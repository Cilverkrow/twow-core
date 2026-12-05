
#include "playerbot/playerbot.h"
#include <algorithm>
#include <chrono>
#include <stdarg.h>
#include <iomanip>
#include <mutex>

#include "Engine.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PerformanceMonitor.h"
#include "playerbot/BotActionLog.h"
#include "playerbot/ActionBudgetPolicy.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/ActionTrail.h"
#include "playerbot/BotUpdateTrace.h"
#include "playerbot/BotCostPolicy.h"   // BOT-COST-01 (twow-repo#808, BotCostTrace): the per-bot cost record and the bucket table
#include "playerbot/GroupOps.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/KnownSpellNodesPolicy.h"   // twow-repo#602 (Rotation.KnownSpellNodes)
#include "playerbot/SpellStampPolicy.h"
#include "playerbot/strategy/actions/GenericSpellActions.h"

#ifdef BUILD_ELUNA
#include "LuaEngine/LuaEngine.h"
#endif

using namespace ai;

// twow-repo#568 (c), AiPlayerbot.WarnUnknownNames (default 0): one "[UnknownName]" line per trigger,
// action or strategy name that has no creator, e.g. 'enemy out of melee range', 'react', 'inferno'.
// Today such names die silently (strategy ignored, trigger skipped, action "UNKNOWN"). Warning only:
// the lookups and their null paths are unchanged. Cost when on: a hash lookup in the engine's own set
// per null result; the process mutex is taken once per name and engine at most.
namespace
{
    // Bounds against names typed by players (co +typo, do <typo>); a full set just stops reporting.
    constexpr size_t UnknownNamesPerEngineCap = 128;
    constexpr size_t UnknownNamesProcessCap = 1024;

    // Region threads run engines in parallel: the process-wide registry only under its mutex.
    bool FirstUnknownNameInProcess(const std::string& key)
    {
        static std::mutex unknownNamesLock;
        static std::set<std::string> unknownNames;
        std::lock_guard<std::mutex> guard(unknownNamesLock);
        if (unknownNames.size() >= UnknownNamesProcessCap)
            return false;
        return unknownNames.insert(key).second;
    }

    const char* UnknownNameKindName(uint8 kind)
    {
        switch (kind)
        {
            case 0: return "trigger";
            case 1: return "action";
            default: return "strategy";
        }
    }

    const char* EngineStateName(BotState state)
    {
        switch (state)
        {
            case BotState::BOT_STATE_COMBAT: return "combat";
            case BotState::BOT_STATE_NON_COMBAT: return "noncombat";
            case BotState::BOT_STATE_DEAD: return "dead";
            case BotState::BOT_STATE_REACTION: return "reaction";
            default: return "other";
        }
    }

    // BOT-COST-01 (twow-repo#808, AiPlayerbot.BotCostTrace): one evaluated action's measured time (the trail's us, no clock read
    // of its own) into the bot's record. The bucket, key and cut name are set once per Action object; after that the hot path
    // compares no strings and allocates nothing. Combat = every action of the combat engine. The per-action name work (slowest
    // action, loop slots) only for a sampled bot; executed = the outcome "OK".
    void NoteActionCost(ai::bot_cost::Record& rec, Action* action, char const* outcome, std::uint64_t us, bool combat)
    {
        if (!action)
            return;
        if (action->costBucket == ai::bot_cost::Unset)
        {
            std::string const name = action->getName();
            action->costKey = ai::bot_cost::KeyOfName(name.c_str());
            ai::bot_cost::CopyName(action->costName, name.c_str());
            action->costBucket = ai::bot_cost::BucketOfName(name.c_str());
        }
        rec.AddBucket(combat ? ai::bot_cost::Combat : ai::bot_cost::Bucket(action->costBucket), us);
        if (rec.sampled)
            rec.NoteAction(action->costKey, action->costName, us, outcome && outcome[0] == 'O' && outcome[1] == 'K' && !outcome[2]);
    }
}

void Engine::WarnUnknownName(UnknownNameKind kind, const std::string& name)
{
    uint8 const k = uint8(kind);
    std::unordered_set<std::string>& seen = unknownNamesSeen[k];
    if (seen.find(name) != seen.end() || seen.size() >= UnknownNamesPerEngineCap)
        return;
    seen.insert(name);

    // Process key without the "::qualifier", so "x::1" and "x::2" are one dead name.
    std::string key(UnknownNameKindName(k));
    key += ':';
    key.append(name, 0, name.find("::"));
    if (!FirstUnknownNameInProcess(key))
        return;

    Player* bot = ai ? ai->GetBot() : nullptr;
    std::string list = ListStrategies();
    if (list.size() > 300)
    {
        list.resize(297);
        list += "...";
    }
    sLog.outError("[UnknownName] kind=%s name='%s' bot=%s class=%u engine=%s strategies=%s",
        UnknownNameKindName(k), name.c_str(), bot ? bot->GetName() : "?", bot ? uint32(bot->getClass()) : 0u,
        EngineStateName(state), list.c_str());
}

Engine::Engine(PlayerbotAI* ai, AiObjectContext *factory, BotState state) : PlayerbotAIAware(ai), aiObjectContext(factory), state(state)
{
    lastRelevance = 0.0f;
    testMode = false;
    lastExecutedAction = nullptr;
}

bool ActionExecutionListeners::Before(Action* action, const Event& event)
{
    bool result = true;
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        result &= (*i)->Before(action, event);
    }
    return result;
}

void ActionExecutionListeners::After(Action* action, bool executed, const Event& event)
{
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        (*i)->After(action, executed, event);
    }
}

bool ActionExecutionListeners::OverrideResult(Action* action, bool executed, const Event& event)
{
    bool result = executed;
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        result = (*i)->OverrideResult(action, result, event);
    }
    return result;
}

bool ActionExecutionListeners::AllowExecution(Action* action, const Event& event)
{
    bool result = true;
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        result &= (*i)->AllowExecution(action, event);
    }
    return result;
}

ActionExecutionListeners::~ActionExecutionListeners()
{
    for (std::list<ActionExecutionListener*>::iterator i = listeners.begin(); i!=listeners.end(); i++)
    {
        delete *i;
    }
    listeners.clear();
}


Engine::~Engine(void)
{
    Reset();

    strategies.clear();
    ClearActionNodeOwners();
}

