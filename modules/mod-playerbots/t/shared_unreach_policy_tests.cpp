// twow-repo#703 CoA pick 1 (AiPlayerbot.Path.SharedUnreach, SharedUnreachPolicy.h): the pure rules of the shared "no way" memory.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "SharedUnreachPolicy.h"

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << std::endl;
        std::exit(1);
    }
}

using namespace ai::shared_unreach;

Params TestParams(std::uint32_t bots, std::uint32_t minutes)
{
    Params params;
    params.bots = bots;
    params.windowMs = minutes * 60000u;
    params.markMs = minutes * 60000u;
    return params;
}
}

int main()
{
    // Loader clamps: Bots 2..8 (the ring keeps 8 give-ups), Minutes 5..240.
    Require(ClampBots(-5) == 2 && ClampBots(0) == 2 && ClampBots(1) == 2 && ClampBots(3) == 3 && ClampBots(8) == 8 && ClampBots(100) == 8,
        "Bots clamped to 2..8");
    Require(ClampMinutes(-1) == 5 && ClampMinutes(4) == 5 && ClampMinutes(30) == 30 && ClampMinutes(240) == 240 && ClampMinutes(9999) == 240,
        "Minutes clamped to 5..240");
    Require(DefaultBots == 3 && DefaultMinutes == 30 && MaxBots <= KeptGiveUps, "defaults 3 bots / 30 min; the ring holds MaxBots");

    // The key is the [UnreachableTop] key: entry, map, 10 yd cell (same point -> same key).
    Key const taker = ai::unreachable_target::KeyOf(1416, 0, -8390.4f, 690.2f);
    Require(!(taker < ai::unreachable_target::KeyOf(1416, 0, -8390.4f, 690.2f)) && !(ai::unreachable_target::KeyOf(1416, 0, -8390.4f, 690.2f) < taker),
        "the same point gives the same key");
    Key const other = ai::unreachable_target::KeyOf(1417, 0, -8390.4f, 690.2f);
    Require(taker < other || other < taker, "another entry is another key");

    Params const params = TestParams(3, 30);
    std::uint32_t const t0 = 1000000;
    std::uint32_t giveUps = 0, bots = 0;

    // OB-10 probe: the same bot counts only once, however often it gives up.
    {
        Store store;
        for (std::uint32_t i = 0; i < 8; ++i)
            Require(!RecordGiveUp(store, taker, 5, 7, t0 + i * 1000, params, giveUps, bots), "one bot never marks");
        Require(giveUps == 8 && bots == 1, "eight give-ups of one bot are one bot");
        Require(!IsMarkedKey(store, taker, t0 + 9000), "not marked by a single bot");
        Require(!RecordGiveUp(store, taker, 5, 8, t0 + 10000, params, giveUps, bots) && bots == 2, "a second bot: two, still no mark");
    }

    // N distinct bots within the window mark the point for markMs; a running mark is not extended.
    {
        Store store;
        Require(!RecordGiveUp(store, taker, 5, 1, t0, params, giveUps, bots), "bot 1");
        Require(!RecordGiveUp(store, taker, 5, 2, t0 + 60000, params, giveUps, bots), "bot 2");
        Require(RecordGiveUp(store, taker, 6, 3, t0 + 120000, params, giveUps, bots) && giveUps == 3 && bots == 3, "bot 3 marks");
        Entry const& entry = store.entries.at(taker);
        Require(entry.markUntilMs == t0 + 120000 + params.markMs && entry.quest == 6, "mark ends markMs after the marking give-up");
        Require(IsMarkedKey(store, taker, t0 + 120000 + params.markMs - 1), "marked until the end");
        Require(!IsMarkedKey(store, taker, t0 + 120000 + params.markMs), "not marked at the end");
        Require(!IsMarkedKey(store, other, t0 + 130000), "another key is not marked");
        Require(!RecordGiveUp(store, taker, 5, 4, t0 + 180000, params, giveUps, bots) && bots == 4, "a fourth bot sets no new mark");
        Require(store.entries.at(taker).markUntilMs == t0 + 120000 + params.markMs, "a running mark is not extended");
        // After the mark ran out and every old give-up (the last one: bot 4) left the window, three fresh bots mark again.
        std::uint32_t const later = t0 + 180000 + params.windowMs + 1000;
        Require(!IsMarkedKey(store, taker, later), "the mark ran out");
        Require(!RecordGiveUp(store, taker, 5, 9, later, params, giveUps, bots), "the old give-ups are out of the window");
        Require(!RecordGiveUp(store, taker, 5, 10, later + 1000, params, giveUps, bots), "second fresh bot");
        Require(RecordGiveUp(store, taker, 5, 11, later + 2000, params, giveUps, bots), "third fresh bot marks again");
    }

    // Give-ups outside the window do not count.
    {
        Store store;
        RecordGiveUp(store, taker, 5, 1, t0, params, giveUps, bots);
        RecordGiveUp(store, taker, 5, 2, t0 + params.windowMs + 1, params, giveUps, bots);
        Require(!RecordGiveUp(store, taker, 5, 3, t0 + params.windowMs + 2, params, giveUps, bots) && bots == 2,
            "bot 1 left the window: two bots, no mark");
    }

    // The world timer wraps (~49 days): only differences are compared.
    {
        Store store;
        std::uint32_t const w = 0xFFFFFFFFu - 30000u;
        RecordGiveUp(store, taker, 5, 1, w, params, giveUps, bots);
        RecordGiveUp(store, taker, 5, 2, w + 20000u, params, giveUps, bots);
        Require(RecordGiveUp(store, taker, 5, 3, w + 60000u, params, giveUps, bots), "marks across the wrap");
        Require(IsMarkedKey(store, taker, w + 70000u), "marked after the wrap");
        Require(!IsMarkedKey(store, taker, w + 60000u + params.markMs), "the mark ends after the wrap");
    }

    // Bounded store: unmarked stale keys go first; a marked key is evicted only when nothing else is left, and that is reported.
    {
        Store store;
        Params small;
        small.bots = 2;
        small.windowMs = 1000;      // short window: a key untouched for 1 s is stale
        small.markMs = 3600000;     // long mark: the marked key stays marked for the whole fill
        RecordGiveUp(store, taker, 5, 1, t0, small, giveUps, bots);
        Require(RecordGiveUp(store, taker, 5, 2, t0 + 1, small, giveUps, bots), "taker marked (2 bots)");
        std::uint32_t const step = 2000;
        for (std::uint32_t i = 0; i < MaxKeys + 50; ++i)
        {
            bool evicted = false;
            RecordGiveUp(store, ai::unreachable_target::KeyOf(std::int32_t(20000 + i), 1, float(i * 20), 0.0f), 1, 1, t0 + 2 + i * step, small,
                giveUps, bots, &evicted);
            Require(!evicted, "stale unmarked keys are evicted before the marked one");
        }
        Require(store.entries.size() <= MaxKeys, "store bounded by MaxKeys");
        Require(IsMarkedKey(store, taker, t0 + 2 + (MaxKeys + 50) * step), "the marked key survived");

        Store full;
        for (std::uint32_t i = 0; i < MaxKeys; ++i)
        {
            Key const k = ai::unreachable_target::KeyOf(std::int32_t(30000 + i), 1, 0.0f, float(i * 20));
            RecordGiveUp(full, k, 1, 1, t0 + i, small, giveUps, bots);
            RecordGiveUp(full, k, 1, 2, t0 + i, small, giveUps, bots);
        }
        bool evicted = false;
        RecordGiveUp(full, taker, 5, 1, t0 + MaxKeys, small, giveUps, bots, &evicted);
        Require(evicted && full.entries.size() == MaxKeys, "all keys marked: the least recently touched marked key goes, reported");
    }

    // The published snapshot answers as the store it was built from (sorted, mark end checked per lookup).
    {
        Store store;
        Params const two = TestParams(2, 30);
        Key const keys[] = { other, taker, ai::unreachable_target::KeyOf(-55, 1, 10.0f, 10.0f), ai::unreachable_target::KeyOf(1416, 1, -8390.4f, 690.2f) };
        for (std::uint32_t i = 0; i < 4; ++i)
        {
            RecordGiveUp(store, keys[i], 1, 1, t0 + i * 1000, two, giveUps, bots);
            if (i != 2)
                RecordGiveUp(store, keys[i], 1, 2, t0 + i * 1000, two, giveUps, bots);
        }
        Snapshot const snapshot = BuildSnapshot(store, t0 + 5000);
        Require(snapshot.size() == 3, "three marked keys published");
        Require(std::is_sorted(snapshot.begin(), snapshot.end(), [](MarkedKey const& a, MarkedKey const& b) { return a.key < b.key; }),
            "snapshot in key order");
        for (std::uint32_t at : { t0 + 5000, t0 + 1000 + two.markMs - 1, t0 + 1000 + two.markMs, t0 + 4000 + two.markMs })
            for (Key const& k : keys)
                Require(SnapshotMarked(snapshot, k, at) == IsMarkedKey(store, k, at), "snapshot == store");
        Require(!SnapshotMarked(Snapshot(), taker, t0), "empty snapshot marks nothing");
        Require(LiveMarks(snapshot, t0 + 5000) == 3 && LiveMarks(snapshot, t0 + 1000 + two.markMs) == 1 && LiveMarks(snapshot, t0 + 4000 + two.markMs) == 0,
            "marked= counts only the marks that still run");
    }

    std::cout << "shared_unreach_policy_tests: OK" << std::endl;
    return 0;
}
