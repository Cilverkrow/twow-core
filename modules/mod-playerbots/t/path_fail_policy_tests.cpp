#include "PathFailPolicy.h"

#include <cstdlib>
#include <string>
#include <iostream>
#include <thread>
#include <vector>

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}
}

int main()
{
    using namespace ai::path_fail;

    // twow-repo#575 (PATH-01 #1): lines per minute, clamped.
    Require(ClampLinesPerMinute(0) == 0, "0 = summary only");
    Require(ClampLinesPerMinute(-3) == 0, "negative = summary only");
    Require(ClampLinesPerMinute(30) == 30, "30 kept");
    Require(ClampLinesPerMinute(100000) == MaxLinesPerMinute, "clamped to 600");

    // Every failure is counted, only the budget is logged; the summary goes to exactly one caller per minute.
    {
        Counters counters;
        std::uint32_t failed = 0, logged = 0, honest = 0;
        Require(!counters.Roll(600, failed, logged, honest), "no summary for the very first minute");
        Require(counters.Take(2) && counters.Take(2), "two lines within the budget");
        Require(!counters.Take(2), "third line over the budget");
        counters.honest.fetch_add(1);
        Require(!counters.Roll(659, failed, logged, honest), "same minute: no summary");
        Require(counters.Roll(660, failed, logged, honest), "next minute: summary");
        Require(failed == 3 && logged == 2 && honest == 1, "summary counts all failures, the logged lines and honest fails");
        Require(counters.Take(2), "budget starts again in the new minute");
    }

    // Shared by map threads: one summary per minute, the budget holds under concurrency.
    {
        Counters counters;
        std::uint32_t f = 0, l = 0, h = 0;
        counters.Roll(60, f, l, h);
        std::atomic<std::uint32_t> taken{ 0 };
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t)
            threads.emplace_back([&counters, &taken]() {
                for (int i = 0; i < 1000; ++i)
                    if (counters.Take(30))
                        taken.fetch_add(1);
            });
        for (std::thread& thread : threads)
            thread.join();
        Require(taken.load() == 30, "exactly the budget is logged under concurrency");
        Require(counters.Roll(120, f, l, h) && f == 4000 && l == 30, "all 4000 failures counted, 30 logged");
    }

    // twow-repo#575 (PATH-01 b): flight results and dock waits per minute.
    {
        TaxiCounters taxi;
        std::uint32_t results[5] = {};
        std::uint32_t waits = 0, logged = 0;
        Require(!taxi.Roll(600, results, waits, logged), "taxi: no summary for the very first minute");
        taxi.Count(TaxiResult::Ok);
        taxi.Count(TaxiResult::NoPath);
        taxi.Count(TaxiResult::NoPath);
        taxi.Count(TaxiResult::TooFar);
        taxi.transportWaits.fetch_add(3);
        Require(taxi.Take(1) && !taxi.Take(1), "taxi: line budget");
        Require(taxi.Roll(660, results, waits, logged), "taxi: summary in the next minute");
        Require(results[0] == 1 && results[1] == 2 && results[2] == 0 && results[3] == 1 && results[4] == 0 && waits == 3 && logged == 1,
            "taxi: summary counts per result, waits, logged lines");
        Require(std::string(TaxiResultName(TaxiResult::TooFar)) == "tooFar" && std::string(TaxiResultName(TaxiResult::NoPath)) == "noPath",
            "taxi: result names");
    }

    // twow-repo#575 (PATH-01 #4): start-zone exclusion, old boxes vs zone boxes.
    Require(InCustomStartZone(1, -100.0f, -7500.0f, false) && InCustomStartZone(1, -100.0f, -7500.0f, true), "island centre: both");
    Require(!InCustomStartZone(1, -503.0f, -7134.0f, false), "Dazlon Brassdigger: outside the old box");
    Require(InCustomStartZone(1, -503.0f, -7134.0f, true), "Dazlon Brassdigger: inside the zone box");
    Require(!InCustomStartZone(1, -618.5f, -4251.7f, true), "Valley of Trials stays a target");
    Require(!InCustomStartZone(1, 819.0f, -5006.0f, true), "Sparkwater flying machine (Durotar) stays a target");
    Require(!InCustomStartZone(0, 3985.0f, -2706.0f, false), "Calhir Dawnchaser: outside the old box");
    Require(InCustomStartZone(0, 3985.0f, -2706.0f, true), "Calhir Dawnchaser: inside the zone boxes");
    Require(InCustomStartZone(0, 4300.0f, -2900.0f, true), "Alah'Thalas: inside the zone boxes");
    Require(InCustomStartZone(0, 3212.6f, -2501.4f, true), "high-elf start point: inside the zone boxes");
    Require(InCustomStartZone(0, 3500.0f, -2500.0f, false) && InCustomStartZone(0, 3500.0f, -2500.0f, true), "old box centre: both");
    Require(!InCustomStartZone(0, 3247.0f, -3048.0f, true), "Eastern Plaguelands spawn: not excluded");
    Require(!InCustomStartZone(0, 3130.0f, -2265.0f, true), "Eastern Plaguelands spawn near the boundary: not excluded");
    Require(!InCustomStartZone(0, 2950.0f, -1500.0f, true), "Western Plaguelands spawn: not excluded");
    Require(!InCustomStartZone(0, -8949.95f, -132.5f, true), "Northshire stays a target");
    Require(!InCustomStartZone(530, -100.0f, -7500.0f, true), "other maps: never");

    // twow-repo#575 (QFO 41747, AiPlayerbot.Path.PartialNoop): Tower of Azora probe values (22.10.2026) - the bot stands at the
    // partial end (-9549.6,-700.3), 18.4 yd from the turn-in NPC.
    {
        float const reach = PartialNoopDefaultReach, gap = PartialNoopDefaultGap;
        Require(IsPartialNoop(true, 0.0f, 18.4f, reach, gap), "Azora: at the partial end, 18.4 yd short = no-op");
        Require(IsPartialNoop(true, 2.0f, 18.4f, reach, gap), "reach is inclusive");
        Require(!IsPartialNoop(true, 2.1f, 18.4f, reach, gap), "still walking towards the partial end: a real move");
        Require(!IsPartialNoop(true, 30.0f, 18.4f, reach, gap), "far from the partial end: a real move");
        Require(!IsPartialNoop(true, 0.0f, 5.0f, reach, gap), "gap is exclusive: a path ending 5 yd short counts as arrived");
        Require(!IsPartialNoop(true, 0.0f, 0.0f, reach, gap), "complete path, bot at the target: no no-op");
        Require(!IsPartialNoop(true, 1.0f, 0.4f, reach, gap), "complete path (end gap 0.4 like the fixed tile): no no-op");
        Require(!IsPartialNoop(false, 0.0f, 18.4f, reach, gap), "other map: never");
        Require(IsPartialNoop(true, 9.0f, 18.4f, 10.0f, gap) && !IsPartialNoop(true, 0.0f, 18.4f, reach, 20.0f), "tuning applies");
    }

    // [PathIsland]: one line per bot and target; the per-bot book is bounded.
    {
        Require(IslandKey(2590700, 62634, -9556.95f, -717.49f) == 2590700, "spawn guid is the key");
        Require(IslandKey(0, 62634, -9556.95f, -717.49f) == IslandKey(0, 62634, -9556.2f, -717.1f), "no guid: entry + whole-yard position");
        Require(IslandKey(0, 62634, -9556.95f, -717.49f) != IslandKey(0, 62634, -9500.0f, -717.49f), "no guid: another spot is another key");
        Require(IslandKey(0, 62634, 10.0f, 20.0f) != IslandKey(0, 313, 10.0f, 20.0f), "no guid: another entry is another key");

        IslandBook book;
        Require(book.FirstTime(2590700), "first time: line due");
        Require(!book.FirstTime(2590700), "same bot and target: no second line");
        Require(book.FirstTime(80934), "another target: line due");
        for (std::uint64_t key = 1; key <= IslandBookMax; ++key)
            book.FirstTime(1000 + key);
        Require(book.keys.size() == IslandBookMax, "book bounded");
        Require(book.FirstTime(2590700), "the oldest key left the book: reported again");
    }

    // twow-repo#575 (live pin 3s, 04.12.2026): the closest failed leg is kept; an empty leg is no leg.
    {
        float gap = -1.0f, dz = 0.0f;
        std::uint32_t pts = 0;
        NoteLegGap(0.0f, 0.0f, 0.0f, 0, 3.0f, 4.0f, 0.0f, gap, &dz, &pts);
        Require(gap == -1.0f && pts == 0, "an empty leg is not noted");
        NoteLegGap(0.0f, 0.0f, 10.0f, 7, 3.0f, 4.0f, 2.0f, gap, &dz, &pts);
        Require(gap == 5.0f && dz == 8.0f && pts == 7, "first leg noted: 2D gap 5, dz end - goal");
        NoteLegGap(30.0f, 40.0f, 0.0f, 3, 0.0f, 0.0f, 0.0f, gap, &dz, &pts);
        Require(gap == 5.0f && dz == 8.0f && pts == 7, "a farther leg does not replace the closest");
        NoteLegGap(1.0f, 0.0f, -1.0f, 4, 0.0f, 0.0f, 0.0f, gap, nullptr, nullptr);
        Require(gap == 1.0f && dz == 8.0f && pts == 7, "a closer leg replaces the gap; dz / pts only when asked");
    }

    // The appendix: every field, the defaults for no leg and no travel target.
    {
        RouteFailDetail d;
        Require(FormatDiag(d, "-", 0, -1.0f) == " astar_same=0 astar_noroute=0 astar_exhausted=0 endleg_best_gap=-1.0 endleg_best_dz=0.0 "
            "endleg_best_pts=0 startleg_best_gap=-1.0 dest_kind=- dest_entry=0 dest_d=-1", "defaults");
        d.astarSame = 1;
        d.astarNoRoute = 2;
        d.astarExhausted = 3;
        d.endLegBestGap = 4.3f;
        d.endLegBestDz = -1.5f;
        d.endLegBestPts = 12;
        d.startLegBestGap = 0.5f;
        Require(FormatDiag(d, "QuestObjective1", -11713, 2.4f) == " astar_same=1 astar_noroute=2 astar_exhausted=3 endleg_best_gap=4.3 "
            "endleg_best_dz=-1.5 endleg_best_pts=12 startleg_best_gap=0.5 dest_kind=QuestObjective1 dest_entry=-11713 dest_d=2",
            "filled fields");
        Require(FormatDiag(d, "", 0, -1.0f).find(" dest_kind=- ") != std::string::npos, "an empty kind prints -");
    }

    // twow-repo#575 F4-2 (upstream d5fd5877, AiPlayerbot.Path.HearthFromBotNode): the gate of a stub from the bot node.
    {
        float const run = 7.0f;
        // Live pin 3s (04.12.2026): a 97 yd hop next to a flight master, all start legs failed - never a hearthstone.
        Require(CheckBotNodeStub(true, true, 97.0f, true, 40.0f, run) == HearthGate::ShortWalk, "97 yd hop: walk");
        Require(CheckBotNodeStub(true, true, 299.0f, true, 10.0f, run) == HearthGate::ShortWalk, "299 yd hop: walk");
        // The floor: 600 s at run speed 7 = 4200 yd; at or below walks, above may hearth.
        Require(CheckBotNodeStub(true, true, 4200.0f, true, 10.0f, run) == HearthGate::ShortWalk, "4200 yd = 600 s: walk");
        Require(CheckBotNodeStub(true, true, 4300.0f, true, 10.0f, run) == HearthGate::Allow, "4300 yd, landing near the goal: hearth");
        // A faster unit walks farther within the floor; no speed falls back to the run speed default.
        Require(CheckBotNodeStub(true, true, 6000.0f, true, 10.0f, 14.0f) == HearthGate::ShortWalk, "mounted 6000 yd: walk");
        Require(CheckBotNodeStub(true, true, 4300.0f, true, 10.0f, 0.0f) == HearthGate::Allow, "speed 0 = default 7");
        // Progress: the landing node must lie nearer the goal than the bot.
        Require(CheckBotNodeStub(true, true, 5000.0f, true, 5000.0f, run) == HearthGate::NoProgress, "landing as far: no");
        Require(CheckBotNodeStub(true, true, 5000.0f, true, 8000.0f, run) == HearthGate::NoProgress, "landing farther: no");
        // The landing node must reach the goal (cost guard: no A* over a whole home part that cannot reach it).
        Require(CheckBotNodeStub(false, true, 9000.0f, true, 10.0f, run) == HearthGate::NoRoute, "landing without reach: no");
        Require(CheckBotNodeStub(false, false, 0.0f, true, 10.0f, run) == HearthGate::NoRoute, "reach first, also on a map change");
        // Map change (Eastern Kingdoms <-> Kalimdor): the fallback only runs after ships and zeppelins gave no route; the stub
        // must land on the goal's map, the distance gates do not apply.
        Require(CheckBotNodeStub(true, false, 0.0f, true, 300.0f, run) == HearthGate::Allow, "map change, landing on the goal map: hearth");
        Require(CheckBotNodeStub(true, false, 0.0f, false, 0.0f, run) == HearthGate::OtherMap, "map change, landing elsewhere: no");
        Require(CheckBotNodeStub(true, true, 9000.0f, false, 0.0f, run) == HearthGate::OtherMap, "same map, landing on another: no");

        // Why the gate has its own floor: the stub cost (unchanged, it orders the A*) falls with deaths and wraps above 10.
        Require(UpstreamHearthStubSeconds(0) == 600u, "0 deaths: 600 s");
        Require(UpstreamHearthStubSeconds(9) == 60u, "9 deaths: 60 s (420 yd at run speed)");
        Require(UpstreamHearthStubSeconds(10) == 2u, "10 deaths: 2 s (14 yd)");
        Require(UpstreamHearthStubSeconds(11) == 4294967236u, "11 deaths: uint32 wrap");
        // The gate has no death input: the 97 yd hop walks whatever the stub costs.
        for (std::uint32_t deaths : {0u, 9u, 10u, 11u})
            Require(UpstreamHearthStubSeconds(deaths) > 0u && CheckBotNodeStub(true, true, 97.0f, true, 40.0f, run) == HearthGate::ShortWalk,
                "gate independent of deaths");

        HearthTrace t;
        t.Note(HearthGate::Allow);
        t.Note(HearthGate::ShortWalk);
        t.Note(HearthGate::ShortWalk);
        t.Note(HearthGate::NoRoute);
        t.Note(HearthGate::NoProgress);
        t.Note(HearthGate::OtherMap);
        t.badEnd = 3;
        Require(FormatHearthTrace(t) == " allow=1 gate_no_route=1 gate_short_walk=2 gate_no_progress=1 gate_other_map=1 bad_end=3",
            "trace fields");

        // twow-repo#575 F4-2 follow-up: the cost fields stay out of the per-fallback line.
        t.astar = 4;
        t.astarGated = 2;
        t.us = 1234;
        Require(FormatHearthTrace(t) == " allow=1 gate_no_route=1 gate_short_walk=2 gate_no_progress=1 gate_other_map=1 bad_end=3",
            "cost not on the per-fallback line");

        // An A* run counts as gated only when the gate refused a stub during it.
        HearthTrace a;
        Require(a.Gated() == 0u, "fresh trace: nothing gated");
        std::uint32_t before = a.Gated();
        a.Note(HearthGate::Allow);
        a.NoteAStar(before);
        before = a.Gated();
        a.Note(HearthGate::ShortWalk);
        a.Note(HearthGate::OtherMap);
        a.NoteAStar(before);
        before = a.Gated();
        a.NoteAStar(before);
        Require(a.astar == 3u && a.astarGated == 1u && a.Gated() == 2u, "3 runs, 1 gated (2 stubs refused in it)");

        // The minute's cost: sums, max, taken once.
        HearthCost cost;
        HearthTrace c1, c2, c3;
        c1.astar = 2; c1.astarGated = 1; c1.us = 300;
        c2.astar = 1; c2.astarGated = 0; c2.us = 5000;
        c3.us = 0x1FFFFFFFFull;   // above uint32: the max clamps, the sum keeps it
        cost.Add(c1);
        cost.Add(c2);
        HearthCostTotals const t1 = cost.Take();
        Require(t1.astar == 3u && t1.astarGated == 1u && t1.usSum == 5300u && t1.usMax == 5000u, "sums and max");
        HearthCostTotals const t0 = cost.Take();
        Require(t0.astar == 0u && t0.astarGated == 0u && t0.usSum == 0u && t0.usMax == 0u, "taken: back to zero");
        cost.Add(c3);
        HearthCostTotals const t3 = cost.Take();
        Require(t3.usSum == 0x1FFFFFFFFull && t3.usMax == 0xFFFFFFFFu, "max clamped to uint32, sum not");

        Require(FormatHearthSummary(7, 5, t1) == " fallbacks=7 logged=5 astar=3 astar_gated=1 us_sum=5300 us_max=5000",
            "summary: the two old fields first, the cost appended");
        Require(FormatHearthSummary(0, 0, HearthCostTotals()) == " fallbacks=0 logged=0 astar=0 astar_gated=0 us_sum=0 us_max=0",
            "empty minute");

        RouteFailDetail d;
        Require(FormatHearthField(d).empty(), "switch off: no field, the line as before");
        d.hearth = 0;
        Require(FormatHearthField(d) == " hearth=0", "hearthstone not usable");
        d.hearth = 1;
        Require(FormatHearthField(d) == " hearth=1", "fallback ran without a route");
    }

    std::cout << "path_fail_policy_tests passed\n";
    return 0;
}
