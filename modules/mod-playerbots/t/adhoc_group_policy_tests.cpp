#include "AdhocGroupPolicy.h"
#include "GroupAiRefresh.h"
#include "ScanSlicePolicy.h"
#include "DeferredLog.h"
#include "ThreadCpuClock.h"

#include <cstdlib>
#include <iostream>
#include <string>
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
    using namespace ai::adhoc_group;

    // Who invites (design 3.1 point 4).
    Require(Decide(10, false, false, 20, false, false) == Invite::AInvitesB, "two ungrouped bots: the lower GUID invites");
    Require(Decide(30, false, false, 20, false, false) == Invite::BInvitesA, "two ungrouped bots: the lower GUID invites (other side)");
    Require(Decide(30, true, true, 20, false, false) == Invite::AInvitesB, "the ad-hoc leader invites");
    Require(Decide(10, false, false, 20, true, true) == Invite::BInvitesA, "a bot asks to join the neighbour's ad-hoc group");
    Require(Decide(10, true, false, 20, false, false) == Invite::None, "a member that does not lead never invites");
    Require(Decide(10, false, false, 20, true, false) == Invite::None, "a bot in a group it does not lead is no candidate");
    Require(Decide(10, true, true, 20, true, true) == Invite::None, "two ad-hoc groups are not merged");

    Require(LevelWindowOk(5, 8, 3) && !LevelWindowOk(5, 9, 3), "level window is max - min <= window");

    // twow-repo#776 P3-AB2 (BotGroups.AdHoc.SameCohort): 0 = no filter, 2 = same GUID parity only, every other value invalid.
    Require(CohortPairOk(0, 1, 2) && CohortPairOk(0, 4, 7), "SameCohort 0: a cross-parity pair is allowed (no filter)");
    Require(CohortPairOk(2, 1, 3) && CohortPairOk(2, 2, 4) && CohortPairOk(2, 90001, 11), "SameCohort 2: a same-parity pair is allowed");
    Require(!CohortPairOk(2, 1, 2) && !CohortPairOk(2, 2, 1) && !CohortPairOk(2, 90002, 11), "SameCohort 2: a cross-parity pair is blocked");
    Require(ValidSameCohort(0) && ValidSameCohort(kSameCohortParity), "SameCohort 0 and 2 are valid");
    Require(!ValidSameCohort(1) && !ValidSameCohort(3) && !ValidSameCohort(0xFFFFFFFFu), "SameCohort 1, 3 and a negative value are invalid (0 at load)");

    // Leave rules (design 3.2).
    LeaveFacts f;
    f.now = 1000;
    f.lastProgress = 990;
    Require(DecideLeave(f) == Leave::None, "working on the objective: stay");

    LeaveFacts done = f;
    done.objectiveDone = true;
    Require(DecideLeave(done) == Leave::ObjectiveDone, "own objective done: leave");

    LeaveFacts turnedIn = f;
    turnedIn.questInProgress = false;
    Require(DecideLeave(turnedIn) == Leave::QuestTurnedIn, "quest gone from the log: leave");

    LeaveFacts instance = f;
    instance.inInstance = true;
    Require(DecideLeave(instance) == Leave::Instance, "instance: leave");

    LeaveFacts far = f;
    far.outOfRangeSince = 1000 - OutOfRangeSeconds + 1;
    Require(DecideLeave(far) == Leave::None, "briefly out of range: stay");
    far.outOfRangeSince = 1000 - OutOfRangeSeconds;
    Require(DecideLeave(far) == Leave::OutOfRange, "out of range for 60 s: leave");

    LeaveFacts levels = f;
    levels.levelWindowSince = 1000 - LevelWindowSeconds;
    Require(DecideLeave(levels) == Leave::LevelWindow, "level window left for 5 min: leave");

    LeaveFacts idle = f;
    idle.lastProgress = 1000 - IdleSeconds;
    Require(DecideLeave(idle) == Leave::Idle, "no progress for 10 min: leave");

    Require(std::string(LeaveName(Leave::ObjectiveDone)) == "objective_done", "reason names for the log");

    // twow-repo#365 HelpUntilDone (owner 25.10.2026): whoever is done helps until the group is done.
    LeaveFacts help = done;
    help.helpUntilDone = true;
    help.groupOpen = true;
    Require(HelpsGroup(help) && DecideLeave(help) == Leave::None, "done, a member still open: stay and help");
    help.groupOpen = false;
    Require(!HelpsGroup(help) && DecideLeave(help) == Leave::GroupDone, "done and nobody open: leave, group_done");
    Require(std::string(LeaveName(Leave::GroupDone)) == "group_done", "group_done in the log");
    LeaveFacts off = done;
    off.groupOpen = true;
    Require(!HelpsGroup(off) && DecideLeave(off) == Leave::ObjectiveDone, "switch off: leave at objective_done as before");
    LeaveFacts helperIdle = help;
    helperIdle.groupOpen = true;
    helperIdle.lastProgress = 1000 - IdleSeconds;
    Require(DecideLeave(helperIdle) == Leave::Idle, "a helper still leaves when the group made no progress for 10 min");
    LeaveFacts helperTurnedIn = help;
    helperTurnedIn.groupOpen = true;
    helperTurnedIn.questInProgress = false;
    Require(DecideLeave(helperTurnedIn) == Leave::QuestTurnedIn, "turned in: leave (no helper without the quest)");

    // BOT-12 (AiPlayerbot.BotGroups.LeaderOtherMap, twow-repo#677): the leader on another map for LeaderOtherMapSeconds.
    {
        std::uint32_t const n = 120;
        LeaveFacts other = f;
        other.leaderOtherMapSeconds = n;
        other.leaderOtherMapSince = 1000 - (n - 1);
        Require(DecideLeave(other) == Leave::None, "leader on another map for N-1 s: stay");
        other.leaderOtherMapSince = 1000 - n;
        Require(DecideLeave(other) == Leave::LeaderOtherMap, "leader on another map for N s: leave, leader_other_map");
        Require(std::string(LeaveName(Leave::LeaderOtherMap)) == "leader_other_map", "leader_other_map in the log");

        // Checked before OutOfRange (and after Instance).
        LeaveFacts both = other;
        both.outOfRangeSince = 1000 - OutOfRangeSeconds;
        Require(DecideLeave(both) == Leave::LeaderOtherMap, "leader_other_map wins over out_of_range when both are due");
        both.inInstance = true;
        Require(DecideLeave(both) == Leave::Instance, "instance still comes first");

        // Switch 0 (leaderOtherMapSeconds 0): the reason never fires, the old order and reasons stay.
        LeaveFacts off0 = other;
        off0.leaderOtherMapSeconds = 0;
        off0.leaderOtherMapSince = 1;
        Require(DecideLeave(off0) == Leave::None, "switch 0: no leader_other_map, however long");
        off0.outOfRangeSince = 1000 - OutOfRangeSeconds;
        Require(DecideLeave(off0) == Leave::OutOfRange, "switch 0: another map is out_of_range after 60 s, as before");
        LeaveFacts fresh;
        Require(fresh.leaderOtherMapSeconds == 0 && fresh.leaderOtherMapSince == 0, "default facts: the rule is off");

        // The out-of-range fact: switch 0 counts another map (old rule); switch on leaves that to the leader_other_map clock.
        Require(OutOfRangeFact(true, false, false), "switch 0: another map is out of range");
        Require(OutOfRangeFact(false, true, false), "switch 0: beyond 2 x radius is out of range");
        Require(!OutOfRangeFact(false, false, false), "switch 0: near is in range");
        Require(!OutOfRangeFact(true, false, true), "switch on: another map is not out_of_range (own clock)");
        Require(OutOfRangeFact(false, true, true), "switch on: beyond 2 x radius on the same map is still out of range");
        Require(!OutOfRangeFact(false, false, true), "switch on: near is in range");

        // Another map: another map id, or another instance of an instanceable map - not a continent region.
        Require(OnOtherMap(true, false, false), "another map id");
        Require(OnOtherMap(false, true, true), "another dungeon instance");
        Require(!OnOtherMap(false, true, false), "another continent region (instance) is the same map");
        Require(!OnOtherMap(false, false, true), "same dungeon instance");

        // Follow: useless only with the rule on, the target on another map and no real player (master or target).
        Require(FollowUselessAcrossMaps(true, true, false, false), "switch on, bot leader on another map: follow not useful");
        Require(!FollowUselessAcrossMaps(true, true, false, true), "switch on, real player on another map: follow as before");
        Require(!FollowUselessAcrossMaps(true, true, true, false), "switch on, real-player master, bot target: follow as before");
        Require(!FollowUselessAcrossMaps(true, false, false, false), "switch on, same map: follow as before");
        Require(!FollowUselessAcrossMaps(false, true, false, false), "switch off: follow as before");

        // The clock: switch off always 0; starts on the first other-map observation and keeps its start; a leader not in the
        // world keeps it (running or not); a same-map observation (or the bot leading itself: otherMap false) resets it.
        Require(LeaderOtherMapClock(false, true, true, 500, 1000) == 0, "clock: switch off is 0");
        Require(LeaderOtherMapClock(false, false, false, 500, 1000) == 0, "clock: switch off, leader gone is 0");
        Require(LeaderOtherMapClock(true, true, true, 0, 1000) == 1000, "clock: starts on another map");
        Require(LeaderOtherMapClock(true, true, true, 500, 1000) == 500, "clock: keeps its start on another map");
        Require(LeaderOtherMapClock(true, false, false, 500, 1000) == 500, "clock: leader not in the world keeps it");
        Require(LeaderOtherMapClock(true, false, false, 0, 1000) == 0, "clock: leader not in the world does not start it");
        Require(LeaderOtherMapClock(true, true, false, 500, 1000) == 0, "clock: same map resets it");
        // Far-teleport gap: another map at 1000, gone at 1060, back on another map at 1120 -> due at N = 120 from 1000.
        {
            std::uint32_t since = 0;
            since = LeaderOtherMapClock(true, true, true, since, 1000);
            since = LeaderOtherMapClock(true, false, false, since, 1060);
            since = LeaderOtherMapClock(true, true, true, since, 1120);
            LeaveFacts gap = f;
            gap.now = 1120;
            gap.leaderOtherMapSeconds = n;
            gap.leaderOtherMapSince = since;
            Require(DecideLeave(gap) == Leave::LeaderOtherMap, "a far teleport in between does not postpone the leave");
        }
    }

    // OB-10 review #660 B1: every way out of the help drops the follower role, except where it is no longer ours.
    HelperFacts helping;
    helping.helping = true;
    Require(DecideHelperExit(helping) == HelperExit::Keep, "seen helping in this pass: keep");
    HelperFacts groupEnded;   // the core disbanded its group (a group of one), it stands alone
    Require(DecideHelperExit(groupEnded) == HelperExit::Release, "its group ended: role 0, master none, leave reset");
    HelperFacts notAdhoc;     // still in that group, but the group left the registry
    Require(DecideHelperExit(notAdhoc) == HelperExit::Release, "its group is no ad-hoc group any more: release in the group");
    HelperFacts ineligible;   // no candidate any more (BG queue, roster): not seen helping
    Require(DecideHelperExit(ineligible) == HelperExit::Release, "no candidate any more: release");
    HelperFacts stopped;      // its objective open again: CheckLeave no longer sees it helping
    Require(DecideHelperExit(stopped) == HelperExit::Release, "helps no longer but stays: release, its own quest again");
    HelperFacts realMaster;
    realMaster.realMaster = true;
    Require(DecideHelperExit(realMaster) == HelperExit::RoleOnly, "a real player took it: only the role goes, the master stays");
    HelperFacts other;
    other.otherGroup = true;
    Require(DecideHelperExit(other) == HelperExit::RoleOnly, "in another group: only the role goes (its accept did the rest)");
    HelperFacts s7;
    s7.otherGroup = true;
    s7.s7Owns = true;
    Require(DecideHelperExit(s7) == HelperExit::Forget, "S7 owns it now: its S7 role stays untouched");
    s7.otherGroup = false;
    s7.realMaster = true;
    Require(DecideHelperExit(s7) == HelperExit::Forget, "S7 owns it: untouched whatever else holds");
    HelperFacts gone;
    gone.loggedOut = true;
    gone.transient = true;
    Require(DecideHelperExit(gone) == HelperExit::Forget, "logged out: forgotten, nothing touched (no AI left)");
    HelperFacts teleport;
    teleport.transient = true;
    teleport.otherGroup = true;
    Require(DecideHelperExit(teleport) == HelperExit::Keep, "teleporting: decided on a later pass");
    // T30-1 (G4): the group manager owns or holds the bot - no longer kept as a helper; S7 and a logout still come first.
    HelperFacts managed;
    managed.helping = true;
    managed.managerOwns = true;
    Require(DecideHelperExit(managed) == HelperExit::Release, "the manager owns it: the helper role is released");
    managed.otherGroup = true;
    Require(DecideHelperExit(managed) == HelperExit::RoleOnly, "the manager owns it, in another group: only the role goes");
    managed.transient = true;
    Require(DecideHelperExit(managed) == HelperExit::Keep, "the manager owns it but it teleports: decided on a later pass");
    managed.s7Owns = true;
    Require(DecideHelperExit(managed) == HelperExit::Forget, "S7 owns it: untouched, the manager gate notwithstanding");
    Require(std::string(HelperExitName(HelperExit::RoleOnly)) == "role_only" &&
        std::string(HelperExitName(HelperExit::Release)) == "release", "exit names for the log");

    // Pair cooldown: symmetric, time bound, bounded size.
    PairCooldownStore store;
    store.Block(7, 3, 700, 100);
    Require(store.IsBlocked(3, 7, 699) && store.IsBlocked(7, 3, 699), "the pair is blocked both ways");
    Require(!store.IsBlocked(3, 7, 700), "the cooldown ends");
    Require(!store.IsBlocked(3, 8, 100), "other pairs are free");

    PairCooldownStore full;
    for (std::uint32_t i = 0; i < PairCooldownStore::MaxPairs + 10; ++i)
        full.Block(i, i + 100000, 50, 100);  // all already expired at now = 100
    Require(full.Size() <= PairCooldownStore::MaxPairs, "the pair store stays bounded");

    // Concurrent access from several map threads.
    PairCooldownStore shared;
    std::vector<std::thread> threads;
    for (std::uint32_t t = 0; t < 4; ++t)
        threads.emplace_back([&shared, t]() {
            for (std::uint32_t i = 0; i < 20000; ++i)
            {
                shared.Block(t * 100000 + i, i, 1000000, i / 10);
                shared.IsBlocked(i, t * 100000 + i, i / 10);
            }
        });
    for (std::thread& thread : threads)
        thread.join();
    Require(shared.Size() <= PairCooldownStore::MaxPairs, "bounded under concurrent use");

    // Registry: which groups are ad-hoc, for which objective.
    Registry registry;
    ObjectiveKey key;
    key.questId = 4402;
    key.objective = 0;
    registry.Register(55, key, 100);
    Registry::Entry entry;
    Require(registry.Find(55, entry) && entry.key == key && entry.created == 100, "registered group found");
    Require(!registry.Find(56, entry), "other groups are not ad-hoc");
    registry.Forget(55);
    Require(!registry.Find(55, entry), "a forgotten group is ordinary again");

    // #628: entries of groups that no longer exist go, the others stay.
    registry.Register(60, key, 100);
    registry.Register(61, key, 100);
    registry.Register(62, key, 100);
    Require(registry.ForgetGone([](std::uint32_t id) { return id != 61; }) == 1, "one gone group forgotten");
    Require(registry.Find(60, entry) && !registry.Find(61, entry) && registry.Find(62, entry), "only the gone group left the registry");
    Require(registry.ForgetGone([](std::uint32_t) { return true; }) == 0, "nothing gone, nothing forgotten");

    // twow-repo#628 fix (GroupAiRefresh.h): the AI part of a world-thread group change, posted to the bot.
    {
        using namespace ai::group_ai_refresh;
        Require(IsWorldManagerSource("adhoc group") && IsWorldManagerSource("quest group"), "the two managers' accept sources");
        Require(!IsWorldManagerSource("group invite") && !IsWorldManagerSource(""), "any other accept runs inline");

        Require(Merge(0, JoinReset) == JoinReset, "a join alone");
        Require(Merge(JoinReset, Follower) == (JoinReset | Follower), "S7: join, then the follower set");
        Require(Merge(JoinReset | Follower, LeaveReset) == LeaveReset, "a leave drops the pending join and the set");
        Require(Merge(LeaveReset, JoinReset) == JoinReset, "a join drops the pending leave");
        Require(Merge(JoinReset | Follower, TurnIn) == (JoinReset | TurnIn), "turn-in replaces the follower set");
        Require(Merge(TurnIn, Follower) == Follower, "the sets exclude each other");
        Require(Merge(Follower, Follower) == Follower, "posting again changes nothing");

        Plan p = PlanFor(JoinReset | Follower);
        Require(p.reset && p.joinStrategies && p.follower && !p.turnIn, "join plan: reset with the accept strategies, then follower");
        p = PlanFor(LeaveReset);
        Require(p.reset && !p.joinStrategies && !p.follower && !p.turnIn, "leave plan: reset only");
        p = PlanFor(TurnIn);
        Require(!p.reset && p.turnIn && !p.follower, "turn-in plan: the set only");
        p = PlanFor(Follower | TurnIn);
        Require(p.turnIn && !p.follower, "never both sets");
        p = PlanFor(0);
        Require(!p.reset && !p.follower && !p.turnIn && !p.forceTravel, "nothing posted, nothing done");

        // S7 StagedOps: the forced quest travel on the bot thread, after the set; a group change drops it.
        Require(Merge(TurnIn, ForceTravel) == (TurnIn | ForceTravel), "turn-in set, then the forced travel to the taker");
        Require(Merge(ForceTravel, LeaveReset) == LeaveReset, "a leave drops a pending forced travel");
        Require(Merge(ForceTravel, JoinReset) == JoinReset, "a new join drops it too (the new group forces again)");
        p = PlanFor(TurnIn | ForceTravel);
        Require(p.turnIn && p.forceTravel && !p.reset, "set and travel, no reset");
        std::uint32_t q = 0;
        int obj = 0;
        UnpackForce(PackForce(4402, 2), q, obj);
        Require(q == 4402 && obj == 2, "objective force packed and unpacked");
        UnpackForce(PackForce(60133, -1), q, obj);
        Require(q == 60133 && obj == -1, "taker force (-1) packed and unpacked");
    }

    // twow-repo#628 ScanSlices (ScanSlicePolicy.h): a pass over all bots spread over several manager updates.
    {
        using ai::scan_slice::SliceEnd;
        Require(SliceEnd(540, 0, 0) == 540 && SliceEnd(540, 0, 1) == 540, "0 or 1 slices: all bots in one update");
        Require(SliceEnd(540, 0, 10) == 54 && SliceEnd(540, 486, 10) == 540, "10 slices of 540: 54 per update, the last ends at 540");
        std::size_t next = 0;
        std::uint32_t updates = 0;
        while (next < 541)
        {
            next = SliceEnd(541, next, 10);
            ++updates;
        }
        Require(updates == 10, "541 bots in 10 slices: still 10 updates (ceil)");
        Require(SliceEnd(3, 0, 10) == 1 && SliceEnd(3, 2, 10) == 3, "more slices than bots: one bot per update");
        Require(SliceEnd(0, 0, 10) == 0, "no bots: nothing to do, the pass ends at once");
        Require(SliceEnd(540, 540, 10) == 540, "a finished pass stays at its end");
    }

    // s7r 26.10.2026 (BotGroups.WorldThreadDefer): the accept tail on the bot thread, after the reset.
    {
        using namespace ai::group_ai_refresh;
        Require(Merge(0, JoinReset | JoinTail) == (JoinReset | JoinTail), "a deferred join: reset and tail");
        Require(Merge(JoinReset | JoinTail, Follower) == (JoinReset | JoinTail | Follower), "S7: the set after the tail");
        Require(Merge(JoinReset | JoinTail, LeaveReset) == LeaveReset, "a leave drops a pending tail (no hello to a left group)");
        Plan const p = PlanFor(JoinReset | JoinTail | Follower);
        Require(p.reset && p.joinStrategies && p.joinTail && p.follower, "tail plan: reset, tail, set");
        Require(!PlanFor(JoinReset).joinTail, "no tail without the request (the key off: the tail ran inline)");
        Require(std::string(JoinTailSource) == "join tail" && !IsWorldManagerSource(JoinTailSource), "the tail is no new accept");
        Require(ai::deferred_log::Fits(0) && ai::deferred_log::Fits(ai::deferred_log::kMaxLines - 1), "room for lines");
        Require(!ai::deferred_log::Fits(ai::deferred_log::kMaxLines), "a bot that never updates does not grow without bound");
    }

    // s7r (QuestGroups.ScanBudgetUs / BotGroups.AdHoc.ScanBudgetUs): a slice also ends after its time budget.
    {
        using ai::scan_slice::BudgetSpent;
        Require(!BudgetSpent(0, 50000, 54), "0 = no budget: by count only");
        Require(!BudgetSpent(1000, 50000, 0), "at least one bot per update, however slow");
        Require(!BudgetSpent(1000, 999, 10) && BudgetSpent(1000, 1000, 10), "ends once the budget is reached");
    }

    // s7r stall control (ThreadCpuClock.h): wall time the thread was not on a CPU.
    {
        using ai::thread_cpu::StallUs;
        Require(StallUs(7600, 1000, 1500) == 7100, "7.6 ms wall, 0.5 ms CPU: 7.1 ms off the CPU");
        Require(StallUs(2000, 1000, 3000) == 0, "all on the CPU: no stall");
        Require(StallUs(2000, 1000, 3100) == 0 && StallUs(2000, 5000, 4000) == 0, "clock granularity or a reset never goes negative");
    }

    std::cout << "adhoc_group_policy_tests passed\n";
    return 0;
}
