
#include "playerbot/playerbot.h"
#include "MageTriggers.h"
#include "MageActions.h"
#include "playerbot/MageWarlockTriggerFixPolicy.h"

#include <atomic>
#include <ctime>

using namespace ai;

bool AnyMageArmorTrigger::IsActive()
{
    Unit* target = GetTarget();
    return !ai->HasAura("ice armor", target) &&
           !ai->HasAura("frost armor", target) &&
           !ai->HasAura("molten armor", target) &&
           !ai->HasAura("mage armor", target);
}

bool MageArmorTrigger::IsActive()
{
    Unit* target = GetTarget();

    // twow-repo#568 (D33): below 34 "mage armor" is unknown, so the node always
    // ran mage armor IMPOSSIBLE -> ice armor -> frost armor, every 5 s even with ice/frost armor up. With mage
    // armor unknown the trigger asks for the best armor the bot can cast instead (ice armor if
    // known, else frost armor); the node and its alternative chain stay, so the same armor is cast as before.
    if (!AI_VALUE2(uint32, "spell id", "mage armor"))
    {
        if (AI_VALUE2(uint32, "spell id", "ice armor"))
            return !ai->HasAura("ice armor", target);

        return !ai->HasAura("frost armor", target);
    }

    return !ai->HasAura("mage armor", target);
}

bool IceArmorTrigger::IsActive()
{
    Unit* target = GetTarget();
    return !ai->HasAura("ice armor", target) &&
           !ai->HasAura("frost armor", target);
}

bool MoltenArmorTrigger::IsActive()
{
    Unit* target = GetTarget();
    return !ai->HasAura("molten armor", target);
}

bool ManaShieldTrigger::IsActive()
{
    return !ai->HasAura("mana shield", bot) && AI_VALUE2(uint8, "mana", "self target") > sPlayerbotAIConfig.mediumMana;
}

bool IceLanceTrigger::IsActive()
{
    Unit* target = GetTarget();
    return target && ai->HasAnyAuraOf(target, "frost nova", "frostbite", NULL);
}

bool HotStreakTrigger::IsActive()
{
    //Usage by id. By name hot streak aura doesn't work.
    return ai->HasAura(48108, bot);
}

bool FireballOrFrostfireBoltFreeTrigger::IsActive()
{
    return ai->HasAura("fireball!", bot);
}

bool NoImprovedScorchDebuffTrigger::IsActive()
{
    if (bot->HasSpell(11095) || bot->HasSpell(12872) || bot->HasSpell(12873))
    {
        return DebuffTrigger::IsActive();
    }

    return false;
}

// twow-repo#602 ROT-01 B1 (AiPlayerbot.Rotation.MageWarlockTriggerFix, MageWarlockTriggerFixPolicy.h). Switch off: the old rule
// with its TBC ids, unchanged in effect (Cold Snap tried only while Cold Snap itself is on cooldown).
bool ColdSnapTrigger::IsActive()
{
    if (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)
        return ai::mw_fix::ColdSnapOld(bot->IsSpellReady(12472), bot->IsSpellReady(11958));

    uint32 const coldSnap = ai::mw_fix::ColdSnapSpellId;
    uint32 const iceBlock = AI_VALUE2(uint32, "spell id", "ice block");
    uint32 const frostNova = AI_VALUE2(uint32, "spell id", "frost nova");
    uint8 const health = AI_VALUE2(uint8, "health", "self target");
    bool const lowHealth = health < sPlayerbotAIConfig.lowHealth;
    Unit* const target = AI_VALUE(Unit*, "current target");
    bool const enemyWithin10 = target && sServerFacade.IsDistanceLessOrEqualThan(AI_VALUE2(float, "distance", "current target"), 10.0f);
    bool const iceBlockReady = iceBlock && bot->IsSpellReady(iceBlock);
    bool const frostNovaReady = frostNova && bot->IsSpellReady(frostNova);
    if (!ai::mw_fix::ColdSnapWanted(bot->HasSpell(coldSnap), bot->IsSpellReady(coldSnap), iceBlock != 0, iceBlockReady, lowHealth,
        frostNova != 0, frostNovaReady, enemyWithin10, health < sPlayerbotAIConfig.mediumHealth))
        return false;

    ai::mw_fix::Counters& c = ai::mw_fix::Global();
    if (iceBlock && !iceBlockReady && lowHealth)
        c.coldSnapIceBlock.fetch_add(1, std::memory_order_relaxed);
    else
        c.coldSnapFrostNova.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// The minute summary (world thread, RandomPlayerbotMgr): only when a count moved.
void ai::mw_fix::Report()
{
    static uint32 lastReport = 0;
    uint32 const now = uint32(time(nullptr));
    if (now < lastReport + 60)
        return;
    lastReport = now;
    Counters& c = Global();
    unsigned long long const iceBlock = c.coldSnapIceBlock.exchange(0, std::memory_order_relaxed);
    unsigned long long const frostNova = c.coldSnapFrostNova.exchange(0, std::memory_order_relaxed);
    unsigned long long const soulLink = c.soulLink.exchange(0, std::memory_order_relaxed);
    if (!AnyCount(iceBlock, frostNova, soulLink))
        return;
    sLog.outBasic("[MageWarlockTriggerFix] summary mode=%u cold_snap_ice_block=%llu cold_snap_frost_nova=%llu soul_link=%llu",
        sPlayerbotAIConfig.rotationMageWarlockTriggerFix, iceBlock, frostNova, soulLink);
}