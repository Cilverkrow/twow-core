#pragma once

#include <atomic>
#include <cstdint>

// Feral stealth idle (CLI-Deep 05911ee7, live bots 50/136/137; OB-10 go 05.12.2026, bug fix: default 0, acceptance unit, then a
// default-1 pair). AiPlayerbot.Rotation.FeralStealthIdleDrop.
//
// The deadlock: the feral "stealthed" multiplier (DpsFeralDruidStrategy.cpp) sets every travel / rpg / quest / loot / attack
// anything action to 0 in both engines, and out of combat the "unstealth" trigger drops Prowl only while the bot itself moves. A
// stealthed feral out of combat with no target in reach can therefore never move and never leave Prowl (12-22 h on live; only
// QuestRescue teleports moved it, and it stayed stealthed). With the switch on for the bot's cohort, the unstealth trigger also
// fires out of combat when no stealth target is in reach - the complement of the rule that casts Prowl (StealthTrigger), so the
// two never both hold for the same facts and Prowl does not flip-flop.
//
// Pure: no project include, no lock, no allocation. The atomics are the minute counters (written on map threads, read and taken on
// the world thread).

namespace ai::feral_stealth
{
// 0 off (default), 1 all, 2 cohort B (odd low guid), 3 cohort A (even low guid). OB-10 05.12.: a value above 3 acts like 1 (all);
// a negative value acts like 0 (off).
inline std::uint32_t ClampMode(std::int32_t value)
{
    if (value <= 0)
        return 0;
    if (value > 3)
        return 1;
    return std::uint32_t(value);
}

// The reach rule of StealthTrigger (Prowl is cast for a target closer than this): 30 yd, 10 less when the target has a victim,
// 10 less again when it also moves, 20 more in a battleground or an arena (each).
struct ReachFacts
{
    bool hasTarget = false;
    float distance = 0.0f;           // 2d distance bot - target
    bool targetHasVictim = false;
    bool targetMovingWithVictim = false;
    bool inBattleground = false;
    bool inArena = false;
};

inline float ReachYards(ReachFacts const& f)
{
    float yards = 30.0f;
    if (f.targetHasVictim)
        yards -= 10.0f;
    if (f.targetMovingWithVictim)
        yards -= 10.0f;
    if (f.inBattleground)
        yards += 20.0f;
    if (f.inArena)
        yards += 20.0f;
    return yards;
}

// True when Prowl's target is in reach (StealthTrigger's last line).
inline bool TargetInReach(ReachFacts const& f)
{
    return f.hasTarget && f.distance < ReachYards(f);
}

// The facts of the idle drop, all read on the bot's own map thread.
struct IdleFacts
{
    bool stealthed = false;          // has the prowl aura
    bool nonCombat = false;          // the non-combat engine is active
    bool inBattleground = false;
    bool inDungeon = false;
    bool hasAttackers = false;
    bool enemyPlayers = false;
    bool masterStealthed = false;    // the bot has a master and that master is stealthed (OB-10 05.12. condition 3)
    bool targetInReach = false;      // TargetInReach(...) for the target StealthTrigger would pick
};

// Drop Prowl: stealthed, out of combat, outside battlegrounds and dungeons, nobody attacking, no enemy player, no stealthed master
// to stay hidden with, and no stealth target in reach.
inline bool DropIdleProwl(IdleFacts const& f)
{
    return f.stealthed && f.nonCombat && !f.inBattleground && !f.inDungeon && !f.hasAttackers && !f.enemyPlayers &&
        !f.masterStealthed && !f.targetInReach;
}

// Seconds between two [FeralStealthDrop] lines of one bot (no log spam: a bot that re-prowls and drops again logs once per window).
constexpr std::uint32_t LogCooldownSeconds = 300;

inline bool LogDue(std::uint32_t now, std::uint32_t lastLog)
{
    return lastLog == 0 || now >= lastLog + LogCooldownSeconds;
}

// Per-minute counts for "[FeralStealthDrop] summary" (switch on), increments, index 0 = cohort A, 1 = cohort B: trigger checks of
// stealthed ferals out of combat, of those the checks where the drop facts hold (the idle state, in both cohorts), and the drops
// (the cohort the switch applies to).
struct Counters
{
    std::atomic<std::uint64_t> checks[2] {};
    std::atomic<std::uint64_t> idle[2] {};
    std::atomic<std::uint64_t> drops[2] {};
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}
}
