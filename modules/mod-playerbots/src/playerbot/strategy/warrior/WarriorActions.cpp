
#include "playerbot/playerbot.h"
#include "WarriorActions.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PullSelfPolicy.h"
#include <cmath>

using namespace ai;

namespace
{
    // twow-repo#726 PULL-SELF: the switch looks at this bot and this target at all - a bot without a real player master, outside a
    // battleground, a creature target (no player position is ever read).
    bool PullSelfLooks(PlayerbotAI* ai, Player* bot, Unit* target)
    {
        return pull_self::Computes(sPlayerbotAIConfig.grindPullToSelf) && !ai->HasRealPlayerMaster() && !bot->InBattleGround() &&
            target && target->IsCreature();
    }

    pull_self::Counters& CountersOf(Player* bot)
    {
        return pull_self::counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0];
    }
}

// twow-repo#726 PULL-SELF C1 (AiPlayerbot.Grind.PullToSelf, default 0; PullSelfPolicy.h): the old reach rule first (unchanged); then,
// while the switch applies, no Charge unless the target is isolated (the bot keeps the target; the node's alternative "reach melee"
// walks in - see the design note, C3 open). The decision is counted here in BOTH arms, once per target (OB-10 V1, 28.11.2026: one
// counting point, so blocked / would_block are comparable); shadow allows the Charge.
bool CastChargeAction::isUseful()
{
    if (!CastReachTargetSpellAction::isUseful())
        return false;
    // switch off: one config read, nothing else (no value lookup, no scan)
    if (!pull_self::Computes(sPlayerbotAIConfig.grindPullToSelf))
        return true;
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!PullSelfLooks(ai, bot, target))
        return true;
    bool const applies = pull_self::Applies(sPlayerbotAIConfig.grindPullToSelf, bot->GetGUIDLow());
    uint32 const neighbours = ai->PullSelfNeighbours(target);
    bool const isolated = pull_self::Isolated(neighbours);
    uint64 const raw = target->GetObjectGuid().GetRawValue();
    if (ai->pullSelfChargeSeen != raw && pull_self::ChargeCountAt(bot->GetDistance(target)))
    {
        ai->pullSelfChargeSeen = raw;
        pull_self::Counters& c = CountersOf(bot);
        bool const inCombat = bot->IsInCombat();
        c.chargeChecks.fetch_add(1, std::memory_order_relaxed);
        if (inCombat)
            c.chargeChecksCombat.fetch_add(1, std::memory_order_relaxed);
        if (!isolated)
        {
            (applies ? c.chargeBlocked : c.chargeWouldBlock).fetch_add(1, std::memory_order_relaxed);
            if (inCombat)
                c.chargeNotIsolatedCombat.fetch_add(1, std::memory_order_relaxed);
            ai->pullSelfEpisode.blocked = true;
        }
    }
    return pull_self::ChargeAllowed(applies, neighbours);
}

// C1/C2: a Charge that was cast is counted; where the switch applies it arms one step back (StepBack > 0).
bool CastChargeAction::Execute(Event& event)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    bool const cast = CastReachTargetSpellAction::Execute(event);
    if (!cast || !PullSelfLooks(ai, bot, target))
        return cast;
    pull_self::Counters& c = CountersOf(bot);
    c.charges.fetch_add(1, std::memory_order_relaxed);
    ai->pullSelfEpisode.charged = true;
    if (!pull_self::Applies(sPlayerbotAIConfig.grindPullToSelf, bot->GetGUIDLow()))
        return cast;
    if (sPlayerbotAIConfig.grindPullToSelfStepBack)
    {
        ai->pullSelfStep.target = target->GetObjectGuid().GetRawValue();
        ai->pullSelfStep.atMs = WorldTimer::getMSTime();
        ai->pullSelfStep.pending = true;
    }
    return cast;
}

// C2: StepBack yd straight away from the target, from the bot's position after the Charge; the point must be in line of sight and
// reachable (MoveTo with path). Once per Charge: the pending step is cleared whether the step starts or not.
bool ChargeStepBackAction::Execute(Event& event)
{
    PlayerbotAI::PullSelfStep const step = ai->pullSelfStep;
    ai->pullSelfStep.pending = false;
    if (!step.pending)
        return false;
    Unit* target = ai->GetUnit(ObjectGuid(step.target));
    // the same Map object first, then the creature's state (the step target is always the charged creature)
    if (!target || !target->IsCreature() || !target->IsInWorld() || target->FindMap() != bot->FindMap() || !target->IsAlive())
        return false;
    pull_self::Counters& c = CountersOf(bot);
    float const dx = bot->GetPositionX() - target->GetPositionX();
    float const dy = bot->GetPositionY() - target->GetPositionY();
    float const len = std::sqrt(dx * dx + dy * dy);
    float const back = float(sPlayerbotAIConfig.grindPullToSelfStepBack);
    // at the target's own spot the line is undefined: step against the bot's facing
    float const ux = len > 0.1f ? dx / len : -std::cos(bot->GetOrientation());
    float const uy = len > 0.1f ? dy / len : -std::sin(bot->GetOrientation());
    float x = bot->GetPositionX() + ux * back;
    float y = bot->GetPositionY() + uy * back;
    float z = bot->GetPositionZ();
    bot->UpdateAllowedPositionZ(x, y, z);
    if (!bot->IsWithinLOS(x, y, z) || !MoveTo(bot->GetMapId(), x, y, z, false, true))
    {
        c.stepFails.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    c.stepBacks.fetch_add(1, std::memory_order_relaxed);
    return true;
}
