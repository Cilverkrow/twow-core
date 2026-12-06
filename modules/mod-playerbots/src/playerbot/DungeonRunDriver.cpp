#include "playerbot/playerbot.h"
#include "playerbot/DungeonRunDriver.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "Group/Group.h"
#include "ObjectAccessor.h"

#include <algorithm>
#include <ctime>

// twow-repo#751 part B, design v1 + v1.1 (OB-10 05.12.2026). World thread only. Thread rule (v1.1 A3): alive, map, instance,
// teleport, level, BG and lockout come from the members' own reports (ReportStore); this file reads of a Player only its
// pointer (online), its AI flags (real player / real master) and the world-thread park state. The actions at the end of a
// run (StopRun, revive, teleport out, reset) follow the existing world-thread precedents: the dungeon clear hook
// (DungeonRunBridge, "maps idle"), RandomPlayerbotMgr::Refresh (revive) and ParkBot (teleport).

namespace ai::dungeon_driver
{
namespace
{
uint32_t Now()
{
    return uint32_t(time(nullptr));
}

Player* Online(uint32_t low)
{
    return low ? sObjectMgr.GetPlayer(ObjectGuid(HIGHGUID_PLAYER, low)) : nullptr;
}

void Log(char const* state, Run const& run, char const* reason)
{
    sLog.outBasic("[DungeonRun] state=%s group=%u serial=%u leader=%u map=%u phase=%s phase_s=%u reason=%s", state,
        run.ready.groupId, run.ready.serial, run.ready.leaderLow, run.ready.dungeonMap, PhaseName(run.phase),
        Now() - run.phaseSince, reason ? reason : "");
}

void EnterPhase(Run& run, Phase phase, uint32_t now)
{
    run.phase = phase;
    run.phaseSince = now;
}
}

Driver& Instance()
{
    static Driver driver;
    return driver;
}

void Driver::Begin(dungeon_run::Ready const& ready, uint32_t now)
{
    if (!ready.groupId || runs.count(ready.groupId))
        return;
    Run run;
    run.ready = ready;
    run.phaseSince = now;
    if (Group* group = sObjectMgr.GetGroupById(ready.groupId))
        for (auto const& slot : group->GetMemberSlots())
            run.members.push_back(slot.guid.GetCounter());
    dungeon_run::Reports().Track(ready.groupId, ready.dungeonMap);
    // A stale end in the dungeon clear mailbox (keyed by the leader tank) must not end this run on its first pass.
    dungeon_run::Ended stale;
    for (uint32_t low : run.members)
        dungeon_run::Mailbox().Take(low, stale);
    Log("ready", run, "");
    runs.emplace(ready.groupId, std::move(run));
}

GroupFacts Driver::Facts(Run const& run, uint32_t now) const
{
    GroupFacts facts;
    Group* const group = sObjectMgr.GetGroupById(run.ready.groupId);
    if (!group)
        return facts;
    facts.exists = true;
    facts.serial = run.ready.serial;   // the serial lives in A's registry; B keys its checks on the member set and leader
    facts.leaderLow = group->GetLeaderGuid().GetCounter();
    for (auto const& slot : group->GetMemberSlots())
    {
        uint32_t const low = slot.guid.GetCounter();
        // A member that was not in the group at ready time = another group: report it as gone (abort group_gone).
        if (std::find(run.members.begin(), run.members.end(), low) == run.members.end())
        {
            facts.exists = false;
            facts.members.clear();
            return facts;
        }
        Member m;
        Player* const player = Online(low);
        m.online = player != nullptr;
        if (player)
        {
            PlayerbotAI* const ai = GetBotAI(player);
            m.realPlayer = !ai || ai->IsRealPlayer() || ai->HasRealPlayerMaster();
            m.parked = sRandomPlayerbotMgr.IsParkedBot(low);
        }
        dungeon_run::MemberReport report;
        if (dungeon_run::Reports().Read(low, report) && report.groupId == run.ready.groupId)
        {
            m.reportedAt = report.reportedAt;
            m.alive = report.alive;
            m.teleporting = report.teleporting;
            m.inBattleground = report.inBattleground;
            m.lockoutSplit = report.lockoutSplit;
            m.onDungeonMap = report.mapId == run.ready.dungeonMap;
            m.instanceId = m.onDungeonMap ? report.instanceId : 0;
            m.levelFits = (!run.ready.minLevel || report.level >= run.ready.minLevel) &&
                (!run.ready.maxLevel || report.level <= run.ready.maxLevel);
        }
        facts.members.push_back(m);
    }
    (void)now;
    return facts;
}

bool Driver::TakeEnd(Run const& run, std::string& reason) const
{
    dungeon_run::Ended ended;
    for (uint32_t low : run.members)
        if (dungeon_run::Mailbox().Take(low, ended))
        {
            reason = ended.reason;
            return true;
        }
    return false;
}

void Driver::StartExit(Run& run, char const* reason, uint32_t now)
{
    run.reason = reason ? reason : "";
    run.exit = ExitState();
    run.exit.since = now;
    // #751 follow-up r1 (OB-10): before A's hold was seen B hands the group back (Stop, RunEnd, done) - no revive, no
    // teleport, no reset; A owns the members' movement until then.
    run.exit.handBack = !run.holdSeen;
    EnterPhase(run, Phase::Exiting, now);
    Log("exit", run, run.reason.c_str());
}

void Driver::StepExit(Run& run, GroupFacts const& facts, uint32_t now)
{
    uint32_t deadInside = 0;
    bool anyInside = false;
    for (Member const& m : facts.members)
    {
        if (Inside(m, now))
        {
            anyInside = true;
            if (Fresh(m, now) && !m.alive)
                ++deadInside;
        }
    }
    // Members that already left the group (A disbanded early, logout) are judged by their own report too.
    if (!facts.exists)
        for (uint32_t low : run.members)
        {
            dungeon_run::MemberReport report;
            if (Online(low) && dungeon_run::Reports().Read(low, report) &&
                (now - report.reportedAt > MaxReportAgeSeconds || report.teleporting || report.mapId == run.ready.dungeonMap))
                anyInside = true;
        }

    ExitStep const step = NextExitStep(run.exit, deadInside, anyInside, now);
    switch (step)
    {
        case ExitStep::Stop:
        {
            if (Player* leader = Online(run.ready.leaderLow))
                dungeon_run::StopRun(leader, run.reason.c_str());
            std::string ignored;
            TakeEnd(run, ignored);   // dc off posts its own end; drop it
            run.exit.stopped = true;
            Log("stop", run, run.reason.c_str());
            break;
        }
        case ExitStep::Revive:
            for (uint32_t low : run.members)
            {
                dungeon_run::MemberReport report;
                Player* const player = Online(low);
                if (player && dungeon_run::Reports().Read(low, report) && !report.alive &&
                    report.mapId == run.ready.dungeonMap && player->IsInWorld() && !player->IsBeingTeleportedFar())
                {
                    player->ResurrectPlayer(0.5f);
                    player->SpawnCorpseBones();
                }
            }
            Log("revive", run, run.reason.c_str());
            break;
        case ExitStep::Leave:
        {
            AreaTriggerTeleport const* const back = sObjectMgr.GetGoBackTrigger(run.ready.dungeonMap);
            for (uint32_t low : run.members)
            {
                Player* const player = Online(low);
                if (!player || !player->IsInWorld() || player->IsBeingTeleported() || player->GetMapId() != run.ready.dungeonMap)
                    continue;
                if (back)
                    player->TeleportTo(back->destination.mapId, back->destination.x, back->destination.y, back->destination.z,
                        back->destination.o);
                else
                    player->TeleportToHomebind(0, false);
            }
            run.exit.leaveIssued = true;
            Log("leave", run, back ? "go_back_trigger" : "homebind");
            break;
        }
        case ExitStep::Forced:
            for (uint32_t low : run.members)
                if (Player* const player = Online(low))
                    if (player->IsInWorld() && !player->IsBeingTeleported() && player->GetMapId() == run.ready.dungeonMap)
                        player->TeleportToHomebind(0, false);
            run.exit.forced = true;
            run.exit.forcedAt = now;
            Log("forced_exit", run, run.reason.c_str());
            break;
        case ExitStep::Incomplete:
            // Some member never left: hand the group back anyway, but never reset an instance with a bot inside.
            dungeon_run::RunEndMailbox().Post({ run.ready.groupId, run.ready.serial, "exit_incomplete:" + run.reason });
            Log("exit_incomplete", run, run.reason.c_str());
            EnterPhase(run, Phase::Done, now);
            break;
        case ExitStep::Release:
            dungeon_run::RunEndMailbox().Post({ run.ready.groupId, run.ready.serial, run.reason });
            run.exit.released = true;
            run.exit.releasedAt = now;
            Log("released", run, run.reason.c_str());
            break;
        case ExitStep::HandedBack:
            Log("handed_back", run, run.reason.c_str());
            EnterPhase(run, Phase::Done, now);
            break;
        case ExitStep::AwaitDisband:
        case ExitStep::Wait:
            break;
        case ExitStep::DisbandTimeout:
            Log("disband_timeout", run, run.reason.c_str());
            EnterPhase(run, Phase::Done, now);
            break;
        case ExitStep::Reset:
        {
            uint32_t reset = 0, kept = 0;
            for (uint32_t low : run.members)
            {
                Player* const player = Online(low);
                if (!player || player->GetGroup())
                {
                    ++kept;
                    continue;
                }
                Player::BoundInstancesMap& binds = player->GetBoundInstances();
                auto const it = binds.find(run.ready.dungeonMap);
                if (it == binds.end())
                    continue;
                if (it->second.perm)
                {
                    ++kept;
                    continue;
                }
                player->UnbindInstance(run.ready.dungeonMap);
                ++reset;
            }
            sLog.outBasic("[DungeonRun] state=reset group=%u map=%u reset=%u kept=%u reason=%s", run.ready.groupId,
                run.ready.dungeonMap, reset, kept, run.reason.c_str());
            EnterPhase(run, Phase::Done, now);
            break;
        }
    }
}

void Driver::Update()
{
    uint32_t const now = Now();
    std::vector<dungeon_run::Ready> const ready = dungeon_run::ReadyMailbox().Drain();
    std::vector<dungeon_run::Disbanded> const disbanded = dungeon_run::DisbandedMailbox().Drain();
    if (!sPlayerbotAIConfig.dungeonRunEnable)
    {
        if (!ready.empty())
            sLog.outBasic("[DungeonRun] state=dropped count=%u reason=switch_off", uint32_t(ready.size()));
        return;
    }
    for (dungeon_run::Ready const& r : ready)
    {
        if (!dungeon_run::Registered().start)
        {
            sLog.outBasic("[DungeonRun] state=refused group=%u map=%u reason=no_dungeon_clear_hook", r.groupId, r.dungeonMap);
            dungeon_run::RunEndMailbox().Post({ r.groupId, r.serial, "no_dungeon_clear_hook" });
            continue;
        }
        // #751 follow-up (OB-10 condition 2): without A's hold hook B can never see the hold - fail-closed up front.
        if (!dungeon_run::GroupRegistered().inRunHold)
        {
            sLog.outBasic("[DungeonRun] state=refused group=%u map=%u reason=no_hold_hook", r.groupId, r.dungeonMap);
            dungeon_run::RunEndMailbox().Post({ r.groupId, r.serial, "no_hold_hook" });
            continue;
        }
        Begin(r, now);
    }
    for (dungeon_run::Disbanded const& d : disbanded)
    {
        auto const it = runs.find(d.groupId);
        if (it != runs.end() && it->second.ready.serial == d.serial)
            it->second.exit.disbanded = true;
    }

    for (auto it = runs.begin(); it != runs.end();)
    {
        Run& run = it->second;
        GroupFacts const facts = Facts(run, now);
        switch (run.phase)
        {
            case Phase::Gather:
            {
                Decision const d = StartCheck(facts, run.ready.serial, run.ready.leaderLow, now);
                if (d.verdict == Verdict::Abort)
                    StartExit(run, d.reason, now);
                else if (d.verdict == Verdict::Go)
                {
                    std::string stale;
                    TakeEnd(run, stale);
                    // #751 follow-up (OB-10 condition 1): tell A before B takes over; a refused post = no start (fail-closed).
                    if (!dungeon_run::StartedMailbox().Post({ run.ready.groupId, run.ready.serial }))
                    {
                        StartExit(run, "started_post_failed", now);
                        break;
                    }
                    EnterPhase(run, Phase::Starting, now);
                    Log("start", run, "");
                }
                else if (Elapsed(run.phaseSince, GatherSeconds, now))
                    StartExit(run, "gather_timeout", now);
                break;
            }
            case Phase::Starting:
            {
                Decision const d = StartCheck(facts, run.ready.serial, run.ready.leaderLow, now);
                if (d.verdict == Verdict::Abort)
                {
                    StartExit(run, d.reason, now);
                    break;
                }
                // #751 follow-up (OB-10 condition 2, no overlap): StartRun is B's first movement write; it waits for A's hold.
                if (!run.holdSeen)
                {
                    HoldStep const hold = NextHoldStep(dungeon_run::GroupRegistered().inRunHold != nullptr,
                        dungeon_run::InRunHold(run.ready.groupId, run.ready.serial), run.phaseSince, now);
                    if (hold == HoldStep::NoHook)
                    {
                        StartExit(run, "no_hold_hook", now);
                        break;
                    }
                    if (hold == HoldStep::Timeout)
                    {
                        StartExit(run, "hold_timeout", now);
                        break;
                    }
                    if (hold == HoldStep::Wait)
                        break;
                    run.holdSeen = true;
                    Log("hold", run, "");
                }
                if (d.verdict == Verdict::Wait)
                {
                    if (Elapsed(run.phaseSince, PendingSeconds, now))
                        StartExit(run, "start_timeout", now);
                    break;
                }
                std::string why;
                Player* const leader = Online(run.ready.leaderLow);
                dungeon_run::Start const s = leader ? dungeon_run::StartRun(leader, &why) : dungeon_run::Start::Refused;
                if (s == dungeon_run::Start::Running)
                {
                    EnterPhase(run, Phase::Running, now);
                    Log("running", run, "");
                }
                else if (s == dungeon_run::Start::Pending)
                {
                    if (Elapsed(run.phaseSince, PendingSeconds, now))
                        StartExit(run, "start_timeout", now);
                }
                else
                {
                    std::string const reason = why.empty() ? std::string("refused") : "refused:" + why;
                    StartExit(run, reason.c_str(), now);
                }
                break;
            }
            case Phase::Running:
            {
                std::string ended;
                Decision const d = RunningCheck(facts, run.ready.serial, run.ready.leaderLow);
                uint32_t const dead = DeadCount(facts, now);
                run.deadSince = TrackDead(dead, run.deadSince, now);
                if (TakeEnd(run, ended))
                {
                    std::string const reason = "ended:" + ended;
                    StartExit(run, reason.c_str(), now);
                }
                else if (d.verdict == Verdict::Abort)
                    StartExit(run, d.reason, now);
                else if (Wiped(dead, uint32_t(facts.members.size()), run.deadSince, now))
                    StartExit(run, "wipe", now);
                else if (Elapsed(run.phaseSince, RunSeconds, now))
                    StartExit(run, "run_timeout", now);
                break;
            }
            case Phase::Exiting:
                StepExit(run, facts, now);
                break;
            case Phase::Done:
                break;
        }
        if (run.phase == Phase::Done)
        {
            dungeon_run::Reports().Track(run.ready.groupId, 0);
            for (uint32_t low : run.members)
                dungeon_run::Reports().Forget(low);
            Log("done", run, run.reason.c_str());
            it = runs.erase(it);
        }
        else
            ++it;
    }
}
}
