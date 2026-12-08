#pragma once

#include <atomic>
#include <cstdint>

// Arcane Power mana guard (twow-repo#602 ROT-01, HARM-UPSTREAM bug fix; design DESIGN-ARCANEPOWER-MANAGUARD-v0.4 after the OB-10
// review 05.12.2026). AiPlayerbot.Rotation.ArcanePowerManaGuard (0 off = default until the acceptance unit, 1 on) and
// AiPlayerbot.Rotation.ArcanePowerReservePct.
//
// The bug: the Turtle Arcane Power (12042) cannot be cancelled, its effect 1 drains maxMana * amount / 100 mana per tick, and after
// every effect-1 tick the caster dies when mana * 10 < maxMana (core src/scripts/spells/spell_mage.cpp, spell_mage_arcane_power).
// Arcane mage bots cast it whenever it is ready and keep casting during it, so a bot with too little mana kills itself.
//
// The guard (both gates only with the switch on, in every PlayerbotAI::CanCastSpell overload):
// - gate 1, start: Arcane Power only when the mana after its own cost covers the kill floor, every tick of the aura, one tick of
//   margin, the reserve and what the bot's mana shields can still drain (remaining absorb x mana per damage: a shield drains mana on
//   absorbed damage, outside any cast); the same rule holds the trigger back, so the node does not fail every tick;
// - gate 2, while the aura is up: no spell with a mana cost that would take the mana below the floor plus the remaining ticks plus one
//   tick margin plus what a shield already up can still drain, and no new mana shield. Spells without a mana cost (potions, gems,
//   drinking, Evocation) are never gated.
// The drain per tick is the script's expression on effect 1's amount: before the start the amount the core gives the aura at apply
// (CalculateSpellDamage: base points, dice, level), while the aura is up the live aura's amount; the tick interval and the duration
// come from the spell. Data that does not look like the scripted spell blocks the start (fail closed). Regen is ignored.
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
    std::int32_t amount = 0;         // effect 1 as the core computes it at apply: the script's "amount" (% of max mana per tick)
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

// Mana a mana shield can still take: its remaining absorb times the mana per point of damage (core Unit::CalculateAbsorbAndResist:
// EffectMultipleValue of the shield's effect; talent mods that lower it are ignored, so this never assumes less). Rounded up.
inline std::uint64_t ShieldDrain(std::int32_t remainingAbsorb, float manaPerDamage)
{
    if (remainingAbsorb <= 0 || !(manaPerDamage > 0.0f))
        return 0;
    double const drain = double(remainingAbsorb) * double(manaPerDamage);
    std::uint64_t const whole = std::uint64_t(drain);
    return double(whole) < drain ? whole + 1 : whole;
}

// Gate 1: may the bot start Arcane Power? cost = its own mana cost (0 in the data, computed anyway); shieldDrain = what the bot's
// mana shields can still take (OB-10 05.12.: a shield blocks only through the mana it can still drain, not as such).
inline bool StartAllowed(SpellFacts const& f, std::uint32_t mana, std::uint32_t maxMana, std::uint32_t cost, std::uint32_t reservePct,
    std::uint64_t shieldDrain)
{
    if (!Valid(f) || maxMana == 0 || mana < cost)
        return false;
    std::uint64_t const tick = TickMana(maxMana, f.amount);
    std::uint64_t const need = Keep(maxMana, tick, Ticks(f.durationMs, f.amplitudeMs)) + shieldDrain +
        std::uint64_t(maxMana) * ClampReservePct(std::int32_t(reservePct)) / 100;
    return std::uint64_t(mana - cost) >= need;
}

