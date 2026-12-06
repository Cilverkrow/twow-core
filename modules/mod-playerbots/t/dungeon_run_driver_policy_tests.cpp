#include "DungeonRunBridge.h"
#include "DungeonRunDriverPolicy.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

// twow-repo#751 part B (design v1 + v1.1, OB-10 05.12.2026): start verdicts with fresh/stale member reports, wipe rule,
// exit order with the disband handshake, and the bounded A <-> B boxes.

namespace
{
using namespace ai::dungeon_driver;

void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

Member Good(uint32_t now)
{
    Member m;
    m.reportedAt = now;
    m.online = true;
    m.alive = true;
    m.levelFits = true;
    m.onDungeonMap = true;
    m.instanceId = 77;
    return m;
}

GroupFacts Five(uint32_t now)
{
    GroupFacts f;
    f.exists = true;
    f.serial = 3;
    f.leaderLow = 10;
    for (int i = 0; i < 5; ++i)
        f.members.push_back(Good(now));
    return f;
}

bool Is(Decision d, Verdict v, char const* reason)
{
    return d.verdict == v && std::strcmp(d.reason, reason) == 0;
}
}

int main()
{
    uint32_t const now = 100000;

    // Start: all fresh, alive, same instance -> go.
    Require(Is(StartCheck(Five(now), 3, 10, now), Verdict::Go, ""), "go");

    // Identity: group gone, serial or leader changed, size.
    GroupFacts f = Five(now);
    f.exists = false;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "group_gone"), "group gone");
    Require(Is(StartCheck(Five(now), 4, 10, now), Verdict::Abort, "serial_changed"), "serial");
    Require(Is(StartCheck(Five(now), 3, 11, now), Verdict::Abort, "leader_changed"), "leader");
    f = Five(now);
    f.members.pop_back();
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "size"), "size");

    // World-thread facts abort before reports: offline, real player, parked.
    f = Five(now);
    f.members[1].online = false;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "offline"), "offline");
    f = Five(now);
    f.members[2].realPlayer = true;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "real_player"), "real player");
    f = Five(now);
    f.members[3].parked = true;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "parked"), "parked");

    // v1.1 A3: a missing or stale report is unknown -> wait, never go and never a report-based abort.
    f = Five(now);
    f.members[0].reportedAt = 0;
    f.members[1].alive = false;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Wait, "report_unknown"), "missing report waits");
    f = Five(now);
    f.members[4].reportedAt = now - MaxReportAgeSeconds - 1;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Wait, "report_unknown"), "stale report waits");
    f = Five(now);
    f.members[4].reportedAt = now - MaxReportAgeSeconds;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Go, ""), "report at the age limit is fresh");

    // Report-based aborts.
    f = Five(now);
    f.members[0].alive = false;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "dead"), "dead");
    f = Five(now);
    f.members[0].inBattleground = true;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "battleground"), "bg");
    f = Five(now);
    f.members[0].levelFits = false;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "level"), "level");
    f = Five(now);
    f.members[0].lockoutSplit = true;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "lockout"), "lockout");

    // Gathering: not on the map yet or teleporting -> wait; two copies -> abort.
    f = Five(now);
    f.members[2].onDungeonMap = false;
    f.members[2].instanceId = 0;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Wait, "gathering"), "off map waits");
    f = Five(now);
    f.members[2].teleporting = true;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Wait, "gathering"), "teleporting waits");
    f = Five(now);
    f.members[2].instanceId = 78;
    Require(Is(StartCheck(f, 3, 10, now), Verdict::Abort, "instance_split"), "instance split");

    // Running: dead members allowed, identity still checked.
    f = Five(now);
    f.members[0].alive = false;
    Require(Is(RunningCheck(f, 3, 10), Verdict::Go, ""), "running with a dead member");
    Require(Is(RunningCheck(Five(now), 3, 11), Verdict::Abort, "leader_changed"), "running leader change");

    // Wipe: all dead at once; more than 3 dead for 120 s; unknown members are not counted dead.
    f = Five(now);
    for (Member& m : f.members)
        m.alive = false;
    Require(DeadCount(f, now) == 5 && Wiped(5, 5, TrackDead(5, 0, now), now), "all dead = wipe");
    f.members[0].reportedAt = 0;
    Require(DeadCount(f, now) == 4, "unknown is not dead");
    uint32_t since = TrackDead(4, 0, now);
    Require(since == now && !Wiped(4, 5, since, now + WipeDeadSeconds - 1), "4 dead, inside 120 s");
    Require(Wiped(4, 5, since, now + WipeDeadSeconds), "4 dead for 120 s = wipe");
    Require(TrackDead(3, since, now) == 0 && !Wiped(3, 5, 0, now + 1000), "3 dead never wipes");

    // Exit order: stop -> revive -> leave -> wait -> release -> await disband -> reset.
    ExitState s;
    s.since = now;
    Require(NextExitStep(s, 1, true, now) == ExitStep::Stop, "stop first");
    s.stopped = true;
    Require(NextExitStep(s, 1, true, now) == ExitStep::Revive, "revive before leaving");
    Require(NextExitStep(s, 0, true, now) == ExitStep::Leave, "leave");
    s.leaveIssued = true;
    Require(NextExitStep(s, 0, true, now + 5) == ExitStep::Wait, "wait while leaving");
    Require(NextExitStep(s, 0, true, now + ExitSeconds) == ExitStep::Forced, "forced exit after 120 s");
    s.forced = true;
    s.forcedAt = now + ExitSeconds;
    Require(NextExitStep(s, 0, true, now + ExitSeconds + 1) == ExitStep::Wait, "wait after forced");
    Require(NextExitStep(s, 0, true, now + ExitSeconds + ForcedExitSeconds) == ExitStep::Incomplete, "exit incomplete");
    Require(NextExitStep(s, 0, false, now + 10) == ExitStep::Release, "release once all out");
    s.released = true;
    s.releasedAt = now + 10;
    Require(NextExitStep(s, 0, false, now + 11) == ExitStep::AwaitDisband, "no reset before the ack");
    Require(NextExitStep(s, 0, false, now + 10 + DisbandAckSeconds) == ExitStep::DisbandTimeout, "disband timeout");
    // twow-repo#751 part A (T34, OB-10): the ack window covers A's ~160 s worst case; an ack at 160 s still finds the run.
    Require(DisbandAckSeconds == 180 && DisbandAckSeconds > 160, "disband ack window above A's 160 s worst case");
    Require(NextExitStep(s, 0, false, now + 10 + 160) == ExitStep::AwaitDisband, "no disband timeout at 160 s");
    s.disbanded = true;
    Require(NextExitStep(s, 0, false, now + 12) == ExitStep::Reset, "reset after the ack");

    // Inside: unknown or teleporting counts as inside; offline does not.
    Member m = Good(now);
    Require(Inside(m, now), "on map = inside");
    m.onDungeonMap = false;
    Require(!Inside(m, now), "outside");
    m.teleporting = true;
    Require(Inside(m, now), "teleporting = inside");
    m.teleporting = false;
    m.reportedAt = 0;
    Require(Inside(m, now), "unknown = inside");
    m.online = false;
    Require(!Inside(m, now), "offline is not inside");

    // Boxes: bounded, drain empties.
    ai::dungeon_run::BoundedBox<ai::dungeon_run::Ready> box;
    for (std::size_t i = 0; i < ai::dungeon_run::MaxQueued; ++i)
        Require(box.Post({ uint32_t(i + 1), 1, 1, 90, 0, 0 }), "post");
    Require(!box.Post({ 999, 1, 1, 90, 0, 0 }), "full box drops");
    Require(box.Drain().size() == ai::dungeon_run::MaxQueued && box.Drain().empty(), "drain");

    // Report store: only tracked groups, due every ReportEverySeconds.
    ai::dungeon_run::ReportStore store;
    Require(!store.Tracked(5), "untracked");
    store.Track(5, 90);
    Require(store.Tracked(5) == 90, "tracked with its map");
    Require(store.Due(1, now), "first report due");
    ai::dungeon_run::MemberReport r;
    r.reportedAt = now;
    store.Write(1, r);
    Require(!store.Due(1, now + ai::dungeon_run::ReportEverySeconds - 1) && store.Due(1, now + ai::dungeon_run::ReportEverySeconds),
        "report cadence");
    store.Track(5, 0);
    Require(!store.Tracked(5), "untracked again");

    // #751 follow-up (OB-10 condition 2): the hold wait before StartRun.
    Require(NextHoldStep(false, true, now, now) == HoldStep::NoHook, "no hook = fail-closed even if a hold were visible");
    Require(NextHoldStep(true, true, now, now + HoldWaitSeconds + 5) == HoldStep::Go, "visible hold goes");
    Require(NextHoldStep(true, false, now, now + HoldWaitSeconds - 1) == HoldStep::Wait, "waits below 30 s");
    Require(NextHoldStep(true, false, now, now + HoldWaitSeconds) == HoldStep::Timeout, "hold_timeout at 30 s");
    Require(HoldWaitSeconds == 30 && HoldWaitSeconds < PendingSeconds, "hold wait inside the pending window");

    // r1 (OB-10): exit before the hold = hand-back. Stop, Release, HandedBack - never Revive/Leave/Forced/Reset, even with
    // dead members inside and the exit and forced windows long over.
    {
        ExitState s;
        s.handBack = true;
        s.since = now;
        uint32_t const late = now + ExitSeconds + ForcedExitSeconds + DisbandAckSeconds + 10;
        Require(NextExitStep(s, 3, true, late) == ExitStep::Stop, "hand-back: stop first");
        s.stopped = true;
        Require(NextExitStep(s, 3, true, late) == ExitStep::Release, "hand-back: release with members inside, no revive/leave/forced");
        s.released = true;
        s.releasedAt = now;
        Require(NextExitStep(s, 3, true, late) == ExitStep::HandedBack, "hand-back: done without ack or reset");
        Require(std::strcmp(ExitStepName(ExitStep::HandedBack), "handed_back") == 0, "handed_back name");
        s.handBack = false;
        s.released = false;
        Require(NextExitStep(s, 3, true, now) == ExitStep::Revive, "after the hold: the normal exit revives");
    }

    // Bridge without registered hooks: no hold, no run info.
    Require(!ai::dungeon_run::InRunHold(5, 3), "no hold without A's hook");
    ai::dungeon_run::RunInfo info;
    Require(!ai::dungeon_run::GetRunInfo(90, info) && info.bossTop == 0, "no run info without dungeon clear");
    ai::dungeon_run::GroupRegistered().inRunHold = [](std::uint32_t g, std::uint32_t s) { return g == 5 && s == 3; };
    Require(ai::dungeon_run::InRunHold(5, 3) && !ai::dungeon_run::InRunHold(5, 4) && !ai::dungeon_run::InRunHold(6, 3),
        "hold only for the exact group id and serial");
    ai::dungeon_run::GroupRegistered().inRunHold = nullptr;

    // Started box: bounded like the others.
    ai::dungeon_run::BoundedBox<ai::dungeon_run::Started> started;
    for (std::size_t i = 0; i < ai::dungeon_run::MaxQueued; ++i)
        Require(started.Post({ uint32_t(i + 1), 1 }), "started post");
    Require(!started.Post({ 999, 1 }), "full started box refuses (started_post_failed)");

    std::cout << "dungeon_run_driver_policy_tests: all checks passed\n";
    return 0;
}
