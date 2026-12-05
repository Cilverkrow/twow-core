#pragma once

#include <atomic>
#include <cstdint>

// Feral stealth idle (CLI-Deep 05911ee7, live bots 50/136/137; OB-10 go 05.12.2026, bug fix: default 0, acceptance unit, then a
// default-1 pair). AiPlayerbot.Rotation.FeralStealthIdleDrop.
//
// The deadlock: a free feral gets "stealth" (Prowl casting, "unstealth", "no stealth") only on its combat engine. A fight that ends
// in Prowl leaves "stealthed" on both engines (CastProwlAction), and the "stealthed" multiplier sets every travel / rpg / quest /
// loot / attack anything action to 0 - while the non-combat engine has no trigger that could ever drop Prowl. The bot sat 12-22 h
// on live; only QuestRescue teleports moved it, and it stayed stealthed. With the switch on for the bot's cohort, the trigger "feral
// stealth idle" (non-combat triggers of "stealthed") drops Prowl out of combat unless the bot is attacked, sees an enemy player, is
// in a battleground or dungeon, or follows a stealthed master. OB-10 05.12. (a): no reach condition out of combat - Prowl is cast
// only by the combat engine, so out of combat there is no recast to flip-flop with (a reach condition would keep the deadlock next
// to a grindable mob).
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
};

// Drop Prowl: stealthed, out of combat, outside battlegrounds and dungeons, nobody attacking, no enemy player, and no stealthed
// master to stay hidden with.
inline bool DropIdleProwl(IdleFacts const& f)
{
    return f.stealthed && f.nonCombat && !f.inBattleground && !f.inDungeon && !f.hasAttackers && !f.enemyPlayers &&
        !f.masterStealthed;
}

// Seconds between two [FeralStealthDrop] lines of one bot (no log spam: a bot that re-prowls and drops again logs once per window).
constexpr std::uint32_t LogCooldownSeconds = 300;

inline bool LogDue(std::uint32_t now, std::uint32_t lastLog)
{
    return lastLog == 0 || now >= lastLog + LogCooldownSeconds;
}

// Flip-flop guard of the acceptance (OB-10 05.12.): a Prowl cast less than this many seconds after the bot's last idle drop is a
// drop -> recast pair.
constexpr std::uint32_t RecastWindowSeconds = 10;

inline bool QuickRecast(std::uint32_t now, std::uint32_t lastDrop)
{
    return lastDrop != 0 && now >= lastDrop && now - lastDrop < RecastWindowSeconds;
}

// Per-minute counts for "[FeralStealthDrop] summary" (switch on), increments, index 0 = cohort A, 1 = cohort B: trigger checks of
// stealthed ferals out of combat, of those the checks where the drop facts hold (the idle state, in both cohorts), the drops (the
// cohort the switch applies to), Prowl casts of ferals (both cohorts), and of those the casts within RecastWindowSeconds of a drop.
struct Counters
{
    std::atomic<std::uint64_t> checks[2] {};
    std::atomic<std::uint64_t> idle[2] {};
    std::atomic<std::uint64_t> drops[2] {};
    std::atomic<std::uint64_t> prowls[2] {};
    std::atomic<std::uint64_t> recast10[2] {};
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}
}