// Gate 2: may the bot cast a spell with this mana cost while the aura is up? isManaShield: the spell adds a mana shield aura;
// shieldDrain: what a shield already up can still take (kept like the ticks, so casts never spend what gate 1 reserved for it).
inline bool CastAllowed(std::uint32_t mana, std::uint32_t maxMana, std::uint32_t cost, std::uint64_t tick, std::uint64_t ticksLeft,
    bool isManaShield, std::uint64_t shieldDrain)
{
    if (isManaShield)
        return false;
    if (cost == 0)
        return true;
    if (mana < cost)
        return false;
    return std::uint64_t(mana - cost) >= Keep(maxMana, tick, ticksLeft) + shieldDrain;
}

// Mana already under what the remaining ticks need, before any cast of the bot: an external loss (Mana Burn, drains) or a path
// outside CanCastSpell. Counted on its own, not as a guard failure (OB-10 05.12. (3)).
inline bool LowBeforeCast(std::uint32_t mana, std::uint32_t maxMana, std::uint64_t tick, std::uint64_t ticksLeft, std::uint64_t shieldDrain)
{
    return std::uint64_t(mana) < KillFloor(maxMana) + ticksLeft * tick + shieldDrain;
}

// Near the kill floor: the next tick (plus what a shield up can still drain) may kill.
inline bool NearKill(std::uint32_t mana, std::uint32_t maxMana, std::uint64_t tick, std::uint64_t shieldDrain)
{
    return std::uint64_t(mana) < KillFloor(maxMana) + tick + shieldDrain;
}

// The bot's own sample of the aura (written and read on its map thread only).
struct Sample
{
    bool open = false;             // an aura window is open (its window line not yet written)
    std::uint32_t seenMs = 0;      // last tick the aura was on the bot (0 = not seen since the last death check)
    bool nearKill = false;         // at that tick the mana was within one tick of the kill floor
    std::uint32_t startMs = 0;     // first tick of this aura window
    std::uint32_t startMana = 0;   // mana at that tick
    std::uint32_t lastMana = 0;    // mana at the last tick with the aura
    std::uint32_t maxMana = 0;     // max mana at the first tick
    std::int32_t amount = 0;       // the aura's effect-1 amount (% of max mana per tick) at the first tick
    std::uint32_t amplitudeMs = 0; // its tick interval
    std::uint32_t casts = 0;       // gate-2 checks the guard let through in this window (0 with the guard off)
    std::int32_t durStart = 0;     // the aura's remaining ms at the first sample (exact ticks: Ticks(durStart) - Ticks(durEnd))
    std::int32_t durEnd = 0;       // ... at the last sample
    std::uint64_t shieldMax = 0;   // largest mana shield drain left seen in the window (> 0: the drop is not pure drain)
    // AiPlayerbot.Rotation.ArcanePowerTrace (f1, OB-10 07.12.2026; kept only with the trace on):
    std::uint32_t prevMs = 0;          // time of the previous sample in this window (0 = none yet)
    std::uint32_t prevMana = 0;        // mana at it
    std::int32_t prevElapsed = 0;      // aura ms elapsed (max duration - remaining) at it
    std::uint32_t castsAtPrev = 0;     // `casts` at it
    std::uint32_t serverOk = 0;        // SMSG_CAST_RESULT ok of the bot while the aura was up (any spell)
    std::uint32_t serverOkAtPrev = 0;  // ... at the previous sample
    std::uint32_t belowFloorMs = 0;    // first sample in the window with the mana below the kill floor (0 = none)
    std::uint32_t lastCheckSpell = 0;  // last gate-2 check the guard let through with a mana cost: spell, cost, mana, time
    std::uint32_t lastCheckCost = 0;
    std::uint32_t lastCheckMana = 0;
    std::uint32_t lastCheckMs = 0;
    std::int32_t targetHpPct = -1;     // the bot's victim's health in % at the last sample (-1 = no victim)
};

// f1 trace (AiPlayerbot.Rotation.ArcanePowerTrace): the aura's effect-1 ticks the core made between two samples. The core ticks
// every amplitude from the apply, so after `elapsedMs` of the aura TicksDone ticks have happened. A tick line is "unscharf" when
// more than one tick lies between the two samples or a sample is more than SharpAgeMs away from the tick (OB-10 07.12. (1); 300 ms =
// about p99 of the sample cadence in casters48 arm A - with the 1000 ms amplitude a 1 s bound could never trigger).
constexpr std::uint32_t SharpAgeMs = 300;

