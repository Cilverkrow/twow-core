#pragma once

#include <atomic>
#include <cstdint>

// Arcane Power mana guard (twow-repo#602 ROT-01, HARM-UPSTREAM bug fix; design DESIGN-ARCANEPOWER-MANAGUARD-v0.3 c204fefe, OB-10 OK
// 05.12.2026). AiPlayerbot.Rotation.ArcanePowerManaGuard (0 off = default until the acceptance unit, 1 on) and
// AiPlayerbot.Rotation.ArcanePowerReservePct.
//
// The bug: the Turtle Arcane Power (12042) cannot be cancelled, its effect 1 drains maxMana * amount / 100 mana per tick, and after
// every effect-1 tick the caster dies when mana * 10 < maxMana (core src/scripts/spells/spell_mage.cpp, spell_mage_arcane_power).
// Arcane mage bots cast it whenever it is ready and keep casting during it, so a bot with too little mana kills itself.
//
// The guard (both gates only with the switch on, in every PlayerbotAI::CanCastSpell overload):
// - gate 1, start: Arcane Power only when the mana after its own cost covers the kill floor, every tick of the aura, one tick of
//   margin and the reserve; never while a mana shield is up (it drains mana on absorbed damage, outside any cast);
// - gate 2, while the aura is up: no spell with a mana cost that would take the mana below the floor plus the remaining ticks plus one
//   tick margin, and no mana shield at all. Spells without a mana cost (potions, gems, drinking, Evocation) are never gated.
// The drain per tick, the tick interval and the duration come from the spell itself (effect 1, as the script reads it); data that
// does not look like the scripted spell blocks the start (fail closed). Mana regeneration is ignored (conservative).
//
// Counting runs with the switch off too (OB-10 05.12. (a)): the bot's own tick samples the aura, so the off arm shows the deaths.
//
// Pure: no project include, no lock, no allocation. The atomics are the minute counters (written on map threads, read and taken on
// the world thread).
namespace ai::ap_guard
{
// The scripted Arcane Power (research DB pin 3b: script_name spell_mage_arcane_power; one rank).
constexpr std::uint32_t ArcanePowerSpellId = 12042;
// SPELL_AURA_PERIODIC_MANA_LEECH (core SpellAuraDefines.h): effect 1 of the scripted spell.
constexpr std::uint32_t PeriodicManaLeechAura = 64;
// A death counts for Arcane Power when the aura was seen on the bot at most this long before the bot was first seen dead.
constexpr std::uint32_t DeathWindowMs = 2000;
// Upper bound of AiPlayerbot.Rotation.ArcanePowerReservePct.
constexpr std::int32_t MaxReservePct = 60;

// OB-10 05.12. (6): 0 or 1; anything else is 0 and the caller writes an error line (bad = true).
inline std::uint32_t ClampMode(std::int32_t value, bool& bad)
{
    bad = value != 0 && value != 1;
    return value == 1 ? 1u : 0u;
}

// Reserve in % of max mana, clamped to 0..MaxReservePct.
inline std::uint32_t ClampReservePct(std::int32_t value)
{
    if (value < 0)
        return 0;
    if (value > MaxReservePct)
        return std::uint32_t(MaxReservePct);
    return std::uint32_t(value);
}

// Effect 1 of the spell, as the script uses it.
struct SpellFacts
{
    std::uint32_t auraType = 0;      // EffectApplyAuraName[1]
    std::int32_t amount = 0;         // CalculateSimpleValue(EFFECT_INDEX_1): the script's "amount" (% of max mana per tick)
    std::uint32_t amplitudeMs = 0;   // EffectAmplitude[1]
    std::int32_t durationMs = 0;     // GetSpellDuration
};

inline bool Valid(SpellFacts const& f)
{
    return f.auraType == PeriodicManaLeechAura && f.amount > 0 && f.amplitudeMs > 0 && f.durationMs > 0;
}

// The script: amount = float(maxMana) * amount / 100. Rounded up, so the guard never assumes less drain than the core takes.
inline std::uint64_t TickMana(std::uint32_t maxMana, std::int32_t amount)
{
    if (amount <= 0)
        return 0;
    return (std::uint64_t(maxMana) * std::uint64_t(amount) + 99) / 100;
}

// The script kills when mana * 10 < maxMana: the lowest mana that survives a tick end.
inline std::uint64_t KillFloor(std::uint32_t maxMana)
{
    return (std::uint64_t(maxMana) + 9) / 10;
}

// Ticks still to come for a remaining duration (a started interval counts as a whole tick).
inline std::uint64_t Ticks(std::int64_t remainingMs, std::uint32_t amplitudeMs)
{
    if (remainingMs <= 0 || amplitudeMs == 0)
        return 0;
    return (std::uint64_t(remainingMs) + amplitudeMs - 1) / amplitudeMs;
}

// Mana the bot must keep after a cast while `ticks` ticks of `tick` mana are still to come: floor + ticks + one tick of margin.
inline std::uint64_t Keep(std::uint32_t maxMana, std::uint64_t tick, std::uint64_t ticks)
{
    return KillFloor(maxMana) + ticks * tick + tick;
}

// Gate 1: may the bot start Arcane Power? cost = its own mana cost (0 in the data, computed anyway).
inline bool StartAllowed(SpellFacts const& f, std::uint32_t mana, std::uint32_t maxMana, std::uint32_t cost, std::uint32_t reservePct,
    bool manaShieldUp)
{
    if (!Valid(f) || manaShieldUp || maxMana == 0 || mana < cost)
        return false;
    std::uint64_t const tick = TickMana(maxMana, f.amount);
    std::uint64_t const need = Keep(maxMana, tick, Ticks(f.durationMs, f.amplitudeMs)) +
        std::uint64_t(maxMana) * ClampReservePct(std::int32_t(reservePct)) / 100;
    return std::uint64_t(mana - cost) >= need;
}

// Gate 2: may the bot cast a spell with this mana cost while the aura is up? isManaShield: the spell adds a mana shield aura.
inline bool CastAllowed(std::uint32_t mana, std::uint32_t maxMana, std::uint32_t cost, std::uint64_t tick, std::uint64_t ticksLeft,
    bool isManaShield)
{
    if (isManaShield)
        return false;
    if (cost == 0)
        return true;
    if (mana < cost)
        return false;
    return std::uint64_t(mana - cost) >= Keep(maxMana, tick, ticksLeft);
}

// Mana already under what the remaining ticks need, before any cast of the bot: an external loss (Mana Burn, drains) or a path
// outside CanCastSpell. Counted on its own, not as a guard failure (OB-10 05.12. (3)).
inline bool LowBeforeCast(std::uint32_t mana, std::uint32_t maxMana, std::uint64_t tick, std::uint64_t ticksLeft)
{
    return std::uint64_t(mana) < KillFloor(maxMana) + ticksLeft * tick;
}

// Near the kill floor: the next tick may kill.
inline bool NearKill(std::uint32_t mana, std::uint32_t maxMana, std::uint64_t tick)
{
    return std::uint64_t(mana) < KillFloor(maxMana) + tick;
}

// The bot's own sample of the aura (written and read on its map thread only).
struct Sample
{
    std::uint32_t seenMs = 0;   // last tick the aura was on the bot (0 = not seen since the last death check)
    bool nearKill = false;      // at that tick the mana was within one tick of the kill floor
};

// The death rule (OB-10 05.12. (4)): the aura is gone when the bot is dead, so a death counts when the aura was seen within
// DeathWindowMs before the bot is first seen dead. Wrap-safe on the ms clock.
inline bool DeathInWindow(Sample const& s, std::uint32_t nowMs)
{
    return s.seenMs != 0 && std::uint32_t(nowMs - s.seenMs) <= DeathWindowMs;
}

// Per-minute counts for "[ArcanePowerGuard] summary" (increments over all bots). The line is written only when a count moved.
struct Counters
{
    std::atomic<std::uint64_t> checks {};          // gate checks with the switch on (gate 1 and gate 2)
    std::atomic<std::uint64_t> blockedStart {};     // gate 1 blocked
    std::atomic<std::uint64_t> blockedCast {};      // gate 2 blocked a mana spell
    std::atomic<std::uint64_t> blockedShield {};    // mana shield blocked (either direction)
    std::atomic<std::uint64_t> badData {};          // gate 1 blocked because the spell data did not look like the scripted spell
    std::atomic<std::uint64_t> lowManaSeen {};      // gate 2 found the mana already too low before the cast
    std::atomic<std::uint64_t> apSeen {};           // sampler: aura starts seen (switch on or off)
    std::atomic<std::uint64_t> deathsApWindow {};   // sampler: deaths within DeathWindowMs of the aura (switch on or off)
    std::atomic<std::uint64_t> deathsApNearKill {}; // ... of those with the last sample within one tick of the floor
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}

// The summary line is written only when something was counted (OB-10 05.12.: no line without a count). Every other count is a
// subset of these three: blocked_* / bad_data / low_mana_seen of checks, deaths_ap_near_kill of deaths_ap_window.
inline bool AnyCount(std::uint64_t checks, std::uint64_t apSeen, std::uint64_t deathsApWindow)
{
    return checks != 0 || apSeen != 0 || deathsApWindow != 0;
}

// "[ArcanePowerGuard] summary" once per minute when a count moved (PlayerbotAI.cpp; called from RandomPlayerbotMgr, world thread).
void Report();
}
