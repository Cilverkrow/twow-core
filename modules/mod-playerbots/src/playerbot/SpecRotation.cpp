// Spec rotations mage/warlock P1 (twow-repo#602 ROT-01; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 311704cb, OB-10 design OK 7cf2cbb5):
// AiPlayerbot.Rotation.SpecMage / AiPlayerbot.Rotation.SpecWarlock. The bodies of the new triggers (M4, W2, W3) and the minute
// summary. The strategy nodes that use them are added only with the key on (the spec strategies); the triggers check the key again,
// so a bot whose strategies were built before a key change stays quiet. Own bot data only (own auras, own pet, current target).
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/SpecRotationPolicy.h"
#include "playerbot/strategy/mage/MageTriggers.h"
#include "playerbot/strategy/warlock/WarlockTriggers.h"

#include <atomic>
#include <ctime>

using namespace ai;

// M4: Arcane Rupture when known and ready and its buff (52502, Arcane Missiles damage) is not on the bot.
bool ArcaneRuptureTrigger::IsActive()
{
    if (!sPlayerbotAIConfig.rotationSpecMage)
        return false;

    uint32 const spellId = AI_VALUE2(uint32, "spell id", "arcane rupture");
    Unit* const target = AI_VALUE(Unit*, "current target");
    if (!spec_rotation::RuptureWanted(spellId != 0, spellId && bot->IsSpellReady(spellId),
        ai->HasAura(spec_rotation::ArcaneRuptureBuffId, bot), target != nullptr))
        return false;

    spec_rotation::Global().rupture.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// M4: Arcane Surge only when the cast check passes (range ignored, as SpellCanBeCastedTrigger): it needs a state the bot cannot see
// in advance, so the node is offered only when the cast can start, never retried on a failed check.
bool ArcaneSurgeTrigger::IsActive()
{
    if (!sPlayerbotAIConfig.rotationSpecMage)
        return false;

    uint32 const spellId = AI_VALUE2(uint32, "spell id", "arcane surge");
    Unit* const target = AI_VALUE(Unit*, "current target");
    if (!spellId || !target || !bot->IsSpellReady(spellId))
        return false;
    if (!ai->CanCastSpell("arcane surge", target, true, nullptr, true))
        return false;

    spec_rotation::Global().surge.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// W2: Health Funnel into the bot's own hurt pet, only while the bot itself is safe (OB-10: guards).
bool HealthFunnelTrigger::IsActive()
{
    if (!sPlayerbotAIConfig.rotationSpecWarlock)
        return false;

    Unit* const pet = AI_VALUE(Unit*, "pet target");
    if (!pet)
        return false;

    uint32 const spellId = AI_VALUE2(uint32, "spell id", "health funnel");
    Unit* const target = AI_VALUE(Unit*, "current target");
    // twow-repo#602 c1 (OB-10 P1 review 65672770): any attacker on the bot blocks the channel, not only its current target (an
    // add hitting a channelling warlock was not seen before). The bot's own attacker set, no other unit is read.
    bool const enemyTargetsBot = !bot->GetAttackers().empty() || (target && target->GetVictim() == bot);
    if (!spec_rotation::FunnelWanted(spellId != 0, !AI_VALUE2(bool, "dead", "pet target"), AI_VALUE2(uint8, "health", "pet target"),
        AI_VALUE2(uint8, "health", "self target"), sPlayerbotAIConfig.mediumHealth, enemyTargetsBot,
        AI_VALUE2(bool, "mounted", "self target")))
        return false;

    spec_rotation::Global().funnel.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// W3: affliction Drain Life below medium health while the bot's own Corruption and Curse of Agony are on the target.
bool AfflictionDrainLifeTrigger::IsActive()
{
    if (!sPlayerbotAIConfig.rotationSpecWarlock)
        return false;

    Unit* const target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    uint32 const spellId = AI_VALUE2(uint32, "spell id", "drain life");
    if (!spec_rotation::DrainLifeWanted(spellId != 0, ai->HasAura("corruption", target, false, true),
        ai->HasAura("curse of agony", target, false, true), AI_VALUE2(uint8, "health", "self target"), sPlayerbotAIConfig.mediumHealth))
        return false;

    spec_rotation::Global().drainLife.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// The minute summary (world thread, RandomPlayerbotMgr): only when a count moved.
void ai::spec_rotation::Report()
{
    static uint32 lastReport = 0;
    uint32 const now = uint32(time(nullptr));
    if (now < lastReport + 60)
        return;
    lastReport = now;
    Counters& c = Global();
    unsigned long long const rupture = c.rupture.exchange(0, std::memory_order_relaxed);
    unsigned long long const surge = c.surge.exchange(0, std::memory_order_relaxed);
    unsigned long long const funnel = c.funnel.exchange(0, std::memory_order_relaxed);
    unsigned long long const drainLife = c.drainLife.exchange(0, std::memory_order_relaxed);
    if (!AnyCount(rupture, surge, funnel, drainLife))
        return;
    sLog.outBasic("[SpecRotation] summary mage=%u warlock=%u rupture=%llu surge=%llu funnel=%llu drain_life=%llu",
        sPlayerbotAIConfig.rotationSpecMage, sPlayerbotAIConfig.rotationSpecWarlock, rupture, surge, funnel, drainLife);
}
