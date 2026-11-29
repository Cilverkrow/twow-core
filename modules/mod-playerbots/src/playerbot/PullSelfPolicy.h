#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

#include "CohortPolicy.h"

namespace ai::pull_self
{
// twow-repo#726 PULL-SELF (owner decision 27.11.2026 via OB-00: "bots pull mobs to themselves and do not run into packs; a warrior
// uses Charge only on an isolated mob - no other hostile within ~6-10 yd - and then steps back 3-4 steps; dungeons go pack by
// pack"). AiPlayerbot.Grind.PullToSelf, default 0. Three parts, one switch:
//   C1 Charge gate: a warrior's Charge only when no other idle hostile creature stands within Radius yd of the target.
//   C2 Step back: after a Charge that landed, the warrior steps StepBack yd straight back from the target (once per Charge), so the
//      fight is not held at the spot where the target stood.
//   C4 Dungeon order: the tank's own pull pick (ShouldPull / FindPullTarget) takes the candidate with the fewest idle hostiles within
//      Radius of it, then the nearest - the smallest pack first, a lone mob before a pack. SHADOW ONLY in this version (OB-10 V3,
//      28.11.2026): the slack rule can pick a lone mob whose route passes a near pack; the pick is counted, never applied, until a
//      route check (line bot -> candidate free of other packs within Radius) exists.
// Measured for every bot the switch computes for (also in shadow): adds per grind pull (the most attackers during the episode - 1),
// in the [PullSelf] minute line. Target choice outdoors stays with Grind.SafePull (#656); PullToSelf does not reorder grind picks.
//
// Mode as Grind.SafePull (SafePullPolicy.h): 0 off (default), 1 all bots, 2 cohort B only, 3 cohort A only, 4 shadow only (every bot
// computes and is counted, nobody's behaviour changes). In modes 2 and 3 the other cohort computes in shadow. Any other value acts
// like 0. Pure rules, no game types.
constexpr std::uint32_t ModeShadow = 4;

// CohortPolicy's modes 1-3; 4 (shadow) and anything else apply to nobody.
inline bool Applies(std::uint32_t mode, std::uint32_t guidLow)
{
    return ai::cohort::Applies(mode, guidLow);
}

inline bool Computes(std::uint32_t mode)
{
    return mode >= ai::cohort::ModeAll && mode <= ModeShadow;
}

// The isolation radius around the target (owner: ~6-10 yd) and the step back (owner: 3-4 steps, ~1 yd each).
constexpr std::uint32_t MinRadius = 6;
constexpr std::uint32_t MaxRadius = 10;
constexpr std::uint32_t DefaultRadius = 8;
constexpr std::uint32_t MaxStepBack = 5;
constexpr std::uint32_t DefaultStepBack = 3;

inline std::uint32_t ClampRadius(std::int32_t yd)
{
    return yd < std::int32_t(MinRadius) ? MinRadius : yd > std::int32_t(MaxRadius) ? MaxRadius : std::uint32_t(yd);
}

inline std::uint32_t ClampStepBack(std::int32_t yd)
{
    return yd < 0 ? 0u : yd > std::int32_t(MaxStepBack) ? MaxStepBack : std::uint32_t(yd);
}

// The neighbour count is capped: a camp of 5 is as "not isolated" as one of 20. The scan still walks the whole list, so the nearest
// distance is exact.
constexpr std::uint32_t CountCap = 8;

// One scan of the bot's "possible targets" around a target: Note() is called once per idle hostile creature that is NOT the target
// itself (the caller skips the target first - CLI-ROT 28.11.2026: otherwise nearest is always 0.0). count = those within radius,
// capped; nearest = the closest at any distance in the list (-1 none). The list is bounded by the bot's sight, not the target's.
struct NeighbourTally
{
    std::uint32_t count = 0;
    float nearest = -1.0f;

