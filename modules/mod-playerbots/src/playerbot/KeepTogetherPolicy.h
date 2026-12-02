#pragma once

// twow-repo#627 keep-together lever (AiPlayerbot.QuestGroups.Manager.KeepTogether, default 0; OB-10 review 7b38e913 of the
// proposal OWNER-0212/VORSCHLAG-ZUSAMMENHALT-HEBEL-20261202.md abea3818). Two parts, one key (0 off, 1 all, 2 cohort B, 3 cohort A,
// anything else 0 + one error line), each acting only on a bot the manager owns and the key's cohort covers:
//   K-a hold: a member of a manager QUEST group whose own objectives of the group quest c are complete stays in the group as a
//     helper (no own trip to the taker, the follower keeps following) while another member on its map object still has c open.
//     Not for a quest with a time limit or an escort quest (QuestFeasibility.SoloSkipEscortIds). The group's own ends stay
//     (no_progress, max time, no_lead, leader_stuck); a helper's turn-in is only delayed. Lines ev=keep_helper / keep_helper_end.
//   K-b leash: the QUEST group's leader starts no attack while a living member on its map object (not dead, not a ghost) is
//     farther than kLeashYards (the kill credit range); it waits at most kLeashWaitMs per wait. Self-defence is never held.
//     After kLeashOffAfter consecutive full waits on the same member the leash is off for that member until it is back within
//     range (keep_leash_off_n).
// The counters are summed by the bots (atomics, any map thread) and taken by the manager once per pass into its minute2 line.
// Header-only, no game headers: the unit tests use it as is.

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace ai::keep_together
{
constexpr float kLeashYards = 74.0f;
constexpr std::uint32_t kLeashWaitMs = 20000;
constexpr std::uint8_t kLeashOffAfter = 3;
constexpr std::size_t kLeashSlots = 4;   // QuestGroups.MaxSize is at most 5: at most 4 other members

inline bool ModeValid(std::int32_t mode)
{
    return mode >= 0 && mode <= 3;
}

// K-a: hold the helper. complete = the bot's own objectives of c are complete (not turned in yet); excluded = c has a time limit
// or is a listed escort; othersOpen = another member on the bot's map object has c in its log and not complete.
inline bool Hold(bool keepOn, bool complete, bool excluded, bool othersOpen)
{
    return keepOn && complete && !excluded && othersOpen;
}

// Why a hold ended (keep_helper_end reason=): none_open, or the group / GROUP mode ended first (group_end).
enum class HoldEnd : std::uint8_t
{
    NoneOpen = 0,   // no other member on the map object has c open any more (all done, or the open ones left the map / group)
    GroupEnd,
    Count,
};
constexpr std::size_t kHoldEnds = std::size_t(HoldEnd::Count);

inline char const* HoldEndName(HoldEnd e)
{
    switch (e)
    {
        case HoldEnd::NoneOpen: return "none_open";
        case HoldEnd::GroupEnd: return "group_end";
        default: return "unknown";
    }
}

// ---- K-b leash ------------------------------------------------------------------------------------------------------------
struct LeashSlot
{
    std::uint32_t low = 0;   // member guid low (0 = free)
    std::uint8_t waits = 0;  // consecutive full waits on this member
    bool off = false;        // leash off for this member until it is back in range
};

struct LeashState
{
    LeashSlot slot[kLeashSlots];
    std::uint32_t waitLow = 0;      // the member of the running wait (0 = none)
    std::uint32_t waitStartMs = 0;
};

// One other member as the leader sees it: on the leader's map object, alive and not a ghost (others are not passed in).
struct LeashMember
{
    std::uint32_t low = 0;
    bool away = false;  // farther than kLeashYards
};

struct LeashStep
{
    bool wait = false;          // hold this attack start
    bool waitStarted = false;   // a new wait began (keep_wait_n)
    std::uint32_t waitedMs = 0; // a wait ended in this step: its length (keep_wait_ms)
    bool leashOff = false;      // a member's leash went off in this step (keep_leash_off_n)
};

inline bool ClockAfter(std::uint32_t nowMs, std::uint32_t sinceMs)
{
    return std::int32_t(nowMs - sinceMs) >= 0;
}

inline LeashSlot* FindSlot(LeashState& s, std::uint32_t low)
{
    for (auto& e : s.slot)
        if (e.low == low)
            return &e;
    return nullptr;
}

// The slots follow the members passed in: a member no longer passed (left, dead, other map) frees its slot; a new member takes
// a free slot (fresh: 0 waits, leash on).
inline void SyncSlots(LeashState& s, LeashMember const* members, std::size_t n)
{
    for (auto& e : s.slot)
    {
        bool present = false;
        for (std::size_t i = 0; i < n; ++i)
            present = present || (members[i].low == e.low && e.low != 0);
        if (!present)
            e = LeashSlot();
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        if (!members[i].low || FindSlot(s, members[i].low))
            continue;
        if (LeashSlot* const free = FindSlot(s, 0))
            free->low = members[i].low;
    }
}

// One attack start of the leader. selfDefence = the leader is in combat, or the target attacks the leader / its group: never
// held, a running wait ends. Otherwise: a member back in range resets its waits and switches its leash on again; the first far
// member whose leash is on is waited for, at most kLeashWaitMs; a full wait counts one consecutive wait on that member, the
// kLeashOffAfter-th switches its leash off. A wait also ends when its member is back in range or no longer passed in.
inline LeashStep Step(LeashState& s, LeashMember const* members, std::size_t n, bool selfDefence, std::uint32_t nowMs)
{
    LeashStep r;
    SyncSlots(s, members, n);
    for (std::size_t i = 0; i < n; ++i)
        if (!members[i].away)
            if (LeashSlot* const e = FindSlot(s, members[i].low))
            {
                e->waits = 0;
                e->off = false;
            }
    std::uint32_t target = 0;
    if (!selfDefence)
        for (std::size_t i = 0; i < n && !target; ++i)
            if (members[i].away)
                if (LeashSlot* const e = FindSlot(s, members[i].low))
                    if (!e->off)
                        target = members[i].low;
    if (s.waitLow && s.waitLow != target)
    {
        r.waitedMs = nowMs - s.waitStartMs;   // the member came back, left, or self-defence: the wait ends early
        s.waitLow = 0;
    }
    if (!target)
        return r;
    if (s.waitLow != target)
    {
        s.waitLow = target;
        s.waitStartMs = nowMs;
        r.wait = true;
        r.waitStarted = true;
        return r;
    }
    if (!ClockAfter(nowMs, s.waitStartMs + kLeashWaitMs))
    {
        r.wait = true;
        return r;
    }
    // A full wait on the same member: count it, the attack goes ahead.
    r.waitedMs = nowMs - s.waitStartMs;
    s.waitLow = 0;
    LeashSlot* const e = FindSlot(s, target);
    if (e && ++e->waits >= kLeashOffAfter)
    {
        e->off = true;
        r.leashOff = true;
    }
    return r;
}

// ---- counters (bots add, the manager harvests) ----------------------------------------------------------------------------
struct Counts
{
    std::uint64_t holds = 0;                      // keep_hold: helper holds started
    std::uint64_t holdEnd[kHoldEnds] = {};        // keep_hold_end_<reason>
    std::uint64_t holdSkip = 0;                   // keep_hold_skip: complete, keep on, but a timed / escort quest
    std::uint64_t waits = 0;                      // keep_wait_n
    std::uint64_t waitMs = 0;                     // keep_wait_ms
    std::uint64_t leashOff = 0;                   // keep_leash_off_n
};

namespace detail
{
inline std::atomic<std::uint64_t> gHolds{0};
inline std::atomic<std::uint64_t> gHoldEnd[kHoldEnds] = {};
inline std::atomic<std::uint64_t> gHoldSkip{0};
inline std::atomic<std::uint64_t> gWaits{0};
inline std::atomic<std::uint64_t> gWaitMs{0};
inline std::atomic<std::uint64_t> gLeashOff{0};
}

inline void NoteHold() { detail::gHolds.fetch_add(1, std::memory_order_relaxed); }
inline void NoteHoldEnd(HoldEnd e)
{
    if (std::size_t(e) < kHoldEnds)
        detail::gHoldEnd[std::size_t(e)].fetch_add(1, std::memory_order_relaxed);
}
inline void NoteHoldSkip() { detail::gHoldSkip.fetch_add(1, std::memory_order_relaxed); }
inline void NoteLeash(LeashStep const& r)
{
    if (r.waitStarted)
        detail::gWaits.fetch_add(1, std::memory_order_relaxed);
    if (r.waitedMs)
        detail::gWaitMs.fetch_add(r.waitedMs, std::memory_order_relaxed);
    if (r.leashOff)
        detail::gLeashOff.fetch_add(1, std::memory_order_relaxed);
}

// Manager side: the counts since the last harvest (each atomic taken and zeroed).
inline Counts Harvest()
{
    Counts c;
    c.holds = detail::gHolds.exchange(0, std::memory_order_relaxed);
    for (std::size_t i = 0; i < kHoldEnds; ++i)
        c.holdEnd[i] = detail::gHoldEnd[i].exchange(0, std::memory_order_relaxed);
    c.holdSkip = detail::gHoldSkip.exchange(0, std::memory_order_relaxed);
    c.waits = detail::gWaits.exchange(0, std::memory_order_relaxed);
    c.waitMs = detail::gWaitMs.exchange(0, std::memory_order_relaxed);
    c.leashOff = detail::gLeashOff.exchange(0, std::memory_order_relaxed);
    return c;
}
}
