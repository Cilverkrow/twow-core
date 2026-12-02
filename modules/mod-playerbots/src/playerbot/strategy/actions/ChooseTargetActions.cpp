#include "playerbot/strategy/Action.h"
#include "ChooseTargetActions.h"
#include "Movement/MovementGenerator.h"
#include "AI/CreatureAI.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"   // twow-repo#333 P1-aa: ProfessionTripOpenKind
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/values/FreeMoveValues.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/CombatRule.h"   // A3 step 5: the healer gate (CombatRule.HealerStart)
#include "playerbot/InvalidTargetPolicy.h"
#include "playerbot/RetargetEmptyPolicy.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/RotCastPolicy.h"
#include "playerbot/PullSelfPolicy.h"   // twow-repo#726 PULL-SELF: [RotPull] near= suffix
#include "playerbot/RotCastTrace.h"
#include "playerbot/GrindPickPolicy.h"
#include "playerbot/QuestGrindModePolicy.h"
#include "playerbot/QuestSearchPolicy.h"   // twow-repo#614: GreyByLevel
#include "playerbot/QuestNeedPolicy.h"   // A3 step 2 H5: [QuestNeed] picks (QuestBook.NeedPerObjective.Log)
#include "playerbot/SupervisorEnforce.h"   // twow-repo#627 keep-together K-b: KeepOn / KeepLeashGo
#include "playerbot/strategy/values/SharedValueContext.h"   // A3 step 2 H5: the item drop list (GAI_VALUE2)
#include "Formulas.h"
#include <algorithm>

// A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; AiPlayerbot.ActivityTrace.StuckReason, log only, default 0): the bot's
// "attack anything" record and the clock of this evaluation, or none. Off: one config read, nothing is stored.
static ai::stuck_reason::AaSlot StuckReasonSlot(PlayerbotAI* ai)
{
    if (!sPlayerbotAIConfig.activityTraceStuckReason)
        return ai::stuck_reason::AaSlot{ nullptr, 0 };
    return ai::stuck_reason::AaSlot{ &ai->StuckReasonAa(), WorldTimer::getMSTime() };
}

bool DpsAssistAction::isUseful()
{
    // if carry flag, do not start fight
    if (bot->HasAura(23333) || bot->HasAura(23335) || bot->HasAura(34976))
        return false;

    return true;
}

