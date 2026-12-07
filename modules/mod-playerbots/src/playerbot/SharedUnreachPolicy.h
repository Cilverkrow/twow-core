#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

#include "UnreachableTargetPolicy.h"

// twow-repo#703 CoA pick 1 (AiPlayerbot.Path.SharedUnreach, default 0; OB-10 COA-PICKS-OB10-20261207.md f9c25d06, OB-00 07.12.2026):
// a shared "no way" memory. Every roster bot pays its own 300 s stall at a quest taker it cannot reach, and the next bot walks into the
// same wall. Here a taker point (unreachable_target::Key: entry, map, 10 yd cell - the key of [UnreachableTarget] / [UnreachableTop])
// that Params::bots distinct bots gave up on within Params::windowMs is marked for Params::markMs; the travel choice of the bots the
// switch applies to skips the marked point. Pure (std only): the unit test and the source contract pin it without game headers. The
// process-wide store, its mutex and the published snapshot live in TravelMgr.cpp; nothing here locks.
namespace ai::shared_unreach
{
using Key = ai::unreachable_target::Key;

constexpr std::size_t MaxKeys = 1024;      // bounded: when full, stale unmarked keys go first, then the least recently touched
constexpr std::size_t KeptGiveUps = 8;     // recent give-ups kept per key (a ring); Bots is clamped to 2..8 so the ring can hold them
constexpr std::uint32_t MinBots = 2;
constexpr std::uint32_t MaxBots = 8;
constexpr std::uint32_t DefaultBots = 3;
constexpr std::uint32_t MinMinutes = 5;
constexpr std::uint32_t MaxMinutes = 240;
constexpr std::uint32_t DefaultMinutes = 30;

inline std::uint32_t ClampBots(int value)
{
    return std::uint32_t(std::min<int>(int(MaxBots), std::max<int>(int(MinBots), value)));
}

inline std::uint32_t ClampMinutes(int value)
{
    return std::uint32_t(std::min<int>(int(MaxMinutes), std::max<int>(int(MinMinutes), value)));
}

struct Params
{
    std::uint32_t bots = DefaultBots;
    std::uint32_t windowMs = DefaultMinutes * 60000u;
    std::uint32_t markMs = DefaultMinutes * 60000u;
};

struct GiveUp
{
    std::uint32_t bot = 0;
    std::uint32_t atMs = 0;
};

struct Entry
{
    GiveUp recent[KeptGiveUps] = {};
    std::uint32_t filled = 0;       // slots in use, at most KeptGiveUps
    std::uint32_t next = 0;         // ring write index
    std::uint32_t markUntilMs = 0;  // 0 = no mark
    std::uint32_t lastTouchMs = 0;
    std::uint32_t quest = 0;        // the quest of the last give-up (log only; the key has no quest)
};

struct Store
{
    std::map<Key, Entry> entries;
};

// The world timer wraps after ~49 days: only differences are compared. A mark end is compared signed, so it holds for spans below
// ~24.8 days; mangosd restarts long before (AutoRestart.MaxServerUptime, dist default 3 days) and Minutes is at most 240.
inline bool Within(std::uint32_t nowMs, std::uint32_t atMs, std::uint32_t spanMs)
{
    return std::uint32_t(nowMs - atMs) <= spanMs;
}

inline bool IsMarked(Entry const& entry, std::uint32_t nowMs)
{
    return entry.markUntilMs != 0 && std::int32_t(entry.markUntilMs - nowMs) > 0;
}

// The give-ups inside the window and how many distinct bots they came from.
inline void CountWindow(Entry const& entry, std::uint32_t nowMs, std::uint32_t windowMs, std::uint32_t& giveUps, std::uint32_t& bots)
{
    giveUps = 0;
    bots = 0;
    std::uint32_t seen[KeptGiveUps] = {};
    for (std::uint32_t i = 0; i < entry.filled; ++i)
    {
        GiveUp const& giveUp = entry.recent[i];
        if (!Within(nowMs, giveUp.atMs, windowMs))
            continue;
        ++giveUps;
        bool known = false;
        for (std::uint32_t j = 0; j < bots; ++j)
            known = known || seen[j] == giveUp.bot;
        if (!known)
            seen[bots++] = giveUp.bot;
    }
}

// Room for one new key: unmarked keys untouched for a whole window go first, then the least recently touched key. evictedMark (may
// be null) is set when that key still had a mark (the snapshot must be published again).
inline void MakeRoom(Store& store, std::uint32_t nowMs, Params const& params, bool* evictedMark = nullptr)
{
    if (store.entries.size() < MaxKeys)
        return;
    for (auto it = store.entries.begin(); it != store.entries.end();)
        it = !IsMarked(it->second, nowMs) && !Within(nowMs, it->second.lastTouchMs, params.windowMs) ? store.entries.erase(it) : std::next(it);
    if (store.entries.size() < MaxKeys)
        return;
    auto oldest = store.entries.begin();
    for (auto it = store.entries.begin(); it != store.entries.end(); ++it)
        if (std::uint32_t(nowMs - it->second.lastTouchMs) > std::uint32_t(nowMs - oldest->second.lastTouchMs))
            oldest = it;
    if (evictedMark && IsMarked(oldest->second, nowMs))
        *evictedMark = true;
    store.entries.erase(oldest);
}

// One give-up of bot at key. True when it sets a new mark; a running mark is not extended (the point comes back after markMs at the
// latest). giveUpsOut / botsOut get the window counts after the give-up (for the mark line). evictedMark: see MakeRoom.
inline bool RecordGiveUp(Store& store, Key const& key, std::uint32_t quest, std::uint32_t bot, std::uint32_t nowMs, Params const& params,
    std::uint32_t& giveUpsOut, std::uint32_t& botsOut, bool* evictedMark = nullptr)
{
    if (store.entries.find(key) == store.entries.end())
        MakeRoom(store, nowMs, params, evictedMark);
    Entry& entry = store.entries[key];
    entry.recent[entry.next] = GiveUp{ bot, nowMs };
    entry.next = (entry.next + 1) % KeptGiveUps;
    if (entry.filled < KeptGiveUps)
        ++entry.filled;
    entry.lastTouchMs = nowMs;
    entry.quest = quest;
    CountWindow(entry, nowMs, params.windowMs, giveUpsOut, botsOut);
    if (IsMarked(entry, nowMs) || botsOut < params.bots)
        return false;
    entry.markUntilMs = nowMs + params.markMs;
    if (!entry.markUntilMs)
        entry.markUntilMs = 1;
    return true;
}

inline bool IsMarkedKey(Store const& store, Key const& key, std::uint32_t nowMs)
{
    auto const it = store.entries.find(key);
    return it != store.entries.end() && IsMarked(it->second, nowMs);
}

// The marked keys as one immutable list in key order. The writer builds it under the store lock whenever the marked set changed (a
// new mark, an evicted mark) and publishes it; readers search it without any lock. A mark that runs out stays in the list until the
// next publish, so the lookup checks the mark end itself: same answers as IsMarkedKey on the store the list was built from.
struct MarkedKey
{
    Key key;
    std::uint32_t untilMs = 0;
};
using Snapshot = std::vector<MarkedKey>;

inline Snapshot BuildSnapshot(Store const& store, std::uint32_t nowMs)
{
    Snapshot snapshot;
    for (auto const& item : store.entries)
        if (IsMarked(item.second, nowMs))
            snapshot.push_back(MarkedKey{ item.first, item.second.markUntilMs });
    return snapshot;
}

inline bool SnapshotMarked(Snapshot const& snapshot, Key const& key, std::uint32_t nowMs)
{
    auto const it = std::lower_bound(snapshot.begin(), snapshot.end(), key,
        [](MarkedKey const& item, Key const& k) { return item.key < k; });
    return it != snapshot.end() && !(key < it->key) && std::int32_t(it->untilMs - nowMs) > 0;
}

// The marks of a snapshot that still run at nowMs (the [SharedUnreachMin] marked= field; expired entries wait for the next publish).
inline std::uint32_t LiveMarks(Snapshot const& snapshot, std::uint32_t nowMs)
{
    std::uint32_t live = 0;
    for (MarkedKey const& item : snapshot)
        if (std::int32_t(item.untilMs - nowMs) > 0)
            ++live;
    return live;
}
}