    void Note(float distance, float radius)
    {
        if (nearest < 0.0f || distance < nearest)
            nearest = distance;
        if (distance <= radius && count < CountCap)
            ++count;
    }
};

inline bool Isolated(std::uint32_t neighbours)
{
    return neighbours == 0;
}

// C1: a Charge is allowed when the switch does not apply to the bot, or the target is isolated.
inline bool ChargeAllowed(bool applies, std::uint32_t neighbours)
{
    return !applies || Isolated(neighbours);
}

// C1 counting point: the decision is counted once per target, at the first check within Charge range (1.12 Charge: 8-25 yd; the
// reach rule before it already needs > 8 yd). Earlier checks - the bot picks a target 30-60 yd away - would count the scan of a
// pack that is still out of the bot's sight, not the refusal (adversarial review 28.11.2026).
constexpr float ChargeCountMaxYd = 25.0f;

inline bool ChargeCountAt(float distance)
{
    return distance >= 0.0f && distance <= ChargeCountMaxYd;
}

// C2: the step back is due from StepMinMs after the Charge until StepMaxMs (the charge stun of the target is ~1 s; later the fight
// has moved and a step back only costs swings), and never while the Charge movement is still running: a Charge over ~12 yd is in
// flight at the first tick after the cast (24 yd/s), and a point move then would cut it short (adversarial review 28.11.2026).
constexpr std::uint32_t StepMinMs = 400;
constexpr std::uint32_t StepMaxMs = 3000;

inline bool StepDue(std::uint32_t sinceMs, bool charging = false)
{
    return !charging && sinceMs >= StepMinMs && sinceMs <= StepMaxMs;
}

// C4: lower neighbour count first, then the nearer candidate. Only candidates at most ReorderSlackYd farther than the nearest one
// take part: the tank must not walk past a near pack to a far lone mob.
constexpr float ReorderSlackYd = 15.0f;

inline bool InSlack(float distance, float nearestDistance)
{
    return distance <= nearestDistance + ReorderSlackYd;
}

inline bool BetterPull(std::uint32_t neighbours, float distance, std::uint32_t bestNeighbours, float bestDistance)
{
    return neighbours < bestNeighbours || (neighbours == bestNeighbours && distance < bestDistance);
}

// The per-episode line ([PullSelf] pull ...) for the guid-cluster / stratified readout: at most LineBudget lines a minute, machine-wide
// (the minute counters stay complete; the lines are a sample when the budget is hit, counted in lines_dropped).
constexpr std::uint32_t LineBudget = 300;
// CLI-ROT [RotPull] suffix (28.11.2026; diagnostic, behind Rotation.CastTrace, independent of the switch): " near=<count>
// near_r=<radius yd> nearest=<yd, 1 decimal, -1 none> near_us=<scan us>"; near=-1 for a target that is not a creature (not scanned).
inline std::string FormatNear(bool creature, std::uint32_t neighbours, std::uint32_t radius, float nearest, std::uint32_t us)
{
    char buf[96];
    if (!creature)
        std::snprintf(buf, sizeof(buf), " near=-1 near_r=%u nearest=-1 near_us=0", radius);
    else if (nearest < 0.0f)
        std::snprintf(buf, sizeof(buf), " near=%u near_r=%u nearest=-1 near_us=%u", neighbours, radius, us);
    else
        std::snprintf(buf, sizeof(buf), " near=%u near_r=%u nearest=%.1f near_us=%u", neighbours, radius, nearest, us);
    return buf;
}

inline std::atomic<std::uint32_t> lineMinute{ 0 };
inline std::atomic<std::uint32_t> lineUsed{ 0 };

inline bool TakeLineBudget(std::uint32_t nowSec)
{
    std::uint32_t const minute = nowSec / 60;
    if (lineMinute.exchange(minute, std::memory_order_relaxed) != minute)
        lineUsed.store(0, std::memory_order_relaxed);
    return lineUsed.fetch_add(1, std::memory_order_relaxed) < LineBudget;
}

// The pull episode of one bot (grind pull to combat end): the most attackers seen, sampled at most every SampleMs.
constexpr std::uint32_t SampleMs = 1000;
constexpr std::uint32_t LateMs = 5000;        // an add that arrives after this counts as late (#653: median late joiner +12 s)
constexpr std::uint32_t EpisodeMaxMs = 120000;
// A pull starts with the walk/charge to the target: the episode counts only once the bot is in combat; without combat within
// EngageMaxMs it is dropped uncounted (the pull never became a fight).
constexpr std::uint32_t EngageMaxMs = 30000;

struct Episode
{
    bool open = false;
    bool engaged = false;      // the bot has been in combat since the pull
    bool applied = false;      // the switch applied to this bot at the pull
    bool dungeon = false;      // a tank's dungeon pull (C4) instead of a grind pull
    bool charged = false;      // a Charge was cast in this episode
    bool blocked = false;      // C1 refused (applied) or would refuse (shadow) a Charge in this episode
    std::uint32_t startMs = 0;
    std::uint32_t engagedMs = 0;
    std::uint32_t lastSampleMs = 0;
    std::uint32_t maxAttackers = 0;
    bool late = false;         // the maximum rose after LateMs
};

inline std::uint32_t Adds(std::uint32_t maxAttackers)
{
    return maxAttackers > 1 ? maxAttackers - 1 : 0;
}

// [PullSelf] counters per cohort (0 = A, 1 = B), increments, taken once per minute by the world thread.
struct Counters
{
    // C1 decisions are counted at one point in both arms (OB-10 V1): Charge isUseful past the reach rule, once per target and bot
    std::atomic<std::uint64_t> chargeChecks{ 0 };     // C1: Charge decisions (creature target beyond reach)
    std::atomic<std::uint64_t> chargeBlocked{ 0 };    // C1: target not isolated, refused (applied)
    std::atomic<std::uint64_t> chargeWouldBlock{ 0 }; // C1: target not isolated, allowed (shadow)
    std::atomic<std::uint64_t> chargeChecksCombat{ 0 };    // V6: the decisions taken while the bot was already in combat
    std::atomic<std::uint64_t> chargeNotIsolatedCombat{ 0 }; // V6: of those, target not isolated (blocked or would block)
    std::atomic<std::uint64_t> charges{ 0 };          // C1: Charge cast
    std::atomic<std::uint64_t> stepBacks{ 0 };        // C2: step back started
    std::atomic<std::uint64_t> stepFails{ 0 };        // C2: no free point behind the bot (no step)
    std::atomic<std::uint64_t> dungeonPicks{ 0 };     // C4: FindPullTarget with a pick
    std::atomic<std::uint64_t> dungeonWould{ 0 };     // C4: the pack-order pick would differ from the nearest (shadow only, OB-10 V3)
    std::atomic<std::uint64_t> pulls{ 0 };            // closed grind pull episodes
    std::atomic<std::uint64_t> adds{ 0 };             // sum of Adds(maxAttackers)
    std::atomic<std::uint64_t> pullsWithAdds{ 0 };    // episodes with Adds >= 1
    std::atomic<std::uint64_t> lateAdds{ 0 };         // episodes whose maximum rose after LateMs
    std::atomic<std::uint64_t> pullDeaths{ 0 };       // episodes that ended with the bot dead
    std::atomic<std::uint64_t> droppedDead{ 0 };      // OB-10 V2: episodes dropped because the bot died before its first combat sample
    std::atomic<std::uint64_t> droppedNoEngage{ 0 };  // OB-10 V2: episodes dropped without combat within EngageMaxMs
    std::atomic<std::uint64_t> warPulls{ 0 };         // the same four for warriors only (C1/C2 act on warriors)
    std::atomic<std::uint64_t> warAdds{ 0 };
    std::atomic<std::uint64_t> warPullsWithAdds{ 0 };
    std::atomic<std::uint64_t> warPullDeaths{ 0 };
    std::atomic<std::uint64_t> linesDropped{ 0 };     // episode lines over LineBudget
    std::atomic<std::uint64_t> scans{ 0 };            // neighbour scans
    std::atomic<std::uint64_t> micros{ 0 };           // time spent scanning (us)
};

inline Counters counters[2];
}