bool AttackAnythingAction::isUseful()
{
    // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; ActivityTrace.StuckReason, log only, default 0): each marker line below names
    // the gate tested next; when this body ends, the note stores the last one (on_sight / ok = true, all others false) for the
    // [StuckReason] line. No test and no result changes. Off: nothing is stored.
    ai::stuck_reason::AaNote stuckNote(StuckReasonSlot(ai), ai::stuck_reason::AaStage::Useful, ai::stuck_reason::AaGate::Activity, relevance);
    if (!ai->AllowActivity(GRIND_ACTIVITY)) //Bot not allowed to be active
        return false;

    stuckNote.gate = ai::stuck_reason::AaGate::RealMaster;
    if (ai->HasRealPlayerMaster())
        return false;

    stuckNote.gate = ai::stuck_reason::AaGate::CannotMove;
    if (!AI_VALUE(bool, "can move around"))
        return false;

    Unit* target = GetTarget();
    stuckNote.gate = target ? ai::stuck_reason::AaGate::Unsafe : ai::stuck_reason::AaGate::NoTarget;

    if (!target || !ai->IsSafe(target))
        return false;

    stuckNote.gate = ai::stuck_reason::AaGate::TripNoGrind;
    // twow-repo#333 Berufe P1-aa (AiPlayerbot.ProfessionTraining.TripNoGrind, OB-00 04.11.2026 after M1r run 8): on an open profession
    // trip (trainer or tool, ai::ProfessionTripOpenKind) a roster bot on its own starts no grind fight - not even through the "attack
    // before being attacked" rule below - so the walk, "rpg buy" and the trainer win. Self-defence stays: a creature that has the bot as
    // its victim or attacks the bot, its pet or its group ("possible attack targets") is still taken (the combat itself starts through
    // "has attackers" -> "set combat state", not here). Switch 0 or another cohort: nothing is read.
    if (ai::cohort::Applies(sPlayerbotAIConfig.professionTrainingTripNoGrind, bot->GetGUIDLow()) && target->GetVictim() != bot &&
        ai::ProfessionTripOpenKind(ai))
    {
        std::list<ObjectGuid> const attackers = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");
        if (std::find(attackers.begin(), attackers.end(), target->GetObjectGuid()) == attackers.end())
            return false;
    }

    stuckNote.gate = ai::stuck_reason::AaGate::HealerOrPull;
    if (!ai::combat_rule::HealerMayAttack(ai))   // A3 step 5: the healer gate (CombatRule.HealerStart, default 0 = the old rule)
        return false;

    // A3 step 5 (CombatRule.RestBeforePull, default 0 = no check): the pull bit - no pull while the rule says rest first, unless the
    // target already fights the bot.
    if (!ai::combat_rule::MayPull(ai, target))
        return false;

    // twow-repo#627 keep-together K-b (AiPlayerbot.QuestGroups.Manager.KeepTogether, default 0; OB-10 7b38e913): the leader of a
    // manager QUEST group starts no attack while a living member on its map is farther than 74 yd (at most 20 s per wait, off for
    // a member after 3 full waits in a row). Self-defence is never held: the bot in combat, or a target that attacks the bot or its
    // group ("possible attack targets", as TripNoGrind above). Key 0 or another cohort: KeepOn is false, nothing is read.
    // [StuckReason] aa_gate=keep_leash: a leash wait is not counted as healer_or_pull.
    stuckNote.gate = ai::stuck_reason::AaGate::KeepLeash;
    if (ai::supervisor::KeepOn(bot->GetGUIDLow()))
    {
        bool selfDefence = bot->IsInCombat() || target->GetVictim() == bot;
        if (!selfDefence)
        {
            std::list<ObjectGuid> const attackers = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");
            selfDefence = std::find(attackers.begin(), attackers.end(), target->GetObjectGuid()) != attackers.end();
        }
        if (!ai::supervisor::KeepLeashGo(ai, selfDefence))
            return false;
    }

    stuckNote.gate = ai::stuck_reason::AaGate::OnSight;
    if(!target->IsPlayer() && bot->isInFront(target,target->GetAttackDistance(bot)*1.5f, M_PI_F*0.5f) && target->CanAttackOnSight(bot) && target->GetLevel() < bot->GetLevel() + 3.0) //Attack before being attacked.
        return true;

    stuckNote.gate = ai::stuck_reason::AaGate::Travelling;
    if (AI_VALUE(bool, "travel target traveling") && CanFreeMoveValue::CanFreeMoveTo(ai, *AI_VALUE(TravelTarget*,"travel target")->GetPosition())) //Bot is traveling
        return false;

    stuckNote.gate = ai::stuck_reason::AaGate::Ok;
    return true;
}

bool ai::AttackAnythingAction::isPossible()
{
    // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; ActivityTrace.StuckReason, log only, default 0): the unchanged test (same
    // operands, same short-circuit) in a local, its result noted for the [StuckReason] line.
    ai::stuck_reason::AaNote stuckNote(StuckReasonSlot(ai), ai::stuck_reason::AaStage::Possible, ai::stuck_reason::AaGate::NotPossible, relevance);
    bool const possible = AttackAction::isPossible() && GetTarget();
    stuckNote.gate = possible ? ai::stuck_reason::AaGate::Ok : ai::stuck_reason::AaGate::NotPossible;
    return possible;
}