struct TickCross
{
    std::uint32_t n = 0;            // ticks between the previous and this sample
    std::uint32_t ageBeforeMs = 0;  // previous sample -> first of those ticks (aura ms)
    std::uint32_t ageAfterMs = 0;   // last of those ticks -> this sample
};

inline std::uint64_t TicksDone(std::int32_t elapsedMs, std::uint32_t amplitudeMs)
{
    if (elapsedMs <= 0 || amplitudeMs == 0)
        return 0;
    return std::uint64_t(elapsedMs) / amplitudeMs;
}

inline TickCross Cross(std::int32_t prevElapsedMs, std::int32_t elapsedMs, std::uint32_t amplitudeMs)
{
    TickCross t;
    std::uint64_t const before = TicksDone(prevElapsedMs, amplitudeMs);
    std::uint64_t const after = TicksDone(elapsedMs, amplitudeMs);
    if (after <= before)
        return t;
    t.n = std::uint32_t(after - before);
    t.ageBeforeMs = std::uint32_t((before + 1) * amplitudeMs - std::uint64_t(prevElapsedMs > 0 ? prevElapsedMs : 0));
    t.ageAfterMs = std::uint32_t(std::uint64_t(elapsedMs) - after * amplitudeMs);
    return t;
}

inline bool Unscharf(TickCross const& t)
{
    return t.n > 1 || t.ageBeforeMs > SharpAgeMs || t.ageAfterMs > SharpAgeMs;
}

// Per-minute counts of the trace lines ("[APTrace] summary"; increments over all bots, only with the trace on).
struct TraceCounters
{
    std::atomic<std::uint64_t> checkLines {};
    std::atomic<std::uint64_t> castLines {};
    std::atomic<std::uint64_t> tickLines {};
    std::atomic<std::uint64_t> unscharf {};
    std::atomic<std::uint64_t> deathLines {};
};

inline TraceCounters& TraceGlobal()
{
    static TraceCounters counters;
    return counters;
}

// "[APTrace] summary" once per minute when a line was written (ArcanePowerGuard.cpp; called from RandomPlayerbotMgr).
void TraceReport();

// Ticks that ended between the first and the last sample of a window line, from the aura's remaining duration at both (exact,
// unlike elapsed ms / interval); the smoke divides the measured drop by them and compares with tick_formula (OB-10 05.12. (3)).
inline std::uint64_t WindowTicks(std::int32_t durStart, std::int32_t durEnd, std::uint32_t amplitudeMs)
{
    std::uint64_t const first = Ticks(durStart, amplitudeMs);
    std::uint64_t const last = Ticks(durEnd, amplitudeMs);
    return first > last ? first - last : 0;
}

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
    std::atomic<std::uint64_t> startHeld {};        // trigger checks that held Arcane Power back (per check, not per decision)
    std::atomic<std::uint64_t> blockedStart {};     // gate 1 blocked in CanCastSpell (paths past the trigger)
    std::atomic<std::uint64_t> blockedCast {};      // gate 2 blocked a mana spell
    std::atomic<std::uint64_t> blockedShield {};    // a new mana shield blocked while the aura is up (per check)
    std::atomic<std::uint64_t> badData {};          // gate 1 (trigger or CanCastSpell) blocked: the data did not look like the script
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
inline bool AnyCount(std::uint64_t checks, std::uint64_t apSeen, std::uint64_t deathsApWindow, std::uint64_t startHeld)
{
    return checks != 0 || apSeen != 0 || deathsApWindow != 0 || startHeld != 0;
}

// "[ArcanePowerGuard] summary" once per minute when a count moved (PlayerbotAI.cpp; called from RandomPlayerbotMgr, world thread).
void Report();
}
