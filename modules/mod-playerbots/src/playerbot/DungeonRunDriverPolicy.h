#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// twow-repo#751 WS10-DUNGEON-WIRE-01, part B (OB-15, design v1 OK OB-10 05.12.2026): the run driver for a pure bot DUNGEON
// group that part A (CLI-GRP, T34) formed. Pure decisions only - the game side gathers the facts and acts on the verdicts.
// Switch AiPlayerbot.DungeonRun.Enable (default 0). Header-only, unit-tested in t/dungeon_run_driver_policy_tests.cpp.
namespace ai::dungeon_driver
{
// Limits (design v1, sections 1 and 3).
constexpr uint32_t PendingSeconds = 120;     // StartRun may answer Pending (strategies installing) this long, then start_timeout
constexpr uint32_t GatherSeconds = 900;      // ready -> all 5 in one instance of the dungeon
constexpr uint32_t RunSeconds = 5400;        // overall run time
constexpr uint32_t WipeDeadSeconds = 120;    // more than WipeDeadMin dead for this long = wipe
constexpr uint32_t WipeDeadMin = 4;          // "more than 3 dead"
constexpr uint32_t ExitSeconds = 120;        // out of the instance; then forced_exit (homebind) once
constexpr uint32_t ForcedExitSeconds = 120;  // after the forced teleport; then exit_incomplete (no reset)
constexpr uint32_t DisbandAckSeconds = 180; // RunEnd posted -> A's Disbanded ack; else disband_timeout, no reset
// twow-repo#751 part A (T34, OB-10 06.12.2026): A posts Disbanded only once every member left the core group; its worst case
// on the normal path is ~160 s (one status, the end, one leave per pass, a silent member's 40 s leave confirmation). 180 s
// covers it, so a normal run keeps its reset (was 120 s: disband_timeout, no reset, the next run in the cleared instance).
constexpr uint32_t MaxReportAgeSeconds = 10; // v1.1 A3: an older member report counts as unknown
constexpr uint32_t GroupSize = 5;
// The A <-> B messages (ReadyMailbox, StartedMailbox, RunEndMailbox, DisbandedMailbox) live in DungeonRunBridge.h next to
// EndedMailbox.

enum class Phase : uint8_t { Gather, Starting, Running, Exiting, Done };

inline char const* PhaseName(Phase phase)
{
    switch (phase)
    {
        case Phase::Gather: return "gather";
        case Phase::Starting: return "start";
        case Phase::Running: return "running";
        case Phase::Exiting: return "exit";
        default: return "done";
    }
}

// One member as the game side sees it this pass. v1.1 A3 (OB-10): alive, map, instance, teleporting, level and BG come
// from the member's own report written on its map thread (reportedAt, seconds); the world thread never reads them from the
// Player. reportedAt = 0 or older than MaxReportAgeSeconds = unknown: wait or time out, never start.
struct Member
{
    uint32_t reportedAt = 0;
    bool online = false;
    bool alive = false;
    bool parked = false;
    bool inBattleground = false;
    bool realPlayer = false;       // a real player, or a bot with a real-player master
    bool levelFits = false;
    bool lockoutSplit = false;     // a PERM bind on the dungeon map for another copy (LockoutGuard)
    bool teleporting = false;
    bool onDungeonMap = false;
    uint32_t instanceId = 0;
};

struct GroupFacts
{
    bool exists = false;
    uint32_t serial = 0;
    uint32_t leaderLow = 0;
    std::vector<Member> members;
};

enum class Verdict : uint8_t { Go, Wait, Abort };

struct Decision
{
    Verdict verdict = Verdict::Wait;
    char const* reason = "";
};

inline bool Fresh(Member const& m, uint32_t now)
{
    return m.reportedAt && now >= m.reportedAt && now - m.reportedAt <= MaxReportAgeSeconds;
}

// Hard conditions, true at gather and at start (design v1 section 2). Wait = the instance is not complete yet, or a
// report is missing or stale. "All in one instance" only with all 5 reports fresh and the same instance id.
inline Decision StartCheck(GroupFacts const& facts, uint32_t expectedSerial, uint32_t expectedLeader, uint32_t now)
{
    if (!facts.exists)
        return { Verdict::Abort, "group_gone" };
    if (facts.serial != expectedSerial)
        return { Verdict::Abort, "serial_changed" };
    if (facts.leaderLow != expectedLeader)
        return { Verdict::Abort, "leader_changed" };
    if (facts.members.size() != GroupSize)
        return { Verdict::Abort, "size" };
    for (Member const& m : facts.members)
    {
        if (!m.online)
            return { Verdict::Abort, "offline" };
        if (m.realPlayer)
            return { Verdict::Abort, "real_player" };
        if (m.parked)
            return { Verdict::Abort, "parked" };
    }
    for (Member const& m : facts.members)
        if (!Fresh(m, now))
            return { Verdict::Wait, "report_unknown" };
    for (Member const& m : facts.members)
    {
        if (!m.alive)
            return { Verdict::Abort, "dead" };
        if (m.inBattleground)
            return { Verdict::Abort, "battleground" };
        if (!m.levelFits)
            return { Verdict::Abort, "level" };
        if (m.lockoutSplit)
            return { Verdict::Abort, "lockout" };
    }
    uint32_t instance = 0;
    for (Member const& m : facts.members)
    {
        if (m.teleporting || !m.onDungeonMap || !m.instanceId)
            return { Verdict::Wait, "gathering" };
        if (instance && m.instanceId != instance)
            return { Verdict::Abort, "instance_split" };
        instance = m.instanceId;
    }
    return { Verdict::Go, "" };
}

// While running: the group must stay the same and online; dead members are allowed (the wipe rule decides).
inline Decision RunningCheck(GroupFacts const& facts, uint32_t expectedSerial, uint32_t expectedLeader)
{
    if (!facts.exists)
        return { Verdict::Abort, "group_gone" };
    if (facts.serial != expectedSerial)
        return { Verdict::Abort, "serial_changed" };
    if (facts.leaderLow != expectedLeader)
        return { Verdict::Abort, "leader_changed" };
    if (facts.members.size() != GroupSize)
        return { Verdict::Abort, "size" };
    for (Member const& m : facts.members)
    {
        if (!m.online)
            return { Verdict::Abort, "offline" };
        if (m.realPlayer)
            return { Verdict::Abort, "real_player" };
    }
    return { Verdict::Go, "" };
}

// Dead = online with a fresh report that says dead (an unknown member is not counted dead).
inline uint32_t DeadCount(GroupFacts const& facts, uint32_t now)
{
    uint32_t dead = 0;
    for (Member const& m : facts.members)
        if (m.online && Fresh(m, now) && !m.alive)
            ++dead;
    return dead;
}

// Wipe: everyone dead at once, or more than 3 dead for WipeDeadSeconds. deadSince = 0 means "not above the threshold".
// Returns the new deadSince for the caller to keep.
inline uint32_t TrackDead(uint32_t dead, uint32_t deadSince, uint32_t now)
{
    if (dead < WipeDeadMin)
        return 0;
    return deadSince ? deadSince : now;
}

inline bool Wiped(uint32_t dead, uint32_t size, uint32_t deadSince, uint32_t now)
{
    if (size && dead >= size)
        return true;
    return deadSince && dead >= WipeDeadMin && now >= deadSince + WipeDeadSeconds;
}

inline bool Elapsed(uint32_t since, uint32_t seconds, uint32_t now)
{
    return now >= since + seconds;
}

// twow-repo#751 follow-up (OB-10 condition 2, no overlap): in Starting B writes movement (StartRun) only once part A's hold
// for this group id and serial is visible. Not visible within HoldWaitSeconds of entering Starting = hold_timeout; no hook =
// no_hold_hook. Both end the run via exit (fail-closed).
constexpr uint32_t HoldWaitSeconds = 30;

enum class HoldStep : uint8_t { Go, Wait, Timeout, NoHook };

inline HoldStep NextHoldStep(bool hookRegistered, bool holdVisible, uint32_t startingSince, uint32_t now)
{
    if (!hookRegistered)
        return HoldStep::NoHook;
    if (holdVisible)
        return HoldStep::Go;
    return Elapsed(startingSince, HoldWaitSeconds, now) ? HoldStep::Timeout : HoldStep::Wait;
}

// Exit (design v1 section 3 + OB-10 v1-a/v1-b): StopRun first; dead members are revived before they leave; reset only
// once every member is confirmed outside; after ExitSeconds a forced homebind teleport (forced_exit); after
// ForcedExitSeconds more the driver gives up without a reset (exit_incomplete).
// v1.1 A1 handshake (OB-10): B posts RunEnd only once every member is confirmed outside (fresh reports); A disbands and
// answers Disbanded; only then B resets. No ack within DisbandAckSeconds = disband_timeout, no reset.
// "Inside" is the conservative reading: a member with a missing or stale report counts as inside.
// #751 follow-up r1 (OB-10): an exit before A's hold was seen (gather aborts, started_post_failed, hold_timeout,
// no_hold_hook) is a hand-back: Stop, Release (RunEnd: A takes the group back and moves it itself), HandedBack = done.
// B then never revives, teleports or resets - it wrote no movement for this group and writes none now.
enum class ExitStep : uint8_t { Stop, Revive, Leave, Wait, Forced, Incomplete, Release, AwaitDisband, Reset, DisbandTimeout, HandedBack };

inline char const* ExitStepName(ExitStep step)
{
    switch (step)
    {
        case ExitStep::Stop: return "stop";
        case ExitStep::Revive: return "revive";
        case ExitStep::Leave: return "leave";
        case ExitStep::Wait: return "wait";
        case ExitStep::Forced: return "forced_exit";
        case ExitStep::Incomplete: return "exit_incomplete";
        case ExitStep::Release: return "release";
        case ExitStep::AwaitDisband: return "await_disband";
        case ExitStep::Reset: return "reset";
        case ExitStep::HandedBack: return "handed_back";
        default: return "disband_timeout";
    }
}

struct ExitState
{
    bool stopped = false;
    bool leaveIssued = false;
    bool forced = false;
    bool released = false;   // RunEnd posted to A
    bool disbanded = false;  // A's Disbanded ack received
    bool handBack = false;   // r1: exit before A's hold was seen - no movement writes, no reset
    uint32_t since = 0;      // exit started
    uint32_t forcedAt = 0;
    uint32_t releasedAt = 0;
};

inline ExitStep NextExitStep(ExitState const& state, uint32_t deadInside, bool anyInside, uint32_t now)
{
    if (state.handBack)
    {
        if (!state.stopped)
            return ExitStep::Stop;
        if (!state.released)
            return ExitStep::Release;
        return ExitStep::HandedBack;
    }
    if (!state.stopped)
        return ExitStep::Stop;
    if (anyInside)
    {
        if (state.forced)
            return Elapsed(state.forcedAt, ForcedExitSeconds, now) ? ExitStep::Incomplete : ExitStep::Wait;
        if (Elapsed(state.since, ExitSeconds, now))
            return ExitStep::Forced;
        if (deadInside)
            return ExitStep::Revive;
        return state.leaveIssued ? ExitStep::Wait : ExitStep::Leave;
    }
    if (!state.released)
        return ExitStep::Release;
    if (!state.disbanded)
        return Elapsed(state.releasedAt, DisbandAckSeconds, now) ? ExitStep::DisbandTimeout : ExitStep::AwaitDisband;
    return ExitStep::Reset;
}

// Inside = on the dungeon map, teleporting, or unknown (no fresh report).
inline bool Inside(Member const& m, uint32_t now)
{
    return !m.online ? false : (!Fresh(m, now) || m.teleporting || m.onDungeonMap);
}
}