bool ai::AttackAnythingAction::Execute(Event& event)
{
    ai::combat_rule::CountPull(ai);   // A3 step 5 (CombatRule.RestBeforePull): pulls and their HP / mana, only with the part on
    // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; ActivityTrace.StuckReason, log only, default 0): this execution's outcome
    // (ok / failed) for the [StuckReason] line, set once the attack result is known. Off: nothing is stored.
    ai::stuck_reason::AaNote stuckNote(StuckReasonSlot(ai), ai::stuck_reason::AaStage::Executed, ai::stuck_reason::AaGate::Failed, relevance);
    // twow-repo#601 S2 diagnostic ([GrindPick], AiPlayerbot.BotUpdateTrace; OB-10 / OB-00 18.10.): the source of this
    // engagement as it was BEFORE the attack starts - AttackAction::Execute puts the bot on the target's attacker list at
    // once, so afterwards a plain grind or quest pull could look like attacker / victim (OB-10 re-check). Off: only this test.
    Unit* const pickTarget = sPlayerbotAIConfig.botUpdateTrace ? GetTarget() : nullptr;
    ai::grind_pick::Source pickSource = ai::grind_pick::Source::None;
    bool pickGrey = false;
    if (pickTarget)
    {
        std::list<ObjectGuid> const attackers = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");
        bool const attacker = std::find(attackers.begin(), attackers.end(), pickTarget->GetObjectGuid()) != attackers.end();
        uint32 const entry = pickTarget->GetEntry();
        bool const neededForQuest = entry && AI_VALUE2(bool, "need for quest", std::to_string(entry));
        Creature* const creature = dynamic_cast<Creature*>(pickTarget);
        pickSource = ai::grind_pick::EngagedSource(attacker, pickTarget->GetVictim() == bot, neededForQuest);
        pickGrey = creature && ai::quest_search::GreyByLevel(creature->GetLevel(), MaNGOS::XP::GetGrayLevel(bot->GetLevel()));   // #614: by level, not XP::Gain
    }

    // twow-repo#601 S2 / S4 [GrindWindow] engaged= / grey_engaged= (GrindMode 1, OB-10 rev. 2): a plain grind engagement (no
    // attacker, not on the bot, no quest need: R4's plain source) of the gap filler's population inside its window (the travel
    // target carries a window end not yet reached, and the quest route backoff still runs: R1 open, read like R1 - an expired
    // gap trip keeps its window end, so after the backoff end no engagement counts as inside a window, recheck; nor after a
    // silent end on an inactive destination while the backoff still runs - the trip is EXPIRED then, recheck 3). No kill hook
    // sees a grey kill (the XP packet comes only with XP), so the engagement is counted, read before the attack like
    // [GrindPick]. Per-bot values and one per-bot quest list, no value per creature. GrindMode 0 / 2: IsQuestGapGrind() is
    // false, nothing else read.
    Unit* const gapTarget = (ai->IsQuestGapGrind() &&
        AI_VALUE(TravelTarget*, "travel target")->GetGapWindowEnd() > uint32(time(nullptr)) &&
        AI_VALUE(TravelTarget*, "travel target")->GetStatus() != TravelStatus::TRAVEL_STATUS_EXPIRED &&
        uint32(time(nullptr)) < uint32(std::max(0, AI_VALUE2(int, "manual int", "quest route backoff until")))) ? GetTarget() : nullptr;
    bool gapPlain = false;
    bool gapGrey = false;
    if (gapTarget)
    {
        std::list<ObjectGuid> const attackers = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");
        std::vector<int32> const& needed = AI_VALUE(std::vector<int32>, "needed quest entries");
        Creature* const creature = dynamic_cast<Creature*>(gapTarget);
        gapPlain = creature && ai::grind_pick::EngagedSource(
            std::find(attackers.begin(), attackers.end(), gapTarget->GetObjectGuid()) != attackers.end(), gapTarget->GetVictim() == bot,
            std::binary_search(needed.begin(), needed.end(), int32(gapTarget->GetEntry()))) == ai::grind_pick::Source::Grind;
        gapGrey = creature && ai::quest_search::GreyByLevel(creature->GetLevel(), MaNGOS::XP::GetGrayLevel(bot->GetLevel()));   // #614: by level, not XP::Gain
    }

    // A3 step 2 H5 (AiPlayerbot.QuestBook.NeedPerObjective.Log, default 0; measurement only, both cohorts): a pick whose source is
    // the quest need (the live "needed quest entries" set) counts in [QuestNeed] picks_quest; picks_stale when its entry serves no open
    // objective of an incomplete quest but a complete one (kill: ReqCreatureOrGOId, item: the item's drop list; a direct check,
    // independent of the live set). Read before the attack, like [GrindPick]; counted only when the attack starts on that target
    // (as [GrindPick]: a failed attempt that is retried counts once, at its engagement). Off: one config read.
    ai::quest_need::BotState* needLog = nullptr;
    Unit* needTarget = nullptr;
    bool needPick = false;
    bool needStale = false;
    if (sPlayerbotAIConfig.questBookNeedPerObjectiveLog)
    {
        needTarget = GetTarget();
        needLog = needTarget && needTarget->GetEntry() ? ai->QuestNeedState() : nullptr;
        if (needLog)
        {
            uint32 const entry = needTarget->GetEntry();
            std::list<ObjectGuid> const attackers = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");
            bool const attacker = std::find(attackers.begin(), attackers.end(), needTarget->GetObjectGuid()) != attackers.end();
            // the live set itself (one binary search, as the gap check above; no value per creature, contract grind_gap_window)
            std::vector<int32> const& neededSet = AI_VALUE(std::vector<int32>, "needed quest entries");
            bool const neededForQuest = std::binary_search(neededSet.begin(), neededSet.end(), int32(entry));
            if (ai::grind_pick::EngagedSource(attacker, needTarget->GetVictim() == bot, neededForQuest) == ai::grind_pick::Source::Quest)
            {
                needPick = true;
                bool servesOpen = false;
                bool servesDone = false;
                for (auto& questStatus : bot->getQuestStatusMap())
                {
                    if (questStatus.second.m_status != QUEST_STATUS_INCOMPLETE)
                        continue;
                    Quest const* quest = sObjectMgr.GetQuestTemplate(questStatus.first);
                    if (!quest || !quest->IsActive())
                        continue;
                    for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; ++objective)
                    {
                        if (quest->ReqCreatureOrGOId[objective] > 0 && uint32(quest->ReqCreatureOrGOId[objective]) == entry)
                            (questStatus.second.m_creatureOrGOcount[objective] < quest->ReqCreatureOrGOCount[objective] ? servesOpen : servesDone) = true;
                        if (quest->ReqItemId[objective] && quest->ReqItemCount[objective])
                        {
                            std::list<int32> const dropList = GAI_VALUE2(std::list<int32>, "item drop list", quest->ReqItemId[objective]);
                            if (std::find(dropList.begin(), dropList.end(), int32(entry)) != dropList.end())
                                (questStatus.second.m_itemcount[objective] < quest->ReqItemCount[objective] ? servesOpen : servesDone) = true;
                        }
                    }
                }
                needStale = ai::quest_need::StalePick(servesOpen, servesDone);
            }
        }
    }

    bool result = AttackAction::Execute(event);
    if (needLog && needPick && result && GetTarget() == needTarget)
    {
        needLog->stats.picksQuest++;
        if (needStale)
            needLog->stats.picksStale++;
    }
    stuckNote.gate = result ? ai::stuck_reason::AaGate::Ok : ai::stuck_reason::AaGate::Failed;
    if (result)
    {
        Unit* grindTarget = GetTarget();
        if (grindTarget)
        {
            // twow-repo#726 PULL-SELF (AiPlayerbot.Grind.PullToSelf, default 0): the grind pull opens the adds-per-pull episode (both
            // cohorts while the switch computes; off: one config read inside).
            ai->OpenPullSelfEpisode();

            std::string grindName = grindTarget->GetName();
            if (!grindName.empty())
            {
                sPlayerbotAIConfig.logEvent(ai, "AttackAnythingAction", grindName + " (lvl " + std::to_string(grindTarget->GetLevel()) + ")", std::to_string(grindTarget->GetEntry()));

                // twow-repo#601 S2 diagnostic: this engagement - the same AttackAnythingAction target bot_events logs above -
                // counted with the source read before the attack, only if it is still the same target.
                if (pickTarget && pickTarget == grindTarget)
                    ai::grind_pick::Global().Add(ai::grind_pick::BandOf(bot->GetLevel()), pickSource, pickGrey);

                // twow-repo#601 S2 / S4 [GrindWindow]: the same target, a plain grind pick of a window (read before the attack).
                if (gapTarget && gapTarget == grindTarget && gapPlain)
                {
                    PlayerbotAI::NoteGrindWindow(uint8(ai::quest_grind_mode::WindowEvent::Engaged));
                    if (gapGrey)
                        PlayerbotAI::NoteGrindWindow(uint8(ai::quest_grind_mode::WindowEvent::GreyEngaged));
                }

                // twow-repo#602 ROT-01 D0 (AiPlayerbot.Rotation.CastTrace): the bot's HP / mana at the grind pull, as its own
                // line (bot_events.csv unchanged); at most 300 lines a minute.
                if (sPlayerbotAIConfig.rotationCastTrace && ai::rot_cast_rt::TakePullBudget(uint32(time(nullptr))))
                {
                    uint32 const guid = bot->GetGUIDLow();
                    int const mana = bot->GetMaxPower(POWER_MANA) ? int(bot->GetPowerPercent(POWER_MANA)) : -1;
                    // twow-repo#726 PULL-SELF / CLI-ROT 28.11.2026: the isolation number of the target (PlayerbotAI::PullSelfNeighbours,
                    // also with Grind.PullToSelf = 0; diagnostic only, behaviour unchanged): near= idle hostiles within near_r yd,
                    // nearest= yd of the closest one, near_us= this call's scan time (0 = from the 1 s cache).
                    uint32 const scannedAt = ai->pullSelfScan.atMs;
                    uint64 const scannedTarget = ai->pullSelfScan.target;
                    float nearest = -1.0f;
                    uint32 const near = ai->PullSelfNeighbours(grindTarget, &nearest);
                    bool const fresh = ai->pullSelfScan.atMs != scannedAt || ai->pullSelfScan.target != scannedTarget;
                    sLog.outBasic("%s%s", ai::rot_cast::FormatPullLine(guid, bot->GetName(), bot->getClass(), bot->GetLevel(),
                        ai::cohort::Letter(guid), grindTarget->GetEntry(), grindTarget->GetLevel(), uint32(bot->GetHealthPercent()),
                        mana, uint32(bot->getAttackers().size()), bot->GetDistance(grindTarget)).c_str(),
                        ai::pull_self::FormatNear(grindTarget->IsCreature(), near, sPlayerbotAIConfig.grindPullToSelfRadius, nearest,
                            fresh ? ai->pullSelfScan.micros : 0u).c_str());
                }

                if (ai->HasStrategy("pull", BotState::BOT_STATE_COMBAT))
                {
                    if (PullStrategy* strategy = PullStrategy::Get(ai))
                    {
                        if (strategy->CanDoPullAction(grindTarget) && (ai->GetBot()->getClass() == CLASS_DRUID || ai->GetBot()->getClass() == CLASS_PALADIN || AI_VALUE2(uint32, "item count", "ammo")))
                        {
                            Event pullEvent("attack anything", grindTarget->GetObjectGuid());
                            bool doAction = ai->DoSpecificAction("pull my target", pullEvent, true);

                            if (doAction)
                            {
                                return true;
                            }
                        }
                    }
                }

                context->GetValue<ObjectGuid>("attack target")->Set(grindTarget->GetObjectGuid());
                ai->StopMoving();
            }
        }
    }

    return result;
}