bool Engine::Reset()
{
    // Re-entrancy guard. This drains and deletes every ActionBasket in `queue`.
    // An action's Execute() is allowed to change the strategy set - BGTactics
    // does it with ChangeStrategy("-buff") / ("-collision") / ("-arena"), and
    // PlayerbotAI::ResetStrategies does it too - and every one of those paths
    // lands in Init() -> Reset() while DoNextAction's do/while walk over the
    // same queue is still running. Draining there ended the tick on the spot
    // ("no actions executed") and freed baskets the walk still owned.
    //
    // So while a walk is in progress we do not touch the queue: we record that
    // a re-init is owed and DoNextAction performs it once the walk has ended.
    // Callers must treat a false return as "deferred, nothing was cleared".
    if (inDoNextAction)
    {
        reinitPending = true;
        // Deliberately greppable: this is the only in-world evidence that the
        // deferral fired. A tick that logs it must go on to log another
        // "A:<action> - OK" rather than "no actions executed".
        LogAction("S:reinit deferred");
        return false;
    }

    ActionNode* action = NULL;
    do
    {
        action = queue.Pop();
        if (!action) break;
        delete action;
    } while (true);

    for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
    {
        TriggerNode* trigger = *i;
        delete trigger;
    }
    triggers.clear();

    for (std::list<Multiplier*>::iterator i = multipliers.begin(); i != multipliers.end(); i++)
    {
        Multiplier* multiplier = *i;
        delete multiplier;
    }
    multipliers.clear();

    return true;
}

void Engine::Init()
{
    // Deferred: the queue belongs to an in-progress DoNextAction walk, which
    // will call Init() again as soon as it finishes.
    if (!Reset())
        return;

    // twow-repo#541 (audit A21): a real rebuild settles a change that was put off while the engine was inactive.
    initStale = false;

    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        strategy->InitMultipliers(multipliers, state);
        strategy->InitTriggers(triggers, state);
        MultiplyAndPush(strategy->getDefaultActions(state), 0.0f, false, Event(), "default");
    }

	if (testMode)
	{
        FILE* file = fopen("test.log", "w");
        fprintf(file, "\n");
        fclose(file);
	}
}

