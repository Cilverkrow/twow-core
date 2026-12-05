#pragma once

#include "RoutePrecheckPolicy.h"
#include "RouteTimePolicy.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace ai::path_fail
{
// twow-repo#575 (PATH-01 #1, AiPlayerbot.Path.RouteFailDetail): what a failed node route search saw. Filled by
// TravelNodeMap::getRoute(position) / getFullPath only when the caller passes it (trace on); the caller logs it.
struct RouteFailDetail
{
    std::uint32_t pairs = 0;          // node pairs tried (A* + navmesh checks)
    std::uint32_t badStart = 0;       // start nodes the bot could not reach within 1 yd (20 yd on a transport)
    std::uint32_t badEnd = 0;         // end nodes from which the target was not reachable within 1 yd
    std::uint32_t startNodes = 0;     // candidate start / end nodes (at most 5 each)
    std::uint32_t endNodes = 0;
    std::string startNode;            // nearest start / end node (name), empty without candidates
    std::string endNode;
    float startNodeDist = -1.0f;      // bot -> nearest start node, target -> nearest end node (yd)
    float endNodeDist = -1.0f;
    float directGap = -1.0f;          // how far the direct navmesh attempt ended from the target (-1 = no path)
    bool noNodes = false;             // no candidate nodes on one side
    bool cooldownSkip = false;        // #416 route cooldown hit, no search ran
    bool budgetStop = false;          // #416 1000 ms budget stopped the search
    bool transportRoute = false;      // bot on a transport: the first pair decides
    bool earlySkip = false;           // twow-repo#592: left out before the direct attempt (AiPlayerbot.Perf.RouteFailEarlySkip 2)
    ai::route_time::RouteTimes times; // twow-repo#592 (PATH-02): phase times of the build (AiPlayerbot.Perf.RouteTimeTrace)
    ai::route_precheck::BuildContext precheck; // twow-repo#592 (PATH-02): what the pre-check saw (AiPlayerbot.Perf.RoutePrecheck)
    // twow-repo#575 (live pin 3s analysis 04.12.2026, 91afd1fd): why the pair loop found no route. 5 440 of 6 780 failed searches
    // had a polygon at the target (precheck=poly) and no cause in the line. Filled with the other loop results, after the loop.
    std::uint32_t astarSame = 0;       // pairs whose start and end node are one node (the node A* returns no route)
    std::uint32_t astarNoRoute = 0;    // pairs whose nodes lie in separate parts of the node graph (hasRouteTo false: travel node data)
    std::uint32_t astarExhausted = 0;  // pairs joined in the graph whose A* found no path anyway (link costs: level, money, faction, spells)
    float endLegBestGap = -1.0f;       // the failed end leg that came closest: 2D distance of its end from the target (-1 = none)
    float endLegBestDz = 0.0f;         // ... its end's height minus the target's
    std::uint32_t endLegBestPts = 0;   // ... its point count
    float startLegBestGap = -1.0f;     // the failed start leg that came closest: 2D distance of its end from the start node (-1 = none)
    // twow-repo#575 F4-2 (AiPlayerbot.Path.HearthFromBotNode): -1 = switch off (no field, the line as before), 0 = hearthstone
    // not usable (no fallback), 1 = the fallback ran without a route. A fallback route is no failure ([HearthRoute] result=route).
    std::int8_t hearth = -1;
};

// twow-repo#575 F4-2: " hearth=N" at the very end of [RouteFailDetail], empty with the switch off.
inline std::string FormatHearthField(RouteFailDetail const& d)
{
    if (d.hearth < 0)
        return std::string();
    return d.hearth ? " hearth=1" : " hearth=0";
}

// twow-repo#575 F4-2 (upstream d5fd5877, AiPlayerbot.Path.HearthFromBotNode, default 0): after every node pair failed, the
// hearthstone fallback builds a node at the bot ("Bot Pos") and asks the node A* for a route over a portal stub (hearthstone
// 8690, mage teleports). The A* dropped that node at once - an unlinked node has no precomputed reach (hasRouteTo) - so the
// fallback never routed. Upstream lets the bot node through; alone that hearths a bot home for a failed short hop (live pin 3s,
// 04.12.2026: 1342 of 1485 same-map fallback cases under 300 yd). With the switch a stub from the bot node needs all of:
//  - its landing node reaches the goal (the node's cached reach; the landing node itself counts),
//  - same map: walking bot -> goal (3D / run speed) takes longer than HearthMinWalkSeconds - a fixed floor, upstream's own
//    "walk if under 10 minutes" without the stub cost's death discount ((10 - deaths) min: 2 s at 10 deaths, uint32 wrap above),
//  - same map: the landing node lies nearer the goal than the bot (progress),
//  - the landing node lies on the goal's map (a map change lands on the goal's continent; ships and zeppelins came first, the
//    fallback runs only after every node route, theirs included, failed).
enum class HearthGate : std::uint8_t
{
    Allow = 0,
    NoRoute,      // the landing node does not reach the goal
    ShortWalk,    // same map, walkable within the floor
    NoProgress,   // same map, the landing node is not nearer the goal
    OtherMap      // the landing node lies on another map than the goal
};

constexpr float HearthMinWalkSeconds = 600.0f;
constexpr float HearthDefaultRunSpeed = 7.0f;

inline HearthGate CheckBotNodeStub(bool landReachesGoal, bool botGoalSameMap, float botToGoal, bool landGoalSameMap, float landToGoal,
    float runSpeed)
{
    if (!landReachesGoal)
        return HearthGate::NoRoute;
    if (!landGoalSameMap)
        return HearthGate::OtherMap;
    if (!botGoalSameMap)
        return HearthGate::Allow;
    float const speed = runSpeed > 0.0f ? runSpeed : HearthDefaultRunSpeed;
    if (!(botToGoal / speed > HearthMinWalkSeconds))
        return HearthGate::ShortWalk;
    if (!(landToGoal < botToGoal))
        return HearthGate::NoProgress;
    return HearthGate::Allow;
}

// The hearthstone stub cost of the node A* (TravelNodeMap::getRoute), unchanged from upstream: max(2, (10 - deaths) * MINUTE) in
// uint32. It only orders the A*; the test pins why the gate must not use it (60 s at 9 deaths, 2 s at 10, a uint32 wrap above).
inline std::uint32_t UpstreamHearthStubSeconds(std::uint32_t deaths)
{
    return std::max(std::uint32_t(2), std::uint32_t((10 - deaths) * 60u));
}

// What the gate said for the stubs of one fallback (all end nodes), plus end nodes skipped for a failed end leg.
struct HearthTrace
{
    std::uint32_t allow = 0;
    std::uint32_t noRoute = 0;
    std::uint32_t shortWalk = 0;
    std::uint32_t noProgress = 0;
    std::uint32_t otherMap = 0;
    std::uint32_t badEnd = 0;
    // twow-repo#575 F4-2 follow-up (OB-10 05.12., for the key-1 acceptance): the fallback's cost, only for the minute summary
    // (HearthCost below); the per-fallback line keeps its fields. astar = node A* runs from the bot node, astarGated = those runs
    // in which the gate refused at least one stub, us = the fallback's wall time in microseconds up to its line.
    std::uint32_t astar = 0;
    std::uint32_t astarGated = 0;
    std::uint64_t us = 0;

    void Note(HearthGate gate)
    {
        switch (gate)
        {
            case HearthGate::Allow: ++allow; break;
            case HearthGate::NoRoute: ++noRoute; break;
            case HearthGate::ShortWalk: ++shortWalk; break;
            case HearthGate::NoProgress: ++noProgress; break;
            case HearthGate::OtherMap: ++otherMap; break;
        }
    }

    // Stubs the gate refused so far (every verdict but Allow).
    std::uint32_t Gated() const { return noRoute + shortWalk + noProgress + otherMap; }

    // One node A* run from the bot node; gatedBefore = Gated() before the run.
    void NoteAStar(std::uint32_t gatedBefore)
    {
        ++astar;
        if (Gated() > gatedBefore)
            ++astarGated;
    }
};

inline std::string FormatHearthTrace(HearthTrace const& t)
{
    char buf[160];
    int const w = std::snprintf(buf, sizeof(buf), " allow=%u gate_no_route=%u gate_short_walk=%u gate_no_progress=%u gate_other_map=%u bad_end=%u",
        t.allow, t.noRoute, t.shortWalk, t.noProgress, t.otherMap, t.badEnd);
    if (w <= 0)
        return std::string();
    return std::string(buf, std::size_t(w) < sizeof(buf) ? std::size_t(w) : sizeof(buf) - 1);
}

// twow-repo#575: keeps the leg whose last point came closest (2D) to its goal; the height difference and the point count of that
// leg when asked for. An empty leg is no leg.
inline void NoteLegGap(float endX, float endY, float endZ, std::size_t points, float goalX, float goalY, float goalZ, float& bestGap,
    float* bestDz, std::uint32_t* bestPts)
{
    if (!points)
        return;
    float const dx = endX - goalX, dy = endY - goalY;
    float const gap = std::sqrt(dx * dx + dy * dy);
    if (bestGap >= 0.0f && gap >= bestGap)
        return;
    bestGap = gap;
    if (bestDz)
        *bestDz = endZ - goalZ;
    if (bestPts)
        *bestPts = std::uint32_t(points);
}

// The diagnosis appendix of [RouteFailDetail], after the switch-gated fields: the A* causes, the closest end / start leg, and the
// bot's travel target behind the move (dest_kind "-" = none, dest_d -1 = other map or none).
inline std::string FormatDiag(RouteFailDetail const& d, std::string const& destKind, std::int32_t destEntry, float destDist)
{
    char buf[320];
    int const w = std::snprintf(buf, sizeof(buf), " astar_same=%u astar_noroute=%u astar_exhausted=%u endleg_best_gap=%.1f "
        "endleg_best_dz=%.1f endleg_best_pts=%u startleg_best_gap=%.1f dest_kind=%s dest_entry=%d dest_d=%.0f",
        d.astarSame, d.astarNoRoute, d.astarExhausted, double(d.endLegBestGap), double(d.endLegBestDz), d.endLegBestPts,
        double(d.startLegBestGap), destKind.empty() ? "-" : destKind.c_str(), destEntry, double(destDist));
    if (w <= 0)
        return std::string();
    return std::string(buf, std::size_t(w) < sizeof(buf) ? std::size_t(w) : sizeof(buf) - 1);
}

// Lines per minute for [RouteFailDetail]; every failure is counted, only the first N a minute are logged.
constexpr std::uint32_t DefaultLinesPerMinute = 30;
constexpr std::uint32_t MaxLinesPerMinute = 600;

inline std::uint32_t ClampLinesPerMinute(std::int32_t lines)
{
    if (lines <= 0)
        return 0;
    if (lines > std::int32_t(MaxLinesPerMinute))
        return MaxLinesPerMinute;
    return std::uint32_t(lines);
}

// Shared by all map threads: failures this minute, lines logged this minute, summary once a minute.
struct Counters
{
    std::atomic<std::uint32_t> failed{0};
    std::atomic<std::uint32_t> logged{0};
    std::atomic<std::uint32_t> honest{0};      // PATH-01 #3: MoveTo2 returned false for an empty route
    std::atomic<std::uint64_t> minute{0};

    // Starts a new minute when due; returns true for exactly one caller, which then logs the summary of the
    // previous minute (outFailed / outLogged / outHonest).
    bool Roll(std::uint64_t nowSeconds, std::uint32_t& outFailed, std::uint32_t& outLogged, std::uint32_t& outHonest)
    {
        std::uint64_t const now = nowSeconds / 60;
        std::uint64_t seen = minute.load(std::memory_order_relaxed);
        if (seen == now || !minute.compare_exchange_strong(seen, now, std::memory_order_relaxed))
            return false;
        outFailed = failed.exchange(0, std::memory_order_relaxed);
        outLogged = logged.exchange(0, std::memory_order_relaxed);
        outHonest = honest.exchange(0, std::memory_order_relaxed);
        return seen != 0;
    }

    // One more failure; true when its detail line is still within this minute's budget.
    bool Take(std::uint32_t linesPerMinute)
    {
        failed.fetch_add(1, std::memory_order_relaxed);
        if (logged.fetch_add(1, std::memory_order_relaxed) < linesPerMinute)
            return true;
        logged.fetch_sub(1, std::memory_order_relaxed);
        return false;
    }
};

inline Counters& SharedCounters() { static Counters counters; return counters; }

// twow-repo#575 F4-2: [HearthRoute] (failed = fallbacks, logged = lines).
inline Counters& HearthCounters() { static Counters counters; return counters; }

// twow-repo#575 F4-2 follow-up (OB-10 05.12.): the cost of every fallback of the minute (logged or not) for the summary line.
// Taken by the caller whose HearthCounters().Roll won; a fallback on another thread at the minute edge may land in the
// neighbouring minute's cost while its count lands in this one (diagnostics only).
struct HearthCostTotals
{
    std::uint32_t astar = 0;
    std::uint32_t astarGated = 0;
    std::uint64_t usSum = 0;
    std::uint32_t usMax = 0;
};

struct HearthCost
{
    std::atomic<std::uint32_t> astar{0};
    std::atomic<std::uint32_t> astarGated{0};
    std::atomic<std::uint64_t> usSum{0};
    std::atomic<std::uint32_t> usMax{0};

    void Add(HearthTrace const& t)
    {
        astar.fetch_add(t.astar, std::memory_order_relaxed);
        astarGated.fetch_add(t.astarGated, std::memory_order_relaxed);
        usSum.fetch_add(t.us, std::memory_order_relaxed);
        std::uint32_t const us = t.us > 0xFFFFFFFFull ? 0xFFFFFFFFu : std::uint32_t(t.us);
        std::uint32_t seen = usMax.load(std::memory_order_relaxed);
        while (us > seen && !usMax.compare_exchange_weak(seen, us, std::memory_order_relaxed))
        {
        }
    }

    HearthCostTotals Take()
    {
        HearthCostTotals totals;
        totals.astar = astar.exchange(0, std::memory_order_relaxed);
        totals.astarGated = astarGated.exchange(0, std::memory_order_relaxed);
        totals.usSum = usSum.exchange(0, std::memory_order_relaxed);
        totals.usMax = usMax.exchange(0, std::memory_order_relaxed);
        return totals;
    }
};

inline HearthCost& HearthCosts() { static HearthCost cost; return cost; }

// The summary line's fields after "[HearthRoute] summary": the two old ones first, the cost appended.
inline std::string FormatHearthSummary(std::uint32_t fallbacks, std::uint32_t logged, HearthCostTotals const& c)
{
    char buf[160];
    int const w = std::snprintf(buf, sizeof(buf), " fallbacks=%u logged=%u astar=%u astar_gated=%u us_sum=%llu us_max=%u", fallbacks,
        logged, c.astar, c.astarGated, static_cast<unsigned long long>(c.usSum), c.usMax);
    if (w <= 0)
        return std::string();
    return std::string(buf, std::size_t(w) < sizeof(buf) ? std::size_t(w) : sizeof(buf) - 1);
}

// twow-repo#575 (QFO 41747, AiPlayerbot.Path.PartialNoop): a target on a navmesh island (Tower of Azora, 22.10.2026) gets a
// partial path that ends short of it; once the bot stands at that end every MoveTo built the same path again, moved nowhere
// and reported success, so the travel retry counter never ran and the bot stood for up to 100 min. The move is a no-op when
// the bot is within reach of the path's end while that end is more than gap from the target (same map only).
constexpr float PartialNoopDefaultReach = 2.0f;
constexpr float PartialNoopDefaultGap = 5.0f;

inline bool IsPartialNoop(bool sameMap, float botToPathEnd, float pathEndToTarget, float reach, float gap)
{
    return sameMap && botToPathEnd <= reach && pathEndToTarget > gap;
}

// [MoveTo] state=partial_noop lines: every no-op is counted (failed), the first DefaultLinesPerMinute a minute are logged.
inline Counters& PartialNoopCounters() { static Counters counters; return counters; }

// [PathIsland] (owner 22.10.2026, "dann fallen uns diese auch in Zukunft auf"): one line per bot and travel target that ends
// in a partial no-op, so islands show up as a list in the test logs. Key = the target's spawn guid, else entry + position.
inline std::uint64_t IslandKey(std::uint64_t spawnGuid, std::int32_t entry, float x, float y)
{
    if (spawnGuid)
        return spawnGuid;
    return (std::uint64_t(std::uint32_t(entry)) << 32) ^ (std::uint64_t(std::uint16_t(std::int32_t(x))) << 16) ^
        std::uint64_t(std::uint16_t(std::int32_t(y)));
}

// Per bot: the keys already reported; at most IslandBookMax (the oldest goes first), so a bot never grows it without bound.
constexpr std::size_t IslandBookMax = 64;

struct IslandBook
{
    std::vector<std::uint64_t> keys;

    // True the first time a key is seen (the line is due), false for a key already reported.
    bool FirstTime(std::uint64_t key)
    {
        if (std::find(keys.begin(), keys.end(), key) != keys.end())
            return false;
        if (keys.size() >= IslandBookMax)
            keys.erase(keys.begin());
        keys.push_back(key);
        return true;
    }
};

// twow-repo#575 (PATH-01 b, AiPlayerbot.Path.TaxiTrace): what bot flights and ship boardings do at runtime. The bot
// travel graph stores TaxiPath ids from another numbering (0 of 270 flight links carry the right id), and 6 Turtle
// ships have no link; this counts flight attempts by result and transport waits, with a line budget per minute.
enum class TaxiResult : std::uint8_t { Ok, NoPath, NoNpc, TooFar, Failed };

inline char const* TaxiResultName(TaxiResult result)
{
    switch (result)
    {
        case TaxiResult::Ok: return "ok";
        case TaxiResult::NoPath: return "noPath";
        case TaxiResult::NoNpc: return "noNpc";
        case TaxiResult::TooFar: return "tooFar";
        default: return "failed";
    }
}

// The core refuses a flight farther than this from the start node (Player::ActivateTaxiPathTo, ERR_TAXITOOFARAWAY).
constexpr float TaxiStartReach = 31.6f;

struct TaxiCounters
{
    std::atomic<std::uint32_t> results[5] = {};
    std::atomic<std::uint32_t> transportWaits{0};
    std::atomic<std::uint32_t> logged{0};
    std::atomic<std::uint64_t> minute{0};

    void Count(TaxiResult result) { results[std::size_t(result)].fetch_add(1, std::memory_order_relaxed); }

    // Same rules as Counters::Roll: one caller per new minute gets the previous minute (none for the very first).
    bool Roll(std::uint64_t nowSeconds, std::uint32_t (&outResults)[5], std::uint32_t& outWaits, std::uint32_t& outLogged)
    {
        std::uint64_t const now = nowSeconds / 60;
        std::uint64_t seen = minute.load(std::memory_order_relaxed);
        if (seen == now || !minute.compare_exchange_strong(seen, now, std::memory_order_relaxed))
            return false;
        for (std::size_t i = 0; i < 5; ++i)
            outResults[i] = results[i].exchange(0, std::memory_order_relaxed);
        outWaits = transportWaits.exchange(0, std::memory_order_relaxed);
        outLogged = logged.exchange(0, std::memory_order_relaxed);
        return seen != 0;
    }

    bool Take(std::uint32_t linesPerMinute)
    {
        if (logged.fetch_add(1, std::memory_order_relaxed) < linesPerMinute)
            return true;
        logged.fetch_sub(1, std::memory_order_relaxed);
        return false;
    }
};

inline TaxiCounters& SharedTaxiCounters() { static TaxiCounters counters; return counters; }

// twow-repo#575 (PATH-01 #4, AiPlayerbot.Path.StartZoneExactBounds): Blackstone Island (5536, map 1) and Thalassian
// Highlands + Alah'Thalas (5225 / 2040, map 0) as rectangles taken from the zone cells of the map files. Validated
// against tw_world_t9 spawns: map 1 box = all 1305 spawns of 5536; map 0 boxes = 2342 of 2346 spawns of 5225/2040,
// none of the 261 Eastern / 181 Western Plaguelands spawns. The old boxes left 8 + 10 quest givers outside.
struct Box
{
    float xMin, xMax, yMin, yMax;
};

constexpr Box BlackstoneBoxes[] = {
    { -1066.7f, 1066.7f, -8533.3f, -6400.0f },
};

constexpr Box ThalassianBoxes[] = {
    { 3733.3f, 4950.0f, -3566.7f, -1233.3f },
    { 3200.0f, 3733.3f, -2666.7f, -1233.3f },
    { 3000.0f, 3200.0f, -2600.0f, -2270.0f },
    { 3400.0f, 3733.3f, -3050.0f, -2666.7f },
    { 3200.0f, 3400.0f, -2900.0f, -2666.7f },
};

template <std::size_t N>
inline bool InAny(Box const (&boxes)[N], float x, float y)
{
    for (Box const& box : boxes)
        if (x >= box.xMin && x < box.xMax && y >= box.yMin && y < box.yMax)
            return true;
    return false;
}

// exact = 0: the boxes before PATH-01 (unchanged); exact = 1: the zone boxes above.
inline bool InCustomStartZone(std::uint32_t mapId, float x, float y, bool exact)
{
    if (!exact)
    {
        if (mapId == 1 && x > -500.0f && x < 350.0f && y > -7850.0f && y < -7100.0f)
            return true;
        if (mapId == 0 && x > 3000.0f && x < 3800.0f && y > -2800.0f && y < -2250.0f)
            return true;
        return false;
    }

    if (mapId == 1)
        return InAny(BlackstoneBoxes, x, y);
    if (mapId == 0)
        return InAny(ThalassianBoxes, x, y);
    return false;
}

// twow-repo#575 (PATH-01 E6, AiPlayerbot.Path.RescueSkipCustomStarts): the quest rescue of a level 1-10 bot picked any
// start position of its faction, so an orc could land on Blackstone Island (goblin start, no route out for other races)
// or a human in the Thalassian Highlands, and the rescue rebinds the hearthstone there. On: the goblin (9) and high-elf
// (10) starts are rescue targets only for bots of that race.
inline bool IsCustomStartRace(std::uint32_t race)
{
    return race == 9 || race == 10;
}

inline bool RescueSkipsStartOf(std::uint32_t targetRace, std::uint32_t botRace, bool on)
{
    return on && targetRace != botRace && IsCustomStartRace(targetRace);
}
}