bool AttackEnemyPlayerAction::isUseful()
{
    return !sPlayerbotAIConfig.IsInPvpProhibitedZone(sServerFacade.GetAreaId(bot));
}

bool AttackEnemyFlagCarrierAction::isUseful()
{
    Unit* target = context->GetValue<Unit*>("enemy flag carrier")->Get();
    // Was bot->HasAura(...) (2026-07-27, fixed) - that's the "am I personally
    // carrying a flag" check used correctly one function above in
    // DpsAssistAction::isUseful() ("if carry flag, do not start fight"), but
    // it was copy-pasted here unchanged. Requiring the ATTACKING bot to
    // already be a flag carrier made this action nearly always false for a
    // normal bot chasing the enemy flag carrier, since regular chasers don't
    // carry a flag - confirmed live: bots chased flag carriers relentlessly
    // but never actually attacked once they caught up. The check belongs on
    // the TARGET (confirming it's genuinely still an active flag carrier),
    // not on the attacker.
    return target && sServerFacade.IsDistanceLessOrEqualThan(sServerFacade.GetDistance2d(bot, target), 75.0f) && (target->HasAura(23333) || target->HasAura(23335) || target->HasAura(34976));
}

bool SelectNewTargetAction::Execute(Event& event)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (target && sServerFacade.UnitIsDead(target))
    {
        // Save the dead target for later looting
        ObjectGuid guid = target->GetObjectGuid();
        if (guid)
        {
            AI_VALUE(LootObjectStack*, "available loot")->Add(guid);
        }
    }

    // Clear the target variables
    ObjectGuid attackTarget = AI_VALUE(ObjectGuid, "attack target");
    std::list<ObjectGuid> possible = AI_VALUE(std::list<ObjectGuid>, "possible targets no los");
    if (attackTarget && find(possible.begin(), possible.end(), attackTarget) == possible.end())
    {
        SET_AI_VALUE(ObjectGuid, "attack target", ObjectGuid());
    }

    // Save the old target and clear the current target
    if(target)
    {
        SET_AI_VALUE(Unit*, "old target", target);
        SET_AI_VALUE(Unit*, "current target", nullptr);
    }
    
    // twow-repo#602 (InvalidTargetPolicy.h, trace for the follow-up (b), log only): the stop below also hits a live but "invalid" target
    if (target && !sServerFacade.UnitIsDead(target))
    {
        ai::invalid_target::droppedLive.fetch_add(1, std::memory_order_relaxed);
        if (bot->IsNonMeleeSpellCasted(false, true, false))   // what InterruptSpell stops: no delayed spells, no channels
            ai::invalid_target::interruptedLive.fetch_add(1, std::memory_order_relaxed);
    }

    // Stop attacking
    bot->SetSelectionGuid(ObjectGuid());
    ai->InterruptSpell();
    bot->AttackStop();


    bool moreAttackers = false;
    // Check if there is any enemy targets available to attack
    if (AI_VALUE(bool, "has attackers"))
    {
        if (ai->HasStrategy("pvp", BotState::BOT_STATE_COMBAT) ||
            ai->HasStrategy("duel", BotState::BOT_STATE_COMBAT))
        {
            // Check if there is an enemy player nearby
            if (AI_VALUE(bool, "has enemy player targets"))
            {
                moreAttackers = true;
                return ai->DoSpecificAction("attack enemy player", event, true);
            }
        }

        // Let the dps/tank assist pick a target to attack
        if (ai->HasStrategy("dps assist", BotState::BOT_STATE_NON_COMBAT))
        {
            moreAttackers = true;
            return TraceRetargetEmpty(ai->DoSpecificAction("dps assist", event, true));
        }
        else if (ai->HasStrategy("tank assist", BotState::BOT_STATE_NON_COMBAT))
        {
            moreAttackers = true;
            return TraceRetargetEmpty(ai->DoSpecificAction("tank assist", event, true));
        }
    }
    
    if (!moreAttackers)
    {
        // Stop pet attacking
        Pet* pet = bot->GetPet();
        if (pet)
        {
            UnitAI* creatureAI = ((Creature*)pet)->AI();
            if (creatureAI)
            {
                // Send pet action packet
                const ObjectGuid& petGuid = pet->GetObjectGuid();
                const ObjectGuid& targetGuid = ObjectGuid();
                const uint8 flag = ACT_COMMAND;
                const uint32 spellId = COMMAND_FOLLOW;
                const uint32 command = (flag << 24) | spellId;

                WorldPacket data(CMSG_PET_ACTION);
                data << petGuid;
                data << command;
                data << targetGuid;
                bot->GetSession()->HandlePetAction(data);
            }
        }
    }

    return false;
}

