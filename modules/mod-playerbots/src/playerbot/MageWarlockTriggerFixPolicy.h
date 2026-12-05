#pragma once

#include <atomic>
#include <cstdint>

// Mage/warlock trigger fixes (twow-repo#602 ROT-01, HARM-UPSTREAM bug fix; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 §4, 05.12.2026).
// AiPlayerbot.Rotation.MageWarlockTriggerFix (0 off = default until the acceptance unit, 1 on).
//
// B1 Cold Snap: the frost "cold snap" trigger asked !IsSpellReady(12472) "icy veins" && IsSpellReady(11958) "cold snap" (TBC ids).
//    In vanilla/Turtle 12472 is Cold Snap itself and 11958 Ice Block, so the bot tried Cold Snap only while Cold Snap was on
//    cooldown and never reset anything. Fixed rule: Cold Snap known and ready, and a frost cooldown worth resetting is used up:
//    Ice Block on cooldown while the bot is at low health, or Frost Nova on cooldown with an enemy within 10 yards while the bot
//    is below medium health (OB-10 review 7cf2cbb5, Q3 (a)).
// B2 Soul Link: the demonology buff strategies use the trigger "soul link", but only the action was registered, so the rule never
//    fired. The trigger is registered now and fires only with the switch on (switch off = the old behaviour: never).
//
// Pure: no project include, no lock, no allocation. The atomics are the minute counters (map threads write, world thread reads).
namespace ai::mw_fix
{
// Vanilla/Turtle spell ids (OB-50 spec-rotations v3: Frost Cold Snap 12472, Ice Block 11958; Demonology Soul Link 19028).
constexpr std::uint32_t ColdSnapSpellId = 12472;
constexpr std::uint32_t SoulLinkSpellId = 19028;

// 0 or 1; anything else is 0 and the caller writes an error line (bad = true).
inline std::uint32_t ClampMode(std::int32_t value, bool& bad)
{
    bad = value != 0 && value != 1;
    return value == 1 ? 1u : 0u;
}

// B1: the old rule, kept byte-for-byte in meaning for the switch off.
inline bool ColdSnapOld(bool icyVeinsReady12472, bool coldSnapReady11958)
{
    return !icyVeinsReady12472 && coldSnapReady11958;
}

// B1: the fixed rule. iceBlockKnown/frostNovaKnown: the bot has a rank of the spell; *Ready: that rank is off cooldown.
inline bool ColdSnapWanted(bool coldSnapKnown, bool coldSnapReady, bool iceBlockKnown, bool iceBlockReady, bool lowHealth,
    bool frostNovaKnown, bool frostNovaReady, bool enemyWithin10, bool belowMediumHealth)
{
    if (!coldSnapKnown || !coldSnapReady)
        return false;
    bool const iceBlockReset = iceBlockKnown && !iceBlockReady && lowHealth;
    bool const frostNovaReset = frostNovaKnown && !frostNovaReady && enemyWithin10 && belowMediumHealth;
    return iceBlockReset || frostNovaReset;
}

// Per-minute counts for "[MageWarlockTriggerFix] summary" (trigger checks that fired, over all bots; increments).
struct Counters
{
    std::atomic<std::uint64_t> coldSnapIceBlock {};   // B1 fired for an Ice Block reset
    std::atomic<std::uint64_t> coldSnapFrostNova {};  // B1 fired for a Frost Nova reset only
    std::atomic<std::uint64_t> soulLink {};           // B2 fired
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}

inline bool AnyCount(std::uint64_t iceBlock, std::uint64_t frostNova, std::uint64_t soulLink)
{
    return iceBlock != 0 || frostNova != 0 || soulLink != 0;
}

// "[MageWarlockTriggerFix] summary" once per minute when a count moved (MageTriggers.cpp; called from RandomPlayerbotMgr).
void Report();
}
