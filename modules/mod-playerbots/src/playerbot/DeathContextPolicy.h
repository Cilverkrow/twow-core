#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace ai::death_context
{
// P2 planner review 282711fa section 3 (OB-10 e8ed76b9, OB-00 (A) 04.12.2026): AiPlayerbot.ActivityTrace.DeathContext, default 0.
// One [DeathContext] line per bot death: who killed the bot (entry, level, rank, elite), what the planner had picked (kind, quest,
// zone, tier), the quest level against the bot level and the band table row of the bot. deaths.csv stays byte-identical (its
// writer region is pinned by death_adds_source_contract). Pure rules and the line format; no game types, no locks, no config.

// The switch fails closed: 1 = on; 0 and every other value = off (the config load logs a value other than 0 and 1).
inline bool Enabled(std::int32_t value)
{
    return value == 1;
}

// Where the killer came from. The death clears every victim before OnDeath runs, so "who has the bot as victim" is not known:
// the current target when it lives, else the highest-level living add of the fight snapshot, else the (dead) current target.
// A living target is taken even when an add struck the last blow (the line says killer_src, the adds fields stay next to it).
enum class KillerSrc : std::uint8_t
{
    None = 0,
    Target = 1,
    Add = 2,
    DeadTarget = 3,
};

inline char const* SrcName(KillerSrc s)
{
    switch (s)
    {
        case KillerSrc::None: return "none";
        case KillerSrc::Target: return "target";
        case KillerSrc::Add: return "add";
        case KillerSrc::DeadTarget: return "dead_target";
    }
    return "none";
}

struct UnitFacts
{
    bool present = false;
    bool alive = false;
    std::uint32_t level = 0;
};

struct KillerPick
{
    KillerSrc src = KillerSrc::None;
    std::size_t addIndex = 0;   // valid for KillerSrc::Add
};

inline KillerPick KillerOf(UnitFacts const& target, UnitFacts const* adds, std::size_t count)
{
    KillerPick pick;
    if (target.present && target.alive)
    {
        pick.src = KillerSrc::Target;
        return pick;
    }
    bool found = false;
    std::uint32_t best = 0;
    for (std::size_t i = 0; adds && i < count; ++i)
    {
        if (!adds[i].present || !adds[i].alive)
            continue;
        if (!found || adds[i].level > best)   // ties keep the first (snapshot order: live victims first)
        {
            found = true;
            best = adds[i].level;
            pick.addIndex = i;
        }
    }
    if (found)
    {
        pick.src = KillerSrc::Add;
        return pick;
    }
    if (target.present)
        pick.src = KillerSrc::DeadTarget;
    return pick;
}

// CreatureInfo::Rank (0 normal, 1 elite, 2 rare elite, 3 world boss, 4 rare): elite as Creature::IsElite (not normal, not rare).
inline bool EliteRank(std::uint32_t rank)
{
    return rank != 0 && rank != 4;
}

// Quest level against the bot level; a quest without its own level (<= 0: the player's level) or no quest gives 0.
inline std::int32_t QuestDelta(std::int32_t questLevel, std::uint32_t botLevel)
{
    return questLevel > 0 ? questLevel - std::int32_t(botLevel) : 0;
}

inline char const* TierText(std::uint8_t lastTier)
{
    switch (lastTier)
    {
        case 1: return "A";
        case 2: return "B";
        case 3: return "C";
    }
    return "-";
}

struct Fields
{
    std::uint32_t bot = 0;
    char const* name = "";
    unsigned long long epoch = 0;
    std::uint32_t level = 0;
    std::uint32_t xpPct = 0;
    char cohort = '-';
    std::uint32_t map = 0;
    std::uint32_t zone = 0;
    std::uint32_t area = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    KillerSrc src = KillerSrc::None;
    std::uint32_t killerEntry = 0;
    std::uint32_t killerLow = 0;
    bool killerPlayer = false;
    std::uint32_t killerLevel = 0;
    std::uint32_t killerRank = 0;
    bool killerElite = false;
    bool killerAlive = false;
    std::uint32_t killerHpPct = 0;
    std::uint32_t attackers = 0;
    std::uint32_t addsMaxLevel = 0;
    std::uint32_t addsElite = 0;
    std::uint32_t travelPurpose = 0;
    std::uint32_t travelQuest = 0;
    std::int32_t travelEntry = 0;
    std::uint32_t travelStatus = 0;
    bool planHas = false;
    char const* planKind = "-";
    std::uint32_t planQuest = 0;
    std::uint32_t planDest = 0;
    std::uint32_t planZone = 0;
    std::uint32_t planAgeS = 0;
    bool planForced = false;
    char const* planTier = "-";
    char const* mode = "-";
    std::uint32_t questId = 0;
    std::int32_t questLevel = 0;
    std::uint32_t questMin = 0;
    std::int32_t questDelta = 0;
    std::uint32_t bandMin = 0;
    std::uint32_t bandMax = 0;
    std::uint32_t bandZone = 0;
    std::uint32_t bandMob = 0;
};

// The buffer the line is written into. Every field at its widest (t/death_context_policy_tests.cpp) stays below it.
constexpr std::size_t LineMax = 1024;

// Writes the line into buf (size LineMax); returns the snprintf result, so a caller logs only 0 < n < size.
inline int Format(Fields const& f, char* buf, std::size_t size)
{
    return std::snprintf(buf, size,
        "[DeathContext] bot=%u name=%s epoch=%llu level=%u xp_pct=%u cohort=%c map=%u zone=%u area=%u x=%.1f y=%.1f z=%.1f"
        " killer_src=%s killer_entry=%u killer_low=%u killer_player=%u killer_level=%u killer_rank=%u killer_elite=%u"
        " killer_alive=%u killer_hp_pct=%u attackers=%u adds_max_level=%u adds_elite=%u"
        " travel_purpose=%u travel_quest=%u travel_entry=%d travel_status=%u"
        " plan_has=%u plan_kind=%s plan_quest=%u plan_dest=%u plan_zone=%u plan_age_s=%u plan_forced=%u plan_tier=%s mode=%s"
        " quest_id=%u quest_level=%d quest_min=%u quest_delta=%d band_min=%u band_max=%u band_zone=%u band_mob=%u",
        f.bot, f.name ? f.name : "", f.epoch, f.level, f.xpPct, f.cohort, f.map, f.zone, f.area, double(f.x), double(f.y),
        double(f.z), SrcName(f.src), f.killerEntry, f.killerLow, f.killerPlayer ? 1u : 0u, f.killerLevel, f.killerRank,
        f.killerElite ? 1u : 0u, f.killerAlive ? 1u : 0u, f.killerHpPct, f.attackers, f.addsMaxLevel, f.addsElite,
        f.travelPurpose, f.travelQuest, int(f.travelEntry), f.travelStatus, f.planHas ? 1u : 0u, f.planKind ? f.planKind : "-",
        f.planQuest, f.planDest, f.planZone, f.planAgeS, f.planForced ? 1u : 0u, f.planTier ? f.planTier : "-",
        f.mode ? f.mode : "-", f.questId, int(f.questLevel), f.questMin, int(f.questDelta), f.bandMin, f.bandMax, f.bandZone,
        f.bandMob);
}
}