// twow-repo#602 W24 pattern B (AiPlayerbot.Rotation.RetargetEmptyTrace, RetargetEmptyPolicy.h; OB-00 06.11.2026 decision (A)): log only.
// The assist picked nothing although "has attackers" is true (Zargrum, cfc-C-u2: 580 FAILED in 29 s after a kill, no damage). The line
// names the first attacker that is not in "possible attack targets" and the first filter it fails (PossibleAttackTargetsValue order);
// if every attacker passes, the first one with reason=assist_none. fails= counts the empty picks since the bot's previous line.
bool SelectNewTargetAction::TraceRetargetEmpty(bool picked)
{
    ai::combat_rule::NoteTargetPick(ai, picked);   // A3 step 5 P5 (CombatRule.TargetRule, default 0): an empty pick arms the backoff
    if (picked || !ai::retarget_empty::Applies(sPlayerbotAIConfig.rotationRetargetEmptyTrace, bot->GetGUIDLow()))
        return picked;

    ++retargetEmptyFails;
    uint64 const now = uint64(time(nullptr));
    if (!ai::retarget_empty::Due(retargetEmptyLastLine, now, ai::retarget_empty::LineIntervalSeconds))
        return picked;

    std::list<ObjectGuid> const attackers = AI_VALUE(std::list<ObjectGuid>, "attackers");
    std::list<ObjectGuid> const possible = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");

    Unit* shown = nullptr;
    ObjectGuid shownGuid;
    ai::retarget_empty::Reason reason = ai::retarget_empty::Reason::AssistNone;
    for (ObjectGuid const& guid : attackers)
    {
        Unit* const unit = ai->GetUnit(guid);
        ai::retarget_empty::Reason const first = ai::retarget_empty::Reason(PossibleAttackTargetsValue::FirstFailingFilter(unit, bot, sPlayerbotAIConfig.sightDistance));
        if (first != ai::retarget_empty::Reason::Ok)
        {
            shown = unit;
            shownGuid = guid;
            reason = first;
            break;
        }
        if (!shownGuid)
        {
            shown = unit;
            shownGuid = guid;
        }
    }

    bool const near = shown && shown->IsInWorld() && shown->GetMapId() == bot->GetMapId();
    Unit* const victim = near ? shown->GetVictim() : nullptr;
    char const* const victimKind = !victim ? "none" : victim == bot ? "self" :
        (victim->IsPlayer() && bot->IsInGroup(static_cast<Player*>(victim))) ? "group" : "other";
    sLog.outBasic("[RetargetEmpty] bot=%u level=%u map=%u x=%.0f y=%.0f fails=%u n_att=%u n_pat=%u entry=%u dist=%.1f reason=%s threat=%u"
        " victim=%s in_combat=%u",
        bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), retargetEmptyFails,
        uint32(attackers.size()), uint32(possible.size()), shownGuid.GetEntry(), near ? bot->GetDistance(shown) : -1.0f,
        ai::retarget_empty::ReasonName(reason), (near && shown->getThreatManager().getThreat(bot) > 0.0f) ? 1u : 0u, victimKind,
        bot->IsInCombat() ? 1u : 0u);

    retargetEmptyLastLine = now;
    retargetEmptyFails = 0;
    return picked;
}
