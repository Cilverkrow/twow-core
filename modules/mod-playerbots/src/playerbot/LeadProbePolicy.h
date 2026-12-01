#pragma once

// twow-repo#627 H-NP0 lead check (AiPlayerbot.QuestGroups.Manager.LeadCheck, default 0; OB-10 reviews ac50b9df / 37a3bd1e).
// A bot of the manager's cohort probes its wish quest on its own thread with its own travel filter: the objective destinations of
// the quest (open objectives only), each asked QuestObjectiveTravelDestination::IsPossible in the group state of the quest
// (PlayerTravelInfo::AsGroupGoal). No copy of a rule: IsPossible itself writes the stage of its refusal into the probe slot.
// The counters are summed by the bots (atomics, any map thread) and taken by the manager once per pass into its minute2 line.
// Header-only, no game headers: the unit tests use it as is.

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace ai::lead_probe
{
// The stage of IsPossible that refused (the highest over the probed destinations), or NoDest (no destination of an open
// objective at all, or none on a map the bot can reach). Appended only: the minute2 field order follows this order.
enum class Reject : std::uint8_t
{
    None = 0,
    Strategy,     // no "rpg quest" strategy
    Goal,         // group goal / focus quest filter
    Elite,        // QuestElite.Defer deferral
    Level,        // quest book window / objective window / quest level above level + 1
    FightEqual,   // quest level + 5 above the level and not "can fight equal"
    Raid,         // raid quest vs raid group
    Mob,          // the target creature: vendor money, MaxLevel above level + 4, elite rank
    QuestType,    // elite / dungeon / raid / pvp quest type rules
    NoDest,
    Count,
};
constexpr std::size_t kRejects = std::size_t(Reject::Count);

inline char const* RejectName(Reject r)
{
    switch (r)
    {
        case Reject::None: return "none";
        case Reject::Strategy: return "strategy";
        case Reject::Goal: return "goal";
        case Reject::Elite: return "elite";
        case Reject::Level: return "level";
        case Reject::FightEqual: return "fight_equal";
        case Reject::Raid: return "raid";
        case Reject::Mob: return "mob";
        case Reject::QuestType: return "quest_type";
        case Reject::NoDest: return "no_dest";
        case Reject::Count: break;
    }
    return "unknown";
}

// The probes of one bot wish: at most this many quests are probed per wish (OB-10 (d)).
constexpr std::uint32_t kMaxProbesPerWish = 3;

// A leader without a goal target this long in GROUP leaves with no_lead (the clock stands in combat and on a prepare target).
constexpr std::uint32_t kNoLeadMs = 600000;

// One pass's harvest (plain values; the manager adds them into its minute).
struct Counts
{
    std::uint64_t probes = 0;
    std::uint64_t probeUs = 0;
    std::uint64_t canLead = 0;
    std::uint64_t rej[kRejects] = {};
};

namespace detail
{
inline std::atomic<std::uint64_t> gProbes{0};
inline std::atomic<std::uint64_t> gProbeUs{0};
inline std::atomic<std::uint64_t> gCanLead{0};
inline std::atomic<std::uint64_t> gRej[kRejects] = {};
}

// Bot side: one probe of one quest (us = its duration, reject = None when it can lead).
inline void Note(std::uint64_t us, Reject reject)
{
    detail::gProbes.fetch_add(1, std::memory_order_relaxed);
    detail::gProbeUs.fetch_add(us, std::memory_order_relaxed);
    if (reject == Reject::None)
        detail::gCanLead.fetch_add(1, std::memory_order_relaxed);
    else if (std::size_t(reject) < kRejects)
        detail::gRej[std::size_t(reject)].fetch_add(1, std::memory_order_relaxed);
}

// Manager side: the counts since the last harvest (each atomic taken and zeroed).
inline Counts Harvest()
{
    Counts c;
    c.probes = detail::gProbes.exchange(0, std::memory_order_relaxed);
    c.probeUs = detail::gProbeUs.exchange(0, std::memory_order_relaxed);
    c.canLead = detail::gCanLead.exchange(0, std::memory_order_relaxed);
    for (std::size_t i = 0; i < kRejects; ++i)
        c.rej[i] = detail::gRej[i].exchange(0, std::memory_order_relaxed);
    return c;
}

// The refusal stage only rises within one probe (the furthest any destination got).
inline void Raise(std::uint8_t* slot, Reject r)
{
    if (slot && *slot < std::uint8_t(r))
        *slot = std::uint8_t(r);
}
}
