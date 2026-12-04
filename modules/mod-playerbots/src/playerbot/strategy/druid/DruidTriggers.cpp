
#include "playerbot/playerbot.h"
#include "playerbot/ServerFacade.h"
#include "DruidTriggers.h"
#include "DruidActions.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/BotSlots.h"
#include "playerbot/FeralStealthIdle.h"
#include <atomic>
#include <ctime>

using namespace ai;

bool NaturesGraspReadyTrigger::IsActive()
{
    uint32 const graspId = AI_VALUE2(uint32, "spell id", "nature's grasp");
    if (!graspId)
        return false;

    SpellEntry const* const graspInfo = sServerFacade.LookupSpellInfo(graspId);
    if (bot->HasSpellCooldown(graspId) || (graspInfo && bot->HasSpellCategoryCooldown(graspInfo->Category)))
        return false;

    return EnemyInRangeTrigger::IsActive();
}

bool EntanglingRootsKiteTrigger::IsActive() 
{ 
	if (!DebuffTrigger::IsActive())
		return false;

    if (AI_VALUE(uint8, "attackers count") > 3)
        return false;

	if (!GetTarget()->HasMana())
		return false;

    std::list<ObjectGuid> attackers = context->GetValue<std::list<ObjectGuid>>("attackers")->Get();
    for (std::list<ObjectGuid>::iterator i = attackers.begin(); i != attackers.end(); i++)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit || !sServerFacade.IsAlive(unit))
            continue;

        if (ai->HasMyAura("entangling roots", unit))
            return false;
    }

    return !HasMaxDebuffs();
}

Value<Unit*>* LifebloomTankTrigger::GetTargetValue()
{
    return context->GetValue<Unit*>("party tank without lifebloom", "lifebloom");
}
// ---------------------------------------------------------------------------------------------------------------------------
// Feral stealth idle (AiPlayerbot.Rotation.FeralStealthIdleDrop; CLI-Deep 05911ee7; policy FeralStealthIdlePolicy.h).

ai::feral_stealth::ReachFacts ai::StealthReachFacts(PlayerbotAI* ai, Player* bot)
{
    AiObjectContext* const context = ai->GetAiObjectContext();
    ai::feral_stealth::ReachFacts f;
    Unit* target = AI_VALUE(Unit*, "enemy player target");
    if (!target)
        target = AI_VALUE(Unit*, "grind target");
    if (!target)
        target = AI_VALUE(Unit*, "dps target");
    if (!target)
        return f;

    f.hasTarget = true;
    f.distance = sServerFacade.GetDistance2d(bot, target);
    f.targetHasVictim = target->GetVictim() != nullptr;
    f.targetMovingWithVictim = f.targetHasVictim && sServerFacade.isMoving(target);
    f.inBattleground = bot->InBattleGround();
#ifndef MANGOSBOT_ZERO
    f.inArena = bot->InArena();
#endif
    return f;
}

bool DruidUnstealthTrigger::IsActive()
{
    if (ai->HasAura("prowl", bot) && !bot->InBattleGround())
    {
        if (!AI_VALUE(bool, "has attackers") && !AI_VALUE(bool, "has enemy player targets"))
        {
            if (AI_VALUE2(bool, "moving", "self target"))
            {
                if (ai->GetMaster())
                {
                    return sServerFacade.IsDistanceGreaterThan(AI_VALUE2(float, "distance", "master target"), 10.0f);
                }
                else
                {
                    return true;
                }
            }
        }
    }

    // Feral stealth idle (switch off: nothing below is read). A stealthed feral out of combat with no stealth target in reach can
    // never move under the "stealthed" multiplier, so the moving rule above never fires: drop Prowl here instead.
    uint32 const mode = sPlayerbotAIConfig.rotationFeralStealthIdleDrop;
    if (!mode || !ai->HasAura("prowl", bot) || !ai->IsStateActive(BotState::BOT_STATE_NON_COMBAT))
        return false;

    uint32 const guidLow = bot->GetGUIDLow();
    unsigned const cohort = ai::cohort::InB(guidLow) ? 1u : 0u;
    ai::feral_stealth::Counters& c = ai::feral_stealth::Global();
    c.checks[cohort].fetch_add(1, std::memory_order_relaxed);

    ai::feral_stealth::IdleFacts f;
    f.stealthed = true;
    f.nonCombat = true;
    f.inBattleground = bot->InBattleGround();
    f.inDungeon = bot->GetMap()->IsDungeon();
    f.hasAttackers = AI_VALUE(bool, "has attackers");
    f.enemyPlayers = AI_VALUE(bool, "has enemy player targets");
    // The master is read only on the bot's own Map object (HARM-RACE guard pair, BotSlots.h).
    Player* const master = ai->GetMaster();
    f.masterStealthed = master && SameMapObject(bot, master) && master->HasStealthAura();
    f.targetInReach = ai::feral_stealth::TargetInReach(StealthReachFacts(ai, bot));
    if (!ai::feral_stealth::DropIdleProwl(f))
        return false;

    c.idle[cohort].fetch_add(1, std::memory_order_relaxed);
    if (!ai::cohort::Applies(mode, guidLow))
        return false;

    c.drops[cohort].fetch_add(1, std::memory_order_relaxed);
    uint32 const now = uint32(time(nullptr));
    if (ai::feral_stealth::LogDue(now, lastDropLog_))
    {
        lastDropLog_ = now;
        sLog.outBasic("[FeralStealthDrop] guid=%u level=%u map=%u zone=%u cohort=%c reason=idle_no_target", guidLow,
            uint32(bot->GetLevel()), bot->GetMapId(), bot->GetZoneId(), ai::cohort::Letter(guidLow));
    }
    return true;
}

namespace
{
unsigned long long TakeCount(std::atomic<std::uint64_t>& counter)
{
    return (unsigned long long)counter.exchange(0, std::memory_order_relaxed);
}
}

void ai::feral_stealth::Report()
{
    static uint32 lastReport = 0;
    uint32 const now = uint32(time(nullptr));
    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop || now < lastReport + 60)
        return;
    lastReport = now;
    Counters& c = Global();
    unsigned long long const checksA = TakeCount(c.checks[0]);
    unsigned long long const checksB = TakeCount(c.checks[1]);
    unsigned long long const idleA = TakeCount(c.idle[0]);
    unsigned long long const idleB = TakeCount(c.idle[1]);
    unsigned long long const dropsA = TakeCount(c.drops[0]);
    unsigned long long const dropsB = TakeCount(c.drops[1]);
    sLog.outBasic("[FeralStealthDrop] summary mode=%u checks=%llu/%llu idle=%llu/%llu drops=%llu/%llu",
        sPlayerbotAIConfig.rotationFeralStealthIdleDrop, checksA, checksB, idleA, idleB, dropsA, dropsB);
}