bool Engine::DoNextAction(Unit* unit, int depth, bool minimal, bool isStunned)
{
    LogAction("--- AI Tick ---");
    if (sPlayerbotAIConfig.logValuesPerTick)
        LogValues();

    bool actionExecuted = false;

    // A strategy change issued from inside an action's Execute() must not drop
    // the queue while we are walking it; Reset() parks the re-init instead and
    // we run it below, after the walk.
    bool const wasInDoNextAction = inDoNextAction;

    // twow-repo#541 (audit A21, AiPlayerbot.Perf.LazyEngineInit): a strategy change made while this engine was not
    // running only marked it stale. PlayerbotAI::Reset(false) activates the non-combat engine without Init(), so the
    // owed rebuild runs here, before the first ProcessTriggers. ChangeEngine and Reset(true) already rebuilt it. This
    // also covers an engine marked stale during its own walk (mid-walk ChangeEngine): it is rebuilt on its next walk.
    if (initStale && !wasInDoNextAction)
    {
        ai::lazy_engine_init::caught.fetch_add(1, std::memory_order_relaxed);
        LogAction("S:stale init");
        Init();
    }

    inDoNextAction = true;

    // twow-repo#541 (audit A25, Perf.PartyTargetMemo, default 0): one memo window per pass. A party-target
    // value computed by a trigger or an isUseful is reused by the following isUseful/isPossible/Execute of
    // this pass until the next Execute advances the window (ListenAndExecute). Closed when this returns.
    ValueMemoWindowScope const valueMemoScope(sPlayerbotAIConfig.perfPartyTargetMemo ? &aiObjectContext->GetValueMemoWindow() : nullptr);

    time_t currentTime = time(0);
    // twow-repo#541 (AiPlayerbot.BotUpdateTrace, OB-00 go 10.10.2026): with the trace on, the engine trace
    // carries the microseconds of the value update + trigger phase and of each evaluated action, so a
    // [BotUpdateSlow] line says where the time went. Off: no clock read, the same trace text as before.
    bool const traceUs = sPlayerbotAIConfig.botUpdateTrace;
    std::uint64_t const phaseStartUs = traceUs ? ai::bot_update::NowUs() : 0;
    aiObjectContext->Update();
    std::uint64_t const valuesUs = traceUs ? ai::bot_update::SinceUs(phaseStartUs) : 0;
    // twow-repo#541 (audit A08): this walk, ProcessTriggers and PushDefaultActions run on the bot's
    // own AI tick, so their pushes pass ownerCache = true.
    ProcessTriggers(minimal);
    std::uint64_t const triggersUs = traceUs ? ai::bot_update::SinceUs(phaseStartUs) - valuesUs : 0;
    // twow-repo#596 D (AiPlayerbot.BotUpdateTraceTriggers): a slow trigger pass names its three slowest checks.
    if (traceUs && sPlayerbotAIConfig.botUpdateTraceTriggers && triggersUs >= ai::trigger_time::SlowPhaseUs)
        LogAction("TIME:values %lluus triggers %lluus slow=%s", (unsigned long long)valuesUs,
            (unsigned long long)triggersUs, slowTriggers.Format().c_str());
    else if (traceUs)
        LogAction("TIME:values %lluus triggers %lluus", (unsigned long long)valuesUs,
            (unsigned long long)triggersUs);
    // BOT-COST-01 (twow-repo#808, AiPlayerbot.BotCostTrace, needs BotUpdateTrace): the two phase times into this bot's record
    // (no clock read of its own); each evaluated action follows in logOutcome. Off: one config read, nothing written.
    ai::bot_cost::Record* const costRecord = traceUs && sPlayerbotAIConfig.botCostTrace ? &ai->CostRecord() : nullptr;
    bool const costCombat = state == BotState::BOT_STATE_COMBAT;
    if (costRecord)
    {
        costRecord->AddBucket(ai::bot_cost::Values, valuesUs);
        costRecord->AddBucket(ai::bot_cost::Triggers, triggersUs);
    }
    PushDefaultActions();

    // BOT-COST-01: the action's us is read once and goes into the trail (the same text as before) and, with the switch, the record.
    // One popped action can log twice from the same start (PREREQ, then OK / FAILED / IMPOSSIBLE when no prerequisite was pushed):
    // the record takes only the time not booked yet for that start, so the buckets never count a span twice.
    std::uint64_t costPopStartUs = 0;
    std::uint64_t costPopBookedUs = 0;
    auto logOutcome = [this, traceUs, costRecord, costCombat, &costPopStartUs, &costPopBookedUs](Action* action, char const* outcome,
        std::uint64_t startUs)
    {
        if (traceUs)
        {
            std::uint64_t const us = ai::bot_update::SinceUs(startUs);
            if (costRecord)
            {
                if (startUs != costPopStartUs)
                {
                    costPopStartUs = startUs;
                    costPopBookedUs = 0;
                }
                NoteActionCost(*costRecord, action, outcome, us > costPopBookedUs ? us - costPopBookedUs : 0, costCombat);
                costPopBookedUs = us;
            }
            LogAction("A:%s - %s %lluus", action->getName().c_str(), outcome, (unsigned long long)us);
        }
        else
            LogAction("A:%s - %s", action->getName().c_str(), outcome);
    };

    std::vector<Action*> modifiedActions;

    int iterations = 0;
    int iterationsPerTick = queue.Size() * (minimal ? (uint32)(sPlayerbotAIConfig.iterationsPerTick / 2) : sPlayerbotAIConfig.iterationsPerTick);
    bool hasBasket = false;
    do 
    {
        float relevance = 0.0f, oldRelevance = 0.0f; // just for reference
        bool skipPrerequisites = false;
        Event event;
        ActionNode* actionNode = NULL;
        bool popped = false;

        {
            // `basket` lives only inside this block, and the block ends at the
            // Pop that frees it. Everything the rest of the iteration needs is
            // copied out first, so no code past the Pop can name the freed
            // basket at all - it is a compile error, not a use-after-free.
            // `hasBasket` carries the only thing the loop condition needs.
            ActionBasket* basket = queue.Peek();
            hasBasket = (basket != NULL);
            if (basket)
            {
                relevance = basket->getRelevance();
                oldRelevance = relevance;
                skipPrerequisites = basket->isSkipPrerequisites();
                event = basket->getEvent();
                if (minimal && (relevance < 100))
                    continue;

                // NOTE: queue.Pop() deletes basket
                actionNode = queue.Pop();
                popped = true;
            }
        }

        if (popped)
        {
            std::uint64_t const actionStartUs = traceUs ? ai::bot_update::NowUs() : 0;
            Action* action = InitializeAction(actionNode);

            // twow-repo#541 (audit A11, AiPlayerbot.Perf.LogActionFastPath): the PerfMon key (a heap
            // string per popped action) only when PerfMon is on; start() returns null otherwise.
            std::unique_ptr<PerformanceMonitorOperation> pmo1;
            if (!sPlayerbotAIConfig.perfLogActionFastPath || sPlayerbotAIConfig.perfMonEnabled)
            {
                std::string actionName = (action ? action->getName() : "unknown");
                if (!event.getSource().empty())
                    actionName += " <" + event.getSource() + ">";

                pmo1 = sPerformanceMonitor.start(PERF_MON_ACTION, actionName, ai);
            }

            if(action)
                action->setRelevance(relevance);

            if (!action)
            {
                if (sPlayerbotAIConfig.CanLogAction(ai, actionNode->getName(), false, ""))
                {
                    std::ostringstream out;
                    out << "try: ";
                    out << actionNode->getName();
                    out << " unknown (";

                    out << std::fixed << std::setprecision(3);
                    out << relevance << ")";

                    if (!event.getSource().empty())
                        out << " [" << event.getSource() << "]";

                    if (ai->GetMaster())
                    {
                        ai->TellPlayerNoFacing(ai->GetMaster(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
                    }
                    else
                    {
                        ai->GetBot()->Say(out.str(), (ai->GetBot()->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                    }
                }
                LogAction("A:%s - UNKNOWN", actionNode->getName().c_str());
            }
            else
            {
                bool isUseful = false;
                if (!isStunned || action->isUsefulWhenStunned())
                {
                    auto pmo2 = sPerformanceMonitor.start(PERF_MON_ACTION, "isUseful", ai);
                    isUseful = action->isUseful();
                    pmo2.reset();
                }

                if (isUseful)
                {
                    if (std::find(modifiedActions.begin(), modifiedActions.end(), action) == modifiedActions.end())
                    {
                        for (std::list<Multiplier*>::iterator i = multipliers.begin(); i != multipliers.end(); i++)
                        {
                            Multiplier* multiplier = *i;
                            relevance *= multiplier->GetValue(action);

                            action->setRelevance(relevance);
                            if (!relevance)
                            {
                                LogAction("Multiplier %s made action %s useless", multiplier->getName().c_str(), action->getName().c_str());
                                break;
                            }
                        }
                    }

                    ActionBasket* peekAction = queue.Peek();
                    if (relevance < oldRelevance && peekAction && peekAction->getRelevance() > relevance) //Relevance changed. Try again.
                    {
                        modifiedActions.push_back(action);
                        PushAgain(actionNode, relevance, event, true);
                        continue;
                    }

                    if (!skipPrerequisites)
                    {
                        logOutcome(action, "PREREQ", actionStartUs);
                        if (MultiplyAndPush(actionNode->getPrerequisites(), relevance + 0.02, false, event, "prereq", true))
                        {
                            PushAgain(actionNode, relevance + 0.01, event, true);
                            continue;
                        }
                    }

                    auto pmo3 = sPerformanceMonitor.start(PERF_MON_ACTION, "isPossible", ai);
                    bool isPossible = action->isPossible();
                    pmo3.reset();

                    if (isPossible && relevance)
                    {
                        // twow-repo#591 (AiPlayerbot.Perf.ActionBudgetStartExempt): a bot without an active travel target chooses one without budget.
                        bool budgetStartExempt = false;
                        if (action && sPlayerbotAIConfig.perfActionBudget && sPlayerbotAIConfig.perfActionBudgetStartExempt &&
                            ai::action_budget::IsTravelTargetChoice(action->getName()))
                        {
                            TravelTarget* travelTarget = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get();
                            budgetStartExempt = ai::action_budget::StartExempt(true, action->getName(), travelTarget && travelTarget->IsActive());
                            if (budgetStartExempt)
                                ai::action_budget::Counter(ai::action_budget::StartExempted).fetch_add(1, std::memory_order_relaxed);
                        }

                        // twow-repo#541 (owner 11.10.2026, AiPlayerbot.Perf.ActionBudget): an expensive action needs budget of
                        // this map thread and world tick (ActionBudgetPolicy.h). Without it the action goes back into the queue
                        // unchanged and this bot's tick ends; after MaxDeferrals deferrals in a row it runs regardless.
                        // twow-repo#591 (CLI-PATH, 15.10.2026): taken only here, once isUseful and isPossible passed - an
                        // action that would be dropped as useless no longer uses a slot, and "executed" counts executions.
                        if (action && sPlayerbotAIConfig.perfActionBudget && !budgetStartExempt &&
                            ai::action_budget::IsExpensive(action->getName(), sPlayerbotAIConfig.perfActionBudgetActions))
                        {
                            uint32 const window = ai::action_budget::Window(WorldTimer::getMSTime());
                            if (!ai::action_budget::TryTake(sPlayerbotAIConfig.perfActionBudget, ai->GetBot()->GetGUIDLow(), window,
                                window, actionBudgetDeferrals, ai::action_budget::ThreadLocal(), sPlayerbotAIConfig.perfActionBudgetLimit))
                            {
                                ++actionBudgetDeferrals;
                                ai::action_budget::Counter(ai::action_budget::Deferred).fetch_add(1, std::memory_order_relaxed);
                                LogAction("A:%s - DEFERRED", action->getName().c_str());
                                PushAgain(actionNode, relevance, event, true);
                                break;
                            }
                            ai::action_budget::Counter(actionBudgetDeferrals >= ai::action_budget::MaxDeferrals
                                ? ai::action_budget::Forced : ai::action_budget::Executed).fetch_add(1, std::memory_order_relaxed);
                            actionBudgetDeferrals = 0;
                        }

                        auto pmo4 = sPerformanceMonitor.start(PERF_MON_ACTION, "Execute", ai);
                        actionExecuted = ListenAndExecute(action, event);
                        pmo4.reset();

#ifdef PLAYERBOT_ELUNA
                        // used by eluna    
                        if (Eluna* e = ai->GetBot()->GetEluna())
                            e->OnActionExecute(ai, action->getName(), actionExecuted);
#endif

                        if (actionExecuted)
                        {
                            logOutcome(action, "OK", actionStartUs);
                            MultiplyAndPush(actionNode->getContinuers(), 0, false, event, "cont", true);
                            lastRelevance = relevance;
                            delete actionNode;
                            break;
                        }
                        else
                        {
                            logOutcome(action, "FAILED", actionStartUs);
                            MultiplyAndPush(actionNode->getAlternatives(), relevance + 0.03, false, event, "alt", true);
                        }
                    }
                    else
                    {
                        if (sPlayerbotAIConfig.CanLogAction(ai,actionNode->getName(), false, ""))
                        {
                            std::ostringstream out;
                            out << "try: ";
                            out << action->getName();
                            out << " impossible (";

                            out << std::fixed << std::setprecision(3);
                            out << action->getRelevance() << ")";

                            if (!event.getSource().empty())
                                out << " [" << event.getSource() << "]";

        if (ai->GetMaster())
                            {
                                ai->TellPlayerNoFacing(ai->GetMaster(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
                            }
                            else
                            {
                                ai->GetBot()->Say(out.str(), (ai->GetBot()->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                            }
                        }
                        logOutcome(action, "IMPOSSIBLE", actionStartUs);
                        // twow-repo#602 T3 (CombatRule.TankTargetTrace): mf_imp of a healer priest in a group fight.
                        if (sPlayerbotAIConfig.combatRuleTankTargetTrace)
                            ai->NoteTankTargetImpossible(actionNode->getName());
                        MultiplyAndPush(actionNode->getAlternatives(), relevance + 0.03, false, event, "alt", true);
                    }
                }
                else
                {
                    if (sPlayerbotAIConfig.CanLogAction(ai,actionNode->getName(), false, ""))
                    {
                        std::ostringstream out;
                        out << "try: ";
                        out << action->getName();
                        out << " useless (";

                        out << std::fixed << std::setprecision(3);
                        out << action->getRelevance() << ")";

                        if (!event.getSource().empty())
                            out << " [" << event.getSource() << "]";

        if (ai->GetMaster())
                        {
                            ai->TellPlayerNoFacing(ai->GetMaster(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
                        }
                        else
                        {
                            ai->GetBot()->Say(out.str(), (ai->GetBot()->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                        }
                    }
                    lastRelevance = relevance;
                    logOutcome(action, "USELESS", actionStartUs);
                }
            }
            delete actionNode;
        }
    }
    while (hasBasket && ++iterations <= iterationsPerTick);

    /*
    if (!basket)
    {
        lastRelevance = 0.0f;
        PushDefaultActions();
        if (queue.Peek() && depth < 2)
            return DoNextAction(unit, depth + 1, minimal, isStunned);
    }
    */

    // MEMORY FIX TEST
 /*   do {
        basket = queue.Peek();
        if (basket) {
            // NOTE: queue.Pop() deletes basket
            delete queue.Pop();
        }
    } while (basket);*/

    if (time(0) - currentTime > 1) {
        LogAction("too long execution");
    }

    if (!actionExecuted)
        LogAction("no actions executed");

    queue.RemoveExpired();

    inDoNextAction = wasInDoNextAction;
    if (!inDoNextAction && reinitPending)
    {
        reinitPending = false;
        Init();
    }

    return actionExecuted;
}

ActionNode* Engine::CreateActionNode(const std::string& name, bool ownerCache)
{
    // twow-repo#541 (audit A08): same first-match answer from the per-engine owner cache, only on
    // the bot's own AI tick (ownerCache), never for ExecuteAction/CanExecuteAction.
    if (ownerCache && sPlayerbotAIConfig.perfActionNodeOwnerCache)
        return CreateActionNodeCached(name);

    ActionNode* actionNode = nullptr;
    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        actionNode = strategy->GetAction(name);
        if (actionNode)
        {
            break;
        }
    }

    if (!actionNode)
    {
        actionNode = new ActionNode(name);
    }

    return actionNode;
}

// twow-repo#541 (audit A08, AiPlayerbot.Perf.ActionNodeOwnerCache). Gives the same answer as the walk
// in CreateActionNode with less work. Which strategy answers a name depends only on the part before
// the first "::": NamedObjectFactory::Create looks up exactly that, and every ActionNode creator
// returns a new node unconditionally. So the first answering strategy in `strategies` order, or
// "none", is remembered per base name. actionNodeOwners is emptied at every change of `strategies`,
// so an entry always describes the current set, also while Init() is deferred (reinitPending) or
// skipped (initMode). The owner still builds the node from the full name, fresh on every call,
// because the caller deletes it.
ActionNode* Engine::CreateActionNodeCached(const std::string& name)
{
    std::string baseName(name, 0, name.find("::"));

    auto const cached = actionNodeOwners.find(baseName);
    if (cached != actionNodeOwners.end())
    {
        Strategy* const owner = cached->second;
        if (!owner)
            return new ActionNode(name);

        if (ActionNode* actionNode = owner->GetAction(name))
            return actionNode;
        // Not reachable while creators are unconditional. Walk again exactly as before.
    }

    ActionNode* actionNode = nullptr;
    Strategy* owner = nullptr;
    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        actionNode = strategy->GetAction(name);
        if (actionNode)
        {
            owner = strategy;
            break;
        }
    }

    actionNodeOwners[baseName] = owner;

    if (!actionNode)
    {
        actionNode = new ActionNode(name);
    }

    return actionNode;
}

bool Engine::MultiplyAndPush(NextAction** actions, float forceRelevance, bool skipPrerequisites, const Event& event, const char* pushType, bool ownerCache)
{
    bool pushed = false;
    if (actions)
    {
        for (int j=0; actions[j]; j++)
        {
            NextAction* nextAction = actions[j];
            if (nextAction)
            {
                ActionNode* actionNode = CreateActionNode(nextAction->getName(), ownerCache);
                InitializeAction(actionNode);

                bool shouldPush = false;
                float k = nextAction->getRelevance();
                if (forceRelevance > 0.0f)
                {
                    k = forceRelevance;
                }
                else if (strcmp(pushType, "default") == 0)
                {
                    k -= 200.0f;
                    shouldPush = true;
                }
                else if (strcmp(pushType, "prereq") == 0 || strcmp(pushType, "alt") == 0 || strcmp(pushType, "again") == 0)
                {
                    k = forceRelevance;
                    shouldPush = true;
                }

                if (!shouldPush)
                {
                    shouldPush = k > 0.0f;
                }

                if (shouldPush)
                {
                    LogAction("PUSH:%s - %f (%s)", actionNode->getName().c_str(), k, pushType);
                    queue.Push(new ActionBasket(actionNode, k, skipPrerequisites, event));
                    pushed = true;
                }
                else
                {
                    delete actionNode;
                }

                delete nextAction;
            }
            else
                break;
        }
        delete[] actions;
    }
    return pushed;
}

ActionResult Engine::ExecuteAction(const std::string& name, Event& event)
{
    ActionResult actionResult = ACTION_RESULT_UNKNOWN;
    ActionNode* actionNode = CreateActionNode(name);
    if (actionNode)
    {
        auto pmo1 = sPerformanceMonitor.start(PERF_MON_ACTION, name, ai);
        Action* action = InitializeAction(actionNode);
        if (action)
        {
            auto pmo2 = sPerformanceMonitor.start(PERF_MON_ACTION, "isUseful", ai);
            bool isUseful = action->isUseful();
            pmo2.reset();
            
            if (isUseful)
            {
                auto pmo3 = sPerformanceMonitor.start(PERF_MON_ACTION, "isPossible", ai);
                bool isPossible = action->isPossible();
                pmo3.reset();

                if (isPossible)
                {
                    action->MakeVerbose(event.getOwner() != nullptr);
                    auto pmo4 = sPerformanceMonitor.start(PERF_MON_ACTION, "Execute", ai);
                    bool executionResult = ListenAndExecute(action, event);
                    pmo4.reset();

                    MultiplyAndPush(action->getContinuers(), 0.0f, false, event, "default");
                    actionResult = executionResult ? ACTION_RESULT_OK : ACTION_RESULT_FAILED;
                }
                else
                {
                    actionResult = ACTION_RESULT_IMPOSSIBLE;
                }
            }
            else
            {
                actionResult = ACTION_RESULT_USELESS;
            }
        }
        delete actionNode;
    }

    return actionResult;
}

bool Engine::CanExecuteAction(const std::string& name, bool isUseful, bool isPossible)
{
    bool result = true;
    ActionNode* actionNode = CreateActionNode(name);
    if (actionNode)
    {
        Action* action = InitializeAction(actionNode);
        if (action)
        {
            if (isUseful)
            {
                result &= action->isUseful();
            }

            if (isPossible)
            {
                result &= action->isPossible();
            }
        }

        delete actionNode;
    }

    return result;
}

void Engine::addStrategy(const std::string& name)
{
    uint64 const tokenBefore = StrategySetToken();

    // The second argument means "rebuild now", and initMode means the opposite
    // - hold rebuilds back until the bulk change is done - so passing one as
    // the other had it exactly backwards. Neither removal needs its own
    // rebuild: they belong to this add, which rebuilds once at the end.
    removeStrategy(name, false);

    Strategy* strategy = aiObjectContext->GetStrategy(name);
    if (strategy)
    {
        std::set<std::string> siblings = aiObjectContext->GetSiblingStrategy(name);
        for (std::set<std::string>::iterator i = siblings.begin(); i != siblings.end(); i++)
        {
            removeStrategy(*i, false);
        }

        LogAction("S:+%s", strategy->getName().c_str());
        if (strategies.insert(std::make_pair(strategy->getName(), strategy)).second)
        {
            strategiesHash ^= StrategyNameHash(strategy->getName());
            // twow-repo#541 (audit A08): the new strategy can be the first to answer a name.
            ClearActionNodeOwners();
        }
        strategy->OnStrategyAdded(state);
    }
    else if (sPlayerbotAIConfig.warnUnknownNames)
    {
        WarnUnknownName(UnknownNameKind::Strategy, name);  // twow-repo#568 (c), warning only
    }

    // Init() empties the action queue, so only pay it when the strategy set
    // actually moved. Re-adding a strategy the engine already carries used to
    // wipe the queue for nothing.
    if (!initMode && StrategySetToken() != tokenBefore)
    {
        Init();
    }
}

void Engine::addStrategies(std::string first, ...)
{
	addStrategy(first);

	va_list vl;
	va_start(vl, first);

	const char* cur;
	do
	{
		cur = va_arg(vl, const char*);
		if (cur)
			addStrategy(cur);
	}
	while (cur);

	va_end(vl);
}

bool Engine::removeStrategy(const std::string& name, bool init)
{
    std::map<std::string, Strategy*>::iterator i = strategies.find(name);
    if (i == strategies.end())
        return false;

    LogAction("S:-%s", name.c_str());

    // DETACH FIRST, notify second. OnStrategyRemoved is allowed to change the
    // strategy set - RpgStrategy's removes "rpg bg" - and that invalidates the
    // iterator we are holding. The old order then read i->first and erased a
    // node that no longer existed, which tears the tree apart on rebalance
    // (SIGABRT in std::_Rb_tree_rebalance_for_erase, reached through
    // ChangeStrategy from inside OnStrategyRemoved).
    //
    // Notifying afterwards also matches what the name promises: by the time a
    // strategy hears it was removed, it is removed. The map holds raw pointers
    // and does not own the strategies (removeAllStrategies only clear()s), so
    // the pointer stays good across the erase.
    Strategy* const removed = i->second;
    strategiesHash ^= StrategyNameHash(i->first);
    // twow-repo#541 (audit A08): the removed strategy may have been the cached owner. Empty the owner
    // cache right after the erase, before OnStrategyRemoved, which may itself change the set or push.
    strategies.erase(i);
    ClearActionNodeOwners();

    if (removed)
        removed->OnStrategyRemoved(state);

    if (init)
    {
        Init();
    }
    
    return true;
}

void Engine::removeAllStrategies()
{
    strategies.clear();
    strategiesHash = 0;
    ClearActionNodeOwners();
    Init();
}

void Engine::toggleStrategy(const std::string& name)
{
    if (!removeStrategy(name, !initMode))
        addStrategy(name);
}

bool Engine::HasStrategy(const std::string& name)
{
    return strategies.find(name) != strategies.end();
}

Strategy* Engine::GetStrategy(const std::string& name) const
{
    auto i = strategies.find(name);
    if (i != strategies.end())
    {
        return i->second;
    }

    return nullptr;
}

bool Engine::KnownSpellNodeSkip(TriggerNode* node)
{
    using namespace ai::known_spell_nodes;
    Player* const bot = ai->GetBot();
    std::uint64_t const stamp = ai::spellstamp::Make(bot->GetSpellMap().size(), bot->GetLevel(), bot->GetFreeTalentPoints(), 0);
    std::uint32_t const nowMs = WorldTimer::getMSTime();
    if (!Recheck(node->knownSpellTaken, node->knownSpellStamp, stamp, nowMs, node->knownSpellTakenMs))
        return node->knownSpellSkip;

    // After a stamp change the "spell id" value may predate the learn (it is refreshed every few seconds): read it fresh.
    bool const stampChanged = node->knownSpellTaken && node->knownSpellStamp != stamp;
    Global().recomputes.fetch_add(1, std::memory_order_relaxed);
    if (stampChanged)
        Global().stampChanges.fetch_add(1, std::memory_order_relaxed);

    NextAction** handlers = node->getHandlers();
    bool skip = handlers && handlers[0];
    for (int i = 0; skip && handlers[i]; i++)
    {
        std::string const name = handlers[i]->getName();
        Action* const action = aiObjectContext->GetAction(name);
        CastSpellAction* const cast = dynamic_cast<CastSpellAction*>(action);
        Handler h;
        h.spellAction = cast != nullptr;
        if (cast)
        {
            h.keepsUnknown = cast->NodeCheckKeepsUnknownSpell() || cast->NodeCheckSpellName() == "mount";
            if (!h.keepsUnknown)
            {
                Value<uint32>* const idValue = aiObjectContext->GetValue<uint32>("spell id", cast->NodeCheckSpellName());
                if (idValue && stampChanged)
                    idValue->Reset();
                h.spellKnown = !idValue || idValue->Get() != 0;
            }
            if (!h.keepsUnknown && !h.spellKnown)
            {
                ActionNode* const actionNode = CreateActionNode(name);
                actionNode->setAction(action);
                NextAction** alternatives = actionNode->getAlternatives();
                h.hasAlternatives = alternatives && alternatives[0];
                NextAction::destroy(alternatives);
                delete actionNode;
            }
        }
        skip = Dead(h);
    }
    NextAction::destroy(handlers);

    node->knownSpellTaken = true;
    node->knownSpellSkip = skip;
    node->knownSpellStamp = stamp;
    node->knownSpellTakenMs = nowMs;
    return skip;
}

void Engine::ProcessTriggers(bool minimal)
{
    // twow-repo#596 D (AiPlayerbot.BotUpdateTraceTriggers): each trigger check timed, the three slowest kept for the
    // TIME entry of DoNextAction. Off: no clock read.
    bool const timeTriggers = sPlayerbotAIConfig.botUpdateTrace && sPlayerbotAIConfig.botUpdateTraceTriggers;
    if (timeTriggers)
        slowTriggers.Clear();

    for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
    {
        TriggerNode* node = *i;
        if (!node)
            continue;

        Trigger* trigger = node->getTrigger();
        if (!trigger)
        {
            trigger = aiObjectContext->GetTrigger(node->getName());
            node->setTrigger(trigger);
            if (!trigger && sPlayerbotAIConfig.warnUnknownNames)
                WarnUnknownName(UnknownNameKind::Trigger, node->getName());  // twow-repo#568 (c), warning only
        }
        if (!trigger)
            continue;

        // twow-repo#568 (D63, AiPlayerbot.Perf.EventTriggerSkip): an event-only trigger (chat command, world packet)
        // returns Event() from Check() while its event flag is unset, so that poll is skipped. A set flag is checked
        // and handled on this pass as before; the Reset loop below still covers every trigger.
        if (sPlayerbotAIConfig.perfEventTriggerSkip && !testMode && trigger->IsEventOnly() && !trigger->IsAlreadyTriggered())
            continue;

        // twow-repo#602 (AiPlayerbot.Rotation.KnownSpellNodes, default 1): a node whose every handler is a spell the bot does not
        // know, without alternatives, is not checked: its push could only end IMPOSSIBLE (KnownSpellNodesPolicy.h), also with a
        // set event flag (the reset loop below clears it). The answer is taken again after a learn, level-up or talent change.
        if (sPlayerbotAIConfig.rotationKnownSpellNodes && !testMode &&
            ai::cohort::Applies(sPlayerbotAIConfig.rotationKnownSpellNodes, ai->GetBot()->GetGUIDLow()))
        {
            std::uint32_t const cls = std::min<std::uint32_t>(ai->GetBot()->getClass(), ai::known_spell_nodes::MaxClass - 1);
            if (KnownSpellNodeSkip(node))
            {
                ai::known_spell_nodes::Global().skipped[cls].fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            ai::known_spell_nodes::Global().checked[cls].fetch_add(1, std::memory_order_relaxed);
        }

        if (testMode || trigger->IsAlreadyTriggered() || trigger->needCheck())
        {
            if (minimal && node->getFirstRelevance() < 100)
                continue;
            // twow-repo#541 (audit A11, AiPlayerbot.Perf.LogActionFastPath): the trigger name copy
            // only when PerfMon is on.
            std::uint64_t const checkStartUs = timeTriggers ? ai::bot_update::NowUs() : 0;   // twow-repo#596 D
            std::unique_ptr<PerformanceMonitorOperation> pmo;
            if (!sPlayerbotAIConfig.perfLogActionFastPath || sPlayerbotAIConfig.perfMonEnabled)
                pmo = sPerformanceMonitor.start(PERF_MON_TRIGGER, trigger->getName(), ai);
            Event event = trigger->Check();
            if (timeTriggers)
                slowTriggers.Add(trigger->getName(), ai::bot_update::SinceUs(checkStartUs));

#ifdef PLAYERBOT_ELUNA
            // used by eluna    
            if (Eluna* e = ai->GetBot()->GetEluna())
                e->OnTriggerCheck(ai, trigger->getName(), !event ? false : true);
#endif

            if (!event)
                continue;

            // twow-repo#541 (audit A08): only DoNextAction and ReactionEngine::FindReaction call this,
            // both on the bot's own AI tick (PlayerbotAI::UpdateAI).
            MultiplyAndPush(node->getHandlers(), 0.0f, false, event, "trigger", true);
            LogAction("T:%s", trigger->getName().c_str());
        }
    }

    for (std::list<TriggerNode*>::iterator i = triggers.begin(); i != triggers.end(); i++)
    {
        Trigger* trigger = (*i)->getTrigger();
        if (trigger) trigger->Reset();
    }
}

void Engine::PushDefaultActions()
{
    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        Strategy* strategy = i->second;
        // twow-repo#541 (audit A08): only DoNextAction calls this, on the bot's own AI tick.
        MultiplyAndPush(strategy->getDefaultActions(state), 0.0f, false, Event(), "default", true);
    }
}

std::string Engine::ListStrategies()
{   
    std::string s;
    if (strategies.empty())
        return s;

    for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
    {
        s.append(i->first);
        s.append(", ");
    }
    return s.substr(0, s.length() - 2);
}

std::list<std::string_view> Engine::GetStrategies()
{
    std::list<std::string_view> result;
    for (const auto& strategy : strategies)
    {
        result.push_back(strategy.first);
    }
    return result;
}

void Engine::PushAgain(ActionNode* actionNode, float relevance, const Event& event, bool ownerCache)
{
    NextAction** nextAction = new NextAction*[2];
    nextAction[0] = new NextAction(actionNode->getName(), relevance);
    nextAction[1] = NULL;
    MultiplyAndPush(nextAction, relevance, true, event, "again", ownerCache);
    delete actionNode;
}

bool Engine::ContainsStrategy(StrategyType type)
{
	for (std::map<std::string, Strategy*>::iterator i = strategies.begin(); i != strategies.end(); i++)
	{
		Strategy* strategy = i->second;
		if (strategy->GetType() & type)
			return true;
	}
	return false;
}

Action* Engine::InitializeAction(ActionNode* actionNode)
{
    Action* action = actionNode->getAction();
    if (!action)
    {
        action = aiObjectContext->GetAction(actionNode->getName());
        actionNode->setAction(action);
        if (!action && sPlayerbotAIConfig.warnUnknownNames)
            WarnUnknownName(UnknownNameKind::Action, actionNode->getName());  // twow-repo#568 (c), warning only
    }

    if (action)
    {
        action->SetReaction(false);
    }

    return action;
}

bool Engine::ListenAndExecute(Action* action, Event& event)
{
    bool actionExecuted = false;
    Action* prevExecutedAction = lastExecutedAction;
    if (actionExecutionListeners.Before(action, event))
    {
        ai->SetLastEvent(event);
        // BOT-12 (twow-repo#677): the outermost action of this thread, for the [GroupOps] off-thread group counts (one pointer
        // pair per execution, read only when a group is created or disbanded off the world thread).
        ai::group_ops::ActionScope const groupOpScope(ai, action);
        // #416: time each action for the [BotSlowUpdate] top-3.
        auto const executeStart = std::chrono::steady_clock::now();
        actionExecuted = actionExecutionListeners.AllowExecution(action, event) ? action->Execute(event) : true;
        uint32 const executeMs = uint32(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - executeStart).count());
        if (executeMs)
            ai->RecordActionTime(action->getName(), executeMs);
        if (actionExecuted)
        {
            ai->SetActionDuration(action);
            lastExecutedAction = action;
        }
    }

    std::string lastActionName = prevExecutedAction ? prevExecutedAction->getName() : "";
    if (sPlayerbotAIConfig.CanLogAction(ai, action->getName(), true, lastActionName))
    {
        std::ostringstream out;
        out << "do: ";
        out << action->getName();
        if (actionExecuted)
            out << " 1 (";
        else
            out << " 0 (";

        out << std::fixed << std::setprecision(2);
        out << action->getRelevance() << ")";

        if(!event.getSource().empty())
            out << " [" << event.getSource() << "]";

        if (actionExecuted)
        {
            const uint32 actionDuration = action->GetDuration();
            if (actionDuration > 0)
            {
                out << " (duration: " << ((float)actionDuration / static_cast<float>(IN_MILLISECONDS)) << "s)";
            }
        }

        if (ai->GetMaster())
        {
            ai->TellPlayerNoFacing(ai->GetMaster(), out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
        }
        else
        {
            ai->GetBot()->Say(out.str(), (ai->GetBot()->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
        }
    }

    if (ai->HasStrategy("debug threat", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        AiObjectContext* context = ai->GetAiObjectContext();

        float deltaThreat = LOG_AI_VALUE(float, "my threat::current target")->GetDelta(5.0f);

        float currentThreat = AI_VALUE2(float, "my threat", "current target");
        float tankThreat = AI_VALUE2(float, "tank threat", "current target");
        float relThreat = AI_VALUE2(uint8, "threat", "current target");

        out << "threat: " << int32(currentThreat)<< "+" << int32(deltaThreat) << " / " << int32(tankThreat) << " ||| " << relThreat;

        ai->TellPlayerNoFacing(ai->GetMaster(), out);
    }

    actionExecuted = actionExecutionListeners.OverrideResult(action, actionExecuted, event);
    actionExecutionListeners.After(action, actionExecuted, event);

    // twow-repo#541 (audit A25): the action (executed or failed) may have changed auras, health or targets;
    // every party-target memo of this pass is stale from here on.
    if (sPlayerbotAIConfig.perfPartyTargetMemo)
        aiObjectContext->GetValueMemoWindow().Advance();
    return actionExecuted;
}

void Engine::TraceNote(const char* format, ...)
{
    if (!sPlayerbotAIConfig.botUpdateTrace)
        return;

    char buf[256];
    va_list ap;
    va_start(ap, format);
    vsnprintf(buf, sizeof(buf), format, ap);
    va_end(ap);
    LogAction("%s", buf);
}

void Engine::LogAction(const char* format, ...)
{
    char buf[1024];

    va_list ap;
    va_start(ap, format);
    vsprintf(buf, format, ap);
    va_end(ap);
    lastAction += "|";
    lastAction += buf;
    if (lastAction.size() > 512)
    {
        if (!sPlayerbotAIConfig.botUpdateTraceTailFix)
        {
            lastAction = lastAction.substr(512);
            size_t pos = lastAction.find("|");
            lastAction = (pos == std::string::npos ? "" : lastAction.substr(pos));
        }
        else
        {
            // twow-repo#541 (audit A11, AiPlayerbot.BotUpdateTraceTailFix): keep the newest 512
            // characters, starting at an entry, in place. Same "|entry|entry" layout as before.
            ai::action_trail::KeepNewest(lastAction, 512);
        }
    }

    if (testMode)
    {
        FILE* file = fopen("test.log", "a");
        fprintf(file, "%s",buf);
        fprintf(file, "\n");
        fclose(file);
    }
    else
    {
        Player* bot = ai->GetBot();
        if (sPlayerbotAIConfig.logInGroupOnly && !bot->GetGroup())
            return;

        sLog.outDetail( "%s %s", bot->GetName(), buf);

        // twow-repo#541 (audit A11, AiPlayerbot.Perf.LogActionFastPath): no action-log file can be
        // written (the log is off and none is open) -> the tee below would only pick a tag and reach
        // a Write that returns at GetHandle. sLog here is BotLog, which already drops a DETAIL line
        // nobody keeps (deep dive L1); the call above stays as it is.
        if (sPlayerbotAIConfig.perfLogActionFastPath && !ai::botdiag::BotActionLog::MayWrite())
            return;

        // BotActionLog tee: every PUSH/A/Tick line also lands in the bot's
        // per-bot file under logs/bots/ when AiPlayerbot.EnableActionLog=1.
        // Tag heuristic extracts the first colon-prefix from `buf` so the
        // per-bot log gets useful tags (PUSH / A / T / etc.) instead of
        // a single "ACTION".
        const char* tag = "ENGINE";
        if (strncmp(buf, "PUSH:", 5) == 0)             tag = "PUSH";
        else if (strncmp(buf, "A:", 2) == 0)           tag = "ACTION";
        else if (strncmp(buf, "T:", 2) == 0)           tag = "TRIGGER_REASON";
        else if (strncmp(buf, "--- AI Tick", 11) == 0) tag = "TICK";
        else if (strncmp(buf, "no actions", 10) == 0)  tag = "NO_ACTION";
        ai::botdiag::BotActionLog::Write(ai, tag, "%s", buf);
    }
}

void Engine::ChangeStrategy(const std::string& names, bool deferInitWhileInactive)
{
    std::vector<std::string> splitted = split(names, ',');

    // Each entry would otherwise rebuild every strategy's triggers, although
    // only the set left at the end matters. Hold the rebuilds back for the
    // whole list and do one afterwards - the same thing
    // PlayerbotAI::ResetStrategies does around its bulk change.
    uint64 const tokenBefore = StrategySetToken();

    bool const wasInitMode = initMode;
    initMode = true;

    for (std::vector<std::string>::iterator i = splitted.begin(); i != splitted.end(); i++)
    {
        const char* name = i->c_str();
        switch (name[0])
        {
            case '+':
            {
                addStrategy(name+1);
                break;
            }
            case '-':
            {
                removeStrategy(name+1, false);
                break;
            }
            case '~':
            {
                toggleStrategy(name+1);
                break;
            }
        }
    }

    initMode = wasInitMode;

    // Caller is in a bulk change of its own - it will rebuild when it is done.
    //
    // The set-token guard is what keeps a no-op change cheap; it is no longer
    // what keeps a real one safe - Reset() now defers while DoNextAction owns
    // the queue. Before both, Init() -> Reset() drained `queue` outright, so a
    // ChangeStrategy issued from inside an action's Execute() destroyed every
    // basket DoNextAction had not popped yet and the walk exited on a null
    // Peek(). BGTactics
    // fires exactly that: `ai->ChangeStrategy("-buff", BOT_STATE_NON_COMBAT)`
    // (BattleGroundTactics.cpp:2716-2718) on every tick of a battleground in
    // progress, whether or not "buff" is still attached. In WSG that ran on the
    // relevance-70 `bg check flag` action and killed the rest of the tick, so
    // `bg move to objective` at relevance 1.0 was queued 23,908 times and
    // popped none.
    //
    // twow-repo#541 (audit A21): an engine that is not running gets the new set now (HasStrategy, OnStrategyAdded/
    // Removed already ran) but rebuilds its triggers only on activation; its triggers and queue are not read until then.
    if (!initMode && StrategySetToken() != tokenBefore)
    {
        if (deferInitWhileInactive)
        {
            initStale = true;
            ai::lazy_engine_init::deferred.fetch_add(1, std::memory_order_relaxed);
            LogAction("S:init deferred");
        }
        else
        {
            Init();
        }
    }
}

void Engine::PrintStrategies(Player* requester, const std::string& engineType)
{
    std::string engineStrategies = engineType;
    engineStrategies.append(" Strategies: ");
    engineStrategies.append(ListStrategies());
    ai->TellPlayer(requester, engineStrategies, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, true);
}

void Engine::LogValues()
{
    if (testMode)
        return;

    Player* bot = ai->GetBot();
    if (sPlayerbotAIConfig.logInGroupOnly && !bot->GetGroup())
        return;

    std::string text = ai->GetAiObjectContext()->FormatValues();
    sLog.outDebug( "Values for %s: %s", bot->GetName(), text.c_str());
}
