// A3 step 6 T30-1 (design T30 v1.1; AiPlayerbot.BotGroups.Manager.Types, default 0): the pure state machine of the group
// manager (GroupDirectivePolicy.h) - the directive bits, the end reasons and their F13 attempt rule, the ack reasons, the
// candidate facts and the engine pass (design 2.2 order, the gap and resume rules, the op budget, the fail-closed timeouts).
// The header names no game type, so this suite compiles it standalone with a fake Io. The game side (default 0, the gates
// G1-G12, the one supervisor::Post) is pinned by t/contracts.d/a3s6_t30_directives_source_contract_tests.cmake.

#include "GroupDirectivePolicy.h"
#include "GroupGatherShadow.h"   // T33-1: the shadow next to the lever (Gather != 0, Lever 0)

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <utility>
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

using namespace ai::group_mgr;
namespace mi = ai::manager_inbox;
namespace go = ai::group_ops;
namespace sv = ai::supervisor;

struct JoinCall
{
    std::uint32_t invitee = 0;
    std::uint32_t inviter = 0;
    std::uint32_t groupId = 0;
    GroupType type = GroupType::Adhoc;
    std::uint32_t questId = 0;
};

struct LeaveCall
{
    std::uint32_t bot = 0;
    std::uint32_t groupId = 0;
};

class FakeIo : public Io
{
public:
    bool supervisor = true;
    bool postOk = true;
    bool joinOk = true;
    std::vector<std::uint32_t> s7;
    std::vector<JoinCall> joins;
    std::vector<LeaveCall> leaves;
    std::vector<std::pair<std::uint32_t, sv::Event>> posts;
    std::vector<std::string> lines;
    std::vector<std::uint32_t> eliteRefused;   // WS30-ELITE-QUEST-01 E4: form_refused calls (the leader guid)
    std::vector<std::uint32_t> eliteLocked;    // OB-10 Q2: refusal_locked calls (one per locked bot)

    bool SupervisorApplies(std::uint32_t) override { return supervisor; }
    bool S7Owns(std::uint32_t low) override
    {
        for (std::uint32_t s : s7)
            if (s == low)
                return true;
        return false;
    }
    bool QueueJoin(std::uint32_t invitee, std::uint32_t inviter, std::uint32_t groupId, GroupType type, std::uint32_t questId,
        std::uint8_t) override
    {
        if (!joinOk)
            return false;
        JoinCall j;
        j.invitee = invitee;
        j.inviter = inviter;
        j.groupId = groupId;
        j.type = type;
        j.questId = questId;
        joins.push_back(j);
        return true;
    }
    bool QueueLeave(std::uint32_t bot, std::uint32_t groupId, std::uint32_t) override
    {
        LeaveCall l;
        l.bot = bot;
        l.groupId = groupId;
        leaves.push_back(l);
        return true;
    }
    bool PostDirective(std::uint32_t low, sv::Event const& event) override
    {
        if (!postOk || (dropFor && low == dropFor))
            return false;
        posts.emplace_back(low, event);
        return true;
    }
    void Line(char const* line) override { lines.emplace_back(line); }
    void EliteFormRefused(std::uint32_t leaderLow) override { eliteRefused.push_back(leaderLow); }
    void EliteRefusalLocked(std::uint32_t low) override { eliteLocked.push_back(low); }
    // twow-repo#751 part A (T34): part B's Ready box (readyOk false = full) and the group-gone posts.
    bool PostRunReady(std::uint32_t core, std::uint32_t serial, std::uint32_t, std::uint32_t map, std::uint32_t minLevel,
        std::uint32_t maxLevel) override
    {
        if (!readyOk)
            return false;
        readies.push_back(RunPost{core, serial, map, minLevel, maxLevel});
        return true;
    }
    void PostRunGone(std::uint32_t core, std::uint32_t serial) override { gones.push_back(RunPost{core, serial, 0, 0, 0}); }

    struct RunPost
    {
        std::uint32_t core;
        std::uint32_t serial;
        std::uint32_t map;
        std::uint32_t minLevel;
        std::uint32_t maxLevel;
    };
    bool readyOk = true;
    std::uint32_t dropFor = 0;   // T34: a directive to this bot is dropped (one member's ring full)
    std::vector<RunPost> readies;
    std::vector<RunPost> gones;

    std::size_t CountLines(char const* needle) const
    {
        std::size_t n = 0;
        for (std::string const& l : lines)
            n += l.find(needle) != std::string::npos ? 1 : 0;
        return n;
    }
};

// The inbox tables, the acks and the op outcomes of one pass.
struct World
{
    StatusTable status;
    EdgeTable edges;
    WishTable wishes;
    std::vector<Ack> acks;
    std::vector<go::ManagerOutcome> outcomes;
    bool started = false;
    std::uint32_t originMs = 0;   // the seconds clock runs on from here (time(nullptr) in the game; it never wraps with the ms)
    // T33-1: the lever's inputs - the Gather arm, Gather.Lever, the place table. The manager clock runs with nowMs from 1 at
    // the first pass; clockLagMs holds it back (a world gap AdvanceClock clamped to one interval).
    std::uint32_t gather = 0;
    std::uint32_t lever = 0;
    PlaceTable places;
    std::uint64_t clockLagMs = 0;
    // twow-repo#751 part A (T34): part B's Started / RunEnd posts and the bots' entry counts of the next pass.
    std::vector<RunStartedIn> runStarted;
    std::vector<RunEndIn> runEnds;
    DungeonBotCounts dungeonBot;
};

std::uint32_t SecOf(World const& w, std::uint32_t nowMs)
{
    return 100000 + std::uint32_t(nowMs - w.originMs) / 1000;
}

void SetStatus(World& w, std::uint32_t low, std::uint32_t nowMs, float x, float y, std::uint32_t quest = 100,
    std::int8_t objective = 0, std::uint8_t questStatus = mi::kQuestIncomplete, std::uint32_t progress = 0, bool zoneHold = false)
{
    mi::StatusSnapshot s;
    s.level = 10;
    s.mapId = 1;
    s.x = x;
    s.y = y;
    s.receivedMs = nowMs;
    mi::StatusFlags f;
    f.alliance = true;
    f.alive = true;
    f.candidate = true;
    f.startZoneHold = zoneHold;
    s.flags = mi::PackFlags(f);
    mi::KeyFacts k;
    k.questId = quest;
    k.objective = objective;
    k.questStatus = questStatus;
    k.progress = progress;
    std::uint32_t key = 0;
    mi::PackKey(k, key);
    s.key = key;
    w.status[low] = s;
}

void SetEdge(World& w, std::uint32_t low, std::uint32_t nowMs, std::uint32_t groupId = 0, std::uint32_t leader = 0,
    std::uint32_t members = 0)
{
    mi::EdgeSnapshot e;
    e.edge.groupId = groupId;
    e.edge.leaderLow = leader;
    e.edge.members = members;
    e.edge.leader = groupId && leader == low;
    e.receivedMs = nowMs;
    w.edges[low] = e;
}

void SetWish(World& w, std::uint32_t low, std::uint32_t nowMs, std::uint32_t quest, float x, float y)
{
    mi::WishSnapshot s;
    s.wish.questId = quest;
    s.wish.openObjectives = 2;
    s.wish.level = 10;
    s.wish.mapId = 1;
    s.wish.x = x;
    s.wish.y = y;
    s.receivedMs = nowMs;
    w.wishes[low] = s;
}

// Every snapshot fresh again (the bots keep posting).
void Refresh(World& w, std::uint32_t nowMs)
{
    for (auto& s : w.status)
        s.second.receivedMs = nowMs;
    for (auto& e : w.edges)
        e.second.receivedMs = nowMs;
    for (auto& s : w.wishes)
        s.second.receivedMs = nowMs;
    for (auto& p : w.places)
        p.second.receivedMs = nowMs;
}

// T33-1: the verdict rules GroupManager.cpp passes (GatherRulesNow): S7's 2D radius, no z, dead counts, StatusSeconds 10.
GatherRules LeverRules()
{
    GatherRules g;
    g.radius = kGatherYards;
    g.zBand = kZUnknown;
    g.deadCounts = true;
    g.maxAgeMs = PlaceMaxAgeMs(10, 1000);
    return g;
}

void SetPlace(World& w, std::uint32_t low, std::uint32_t nowMs, float x, float y, std::uint32_t mapId = 1)
{
    PlaceSnapshot p;
    p.place.mapId = mapId;
    p.place.x = x;
    p.place.y = y;
    p.receivedMs = nowMs;
    w.places[low] = p;
}

Rules AdhocRules()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeAdhoc;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    return r;
}

void Run(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t nowMs, bool resumed = false)
{
    if (!w.started)
    {
        w.started = true;
        w.originMs = nowMs;
    }
    PassInput in;
    in.nowMs = nowMs;
    in.nowSec = SecOf(w, nowMs);
    in.resumed = resumed;
    in.status = &w.status;
    in.edges = &w.edges;
    in.wishes = &w.wishes;
    in.acks = &w.acks;
    in.outcomes = &w.outcomes;
    in.gather = w.gather;
    in.gatherLever = w.lever;
    in.mgrMs = 1u + std::uint64_t(nowMs - w.originMs) - w.clockLagMs;
    in.places = &w.places;
    in.gatherRules = LeverRules();
    in.started = &w.runStarted;
    in.runEnds = &w.runEnds;
    in.dungeonBot = w.dungeonBot;
    e.Pass(in, r, io);
    w.acks.clear();
    w.outcomes.clear();
    w.runStarted.clear();
    w.runEnds.clear();
    w.dungeonBot = DungeonBotCounts();
}

// One pass per second (the manager's interval), the snapshots kept fresh, up to and including until. Returns the last time.
std::uint32_t Tick(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t t, std::uint32_t until)
{
    while (std::uint32_t(until - t) >= 1000 && std::uint32_t(until - t) < 0x80000000u)
    {
        t += 1000;
        Refresh(w, t);
        Run(e, w, r, io, t);
    }
    return t;
}

go::ManagerOutcome Outcome(std::uint32_t bot, std::uint32_t other, go::OpKind kind, go::ManagerOpResult result,
    go::Verdict verdict = go::Verdict::Execute)
{
    go::ManagerOutcome o;
    o.bot = bot;
    o.other = other;
    o.kind = kind;
    o.result = result;
    o.verdict = verdict;
    return o;
}

Ack AckFor(std::uint32_t low, std::uint32_t seq, std::uint8_t state, std::uint8_t reason = 0)
{
    Ack a;
    a.low = low;
    a.seq = seq;
    a.state = state;
    a.reason = reason;
    return a;
}

std::uint32_t SeqOf(FakeIo const& io, std::uint32_t low, Verb verb)
{
    std::uint32_t seq = 0;
    for (auto const& p : io.posts)
        if (p.first == low && UnpackDirective(p.second.b).verb == verb)
            seq = p.second.a;
    return seq;
}

std::size_t Posts(FakeIo const& io, Verb verb)
{
    std::size_t n = 0;
    for (auto const& p : io.posts)
        n += UnpackDirective(p.second.b).verb == verb ? 1 : 0;
    return n;
}

// Bots 1 and 2 on the same objective 10 yd apart; pass 1 forms and queues the one join, pass 2 executes and confirms it
// (core group 77) and sends both Enters. Returns the time of pass 2.
std::uint32_t FormAdhocPair(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t t0)
{
    SetStatus(w, 1, t0, 0.0f, 0.0f);
    SetStatus(w, 2, t0, 10.0f, 0.0f);
    SetEdge(w, 1, t0);
    SetEdge(w, 2, t0);
    Run(e, w, r, io, t0);
    Require(io.joins.size() == 1, "forming: one join op in the first pass (budget 1)");
    Require(io.joins[0].groupId == 0 && io.joins[0].type == GroupType::Adhoc && io.joins[0].questId == 100,
        "forming: a new ADHOC group (groupId 0) on the pair's quest");
    std::uint32_t const invitee = io.joins[0].invitee;
    std::uint32_t const inviter = io.joins[0].inviter;
    Require((invitee == 1 && inviter == 2) || (invitee == 2 && inviter == 1), "forming: the pair joins");
    std::uint32_t const t1 = t0 + 1000;
    Refresh(w, t1);
    w.outcomes.push_back(Outcome(invitee, inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, invitee, t1, 77, inviter, 2);
    SetEdge(w, inviter, t1, 77, inviter, 2);
    Run(e, w, r, io, t1);
    Require(e.Total(Cnt::Joined) == 2, "both members confirmed by their edges");
    Require(Posts(io, Verb::Enter) == 2, "one Enter per member after the confirmation");
    return t1;
}

void TestDirectiveBits()
{
    DirectiveBits d;
    d.verb = Verb::Enter;
    d.type = GroupType::Quest;
    d.objective = 3;
    d.reason = EndReason::NoProgress;   // not carried by an Enter
    d.serial = 0xBEEF;
    std::uint32_t const b = PackDirective(d);
    Require((b & 0xFu) == 1 && ((b >> 4) & 0x3u) == 1 && ((b >> 6) & 0x7u) == 4, "Enter: verb, type, objective + 1");
    Require(((b >> 9) & 0x7Fu) == 0, "Enter: b9-15 stay 0 (T33 reads them)");
    Require((b >> 16) == 0xBEEF, "the serial in b16-31 (9b R3)");
    DirectiveBits const u = UnpackDirective(b);
    Require(u.verb == Verb::Enter && u.type == GroupType::Quest && u.objective == 3 && u.reason == EndReason::None && u.serial == 0xBEEF,
        "Enter round trip");
    d.verb = Verb::Exit;
    d.objective = -1;
    DirectiveBits const x = UnpackDirective(PackDirective(d));
    Require(x.verb == Verb::Exit && x.objective == -1 && x.reason == EndReason::NoProgress, "Exit carries the end reason");
    Require(std::uint32_t(EndReason::Count) < 128, "every end reason fits b9-15");
    sv::Event const ev = MakeDirective(42, d, 1234, 1, 5.0f, 6.0f, 999);
    Require(ev.kind == sv::EventKind::GroupDirective && ev.a == 42 && ev.c == 1234 && ev.mapId == 1 && ev.z == 0.0f && ev.atMs == 999,
        "the event: kind, seq, quest id, map, no gather point");
    Require(ev.source == std::uint8_t(sv::Requester::GroupMgr) && ev.source == 2, "source = Requester::GroupMgr (2)");
}

// twow-repo#751 part A T34 (design note v0.3 section 1; CLI-Projekt 2): b9-12 carry the leg of a Dungeon Enter/Update only; any
// other type packs 0 there whatever d.leg says (key 0 byte-identical), and an Exit keeps its end reason.
void TestLegBits()
{
    for (std::uint8_t leg = 0; leg < 16; ++leg)
    {
        DirectiveBits d;
        d.verb = Verb::Update;
        d.type = GroupType::Dungeon;
        d.serial = 7;
        d.leg = leg;
        std::uint32_t const b = PackDirective(d);
        Require(((b >> 9) & 0xFu) == leg && UnpackDirective(b).leg == leg, "Dungeon Update: the leg round trip");
        d.type = GroupType::Quest;
        Require(((PackDirective(d) >> 9) & 0xFu) == 0, "Quest: b9-12 stay 0 whatever the leg");
        d.type = GroupType::Adhoc;
        Require(((PackDirective(d) >> 9) & 0xFu) == 0, "Adhoc: b9-12 stay 0 whatever the leg");
        d.type = GroupType::Dungeon;
        d.verb = Verb::Exit;
        d.reason = EndReason::NoProgress;
        DirectiveBits const x = UnpackDirective(PackDirective(d));
        Require(x.reason == EndReason::NoProgress && x.leg == 0, "Exit: the end reason, no leg");
    }
}

// A3 step 3 T02-GROUP (Q8 (a); AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): b13-14 gatherKind and
// b15 gatherFlag travel with every verb but Exit; b9-12 stay 0 (T34); an Exit keeps its end reason in b9-15 and reads no gather
// bits. Every verb 0-15 x gatherKind 0-3 x gatherFlag.
void TestGatherBits()
{
    for (std::uint32_t v = 0; v < 16; ++v)
        for (std::uint32_t kind = 0; kind < 4; ++kind)
            for (std::uint32_t flag = 0; flag < 2; ++flag)
            {
                DirectiveBits d;
                d.verb = Verb(v);
                d.type = GroupType::Quest;
                d.objective = 2;
                d.reason = EndReason::NoProgress;
                d.serial = 0xA5C3;
                d.gatherKind = std::uint8_t(kind);
                d.gatherFlag = flag != 0;
                std::uint32_t const b = PackDirective(d);
                DirectiveBits const u = UnpackDirective(b);
                Require(u.verb == Verb(v) && u.type == GroupType::Quest && u.objective == 2 && u.serial == 0xA5C3,
                    "verb, type, objective and serial round trip with the gather bits");
                if (Verb(v) == Verb::Exit)
                {
                    Require(((b >> 9) & 0x7Fu) == std::uint32_t(EndReason::NoProgress), "Exit: b9-15 is the end reason");
                    Require(u.reason == EndReason::NoProgress && u.gatherKind == 0 && !u.gatherFlag, "Exit: the reason, no gather bits");
                }
                else
                {
                    Require(((b >> 9) & 0xFu) == 0, "b9-12 stay 0 (T34)");
                    Require(((b >> 13) & 0x3u) == kind && ((b >> 15) & 0x1u) == flag, "b13-14 gatherKind, b15 gatherFlag");
                    Require(u.gatherKind == kind && u.gatherFlag == (flag != 0) && u.reason == EndReason::None,
                        "the gather bits round trip, no end reason");
                }
            }
    DirectiveBits w;
    w.verb = Verb::Enter;
    w.gatherKind = 0xFF;
    std::uint32_t const wb = PackDirective(w);
    Require(((wb >> 13) & 0x3u) == 3 && ((wb >> 15) & 0x1u) == 0 && ((wb >> 9) & 0xFu) == 0, "gatherKind is masked to b13-14");
    DirectiveBits x;
    x.verb = Verb::Exit;
    x.gatherKind = 3;
    x.gatherFlag = true;
    Require(((PackDirective(x) >> 9) & 0x7Fu) == 0, "an Exit packs no gather bits (reason None)");
    Require(UnpackDirective(PackDirective(x)).gatherKind == 0 && !UnpackDirective(PackDirective(x)).gatherFlag, "nor reads them");
}

void TestReasons()
{
    Require(std::string(EndReasonName(EndReason::ForeignGroup)) == "foreign_group" &&
        std::string(EndReasonName(EndReason::ExtLeft)) == "ext_left" &&
        std::string(EndReasonName(EndReason::DirectiveDropped)) == "directive_dropped", "end reason names for the log");
    // F13 (a): only the S7 dissolve reasons except turned_in are a QUEST attempt.
    Require(CountsAsQuestAttempt(EndReason::NoProgress) && CountsAsQuestAttempt(EndReason::RendezvousTimeout) &&
        CountsAsQuestAttempt(EndReason::LeaderStuck), "S7 reasons count as an attempt");
    Require(!CountsAsQuestAttempt(EndReason::TurnedIn), "turned_in is no attempt");
    Require(!CountsAsQuestAttempt(EndReason::AckTimeout) && !CountsAsQuestAttempt(EndReason::JoinFailed) &&
        !CountsAsQuestAttempt(EndReason::SwitchOff) && !CountsAsQuestAttempt(EndReason::ObjectiveDone),
        "manager and ADHOC reasons are no attempt");
    Require(FromLeave(ai::adhoc_group::Leave::LeaderOtherMap) == EndReason::LeaderOtherMap &&
        FromDissolve(ai::quest_groups::Dissolve::TooSmall) == EndReason::TooSmall, "legacy reasons map one to one");
    // F12 (a): the ack reason is uint8(Deny) 1-7, own reasons from 16.
    Require(std::string(AckReasonName(3)) == std::string(sv::DenyName(sv::Deny::Requester)), "1-7 = the supervisor's deny");
    Require(std::string(AckReasonName(kAckReasonStartZoneHold)) == "start_zone_hold" && kAckReasonStartZoneHold == 16,
        "16 = start_zone_hold (R8)");
    Require(std::string(AckReasonName(19)) == "gather_other_map" && std::string(AckReasonName(20)) == "no_open_group" &&
        std::string(AckReasonName(17)) == "reserved_17", "17/18 reserved, 19/20 named for T33");
    Require(ExitDone(mi::kAckApplied, 0) && ExitDone(mi::kAckRefused, std::uint8_t(sv::Deny::SameMode)) &&
        ExitDone(mi::kAckRefused, std::uint8_t(sv::Deny::PassiveHold)), "Exit done: 2, or 3 with SameMode / PassiveHold");
    Require(!ExitDone(mi::kAckRefused, std::uint8_t(sv::Deny::Requester)) && !ExitDone(mi::kAckReceived, 0), "other Exit answers fail");
}

void TestCandidate()
{
    World w;
    SetStatus(w, 1, 1000, 0.0f, 0.0f);
    SetEdge(w, 1, 1000);
    CandidateFacts c = Candidate(w.status[1], &w.edges[1], nullptr, true, false, 2000, 30000);
    Require(c.adhoc && !c.quest, "a fresh ungrouped bot with an open objective: an ADHOC candidate");
    c = Candidate(w.status[1], &w.edges[1], nullptr, true, false, 40000, 30000);
    Require(c.stale && !c.adhoc, "a stale status: no candidate");
    c = Candidate(w.status[1], &w.edges[1], nullptr, false, false, 2000, 30000);
    Require(c.noSupervisor && !c.adhoc, "F2 (a): no candidate without the supervisor");
    SetEdge(w, 1, 1000, 9, 5, 2);
    c = Candidate(w.status[1], &w.edges[1], nullptr, true, false, 2000, 30000);
    Require(!c.adhoc && !c.busy, "grouped: no candidate");
    SetEdge(w, 1, 1000);
    SetWish(w, 1, 1000, 300, 0.0f, 0.0f);
    c = Candidate(w.status[1], &w.edges[1], &w.wishes[1], true, false, 2000, 30000);
    Require(c.quest, "a fresh wish: a QUEST candidate");
    c = Candidate(w.status[1], &w.edges[1], &w.wishes[1], true, true, 2000, 30000);
    Require(!c.quest, "a blocked quest (attempts, cooldown): no QUEST candidate");
    SetStatus(w, 1, 1000, 0.0f, 0.0f, 100, 0, mi::kQuestIncomplete, 0, true);
    c = Candidate(w.status[1], &w.edges[1], &w.wishes[1], true, false, 2000, 30000);
    Require(c.zoneHold && !c.quest, "F14 (a): a start-zone hold is never a QUEST candidate");
}

// Types 0 (the default): the engine forms nothing, queues nothing, posts nothing, writes no line.
void TestTypesZero()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    r.types = 0;
    SetStatus(w, 1, 1000, 0.0f, 0.0f);
    SetStatus(w, 2, 1000, 10.0f, 0.0f);
    SetEdge(w, 1, 1000);
    SetEdge(w, 2, 1000);
    for (std::uint32_t t = 1000; t <= 200000; t += 1000)
    {
        Refresh(w, t);
        Run(e, w, r, io, t);
    }
    Require(io.joins.empty() && io.leaves.empty() && io.posts.empty(), "Types 0: no op, no directive");
    Require(io.lines.empty(), "Types 0: no line (no [GroupMgr] minute either)");
    Require(!e.HasGroups() && !e.View().Any(), "Types 0: the registry and the view stay empty");
    // An owned bot in a bot-only group is not touched either (F4 needs Types).
    SetEdge(w, 1, 201000, 50, 1, 2);
    SetEdge(w, 2, 201000, 50, 1, 2);
    Run(e, w, r, io, 201000);
    Require(io.leaves.empty(), "Types 0: no foreign_group dissolve");
}

void TestAdhocAcked()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t const t1 = FormAdhocPair(e, w, r, io, 1000);
    Require(e.View().Any(), "the view holds the members");
    ViewEntry v;
    Require(e.View().Find(1, v) && v.coreGroupId == 77 && v.questRole == 0, "an ADHOC member: managed, no QUEST role");
    Require(e.View().KeyOf(77, v) && v.questId == 100 && v.objective == 0, "the group's key by its core id (ReadKey)");
    // Pass order (M15): the ack drained in the same pass as the deadline check counts, no timeout.
    std::uint32_t const t2 = Tick(e, w, r, io, t1, t1 + kAckTimeoutMs) + 1000;
    Require(e.Total(Cnt::AckTimeout) == 0, "no timeout at exactly kAckTimeoutMs");
    Refresh(w, t2);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t2);
    Require(e.Total(Cnt::AckApp) == 2 && e.Total(Cnt::AckTimeout) == 0, "acks before deadlines: acked, no timeout");
    Require(e.Total(Cnt::Formed) == 1, "two acked members: the group is formed");
    Require(io.CountLines("[GroupMgr] event=formed") == 1, "one formed line");
    // A stale ack (an old seq) is counted, nothing else.
    Refresh(w, t2 + 1000);
    w.acks.push_back(AckFor(1, 999999, mi::kAckRefused, 3));
    Run(e, w, r, io, t2 + 1000);
    Require(e.Total(Cnt::AckStale) == 1 && e.Groups().size() == 1, "an ack of an unknown seq: ack_stale only");
}

// No supervisor answers (no PostDirectiveAck caller in this pair): every Enter times out, the group ends cleanly.
void TestAckTimeoutFailClosed()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs + 1000);
    Require(e.Total(Cnt::AckTimeout) == 2, "both Enters time out (fail closed)");
    Require(e.TotalLeave(EndReason::AckTimeout) == 2, "ack_timeout booked per member");
    Require(Posts(io, Verb::Exit) == 2, "an Exit for each delivered Enter");
    Require(io.leaves.size() == 1, "one leave op per pass (budget)");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[0].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    Run(e, w, r, io, t);
    Require(io.leaves.size() == 2, "the second leave in the next pass");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[1].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Stale, go::Verdict::DropAlreadyLeft));
    SetEdge(w, 1, t);
    SetEdge(w, 2, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Exit), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Exit), mi::kAckRefused, std::uint8_t(sv::Deny::SameMode)));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Left) == 2 && e.Groups().empty(), "both left (executed, already left): the group is gone");
    Require(io.CountLines("[GroupMgr] event=dissolved") == 1, "one dissolved line");
    Require(!e.HasGroups() && !e.View().Any(), "exits answered: nothing held, the call site may stop");
}

// M7: the join clock starts at Execute; a queued join without an outcome never times out.
void TestJoinClock()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    SetStatus(w, 1, 1000, 0.0f, 0.0f);
    SetStatus(w, 2, 1000, 10.0f, 0.0f);
    SetEdge(w, 1, 1000);
    SetEdge(w, 2, 1000);
    Run(e, w, r, io, 1000);
    for (std::uint32_t t = 2000; t <= 1000 + 3 * kJoinConfirmMs; t += 1000)
    {
        Refresh(w, t);
        Run(e, w, r, io, t);
    }
    Require(e.Total(Cnt::JoinFailed) == 0 && io.joins.size() == 1, "pending join: no clock, no second join (M8)");
    std::uint32_t t = 1000 + 3 * kJoinConfirmMs + 1000;
    w.outcomes.push_back(Outcome(io.joins[0].invitee, io.joins[0].inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
    Run(e, w, r, io, t);
    for (t += 1000; t <= 1000 + 4 * kJoinConfirmMs + 2000; t += 1000)
    {
        Refresh(w, t);
        Run(e, w, r, io, t);
    }
    Require(e.Total(Cnt::JoinFailed) == 1, "executed, never confirmed: join_failed after kJoinConfirmMs");
    // A failed join op: the member ends without a leave op.
    Engine e2;
    World w2;
    FakeIo io2;
    SetStatus(w2, 1, 1000, 0.0f, 0.0f);
    SetStatus(w2, 2, 1000, 10.0f, 0.0f);
    SetEdge(w2, 1, 1000);
    SetEdge(w2, 2, 1000);
    Run(e2, w2, r, io2, 1000);
    Refresh(w2, 2000);
    w2.outcomes.push_back(Outcome(io2.joins[0].invitee, io2.joins[0].inviter, go::OpKind::Join, go::ManagerOpResult::Failed));
    Run(e2, w2, r, io2, 2000);
    Refresh(w2, 3000);
    Run(e2, w2, r, io2, 3000);
    Require(e2.Total(Cnt::JoinFailed) == 1 && io2.leaves.empty() && io2.posts.empty(), "a failed join: no leave, no directive");
}

// M15: a world hitch (15 s between passes at a 1 s interval) ends no deadline.
void TestGapRule()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t += 15000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::GapSuspend) == 1 && e.Total(Cnt::AckTimeout) == 0, "a 15 s gap: gap_suspend, no ack timeout");
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs + 1000);
    Require(e.Total(Cnt::AckTimeout) == 2, "the deadline runs on after the gap");
}

// M16: a resume (> 120 s off) keeps the registry, restarts the anchors and ends nothing in that pass.
void TestResume()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t += 200000;
    // The caller cleared its tables on the resume (DrainInbox): no snapshot in this pass and the next ones.
    w.status.clear();
    w.edges.clear();
    w.wishes.clear();
    Run(e, w, r, io, t, true);
    Require(e.Total(Cnt::AckTimeout) == 0 && e.Groups().size() == 1, "resume pass: no timeout, no member forgotten");
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs / 2);
    Require(e.Total(Cnt::AckTimeout) == 0 && e.Groups().size() == 1, "the anchors restarted at the resume, silent not yet");
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs);
    Require(e.Total(Cnt::AckTimeout) == 2, "then the deadline ends them");
}

// R10: an Enter the supervisor's postbox does not take ends the member at once (directive_dropped), no ack wait, no Exit.
void TestDirectiveDropped()
{
    Engine e;
    World w;
    FakeIo io;
    io.postOk = false;
    Rules const r = AdhocRules();
    SetStatus(w, 1, 1000, 0.0f, 0.0f);
    SetStatus(w, 2, 1000, 10.0f, 0.0f);
    SetEdge(w, 1, 1000);
    SetEdge(w, 2, 1000);
    Run(e, w, r, io, 1000);
    Refresh(w, 2000);
    w.outcomes.push_back(Outcome(io.joins[0].invitee, io.joins[0].inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, 1, 2000, 77, io.joins[0].inviter, 2);
    SetEdge(w, 2, 2000, 77, io.joins[0].inviter, 2);
    Run(e, w, r, io, 2000);
    Require(e.Total(Cnt::DirDropped) == 2 && e.TotalLeave(EndReason::DirectiveDropped) == 2, "both Enters dropped: directive_dropped");
    Require(io.posts.empty() && e.Total(Cnt::DirSent) == 0, "nothing delivered, no Exit owed");
    Require(io.leaves.size() == 1, "the leave op follows at once (fail closed)");
}

// F8 (a): a refused Exit goes once more in a later pass, then the bot is blocked (exit_failed).
void TestExitRetry()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs + 1000);
    std::uint32_t const first = SeqOf(io, 1, Verb::Exit);
    Require(first != 0, "the first Exit went out");
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, first, mi::kAckRefused, std::uint8_t(sv::Deny::Requester)));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::ExitPending) == 1 && SeqOf(io, 1, Verb::Exit) == first, "a refused Exit: exit_pending, not resent in that pass");
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    std::uint32_t const second = SeqOf(io, 1, Verb::Exit);
    Require(second != first, "the second Exit goes out in the next pass");
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, second, mi::kAckRefused, std::uint8_t(sv::Deny::Requester)));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::ExitFailed) == 1 && io.CountLines("[GroupMgr] event=exit_failed bot=1") == 1, "twice refused: exit_failed");
    Require(e.Bots().count(1) && e.Bots().at(1).blockedUntilSec > 0, "the bot stays blocked (no candidate) for kExitBlockSec");
}

// 2.8: Types back to 0 ends every group (switch_off), one op per pass; HasGroups keeps the pass until then.
void TestSwitchOff()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t);
    r.types = 0;
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    Require(e.TotalLeave(EndReason::SwitchOff) == 2 && Posts(io, Verb::Exit) == 2, "switch off: every member ends with an Exit");
    Require(io.leaves.size() == 1 && e.HasGroups(), "one leave per pass, the registry still holds the group");
}

// F4 (a): an owned bot in an existing bot-only group is taken out (foreign_group); a group with an unseen member is not.
void TestForeignGroup()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    SetStatus(w, 1, 1000, 0.0f, 0.0f, 0);
    SetStatus(w, 2, 1000, 10.0f, 0.0f, 0);
    SetEdge(w, 1, 1000, 50, 1, 2);
    SetEdge(w, 2, 1000, 50, 1, 2);
    SetStatus(w, 3, 1000, 500.0f, 0.0f, 0);
    SetEdge(w, 3, 1000, 60, 3, 2);   // a member that posts no edge (a real player or the other cohort)
    Run(e, w, r, io, 1000);
    Require(e.Total(Cnt::Foreign) == 2 && e.TotalLeave(EndReason::ForeignGroup) == 2, "a bot-only group: each owned member to leave");
    Require(io.leaves.size() == 1 && io.leaves[0].groupId == 50, "one leave op per pass (budget)");
    Require(io.CountLines("[GroupMgr] event=foreign core=50") == 2, "a foreign line per member");
    Require(e.Total(Cnt::SkipUnknown) == 1, "a group with an unseen member: skip_unknown, no leave");
    Refresh(w, 2000);
    Run(e, w, r, io, 2000);
    Require(io.leaves.size() == 2 && io.leaves[1].groupId == 50 && io.leaves[1].bot != io.leaves[0].bot, "the second member next pass");
    Require(e.Total(Cnt::Foreign) == 2, "no repeat while the leave is out (kLeaveConfirmMs)");
    Engine e2;
    FakeIo io2;
    io2.s7.push_back(1);
    io2.s7.push_back(2);
    Run(e2, w, r, io2, 2000);
    Require(io2.leaves.empty() && e2.Total(Cnt::SkipS7) == 2, "S7 owns the bots: skip_s7, no leave");
}

// F13 (a): a QUEST group that ends on an S7 reason counts an attempt; a manager reason only sets the cooldown.
void TestQuestAttempts()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    // (a) the Enters time out: no attempt, the retry cooldown.
    {
        Engine e;
        World w;
        FakeIo io;
        SetStatus(w, 1, 1000, 0.0f, 0.0f, 300, -1);
        SetStatus(w, 2, 1000, 100.0f, 0.0f, 300, -1);
        SetEdge(w, 1, 1000);
        SetEdge(w, 2, 1000);
        SetWish(w, 1, 1000, 300, 0.0f, 0.0f);
        SetWish(w, 2, 1000, 300, 100.0f, 0.0f);
        Run(e, w, r, io, 1000);
        Require(io.joins.size() == 1 && io.joins[0].type == GroupType::Quest && io.joins[0].questId == 300, "QUEST: a join for the wish");
        std::uint32_t const inviter = io.joins[0].inviter;
        std::uint32_t const invitee = io.joins[0].invitee;
        Refresh(w, 2000);
        w.outcomes.push_back(Outcome(invitee, inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, invitee, 2000, 88, inviter, 2);
        SetEdge(w, inviter, 2000, 88, inviter, 2);
        Run(e, w, r, io, 2000);
        ViewEntry v;
        Require(e.View().Find(inviter, v) && v.questRole == 2 && e.View().Find(invitee, v) && v.questRole == 1,
            "the S7 role mirror: leader 2, follower 1 (3.6)");
        std::uint32_t const t = Tick(e, w, r, io, 2000, 2000 + kAckTimeoutMs + 1000);
        Require(e.TotalLeave(EndReason::AckTimeout) == 2, "QUEST: the Enters time out");
        std::uint32_t const nowSec = SecOf(w, t);
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0, "ack_timeout: no QUEST attempt");
        Require(e.QuestCooldown(1, 300, nowSec), "ack_timeout: the retry cooldown only");
    }
    // (b) acked, never gathered (100 yd apart): rendezvous_timeout after RendezvousMinutes counts an attempt.
    {
        Engine e;
        World w;
        FakeIo io;
        SetStatus(w, 1, 1000, 0.0f, 0.0f, 300, -1);
        SetStatus(w, 2, 1000, 100.0f, 0.0f, 300, -1);
        SetEdge(w, 1, 1000);
        SetEdge(w, 2, 1000);
        SetWish(w, 1, 1000, 300, 0.0f, 0.0f);
        SetWish(w, 2, 1000, 300, 100.0f, 0.0f);
        Run(e, w, r, io, 1000);
        std::uint32_t const inviter = io.joins[0].inviter;
        std::uint32_t const invitee = io.joins[0].invitee;
        Refresh(w, 2000);
        w.outcomes.push_back(Outcome(invitee, inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, invitee, 2000, 88, inviter, 2);
        SetEdge(w, inviter, 2000, 88, inviter, 2);
        Run(e, w, r, io, 2000);
        Refresh(w, 3000);
        w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
        Run(e, w, r, io, 3000);
        Require(e.Total(Cnt::Formed) == 1, "QUEST group formed");
        std::uint32_t t = 3000;
        for (std::uint32_t i = 0; i < r.timers.rendezvousMinutes * 60 + 5 && e.TotalLeave(EndReason::RendezvousTimeout) == 0; ++i)
        {
            t += 1000;
            Refresh(w, t);
            Run(e, w, r, io, t);
        }
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 2, "never gathered: rendezvous_timeout");
        Require(e.QuestAttempts(1, 300) == 1 && e.QuestAttempts(2, 300) == 1, "an S7 reason: one attempt per member");
    }
}

// WS30-ELITE-QUEST-01 E4 (QuestElite.Defer): the form floor reaches the engine only through Rules (GroupManager.cpp hands it
// PlayerbotAI::EliteMayForm with the key on). Null = the old forming; a refused bucket forms nothing and counts once per
// clock minute; with a cohort mode the bucket key splits the cohorts (odd / even guid never share a group).
bool FloorNeedsThree(std::uint32_t questId, std::uint32_t, std::uint32_t size, std::uint32_t)
{
    return questId != 300 || size >= 3;
}

void TestEliteFormFloor()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    auto two = [](World& w, std::uint32_t a, std::uint32_t b) {
        SetStatus(w, a, 1000, 0.0f, 0.0f, 300, -1);
        SetStatus(w, b, 1000, 100.0f, 0.0f, 300, -1);
        SetEdge(w, a, 1000);
        SetEdge(w, b, 1000);
        SetWish(w, a, 1000, 300, 0.0f, 0.0f);
        SetWish(w, b, 1000, 300, 100.0f, 0.0f);
    };
    // (a) no floor (key 0): the pair forms as before.
    {
        Engine e;
        World w;
        FakeIo io;
        two(w, 1, 2);
        Run(e, w, r, io, 1000);
        Require(io.joins.size() == 1 && io.joins[0].questId == 300 && io.eliteRefused.empty(), "E4 off: the pair forms");
    }
    // (b) the floor refuses a pair: no join; form_refused once in the clock minute, again in the next one.
    {
        Rules rf = r;
        rf.eliteFormOk = &FloorNeedsThree;
        Engine e;
        World w;
        FakeIo io;
        two(w, 1, 2);
        std::uint32_t t = 1000;
        Run(e, w, rf, io, t);
        for (int i = 0; i < 10; ++i)
        {
            t += 1000;
            Refresh(w, t);
            Run(e, w, rf, io, t);
        }
        Require(io.joins.empty(), "E4: a refused pair forms no group");
        Require(io.eliteRefused.size() == 1 && io.eliteRefused[0] != 0, "E4: form_refused once per bucket and minute");
        // One pass per second up to the seconds clock 100025 (the next clock minute starts at 100020): no gap for the engine.
        t = Tick(e, w, rf, io, t, 26000);
        Require(io.eliteRefused.size() == 2 && io.joins.empty(), "E4: counted again in the next minute, still not formed");
        // A third bot in reach: the formation of three passes the floor and forms.
        SetStatus(w, 3, t, 50.0f, 0.0f, 300, -1);
        SetEdge(w, 3, t);
        SetWish(w, 3, t, 300, 50.0f, 0.0f);
        t += 1000;
        Refresh(w, t);
        Run(e, w, rf, io, t);
        Require(!io.joins.empty() && io.joins[0].questId == 300, "E4: three bots pass the floor and form");
    }
    // (c) cohort split: an odd and an even bot never share a bucket; two odd bots form.
    {
        Rules rc = r;
        rc.eliteCohortSplit = true;
        Engine e;
        World w;
        FakeIo io;
        two(w, 1, 2);
        Run(e, w, rc, io, 1000);
        Require(io.joins.empty(), "cohort split: odd + even form no group");
        Engine e2;
        World w2;
        FakeIo io2;
        two(w2, 1, 3);
        Run(e2, w2, rc, io2, 1000);
        Require(io2.joins.size() == 1 && io2.joins[0].questId == 300, "cohort split: two odd bots form");
    }
    // (d) OB-10 Q2: with the wish skip on, a refused bucket locks all its bots on the quest (own store, no attempt), the view
    // lists the pairs, so the bot side (ReadWish) wishes its next waiting quest (400 here), which forms. Wish skip off: no lock.
    for (bool const skip : { false, true })
    {
        Rules rl = r;
        rl.eliteFormOk = &FloorNeedsThree;
        rl.wishSkipBlocked = skip;
        Engine e;
        World w;
        FakeIo io;
        two(w, 1, 2);
        Run(e, w, rl, io, 1000);
        Require(io.joins.empty() && io.eliteRefused.size() == 1, "Q2: the bucket is refused");
        Require(io.eliteLocked.size() == (skip ? 2u : 0u), "Q2: both bots locked only with the wish skip on");
        Require(e.View().BlockedForBot(1, 300) == skip && e.View().BlockedForBot(2, 300) == skip, "Q2: the view lists the pairs");
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0, "Q2: no attempt charged");
        if (!skip)
            continue;
        // The bot side skips the listed 300 and wishes its next waiting quest.
        SetWish(w, 1, 2000, 400, 0.0f, 0.0f);
        SetWish(w, 2, 2000, 400, 100.0f, 0.0f);
        Refresh(w, 2000);
        Run(e, w, rl, io, 2000);
        Require(io.joins.size() == 1 && io.joins[0].questId == 400, "Q2: the next waiting quest forms");
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0, "Q2: still no attempt on the refused quest");
    }
    // (e) OB-10 Q2 option 1, aligned expiry: a lock ends at the next multiple of the retry cooldown, never 0 s on a boundary.
    Require(EliteLockUntil(100000, 60) == 100020 && EliteLockUntil(100020, 60) == 100080 &&
        EliteLockUntil(100079, 60) == 100080 && EliteLockUntil(100000, 0) == 100000,
        "EliteLockUntil: the next boundary, a boundary locks to the next one, cooldown 0 = no lock");
    auto addBot = [](World& w, std::uint32_t low, std::uint32_t t, float x) {
        SetStatus(w, low, t, x, 0.0f, 300, -1);
        SetEdge(w, low, t);
        SetWish(w, low, t, 300, x, 0.0f);
    };
    Rules ra = r;
    ra.eliteFormOk = &FloorNeedsThree;
    ra.wishSkipBlocked = true;
    ra.retryCooldownMinutes = 1;   // boundaries every 60 s: seconds clock 100020, 100080, ...
    // Two staggered pairs: refused 10 s apart, both locked to the same boundary, then the four bots form one group there
    // (with now + cooldown the pairs would come back at 100060 / 100070 and never pool).
    {
        Engine e;
        World w;
        FakeIo io;
        two(w, 1, 2);
        Run(e, w, ra, io, 1000);   // seconds clock 100000
        Require(io.joins.empty() && e.View().BlockedForBot(1, 300) && e.View().BlockedForBot(2, 300),
            "staggered: the first pair is refused and locked");
        std::uint32_t t = Tick(e, w, ra, io, 1000, 10000);
        addBot(w, 3, t + 1000, 50.0f);
        addBot(w, 4, t + 1000, 25.0f);
        t = Tick(e, w, ra, io, t, 11000);   // 100010
        Require(io.joins.empty() && e.View().BlockedForBot(3, 300) && e.View().BlockedForBot(4, 300),
            "staggered: the second pair is refused and locked");
        t = Tick(e, w, ra, io, t, 20000);   // 100019
        Require(io.joins.empty() && e.View().BlockedForBot(1, 300) && e.View().BlockedForBot(3, 300),
            "staggered: both pairs still locked before the boundary");
        t = Tick(e, w, ra, io, t, 21000);   // 100020 = the boundary
        Require(!io.joins.empty(), "staggered: both pairs unlock at the same boundary and form");
        for (auto const& j : io.joins)
            Require(j.questId == 300 && j.inviter == io.joins[0].inviter, "staggered: one group of the four bots");
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(3, 300) == 0, "staggered: no attempt charged by the locks");
    }
    // A refusal exactly on a boundary (100020 % 60 == 0) locks to the next boundary, not for 0 s.
    {
        Engine e;
        World w;
        FakeIo io;
        Run(e, w, ra, io, 1000);   // seconds clock origin 100000, no bots
        std::uint32_t t = Tick(e, w, ra, io, 1000, 20000);
        addBot(w, 1, t + 1000, 0.0f);
        addBot(w, 2, t + 1000, 100.0f);
        t = Tick(e, w, ra, io, t, 21000);   // 100020
        Require(io.joins.empty() && e.View().BlockedForBot(1, 300) && e.View().BlockedForBot(2, 300),
            "boundary: a refusal on the boundary is locked (not 0 s)");
        t = Tick(e, w, ra, io, t, 80000);   // 100079
        Require(io.joins.empty() && e.View().BlockedForBot(1, 300), "boundary: locked up to the next boundary");
    }
}

// OB-10 note on #984: a Status lost to a full ring leaves the old wish behind. A wish older than WishFreshMs (1.5 periods)
// is no wish, even while it is younger than kStaleMs; a wish of the latest period forms as before.
void TestWishLeftover()
{
    Require(WishFreshMs(10) == 15000 && WishFreshMs(0) == 0, "WishFreshMs: 1.5 status periods");
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    Engine e;
    World w;
    FakeIo io;
    SetWish(w, 1, 1000, 300, 0.0f, 0.0f);
    SetWish(w, 2, 1000, 300, 100.0f, 0.0f);
    SetStatus(w, 1, 20000, 0.0f, 0.0f, 300, -1);
    SetStatus(w, 2, 20000, 100.0f, 0.0f, 300, -1);
    SetEdge(w, 1, 20000);
    SetEdge(w, 2, 20000);
    Run(e, w, r, io, 20000);
    Require(io.joins.empty(), "a 19 s old wish (status period 10 s) forms no QUEST group");
    SetWish(w, 1, 21000, 300, 0.0f, 0.0f);
    SetWish(w, 2, 21000, 300, 100.0f, 0.0f);
    Refresh(w, 21000);
    Run(e, w, r, io, 21000);
    Require(io.joins.size() == 1 && io.joins[0].type == GroupType::Quest, "a wish of the latest period forms as before");
}

// The minute lines: fixed fields, only while Types != 0 or the registry holds anything.
void TestMinuteLine()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    for (std::uint32_t t = 1000; t <= 62000; t += 1000)
        Run(e, w, r, io, t);
    Require(io.CountLines("[GroupMgr] minute types=1 passes=") == 1, "one minute line with the type stand first");
    Require(io.CountLines("[GroupMgr] minute2 leave_quest_turned_in=0") == 1, "one minute2 line, every reason, 0 included");
    Require(io.CountLines(" owned=0") == 1 && io.CountLines(" lines_dropped=0") == 1, "stands and the line budget field");
    // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): wish_blocked appended at the end, after owned (no wish: 0).
    Require(io.CountLines(" owned=0 wish_blocked=0") == 1, "wish_blocked appended after owned (no wish: 0)");
    char buf[2048];
    MinuteCounts m;
    Stands s;
    Require(FormatMinute(buf, sizeof(buf), m, s) > 0 && std::strlen(buf) < 1024, "the minute line stays far below 4096 characters");
    Require(FormatMinute2(buf, sizeof(buf), m) > 0 && std::strlen(buf) < 1024, "minute2 too");
}

// 32-bit ms wrap: the deadlines measure by unsigned difference.
void TestWrap()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t const t0 = 0xFFFFFFFFu - 1500u;
    std::uint32_t t = FormAdhocPair(e, w, r, io, t0);
    t = Tick(e, w, r, io, t, t + 2000);   // wraps
    Require(t < 1000000, "the ms clock wrapped");
    Require(e.Total(Cnt::AckTimeout) == 0 && e.Total(Cnt::GapSuspend) == 0, "over the wrap: no false timeout, no false gap");
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs);
    Require(e.Total(Cnt::AckTimeout) == 2, "the timeout still fires after the wrap");
}

Rules QuestRulesOnly()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    return r;
}

// Bots 1 and 2 with a wish for quest 300 (objective as given), 100 yd apart; pass 1 forms the QUEST group and queues the join.
void SetQuestPair(World& w, std::uint32_t t, std::int8_t objective)
{
    SetStatus(w, 1, t, 0.0f, 0.0f, 300, objective);
    SetStatus(w, 2, t, 100.0f, 0.0f, 300, objective);
    SetEdge(w, 1, t);
    SetEdge(w, 2, t);
    SetWish(w, 1, t, 300, 0.0f, 0.0f);
    SetWish(w, 2, t, 300, 100.0f, 0.0f);
}

// F13 (a): a QUEST group that never got going (the follower's join refused at push, or its Enter refused) ends as join_stale:
// no attempt for anybody, only the retry cooldown (too_small would charge the leader; MaxAttempts would lock it out).
void TestFormingNoAttempt()
{
    Rules const r = QuestRulesOnly();
    {
        Engine e;
        World w;
        FakeIo io;
        io.joinOk = false;
        SetQuestPair(w, 1000, -1);
        Run(e, w, r, io, 1000);
        Require(e.TotalLeave(EndReason::OpRefused) == 1, "forming: the follower's join refused at push (op_refused)");
        Tick(e, w, r, io, 1000, 3000);
        Require(e.TotalLeave(EndReason::JoinStale) == 1 && e.TotalLeave(EndReason::TooSmall) == 0,
            "forming: the leader left alone ends as join_stale, not too_small");
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0, "forming: no QUEST attempt (F13 (a))");
        Require(e.Groups().empty(), "forming: the group is gone");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        SetQuestPair(w, 1000, -1);
        Run(e, w, r, io, 1000);
        std::uint32_t const leader = io.joins[0].inviter;
        std::uint32_t const follower = io.joins[0].invitee;
        Refresh(w, 2000);
        w.outcomes.push_back(Outcome(follower, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, follower, 2000, 88, leader, 2);
        SetEdge(w, leader, 2000, 88, leader, 2);
        Run(e, w, r, io, 2000);
        Refresh(w, 3000);
        w.acks.push_back(AckFor(leader, SeqOf(io, leader, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(follower, SeqOf(io, follower, Verb::Enter), mi::kAckRefused, std::uint8_t(sv::Deny::PassiveHold)));
        Run(e, w, r, io, 3000);
        Require(e.TotalLeave(EndReason::AckRefused) == 1, "forming: the follower's Enter refused (PASSIVE passive_hold)");
        Require(e.TotalLeave(EndReason::JoinStale) == 1 && e.TotalLeave(EndReason::TooSmall) == 0,
            "forming: the acked leader alone ends as join_stale");
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0, "forming: a PASSIVE refusal charges no attempt");
    }
}

// twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1; QuestGroups.Manager.WishSkipBlocked): the bot side (ManagerFacts.cpp
// ReadWish) emulated - the bot holds quests 300 and 400 and wishes the first one (lowest id, BetterWish's order for normal
// quests) that the view does not block for it; skip false = the old wish.
std::uint32_t WishAfterSkip(Engine const& e, std::uint32_t low, bool skip)
{
    std::uint32_t const held[2] = { 300, 400 };
    for (std::uint32_t q : held)
        if (!skip || !e.View().BlockedForBot(low, q))
            return q;
    return 0;
}

// twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the registry holds a QUEST group on the quest.
bool HasQuestGroup(Engine const& e, std::uint32_t questId)
{
    for (auto const& entry : e.Groups())
        if (entry.second.type == GroupType::Quest && entry.second.questId == questId)
            return true;
    return false;
}

// twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the view lists the (bot, quest) pairs the manager blocks, only with the key
// on; a bot whose first waiting quest failed is a QUEST candidate for its second one in the next pass; key off = as before.
void TestWishSkipBlocked()
{
    // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the view alone - an empty publish lists nothing (no lock while off), a
    // sorted list hits and misses, an empty one clears it.
    {
        ManagedView v;
        std::vector<std::uint64_t> keys;
        v.PublishBlocked(keys);
        Require(!v.AnyBlocked() && !v.BlockedForBot(1, 300), "wish skip view: an empty publish (key off) lists nothing");
        keys.push_back(ai::quest_groups::BlockKey(2, 300));
        keys.push_back(ai::quest_groups::BlockKey(1, 300));
        ai::quest_groups::SortBlockKeys(keys);
        v.PublishBlocked(keys);
        Require(keys.empty(), "wish skip view: the publish takes the list, the scratch comes back empty");
        Require(v.AnyBlocked() && v.BlockedForBot(1, 300) && v.BlockedForBot(2, 300), "wish skip view: hit");
        Require(!v.BlockedForBot(1, 400) && !v.BlockedForBot(3, 300) && !v.BlockedForBot(1, 0), "wish skip view: miss");
        v.PublishBlocked(keys);
        Require(!v.AnyBlocked() && !v.BlockedForBot(1, 300), "wish skip view: an empty publish after a list clears it");
    }
    for (int on = 0; on < 2; ++on)
    {
        bool const key = on != 0;
        Rules r = QuestRulesOnly();
        r.wishSkipBlocked = key;
        Engine e;
        World w;
        FakeIo io;
        // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the first QUEST group on 300 fails while forming
        // (TestFormingNoAttempt): both bots get the retry cooldown on 300.
        io.joinOk = false;
        SetQuestPair(w, 1000, -1);
        Run(e, w, r, io, 1000);
        Require(e.TotalLeave(EndReason::OpRefused) == 1, "wish skip: the QUEST group on 300 fails (op_refused)");
        std::uint32_t t = Tick(e, w, r, io, 1000, 5000);
        Require(e.Groups().empty() && e.Bots().empty(), "wish skip: the failed group is gone, no bot held");
        std::uint32_t const sec = SecOf(w, t);
        Require(e.QuestCooldown(1, 300, sec) && e.QuestCooldown(2, 300, sec), "wish skip: both bots blocked on 300 (retry cooldown)");
        Require(e.View().AnyBlocked() == key && e.View().BlockedForBot(1, 300) == key && e.View().BlockedForBot(2, 300) == key,
            "wish skip: the view lists the blocked pairs only with the key on");
        Require(!e.View().BlockedForBot(1, 400) && !e.View().BlockedForBot(2, 400), "wish skip: a quest without a block is not listed");
        // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the bots post their next wish (ReadWish skips what the view blocks).
        io.joinOk = true;
        t += 1000;
        SetWish(w, 1, t, WishAfterSkip(e, 1, key), 0.0f, 0.0f);
        SetWish(w, 2, t, WishAfterSkip(e, 2, key), 100.0f, 0.0f);
        Refresh(w, t);
        Run(e, w, r, io, t);
        if (key)
            Require(HasQuestGroup(e, 400) && !HasQuestGroup(e, 300), "wish skip key on: the second waiting quest forms in one pass");
        else
            Require(e.Groups().empty(), "wish skip key off: the blocked wish keeps both bots out of the QUEST pool (as before)");
        // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the pairs come from the stores, not from the wish - still listed
        // while 400 is the wish. op_refused is a manager reason: the block lives in questCooldown_ (no queue entry, no
        // attempt), which the queue sweep never touches; TestWishSkipQueueHold covers the queue store's hold.
        t = Tick(e, w, r, io, t, t + 5000);
        Require(e.View().BlockedForBot(1, 300) == key && e.View().BlockedForBot(2, 300) == key,
            "wish skip: still listed while another quest is the wish (questCooldown_)");
        t = Tick(e, w, r, io, t, t + 700000);
        Require(e.View().BlockedForBot(1, 300) == key && e.View().BlockedForBot(2, 300) == key,
            "wish skip: a questCooldown_ block (manager reason) still listed after 700 s (cooldown 30 min)");
        Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0,
            "wish skip: a manager reason charges no attempt, nor does the skip");
        // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): wish_blocked counts the blocked wishes with the key on or off (the
        // passes right after the failure still post the wish 300); at least one minute line is not 0.
        Require(io.CountLines(" wish_blocked=0") < io.CountLines("[GroupMgr] minute types="),
            "wish skip: wish_blocked counts the blocked wishes (key on and off)");
    }
}

// twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): an S7 attempt reason (rendezvous_timeout, TestQuestAttempts (b)) puts the
// block into the queue store (questQueue_.Failed with the hold). The bots wish nothing afterwards, so nothing marks the entry
// Seen again: the key on keeps it (listed while its cooldown runs, the attempt kept past the cooldown, so attempts add up);
// the key off drops it in the first sweep past 600 s unseen (the old rule, the attempt back to 0).
void TestWishSkipQueueHold()
{
    for (int on = 0; on < 2; ++on)
    {
        bool const key = on != 0;
        Rules r = QuestRulesOnly();
        r.wishSkipBlocked = key;
        Engine e;
        World w;
        FakeIo io;
        SetQuestPair(w, 1000, -1);
        Run(e, w, r, io, 1000);
        Require(io.joins.size() == 1 && io.joins[0].type == GroupType::Quest && io.joins[0].questId == 300,
            "wish skip hold: a join for the wish 300");
        std::uint32_t const inviter = io.joins[0].inviter;
        std::uint32_t const invitee = io.joins[0].invitee;
        Refresh(w, 2000);
        w.outcomes.push_back(Outcome(invitee, inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, invitee, 2000, 88, inviter, 2);
        SetEdge(w, inviter, 2000, 88, inviter, 2);
        Run(e, w, r, io, 2000);
        Refresh(w, 3000);
        w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
        Run(e, w, r, io, 3000);
        Require(e.Total(Cnt::Formed) == 1, "wish skip hold: QUEST group formed");
        std::uint32_t t = 3000;
        for (std::uint32_t i = 0; i < r.timers.rendezvousMinutes * 60 + 5 && e.TotalLeave(EndReason::RendezvousTimeout) == 0; ++i)
        {
            t += 1000;
            Refresh(w, t);
            Run(e, w, r, io, t);
        }
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 2, "wish skip hold: never gathered, rendezvous_timeout (S7 reason)");
        Require(e.QuestAttempts(1, 300) == 1 && e.QuestAttempts(2, 300) == 1, "wish skip hold: one attempt per member (queue store)");
        // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): from here on no wish (the skip), out of the core group.
        w.wishes.clear();
        SetEdge(w, 1, t);
        SetEdge(w, 2, t);
        std::uint32_t const failed = t;
        t = Tick(e, w, r, io, t, failed + 700000);
        if (key)
        {
            Require(e.QuestAttempts(1, 300) == 1 && e.QuestAttempts(2, 300) == 1,
                "wish skip hold key on: the queue entry stays past the 600 s sweep, unseen");
            Require(e.View().BlockedForBot(1, 300) && e.View().BlockedForBot(2, 300),
                "wish skip hold key on: the queue store's pair is listed after 700 s (cooldown 30 min)");
            t = Tick(e, w, r, io, t, failed + 2500000);
            Require(e.QuestAttempts(1, 300) == 1 && e.QuestAttempts(2, 300) == 1,
                "wish skip hold key on: the attempt kept past the cooldown + 600 s (attempts add up)");
            Require(!e.View().BlockedForBot(1, 300) && !e.View().BlockedForBot(2, 300),
                "wish skip hold key on: not listed once the cooldown ran out (below MaxAttempts the bot may wish it again)");
        }
        else
        {
            Require(e.QuestAttempts(1, 300) == 0 && e.QuestAttempts(2, 300) == 0,
                "wish skip hold key off: the entry goes in the sweep after 600 s unseen (old rule, attempts back to 0)");
            Require(!e.View().AnyBlocked(), "wish skip hold key off: nothing listed");
        }
    }
}

// 3.1: a QUEST group publishes objective -1 for its key (ReadKey then sums every objective); the Enter keeps the objective.
void TestQuestViewKey()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = QuestRulesOnly();
    SetQuestPair(w, 1000, 2);
    Run(e, w, r, io, 1000);
    std::uint32_t const leader = io.joins[0].inviter;
    std::uint32_t const follower = io.joins[0].invitee;
    Refresh(w, 2000);
    w.outcomes.push_back(Outcome(follower, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, follower, 2000, 88, leader, 2);
    SetEdge(w, leader, 2000, 88, leader, 2);
    Run(e, w, r, io, 2000);
    ViewEntry v;
    Require(e.View().KeyOf(88, v) && v.questId == 300 && v.objective == -1, "QUEST key: the quest, objective -1 (all objectives)");
    Require(!io.posts.empty() && UnpackDirective(io.posts[0].second.b).objective == 2, "the Enter still carries the leader's objective");
}

// 2.3 Ende: a leave's outcome comes before the bot's next edge. Its old edge names the group it left: no orphan leave while the
// group is open, no foreign_group after it is gone; the next edge (another group) releases the hold.
void TestLeaveEdgeLag()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t = Tick(e, w, r, io, t, t + kAckTimeoutMs + 1000);
    Require(io.leaves.size() == 1, "fail closed: the first leave");
    std::uint32_t const first = io.leaves[0].bot;
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(first, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Orphan) == 0 && e.TotalLeave(EndReason::Orphan) == 0, "the left bot's old edge starts no orphan leave");
    Require(io.leaves.size() == 2 && io.leaves[1].bot != first, "the budget goes to the second member's leave");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[1].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    Run(e, w, r, io, t);
    t = Tick(e, w, r, io, t, t + 3000);   // the group is swept, both old edges still name core 77 (2 of 2 members)
    Require(e.Groups().empty() && e.Total(Cnt::Foreign) == 0 && e.TotalLeave(EndReason::ForeignGroup) == 0,
        "old edges of a dissolved manager group: no foreign_group");
    Require(io.leaves.size() == 2 && io.CountLines("action=dissolve") == 0, "no stray leave, no foreign line");
    t += 1000;
    SetEdge(w, 1, t);
    SetEdge(w, 2, t);
    Run(e, w, r, io, t);
    Require(e.Bots().at(1).outGroupId == 0 && e.Bots().at(2).outGroupId == 0, "the next edge (no group) confirms the leave");
}

// M15: steps (2) and (3) run before the gap rule - a clock they set in the hitch pass stays where it is.
void TestGapSameMs()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    SetStatus(w, 1, 1000, 0.0f, 0.0f);
    SetStatus(w, 2, 1000, 10.0f, 0.0f);
    SetEdge(w, 1, 1000);
    SetEdge(w, 2, 1000);
    Run(e, w, r, io, 1000);
    std::uint32_t t = 16000;   // a 15 s hitch that also delivers the join's Execute
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.joins[0].invitee, io.joins[0].inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::GapSuspend) == 1 && e.Total(Cnt::JoinFailed) == 0, "the hitch pass: gap_suspend, no join_failed at once");
    t = Tick(e, w, r, io, t, t + kJoinConfirmMs);
    Require(e.Total(Cnt::JoinFailed) == 0, "the join clock runs from the hitch pass");
    t = Tick(e, w, r, io, t, t + 2000);
    Require(e.Total(Cnt::JoinFailed) == 1, "then join_failed after kJoinConfirmMs");
}

// M15 stale anchor: a 45 s hitch (no posts in between) makes no member silent and ends no group.
void TestGapStaleAnchor()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Formed) == 1, "formed");
    t += 45000;
    Run(e, w, r, io, t);   // every snapshot is 45 s old
    Require(e.Total(Cnt::GapSuspend) == 1 && io.CountLines("[GroupMgr] event=gap ms=45000 action=suspend") == 1, "gap line");
    Require(e.Groups().size() == 1 && e.TotalLeave(EndReason::TooSmall) == 0 && e.TotalLeave(EndReason::LeaderLost) == 0,
        "no member silent after the hitch: the group goes on");
    t = Tick(e, w, r, io, t, t + 5000);
    Require(e.Groups().size() == 1 && e.Groups().begin()->second.state == GroupState::Active, "still active after the hitch");
}

// R10: an Exit to a bot the supervisor no longer applies to is done (it cannot be in GROUP): no dir_dropped, no exit_failed.
void TestExitNoSupervisor()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    io.supervisor = false;
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    Require(e.TotalLeave(EndReason::NoSupervisor) == 2, "no supervisor: the group ends (m7)");
    Require(e.Total(Cnt::ExitSkipped) == 2 && e.Total(Cnt::DirDropped) == 0, "the Exits are skipped, not dropped");
    t = Tick(e, w, r, io, t, t + 3 * kAckTimeoutMs);
    Require(e.Total(Cnt::ExitPending) == 0 && e.Total(Cnt::ExitFailed) == 0, "no exit_pending, no exit_failed alarm");
}

// A member that ends while its join is queued: the join may still run. No mark-left on a pre-join edge; the leave goes out once
// an edge shows the core group (no bot left in a group nobody owns).
void TestEndWhileJoinQueued()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    SetStatus(w, 1, 1000, 0.0f, 0.0f);
    SetStatus(w, 2, 1000, 10.0f, 0.0f);
    SetEdge(w, 1, 1000);
    SetEdge(w, 2, 1000);
    Run(e, w, r, io, 1000);
    std::uint32_t const invitee = io.joins[0].invitee;
    std::uint32_t const inviter = io.joins[0].inviter;
    r.types = 0;   // switch off while the join is queued
    Refresh(w, 2000);
    Run(e, w, r, io, 2000);
    Require(e.TotalLeave(EndReason::SwitchOff) == 2 && io.leaves.empty() && e.Total(Cnt::Left) == 0,
        "queued join: nobody marked left, no leave yet");
    Refresh(w, 3000);
    w.outcomes.push_back(Outcome(invitee, inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
    Run(e, w, r, io, 3000);   // the edges still predate the join
    Require(io.leaves.empty() && e.Total(Cnt::Left) == 0, "executed, no edge yet: wait, no mark-left");
    SetEdge(w, invitee, 4000, 77, inviter, 2);
    SetEdge(w, inviter, 4000, 77, inviter, 2);
    Refresh(w, 4000);
    Run(e, w, r, io, 4000);
    Require(io.leaves.size() == 1 && io.leaves[0].bot == invitee && io.leaves[0].groupId == 77,
        "the edge shows the core group: the invitee's leave first (non-leader first)");
    Refresh(w, 5000);
    w.outcomes.push_back(Outcome(invitee, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    Run(e, w, r, io, 5000);
    Require(io.leaves.size() == 2 && io.leaves[1].bot == inviter && io.leaves[1].groupId == 77, "then the leader's leave");
}

// 2.1 cohorts: with Manager 2 (cohort B, odd guids) only bot 3 is owned - no pair with bot 4, no foreign leave for bot 4.
void TestCohort()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    r.mode = 2;
    SetStatus(w, 3, 1000, 0.0f, 0.0f);
    SetStatus(w, 4, 1000, 10.0f, 0.0f);
    SetEdge(w, 3, 1000);
    SetEdge(w, 4, 1000);
    std::uint32_t t = 1000;
    Run(e, w, r, io, t);
    t = Tick(e, w, r, io, t, 61000);
    Require(io.joins.empty(), "cohort B: the even bot is no candidate, no pair");
    Require(io.CountLines(" owned=1") == 1, "cohort B: one owned bot in the minute line");
    t += 1000;
    SetEdge(w, 3, t, 60, 3, 2);
    SetEdge(w, 4, t, 60, 3, 2);
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Foreign) == 1 && io.leaves.size() == 1 && io.leaves[0].bot == 3, "a foreign leave only for the owned bot");
}

// M2: a silent member gets no leave op at the end (no leave_unconfirmed); it stays held and gets the orphan leave when it posts
// again from the group.
void TestSilentMember()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    std::uint32_t const leader = io.joins[0].inviter;
    std::uint32_t const quiet = io.joins[0].invitee;
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Formed) == 1, "formed");
    // Only the leader keeps posting.
    std::uint32_t const until = t + mi::kStaleMinMs + 1000;
    while (t < until)
    {
        t += 1000;
        w.status[leader].receivedMs = t;
        w.edges[leader].receivedMs = t;
        Run(e, w, r, io, t);
    }
    Require(e.TotalLeave(EndReason::TooSmall) == 2 && e.Total(Cnt::LeaveSilent) == 1, "the silent member ends without an op");
    Require(io.leaves.size() == 1 && io.leaves[0].bot == leader, "only the leader's leave goes out");
    Require(e.Bots().count(quiet) && e.Bots().at(quiet).staleGroupId == 77, "the silent bot stays held on its group");
    t += 1000;
    w.status[leader].receivedMs = t;
    w.edges[leader].receivedMs = t;
    w.status[quiet].receivedMs = t;
    w.edges[quiet].receivedMs = t;   // it posts again, still in core group 77
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Orphan) == 1 && io.leaves.size() == 2 && io.leaves[1].bot == quiet, "back from silence in the group: orphan");
    Require(e.Total(Cnt::LeaveUnconfirmed) == 0, "no leave_unconfirmed alarm");
}

// m6: a member whose leave waits in the op queue still reports the core group - no false real_player. Also join n+1 carries
// the confirmed core id (M8).
void TestRealPlayerLeaving()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = QuestRulesOnly();
    for (std::uint32_t low = 1; low <= 3; ++low)
    {
        SetStatus(w, low, 1000, float(low - 1) * 10.0f, 0.0f, 300, -1);
        SetEdge(w, low, 1000);
        SetWish(w, low, 1000, 300, float(low - 1) * 10.0f, 0.0f);
    }
    Run(e, w, r, io, 1000);
    Require(io.joins.size() == 1 && io.joins[0].invitee == 2 && io.joins[0].inviter == 1 && io.joins[0].groupId == 0,
        "QUEST of 3: the first join makes the group");
    Refresh(w, 2000);
    w.outcomes.push_back(Outcome(2, 1, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, 1, 2000, 88, 1, 2);
    SetEdge(w, 2, 2000, 88, 1, 2);
    Run(e, w, r, io, 2000);
    Require(io.joins.size() == 2 && io.joins[1].invitee == 3 && io.joins[1].groupId == 88, "join n+1 with the confirmed core id (M8)");
    Refresh(w, 3000);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    w.outcomes.push_back(Outcome(3, 1, go::OpKind::Join, go::ManagerOpResult::Executed));
    for (std::uint32_t low = 1; low <= 3; ++low)
        SetEdge(w, low, 3000, 88, 1, 3);
    Run(e, w, r, io, 3000);
    Require(e.Total(Cnt::Formed) == 1 && e.Total(Cnt::Joined) == 3, "formed with two acked, the third joined");
    std::uint32_t t = Tick(e, w, r, io, 3000, 3000 + kAckTimeoutMs + 1000);
    Require(e.TotalLeave(EndReason::AckTimeout) == 1 && io.leaves.size() == 1 && io.leaves[0].bot == 3,
        "the third member's Enter times out: its leave is queued (no outcome yet)");
    t = Tick(e, w, r, io, t, t + kRealPlayerGraceMs + 5000);
    Require(e.TotalLeave(EndReason::RealPlayer) == 0 && e.Groups().size() == 1, "a leaving member still reports: no real_player");
}

// Ends the pair of FormAdhocPair after r.types went to 0: pass 1 ends both (Exit + the first leave), pass 2 executes it and
// queues the second, pass 3 executes that, the edges show no group and both Exits are applied. Returns the time of pass 3.
std::uint32_t SwitchOffPair(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t t)
{
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    Require(io.leaves.size() == 1, "switch off: the first leave");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[0].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    Run(e, w, r, io, t);
    Require(io.leaves.size() == 2, "switch off: the second leave");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[1].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    SetEdge(w, 1, t);
    SetEdge(w, 2, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Exit), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Exit), mi::kAckApplied));
    Run(e, w, r, io, t);
    return t;
}

std::uint32_t MaxSeq(FakeIo const& io)
{
    std::uint32_t seq = 0;
    for (auto const& p : io.posts)
        seq = std::max<std::uint32_t>(seq, p.second.a);
    return seq;
}

// 9b R3: the group serial and the directive seq are never reset - an emptied registry after a switch off and on hands out the
// next serial and the next seq, so an old directive or ack can never match a new group.
void TestSerialAcrossOffOn()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    std::uint16_t const firstSerial = UnpackDirective(io.posts.back().second.b).serial;
    Require(firstSerial != 0, "the first group has a serial on the wire");
    r.types = 0;
    t = SwitchOffPair(e, w, r, io, t);
    Require(!e.HasGroups() && !e.View().Any(), "off: the registry is empty");
    std::uint32_t const seqBefore = MaxSeq(io);
    // On again with a new pair (bots 3 and 4).
    r.types = kTypeAdhoc;
    w.status.clear();
    w.edges.clear();
    t += 1000;
    SetStatus(w, 3, t, 0.0f, 0.0f);
    SetStatus(w, 4, t, 10.0f, 0.0f);
    SetEdge(w, 3, t);
    SetEdge(w, 4, t);
    std::size_t const joins = io.joins.size();
    Run(e, w, r, io, t);
    Require(io.joins.size() == joins + 1, "on: the new pair's join");
    JoinCall const j = io.joins.back();
    std::size_t const posts = io.posts.size();
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(j.invitee, j.inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, j.invitee, t, 78, j.inviter, 2);
    SetEdge(w, j.inviter, t, 78, j.inviter, 2);
    Run(e, w, r, io, t);
    Require(io.posts.size() == posts + 2, "on: two Enters for the new group");
    for (std::size_t i = posts; i < io.posts.size(); ++i)
    {
        DirectiveBits const d = UnpackDirective(io.posts[i].second.b);
        Require(d.verb == Verb::Enter && d.serial > firstSerial, "the new group's serial follows the old one (no reset)");
        Require(io.posts[i].second.a > seqBefore, "the new seqs follow every old one (no reset, never 0)");
    }
}

// The wire carries the serial's low 16 bits only: NextGroupSerial skips 0 there and the low 16 bits of a live group.
void TestSerialLow16()
{
    auto const none = [](std::uint16_t) { return false; };
    auto const live1 = [](std::uint16_t low16) { return low16 == 1; };
    Require(NextGroupSerial(0, none) == 1u && NextGroupSerial(41, none) == 42u, "monotonic");
    Require(NextGroupSerial(0xFFFFu, none) == 0x10001u, "a serial whose low 16 bits are 0 is skipped");
    Require(NextGroupSerial(0xFFFFFFFFu, none) == 1u, "the 32-bit wrap skips 0");
    Require(NextGroupSerial(0xFFFFu, live1) == 0x10002u, "low 16 bits 0, then a collision with live group 1: both skipped");
    Require(NextGroupSerial(0xFFFFFFFFu, live1) == 2u, "after the wrap, serial 1 is still live: skipped");
    Require(NextGroupSerial(5, live1) == 6u, "no collision: the next value");
}

// 3.4 / R4: an ack counts only for its own directive (this bot's open Exit or its group's Enter, by seq); any other ack - an
// unknown seq, another bot's seq, a bot nobody holds, any state - is ack_stale and changes nothing.
void TestAckStale()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    std::uint32_t const seq1 = SeqOf(io, 1, Verb::Enter);
    std::uint32_t const seq2 = SeqOf(io, 2, Verb::Enter);
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, seq2, mi::kAckRefused, std::uint8_t(sv::Deny::Requester)));
    w.acks.push_back(AckFor(2, seq1, mi::kAckApplied));
    w.acks.push_back(AckFor(1, 0x7FFFFFF0u, mi::kAckReceived));
    w.acks.push_back(AckFor(3, seq1, mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::AckStale) == 4 && e.Total(Cnt::AckRcv) == 0 && e.Total(Cnt::AckApp) == 0 && e.Total(Cnt::AckRef) == 0,
        "four non-matching acks: ack_stale each, no other count");
    Require(e.Groups().size() == 1 && Posts(io, Verb::Exit) == 0 && io.leaves.empty() && io.CountLines("event=ack") == 0,
        "a stale ack: no end, no Exit, no leave, no ack line");
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, seq1, mi::kAckReceived));
    w.acks.push_back(AckFor(1, seq1, mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::AckRcv) == 1 && e.Total(Cnt::AckApp) == 1 && e.Total(Cnt::AckStale) == 4, "its own seq: received, applied");
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, seq1, mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::AckStale) == 5 && e.Total(Cnt::AckApp) == 1, "the same ack again (already acked): stale");
}

// 2.8 + F8 (a): on switch_off every member gets an Exit (reason switch_off, its group's serial) with its leave; a refused Exit
// goes once more in a later pass; the registry keeps the bot until its Exit is answered. Without the supervisor: exit_skipped.
void TestSwitchOffExits()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    std::uint16_t const serial = UnpackDirective(io.posts.back().second.b).serial;
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t);
    r.types = 0;
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    Require(Posts(io, Verb::Exit) == 2 && io.leaves.size() == 1, "switch off: both Exits go out with the first leave");
    for (auto const& p : io.posts)
    {
        DirectiveBits const d = UnpackDirective(p.second.b);
        if (d.verb == Verb::Exit)
            Require(d.reason == EndReason::SwitchOff && d.serial == serial, "the Exit: reason switch_off, the group's serial");
    }
    std::uint32_t const firstExit = SeqOf(io, 1, Verb::Exit);
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[0].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    w.acks.push_back(AckFor(1, firstExit, mi::kAckRefused, std::uint8_t(sv::Deny::Requester)));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::ExitPending) == 1 && Posts(io, Verb::Exit) == 2 && io.leaves.size() == 2,
        "bot 1's Exit refused: exit_pending, not resent in that pass; the second leave");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[1].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    SetEdge(w, 1, t);
    SetEdge(w, 2, t);
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Exit), mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(Posts(io, Verb::Exit) == 3 && SeqOf(io, 1, Verb::Exit) != firstExit, "the one Exit retry for bot 1");
    ViewEntry v;
    Require(e.Groups().empty() && e.Bots().count(1) && !e.Bots().count(2) && e.View().Find(1, v) && !e.View().Find(2, v),
        "both left: bot 2 (Exit applied) is free, bot 1 stays held until its Exit is answered");
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Exit), mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(!e.HasGroups() && !e.View().Any() && e.Total(Cnt::ExitFailed) == 0, "the retry applied: nothing held");

    // The supervisor no longer applies (R10): the Exits are skipped, nothing waits for an ack.
    Engine e2;
    World w2;
    FakeIo io2;
    Rules r2 = AdhocRules();
    std::uint32_t t2 = FormAdhocPair(e2, w2, r2, io2, 1000);
    io2.supervisor = false;
    r2.types = 0;
    t2 += 1000;
    Refresh(w2, t2);
    Run(e2, w2, r2, io2, t2);
    Require(e2.TotalLeave(EndReason::SwitchOff) == 2 && e2.Total(Cnt::ExitSkipped) == 2 && Posts(io2, Verb::Exit) == 0,
        "switch off without the supervisor: exit_skipped for both");
}

std::string LastLine(FakeIo const& io, char const* needle);

std::size_t CountMinute2(FakeIo const& io)
{
    return io.CountLines("[GroupMgr] minute2 ");
}

// T30-1e (CLI-Projekt, R9 P5): the pass in which the registry empties with Types 0 prints minute and minute2 once with the
// increments so far (RunDirectives returns early from the next pass on); a later start counts its first minute afresh.
void TestFinalFlush()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t);
    t = Tick(e, w, r, io, t, t + 70000);   // one regular minute pair printed, the next minute running
    std::size_t const before = CountMinute2(io);
    Require(before == 1, "one regular minute2 line so far");
    r.types = 0;
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    Require(e.TotalLeave(EndReason::SwitchOff) == 2 && io.leaves.size() == 1 && e.HasGroups() && CountMinute2(io) == before,
        "switch off: the registry still holds the group, no early line");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[0].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Exit), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Exit), mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.HasGroups() && CountMinute2(io) == before, "one leave still open: no line yet");
    t += 1000;
    Refresh(w, t);
    w.outcomes.push_back(Outcome(io.leaves[1].bot, 0, go::OpKind::Leave, go::ManagerOpResult::Executed));
    SetEdge(w, 1, t);
    SetEdge(w, 2, t);
    std::size_t const lines = io.lines.size();
    Run(e, w, r, io, t);
    Require(!e.HasGroups(), "the registry is empty after this pass");
    Require(CountMinute2(io) == before + 1 && io.CountLines("[GroupMgr] minute types=0 ") == 1,
        "the emptying pass prints minute and minute2 once, mid-minute");
    std::string const flushed = LastLine(io, "[GroupMgr] minute2 ");
    Require(flushed.find(" leave_switch_off=2") != std::string::npos && flushed.find(" self_left=0") != std::string::npos,
        "the flushed minute2 holds the switch_off leaves of the minute");
    Require(LastLine(io, "[GroupMgr] minute types=0 ").find(" left=2") != std::string::npos && io.lines.size() > lines,
        "the flushed minute line holds both left");
    // The game stops calling the pass now (no Types, nothing held). A later start: its first minute counts from its own first
    // pass, not from the flushed minute.
    r.types = kTypeAdhoc;
    t = Tick(e, w, r, io, t, t + 60000);
    Require(CountMinute2(io) == before + 1, "a new start: no line before its first full minute");
    t = Tick(e, w, r, io, t, t + 1000);
    Require(CountMinute2(io) == before + 2, "a new start: its first minute line after 60 s");
    // With Types on the registry keeps its bot entries, so the flush cannot fire; the contract pins its "!r.types" anyway.
}

// The T02-GROUP read: IsManaged(guid, serial) is true only for a live member of the group with these low 16 bits; another
// serial, serial 0, a bot not held, an ending member and an empty registry answer false (IsManaged(guid) stays true while held).
void TestManagedSerialView()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    Require(!e.View().IsMember(1, 1), "an empty registry: false (the atomic fast path)");
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    std::uint16_t const serial = UnpackDirective(io.posts.back().second.b).serial;
    Require(e.View().IsMember(1, serial) && e.View().IsMember(2, serial), "both members are live under the Enter's serial");
    Require(!e.View().IsMember(1, std::uint16_t(serial + 1)) && !e.View().IsMember(1, 0) && !e.View().IsMember(3, serial),
        "another serial, serial 0, a bot not held: false");
    r.types = 0;
    t += 1000;
    Refresh(w, t);
    Run(e, w, r, io, t);
    ViewEntry v;
    Require(!e.View().IsMember(1, serial) && !e.View().IsMember(2, serial) && e.View().Find(1, v) && e.View().Find(2, v),
        "ending members (Exit sent): not live, still held");
}

// ---- T30-1b ----------------------------------------------------------------------------------------------------------------
// A left ack (state 4, seq 0) with the serial the bot holds (b16-31 of the state word).
Ack LeftAck(std::uint32_t low, std::uint16_t serial, std::uint8_t reason, std::uint32_t seq = 0)
{
    Ack a = AckFor(low, seq, mi::kAckLeft, reason);
    a.serial = serial;
    return a;
}

// The pair of FormAdhocPair, both Enters applied in the next pass: the group is formed. Returns the time of that pass.
std::uint32_t FormAckedPair(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t t0)
{
    std::uint32_t t = FormAdhocPair(e, w, r, io, t0) + 1000;
    Refresh(w, t);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::Formed) == 1 && e.Total(Cnt::AckApp) == 2, "the pair is formed (both Enters applied)");
    return t;
}

// The names and the classification of the T30-1b reasons (G2, G5, G6).
void TestLeftReasons()
{
    Require(std::string(EndReasonName(EndReason::BotLeftDone)) == "bot_left_done" &&
        std::string(EndReasonName(EndReason::BotLeftLost)) == "bot_left_lost" &&
        std::string(EndReasonName(EndReason::BotLeftOff)) == "bot_left_off", "the three bot_left reason names");
    // T33-1 appends gather_timeout after them, twow-repo#627 H-NP0 no_lead after that; the values above stay.
    Require(std::size_t(EndReason::BotLeftOff) + 1 == std::size_t(EndReason::GatherTimeout) &&
        std::size_t(EndReason::GatherTimeout) + 1 == std::size_t(EndReason::NoLead) &&
        std::size_t(EndReason::NoLead) + 1 == std::size_t(EndReason::DungeonNotReady) && kEndReasons <= 128,
        "appended in order, fits b9-15");
    // twow-repo#751 part A (T34, plan 2.3): the three DUNGEON reasons after no_lead, right before Count.
    Require(std::size_t(EndReason::DungeonNotReady) + 1 == std::size_t(EndReason::DungeonRunEnd) &&
        std::size_t(EndReason::DungeonRunEnd) + 1 == std::size_t(EndReason::DungeonNoRunEnd) &&
        std::size_t(EndReason::DungeonNoRunEnd) + 1 == kEndReasons, "the DUNGEON reasons appended last");
    Require(std::string(EndReasonName(EndReason::DungeonNotReady)) == "dungeon_not_ready" &&
        std::string(EndReasonName(EndReason::DungeonRunEnd)) == "dungeon_run_end" &&
        std::string(EndReasonName(EndReason::DungeonNoRunEnd)) == "dungeon_no_run_end", "the DUNGEON reason names");
    DirectiveBits d;
    d.verb = Verb::Exit;
    d.reason = EndReason::BotLeftOff;
    Require(UnpackDirective(PackDirective(d)).reason == EndReason::BotLeftOff, "an Exit carries bot_left_off");
    Require(std::string(AckReasonName(21)) == "legacy_group_role" && std::string(AckReasonName(22)) == "arbiter_off" &&
        std::string(AckReasonName(23)) == "lane_busy" && std::string(AckReasonName(24)) == "goal_not_in_log" &&
        std::string(AckReasonName(25)) == "focus_conflict" && std::string(AckReasonName(26)) == "goal_done" &&
        std::string(AckReasonName(27)) == "goal_lost" && std::string(AckReasonName(28)) == "no_lead" &&
        std::string(AckReasonName(29)) == "dungeon_off" && std::string(AckReasonName(30)) == "leg_unknown" &&
        std::string(AckReasonName(31)) == "foreign_master" && std::string(AckReasonName(32)) == "unknown",
        "ack reasons 21-27 (T02-GROUP), 28 no_lead (H-NP0), 29/30 T34, 31 foreign_master (T34, CLI-Projekt (c))");
    Require(std::string(AckStateName(mi::kAckLeft)) == "left" && mi::kAckLeft == 4 && std::string(AckStateName(5)) == "unknown",
        "ack state 4 = left");
    Require(FromLeftReason(kAckReasonGoalDone) == EndReason::BotLeftDone && FromLeftReason(kAckReasonGoalLost) == EndReason::BotLeftLost &&
        FromLeftReason(kAckReasonArbiterOff) == EndReason::BotLeftOff && FromLeftReason(0) == EndReason::BotLeftOff,
        "left reason 26 done, 27 lost, else off");
    Require(!CountsAsQuestAttempt(EndReason::BotLeftDone) && !CountsAsQuestAttempt(EndReason::BotLeftLost) &&
        !CountsAsQuestAttempt(EndReason::BotLeftOff), "no bot_left reason is an S7 attempt");
    Require(IsNaturalEnd(EndReason::BotLeftDone) && !IsNaturalEnd(EndReason::BotLeftLost) && !IsNaturalEnd(EndReason::BotLeftOff) &&
        IsNaturalEnd(EndReason::TurnedIn) && IsNaturalEnd(EndReason::QuestTurnedIn) && IsNaturalEnd(EndReason::ObjectiveDone) &&
        IsNaturalEnd(EndReason::GroupDone) && !IsNaturalEnd(EndReason::NoProgress), "the natural ends (G5)");
    Require(IsManagerReason(EndReason::BotLeftLost) && IsManagerReason(EndReason::BotLeftOff) && !IsManagerReason(EndReason::BotLeftDone),
        "bot_left_lost / bot_left_off are the manager's own, bot_left_done is not");
    // twow-repo#627 H-NP0: left reason 28 = no_lead, the manager's own end (retry cooldown), no natural end, no S7 attempt.
    Require(FromLeftReason(kAckReasonNoLead) == EndReason::NoLead && kAckReasonNoLead == 28 &&
        std::string(EndReasonName(EndReason::NoLead)) == "no_lead", "left reason 28 no_lead");
    Require(IsManagerReason(EndReason::NoLead) && !IsNaturalEnd(EndReason::NoLead) && !CountsAsQuestAttempt(EndReason::NoLead),
        "no_lead: the manager's own, not natural, no S7 attempt");
}

// twow-repo#627 H-NP0 (QuestGroups.Manager.LeadCheck): the engine forms a QUEST group only around a wish that can lead, the
// leader is the highest level of those; key off: the old leader (most open objectives, then the lower guid), canLead ignored.
void TestLeadCheckForm()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    auto two = [](World& w, bool lead1, bool lead2) {
        SetStatus(w, 1, 1000, 0.0f, 0.0f, 300, -1);
        SetStatus(w, 2, 1000, 100.0f, 0.0f, 300, -1);
        w.status[2].level = 12;
        SetEdge(w, 1, 1000);
        SetEdge(w, 2, 1000);
        SetWish(w, 1, 1000, 300, 0.0f, 0.0f);
        SetWish(w, 2, 1000, 300, 100.0f, 0.0f);
        w.wishes[1].wish.canLead = lead1;
        w.wishes[2].wish.canLead = lead2;
    };
    auto rejects = [](FakeIo const& io) {
        std::size_t n = 0;
        for (std::string const& l : io.lines)
            n += l.find("[GroupMgr] event=form_reject reason=no_dest quest=300 map=1 cands=2 maxlvl=12") != std::string::npos ? 1 : 0;
        return n;
    };
    // (a) key off: canLead is ignored, the old leader (equal open objectives: the lower guid).
    {
        Engine e;
        World w;
        FakeIo io;
        two(w, false, false);
        Run(e, w, r, io, 1000);
        Require(io.joins.size() == 1 && io.joins[0].inviter == 1 && rejects(io) == 0, "LeadCheck off: the old leader, no reject");
    }
    Rules rl = r;
    rl.leadCheck = true;
    // (b) key on, nobody can lead: no group, one form_reject line (10-minute limit).
    {
        Engine e;
        World w;
        FakeIo io;
        two(w, false, false);
        std::uint32_t t = 1000;
        Run(e, w, rl, io, t);
        for (int i = 0; i < 5; ++i)
        {
            t += 1000;
            Refresh(w, t);
            Run(e, w, rl, io, t);
        }
        Require(io.joins.empty(), "LeadCheck: nobody can lead, no group");
        Require(rejects(io) == 1, "LeadCheck: one form_reject line per bucket and 10 minutes");
    }
    // (c) both can lead: the higher level leads.
    {
        Engine e;
        World w;
        FakeIo io;
        two(w, true, true);
        Run(e, w, rl, io, 1000);
        Require(io.joins.size() == 1 && io.joins[0].inviter == 2 && io.joins[0].invitee == 1, "LeadCheck: the highest level leads");
    }
    // (d) only the lower level can lead: it leads, the other joins as a member.
    {
        Engine e;
        World w;
        FakeIo io;
        two(w, true, false);
        Run(e, w, rl, io, 1000);
        Require(io.joins.size() == 1 && io.joins[0].inviter == 1 && io.joins[0].invitee == 2 && rejects(io) == 0,
            "LeadCheck: a member need not lead");
    }
}

// twow-repo#627 H-NP0 (QuestGroups.Manager.LeadCheck): the minute2 line is unchanged without the key (no leave_no_lead in the
// leave loop) and AppendLeadCheck puts every H-NP0 field at its end.
bool EndsWith(std::string const& s, char const* suffix);

void TestLeadCheckMinute2()
{
    MinuteCounts m;
    m.leave[std::size_t(EndReason::GatherTimeout)] = 3;
    m.leave[std::size_t(EndReason::NoLead)] = 7;
    m.formRejectNoDest = 4;
    m.probes = 9;
    m.probeUs = 1234;
    m.probeCanLead = 5;
    m.probeRej[std::size_t(ai::lead_probe::Reject::Level)] = 2;
    m.probeRej[std::size_t(ai::lead_probe::Reject::NoDest)] = 1;
    m.otherMapOpenMaxMs = 11;
    char buf[4096];
    int const n = FormatMinute2(buf, sizeof(buf), m);
    std::string const base(buf);
    Require(n > 0 && base.find("leave_no_lead") == std::string::npos && base.find(" leave_gather_timeout=3") != std::string::npos &&
        EndsWith(buf, " follow_other_map_open_max_ms=11"), "key 0: minute2 without leave_no_lead, ends as before");
    int const n2 = AppendLeadCheck(buf, sizeof(buf), n, m);
    std::string const all(buf);
    Require(n2 > n && all.compare(0, base.size(), base) == 0, "the key's fields only appended");
    Require(all.substr(base.size()) == " leave_no_lead=7 form_reject_no_dest=4 probes=9 probe_us=1234 probe_can_lead=5"
        " probe_rej_strategy=0 probe_rej_goal=0 probe_rej_elite=0 probe_rej_level=2 probe_rej_fight_equal=0 probe_rej_raid=0"
        " probe_rej_mob=0 probe_rej_quest_type=0 probe_rej_no_dest=1", "the H-NP0 tail");
}

// twow-repo#627 H-NP1 (QuestGroups.Manager.LeadReach, OB-10 a4981514): the H-NP0 tail keeps its end (no H-NP1 stage in it), the
// H-NP1 stages follow only through AppendLeadReach; the rule and the range at their edges.
void TestLeadReach()
{
    namespace lp = ai::lead_probe;
    MinuteCounts m;
    m.probeRej[std::size_t(lp::Reject::NoDest)] = 1;
    m.probeRej[std::size_t(lp::Reject::NoEnemy)] = 2;
    m.probeRej[std::size_t(lp::Reject::NoEnemyGo)] = 3;
    m.probeRej[std::size_t(lp::Reject::Far)] = 4;
    m.probeRej[std::size_t(lp::Reject::Color)] = 5;
    char buf[4096];
    int const n = FormatMinute2(buf, sizeof(buf), m);
    int const n2 = AppendLeadCheck(buf, sizeof(buf), n, m);
    std::string const lead(buf);
    Require(EndsWith(buf, " probe_rej_quest_type=0 probe_rej_no_dest=1"), "LeadCheck alone: the H-NP0 tail ends at no_dest");
    int const n3 = AppendLeadReach(buf, sizeof(buf), n2, m);
    std::string const all(buf);
    Require(n3 > n2 && all.compare(0, lead.size(), lead) == 0, "the H-NP1 stages only appended");
    Require(all.substr(lead.size()) == " probe_rej_no_enemy=2 probe_rej_no_enemy_go=3 probe_rej_far=4 probe_rej_color=5",
        "the H-NP1 tail: gameobject targets and color each on their own");

    Require(lp::kRejectsLeadCheck == std::size_t(lp::Reject::NoDest) + 1 && lp::kRejects == lp::kRejectsLeadCheck + 4,
        "four stages after no_dest");
    Require(lp::ReachRule(-5, 10.0f, 1000, 20, 25) == lp::Reject::NoEnemyGo, "a gameobject target (kill credit or loot)");
    Require(lp::ReachRule(0, 10.0f, 1000, 20, 25) == lp::Reject::NoEnemy, "no target entry");
    Require(lp::ReachRule(42, 1000.0f, 1000, 20, 25) == lp::Reject::None, "at the radius: counts");
    Require(lp::ReachRule(42, 1000.5f, 1000, 20, 25) == lp::Reject::Far, "just beyond the radius: far");
    Require(lp::ReachRule(42, 3.4e38f, 5000, 20, 25) == lp::Reject::Far, "no point on the bot's map (FLT_MAX): far");
    Require(lp::ReachRule(42, 10.0f, 1000, 27, 25) == lp::Reject::None, "level + 2 (yellow): counts");
    Require(lp::ReachRule(42, 10.0f, 1000, 28, 25) == lp::Reject::Color, "level + 3 (orange): color");
    Require(lp::ReachRule(42, 2000.0f, 1000, 40, 25) == lp::Reject::Far, "far is judged before color");
    Require(lp::ReachValid(0) && lp::ReachValid(100) && lp::ReachValid(1000) && lp::ReachValid(5000), "0 and 100-5000 valid");
    Require(!lp::ReachValid(99) && !lp::ReachValid(5001) && !lp::ReachValid(-1) && !lp::ReachValid(1), "outside: invalid (0 + error)");
}

// The state word: b0-7 the state, b16-31 the serial; an old-style ack (state 2, upper bits 0) reads and matches as before.
void TestAckWord()
{
    mi::Event ev{};
    ev.botLow = 5;
    ev.kind = mi::Kind::DirectiveAck;
    ev.seq = 42;
    ev.mapOrDungeon = mi::kAckApplied;
    Ack a = AckOf(ev);
    Require(a.low == 5 && a.seq == 42 && a.state == mi::kAckApplied && a.serial == 0 && a.reason == 0, "state 2, serial bits 0");
    ev.seq = 0;
    ev.mapOrDungeon = (std::uint32_t(0xBEEF) << 16) | mi::kAckLeft;
    ev.reason = kAckReasonGoalLost;
    a = AckOf(ev);
    Require(a.state == mi::kAckLeft && a.serial == 0xBEEF && a.seq == 0 && a.reason == 27, "state 4 with the serial in b16-31");

    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t const t = FormAdhocPair(e, w, r, io, 1000) + 1000;
    Refresh(w, t);
    for (std::uint32_t low = 1; low <= 2; ++low)
    {
        mi::Event old{};
        old.botLow = low;
        old.kind = mi::Kind::DirectiveAck;
        old.seq = SeqOf(io, low, Verb::Enter);
        old.mapOrDungeon = mi::kAckApplied;
        w.acks.push_back(AckOf(old));
    }
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::AckApp) == 2 && e.Total(Cnt::AckStale) == 0 && e.Total(Cnt::Formed) == 1 && e.Total(Cnt::SelfLeft) == 0,
        "old-style acks (state 2, upper bits 0) match their Enters as before");
}

// G2: a left ack with the serial of the bot's current group, its Enter applied, no Exit open: self_left, the member ends with
// bot_left_done, the tracked Exit goes out and the leave is queued.
void TestSelfLeft()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAckedPair(e, w, r, io, 1000);
    std::uint16_t const serial = UnpackDirective(io.posts.back().second.b).serial;
    std::uint32_t const bot = io.joins[0].invitee;   // not the leader: its leave goes first (2.3 Ende)
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(LeftAck(bot, serial, kAckReasonGoalDone));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::SelfLeft) == 1 && e.Total(Cnt::AckStale) == 0, "a matching left ack: self_left, not stale");
    Require(e.TotalLeave(EndReason::BotLeftDone) == 1, "the member ends with bot_left_done");
    Require(io.CountLines("[GroupMgr] event=self_left group=") == 1 && io.CountLines(" reason=goal_done") == 1 &&
        io.CountLines(" reason=bot_left_done ") == 1, "one self_left line (ack reason name) and the leave line");
    bool exitPosted = false;
    for (auto const& p : io.posts)
    {
        DirectiveBits const d = UnpackDirective(p.second.b);
        if (p.first == bot && d.verb == Verb::Exit)
            exitPosted = d.reason == EndReason::BotLeftDone && d.serial == serial;
    }
    Require(exitPosted, "the tracked Exit: reason bot_left_done, the group's serial");
    Require(e.Bots().count(bot) && e.Bots().at(bot).exitOpen, "the Exit waits for its ack");
    Require(!io.leaves.empty() && io.leaves[0].bot == bot && io.leaves[0].groupId == 77, "the leave op for the bot");
    // bot_left_done is a natural end and the partner's too_small a follow-on end: no osc at all.
    Require(e.TotalLeave(EndReason::TooSmall) == 1 && e.Total(Cnt::Osc) == 0, "osc: none for bot_left_done and its too_small");
}

// G2: every other left ack is left_stale (T30-1c) and nothing else.
void TestLeftAckStale()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    std::uint32_t t = FormAckedPair(e, w, r, io, 1000);
    std::uint16_t const serial = UnpackDirective(io.posts.back().second.b).serial;
    std::size_t const posts = io.posts.size();
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(LeftAck(1, std::uint16_t(serial + 1), kAckReasonGoalDone));   // another serial
    w.acks.push_back(LeftAck(1, serial, kAckReasonGoalDone, SeqOf(io, 1, Verb::Enter)));   // seq != 0
    w.acks.push_back(LeftAck(3, serial, kAckReasonGoalDone));   // a bot nobody holds
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::LeftStale) == 3 && e.Total(Cnt::AckStale) == 0 && e.Total(Cnt::SelfLeft) == 0, "wrong serial, seq != 0, no group: left_stale each");
    Require(e.Groups().size() == 1 && io.posts.size() == posts && io.leaves.empty() && io.CountLines("event=self_left") == 0 &&
        io.CountLines("event=leave ") == 0, "a stale left ack: no end, no Exit, no leave, no line");
    // The member is no longer Acked and its Exit is open (after a matching left ack): a second one is stale.
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(LeftAck(1, serial, kAckReasonGoalLost));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::SelfLeft) == 1 && e.TotalLeave(EndReason::BotLeftLost) == 1, "the matching one ends bot 1 (bot_left_lost)");
    Require(e.Bots().count(1) && e.Bots().at(1).exitOpen, "bot 1's Exit is open");
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(LeftAck(1, serial, kAckReasonGoalLost));
    Run(e, w, r, io, t);
    Require(e.Total(Cnt::SelfLeft) == 1 && e.Total(Cnt::LeftStale) == 4 && e.Total(Cnt::AckStale) == 0 && e.TotalLeave(EndReason::BotLeftLost) == 1,
        "a left ack while its Exit is open: left_stale only");
    // A member whose Enter is not applied yet (Directed): stale.
    Engine e2;
    World w2;
    FakeIo io2;
    std::uint32_t t2 = FormAdhocPair(e2, w2, r, io2, 1000);
    std::uint16_t const serial2 = UnpackDirective(io2.posts.back().second.b).serial;
    t2 += 1000;
    Refresh(w2, t2);
    w2.acks.push_back(LeftAck(1, serial2, kAckReasonArbiterOff));
    Run(e2, w2, r, io2, t2);
    Require(e2.Total(Cnt::LeftStale) == 1 && e2.Total(Cnt::AckStale) == 0 && e2.Total(Cnt::SelfLeft) == 0 && e2.TotalLeave(EndReason::BotLeftOff) == 0,
        "a left ack before ack 2: left_stale only");
}

// G5: osc counts an end without a natural reason less than kOscSec after the Enter's ack 2.
void TestOsc()
{
    Require(kOscSec == 900, "kOscSec = 15 minutes");
    Require(CountsAsOsc(true, 1000, 1000 + 899, EndReason::NoProgress) && !CountsAsOsc(true, 1000, 1000 + 900, EndReason::NoProgress),
        "no_progress within 15 minutes of the ack: osc; at 15 minutes: none");
    Require(!CountsAsOsc(true, 1000, 1001, EndReason::TurnedIn) && !CountsAsOsc(true, 1000, 1001, EndReason::BotLeftDone) &&
        !CountsAsOsc(true, 1000, 1001, EndReason::ObjectiveDone), "a natural end is no osc");
    Require(!CountsAsOsc(false, 0, 1, EndReason::NoProgress), "no ack 2: no osc");
    Require(CountsAsOsc(true, 1000, 1001, EndReason::BotLeftLost) && CountsAsOsc(true, 1000, 1001, EndReason::BotLeftOff),
        "bot_left_lost / bot_left_off are osc");
    Require(!CountsAsOsc(true, 1000, 1001, EndReason::TooSmall) && !CountsAsOsc(true, 1000, 1001, EndReason::SwitchOff),
        "too_small (follow-on) and switch_off (operator) are no osc");
    // In the engine: a goal_lost self-exit 1 s after the acks is one osc; the partner's too_small is none.
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    std::uint32_t t = FormAckedPair(e, w, r, io, 1000);
    std::uint16_t const serial = UnpackDirective(io.posts.back().second.b).serial;
    std::uint32_t const bot = io.joins[0].invitee;
    t += 1000;
    Refresh(w, t);
    w.acks.push_back(LeftAck(bot, serial, kAckReasonGoalLost));
    Run(e, w, r, io, t);
    Require(e.TotalLeave(EndReason::BotLeftLost) == 1 && e.TotalLeave(EndReason::TooSmall) == 1 && e.Total(Cnt::Osc) == 1,
        "goal_lost within 15 minutes: one osc, none for the partner's too_small");
    // switch_off right after the acks: no osc.
    Engine e3;
    World w3;
    FakeIo io3;
    Rules r3 = AdhocRules();
    std::uint32_t t3 = FormAckedPair(e3, w3, r3, io3, 1000);
    r3.types = 0;
    t3 += 1000;
    Refresh(w3, t3);
    Run(e3, w3, r3, io3, t3);
    Require(e3.TotalLeave(EndReason::SwitchOff) == 2 && e3.Total(Cnt::Osc) == 0, "switch_off: no osc");
    // Ended before ack 2 (ack_timeout): no osc.
    Engine e2;
    World w2;
    FakeIo io2;
    Rules const r2 = AdhocRules();
    std::uint32_t t2 = FormAdhocPair(e2, w2, r2, io2, 1000);
    t2 = Tick(e2, w2, r2, io2, t2, t2 + kAckTimeoutMs + 1000);
    Require(e2.TotalLeave(EndReason::AckTimeout) == 2 && e2.Total(Cnt::Osc) == 0, "no ack 2, no osc");
}

// F13 (a) for the left reasons: bot_left_done forgets the S7 entry (no attempt, no cooldown); bot_left_lost sets the retry
// cooldown only.
void TestLeftQuest()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    for (std::uint8_t const reason : { kAckReasonGoalDone, kAckReasonGoalLost })
    {
        Engine e;
        World w;
        FakeIo io;
        SetStatus(w, 1, 1000, 0.0f, 0.0f, 300, -1);
        SetStatus(w, 2, 1000, 100.0f, 0.0f, 300, -1);
        SetEdge(w, 1, 1000);
        SetEdge(w, 2, 1000);
        SetWish(w, 1, 1000, 300, 0.0f, 0.0f);
        SetWish(w, 2, 1000, 300, 100.0f, 0.0f);
        Run(e, w, r, io, 1000);
        Require(io.joins.size() == 1, "QUEST: a join for the wish");
        std::uint32_t const inviter = io.joins[0].inviter;
        std::uint32_t const invitee = io.joins[0].invitee;
        Refresh(w, 2000);
        w.outcomes.push_back(Outcome(invitee, inviter, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, invitee, 2000, 88, inviter, 2);
        SetEdge(w, inviter, 2000, 88, inviter, 2);
        Run(e, w, r, io, 2000);
        std::uint16_t const serial = UnpackDirective(io.posts.back().second.b).serial;
        Refresh(w, 3000);
        w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
        Run(e, w, r, io, 3000);
        Require(e.Total(Cnt::Formed) == 1, "QUEST group formed");
        Refresh(w, 4000);
        w.acks.push_back(LeftAck(invitee, serial, reason));
        Run(e, w, r, io, 4000);
        Require(e.Total(Cnt::SelfLeft) == 1, "QUEST: the left ack ends the member");
        Require(e.QuestAttempts(invitee, 300) == 0, "a left reason is no QUEST attempt");
        if (reason == kAckReasonGoalDone)
            Require(e.TotalLeave(EndReason::BotLeftDone) == 1 && !e.QuestCooldown(invitee, 300, SecOf(w, 4000)),
                "bot_left_done: the entry is forgotten like turned_in (no cooldown)");
        else
            Require(e.TotalLeave(EndReason::BotLeftLost) == 1 && e.QuestCooldown(invitee, 300, SecOf(w, 4000)),
                "bot_left_lost: the retry cooldown only");
    }
}

// T30-1d: the minute2 tail after left_stale with every T30-1d field 0.
#define kOtherMapTail0 " follow_other_map=0 follow_other_map_600=0 follow_other_map_ms=0 follow_quest_ms=0 follow_other_map_short=0" \
    " follow_other_map_max_ms=0 follow_other_map_open=0 follow_other_map_open_max_ms=0"

// OB-10 smoke note: skip_unknown_30m at the end of minute2 is a level - the bots skip_unknown without a break for >= 30 min.
bool EndsWith(std::string const& s, char const* suffix)
{
    std::size_t const n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

std::string LastLine(FakeIo const& io, char const* needle)
{
    std::string last;
    for (std::string const& l : io.lines)
        if (l.find(needle) != std::string::npos)
            last = l;
    return last;
}

void TestSkipUnknownLong()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = AdhocRules();
    SetStatus(w, 3, 1000, 500.0f, 0.0f, 0);
    SetEdge(w, 3, 1000, 60, 3, 2);   // a member that posts no edge: skip_unknown every pass
    Run(e, w, r, io, 1000);
    std::uint32_t t = Tick(e, w, r, io, 1000, 1000 + 1700000);
    Require(io.CountLines(" skip_unknown_30m=1") == 0 && io.CountLines(" skip_unknown_30m=0") > 0, "under 30 minutes: 0");
    Require(EndsWith(LastLine(io, "[GroupMgr] minute2 "), " osc=0 self_left=0 skip_unknown_30m=0 left_stale=0" kOtherMapTail0),
        "minute2 ends with osc, self_left, skip_unknown_30m, left_stale, then the T30-1d fields");
    Require(LastLine(io, "[GroupMgr] minute types=").find(" osc=") == std::string::npos, "the minute line keeps its fields");
    t = Tick(e, w, r, io, t, 1000 + 1900000);
    Require(EndsWith(LastLine(io, "[GroupMgr] minute2 "), " skip_unknown_30m=1 left_stale=0" kOtherMapTail0), "skip_unknown for over 30 minutes: 1");
    SetEdge(w, 3, t);   // out of the group: the run ends
    t = Tick(e, w, r, io, t, t + 61000);
    Require(EndsWith(LastLine(io, "[GroupMgr] minute2 "), " skip_unknown_30m=0 left_stale=0" kOtherMapTail0), "no longer skip_unknown: 0 again (a level)");
    SetEdge(w, 3, t, 60, 3, 2);   // back in: a new run starts from 0
    t = Tick(e, w, r, io, t, t + 61000);
    Require(EndsWith(LastLine(io, "[GroupMgr] minute2 "), " skip_unknown_30m=0 left_stale=0" kOtherMapTail0), "a new run counts from its own start");
}

// T30-1d: a two-bot QUEST group (quest 300), both Enters applied at t0 + 2000. Returns that time; leader / follower out.
std::uint32_t FormQuestPair(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t t0, std::uint32_t& leader,
    std::uint32_t& follower)
{
    SetQuestPair(w, t0, -1);
    Run(e, w, r, io, t0);
    Require(io.joins.size() == 1, "T30-1d: a QUEST join for the wish");
    leader = io.joins[0].inviter;
    follower = io.joins[0].invitee;
    Refresh(w, t0 + 1000);
    w.outcomes.push_back(Outcome(follower, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, follower, t0 + 1000, 88, leader, 2);
    SetEdge(w, leader, t0 + 1000, 88, leader, 2);
    Run(e, w, r, io, t0 + 1000);
    Refresh(w, t0 + 2000);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t0 + 2000);
    Require(e.Total(Cnt::Formed) == 1, "T30-1d: the QUEST group formed");
    return t0 + 2000;
}

Rules QuestOtherMapRules()
{
    Rules r;
    r.mode = 1;
    r.types = kTypeQuest;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    r.timers.rendezvousMinutes = 60;   // the follower 100 yd away stays in Rendezvous for the whole test
    return r;
}

// T30-1d (OB-10 review of R9, B4): a QUEST follower on another map than its leader. An episode opens and closes only on fresh
// snapshots of both, closes as end=back or with the member (end=ended, switch_off too); minute2 counts it even without lines.
void TestFollowOtherMap()
{
    {
        Engine e;
        World w;
        FakeIo io;
        Rules r = QuestOtherMapRules();
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t t = FormQuestPair(e, w, r, io, 1000, leader, follower);
        std::uint32_t const baseAt = t;
        std::uint64_t const base0 = e.Total(Cnt::FollowQuestMs);
        t = Tick(e, w, r, io, t, t + 10000);
        Require(e.Total(Cnt::FollowOtherMap) == 0 && io.CountLines("event=other_map") == 0, "one map: no episode");
        Require(e.Total(Cnt::FollowQuestMs) == base0 + 10000, "the base: the follower only, 1000 ms a pass");
        w.status[follower].mapId = 2;
        std::uint32_t const openAt = t + 1000;
        t = Tick(e, w, r, io, t, openAt + 700000);
        Require(e.Total(Cnt::FollowOtherMap) == 0, "an open episode is not counted before it closes");
        Require(io.CountLines(" follow_other_map_open=1") > 0, "minute2 shows the open episode (a level)");
        {
            std::string const last = LastLine(io, "[GroupMgr] minute2 ");
            std::size_t const at = last.find(" follow_other_map_open_max_ms=");
            Require(at != std::string::npos && std::stoull(last.substr(at + 30)) >= 600000ull &&
                std::stoull(last.substr(at + 30)) <= 700000ull, "minute2 shows the open episode's age (600-700 s here)");
        }
        w.status[follower].mapId = 1;
        t = Tick(e, w, r, io, t, t + 1000);
        std::uint32_t const ms = t - openAt;
        Require(e.Total(Cnt::FollowOtherMap) == 1 && e.Total(Cnt::FollowOtherMap600) == 1 && e.Total(Cnt::FollowOtherMapMs) == ms &&
            e.Total(Cnt::FollowOtherMapShort) == 0, "back on the leader's map: one episode, >= 600 s, its ms");
        Require(io.CountLines("[GroupMgr] event=other_map group=") == 1 &&
            io.CountLines((" ms=" + std::to_string(ms) + " end=back reason=-").c_str()) == 1, "one other_map line with its ms and end=back");
        Require(e.Total(Cnt::FollowQuestMs) == base0 + (t - baseAt), "the base runs on through the episode");
        t = Tick(e, w, r, io, t, t + 121000);
        Require(EndsWith(LastLine(io, "[GroupMgr] minute2 "), " follow_other_map_max_ms=0 follow_other_map_open=0 follow_other_map_open_max_ms=0"),
            "a later minute: no max, nothing open");
        // A short episode, then switch_off (Types 0): the member ends and the episode closes as end=ended.
        w.status[follower].mapId = 2;
        t = Tick(e, w, r, io, t, t + 5000);
        r.types = 0;
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.Total(Cnt::FollowOtherMap) == 2 && e.Total(Cnt::FollowOtherMap600) == 1 && io.CountLines(" end=ended reason=switch_off") == 1,
            "switch_off closes the open episode (end=ended with its reason), short: not >= 600 s");
        t = Tick(e, w, r, io, t, t + 61000);
        Require(io.CountLines(" follow_other_map_open=1") > 0 && LastLine(io, "[GroupMgr] minute2 ").find(" follow_other_map_open=1") == std::string::npos,
            "after switch_off nothing stays open");
    }
    {
        // A stale leader snapshot opens nothing: the follower moves while the leader's status is old (the leader is silent, the
        // group ends too_small before its rules run, and no other_map line is written). A stale snapshot is a silent member,
        // so the Fresh check in QuestRules is a second line behind this; the contract pins it.
        Engine e;
        World w;
        FakeIo io;
        Rules const r = QuestOtherMapRules();
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t t = FormQuestPair(e, w, r, io, 1000, leader, follower);
        // The leader stops posting at t; the follower and the edges stay fresh. 30 s later the leader is still fresh.
        for (int i = 0; i < 30; ++i)
        {
            t += 1000;
            w.status[follower].receivedMs = t;
            for (auto& ed : w.edges)
                ed.second.receivedMs = t;
            Run(e, w, r, io, t);
        }
        Require(e.TotalLeave(EndReason::LeaderLost) == 0 && e.Total(Cnt::FollowOtherMap) == 0, "the leader is fresh for 30 s");
        // One second more: the leader's snapshot is stale in the pass the follower shows another map.
        t += 1000;
        w.status[follower].mapId = 2;
        w.status[follower].receivedMs = t;
        for (auto& ed : w.edges)
            ed.second.receivedMs = t;
        Run(e, w, r, io, t);
        Require(e.TotalLeave(EndReason::TooSmall) >= 1, "the silent leader ends the group (too_small: it no longer counts)");
        Require(e.Total(Cnt::FollowOtherMap) == 0 && io.CountLines("event=other_map") == 0, "stale leader: no episode opens or closes");
    }
    {
        // ADHOC groups are not measured (they have their own LeaderOtherMap rule).
        Engine e;
        World w;
        FakeIo io;
        Rules const r = AdhocRules();
        std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
        w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
        t = Tick(e, w, r, io, t, t + 1000);
        w.status[2].mapId = 2;
        t = Tick(e, w, r, io, t, t + 90000);
        Require(e.Total(Cnt::FollowOtherMap) == 0 && e.Total(Cnt::FollowQuestMs) == 0 && io.CountLines("event=other_map") == 0,
            "ADHOC: no episode, no base");
    }
    {
        // A joint map change: the follower's post shows the new map first, the leader's next one too (the group then ends
        // leader_stuck). The episode never counted: follow_other_map_short, no line.
        Engine e;
        World w;
        FakeIo io;
        Rules const r = QuestOtherMapRules();
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t t = FormQuestPair(e, w, r, io, 1000, leader, follower);
        w.status[follower].mapId = 2;
        t = Tick(e, w, r, io, t, t + 1000);
        w.status[leader].mapId = 2;
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.Total(Cnt::FollowOtherMapShort) == 1 && e.Total(Cnt::FollowOtherMap) == 0 && io.CountLines("event=other_map") == 0,
            "joint map change: one short episode, not counted, no line");
        Require(e.TotalLeave(EndReason::LeaderStuck) >= 1, "the leader off the group's map ends it");
    }
    {
        // The leader leaves the group's map: the episode opened in that pass ends with the group at once (short, no line).
        Engine e;
        World w;
        FakeIo io;
        Rules const r = QuestOtherMapRules();
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t t = FormQuestPair(e, w, r, io, 1000, leader, follower);
        w.status[leader].mapId = 2;
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.TotalLeave(EndReason::LeaderStuck) >= 1 && e.Total(Cnt::FollowOtherMapShort) == 1 && e.Total(Cnt::FollowOtherMap) == 0 &&
            io.CountLines("event=other_map") == 0, "leader_stuck: no 0 ms episode");
    }
    {
        // ForgetGone (logout, roster release): the open episode closes at the last pass (end=gone), its line at the next pass.
        Engine e;
        World w;
        FakeIo io;
        Rules const r = QuestOtherMapRules();
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t t = FormQuestPair(e, w, r, io, 1000, leader, follower);
        w.status[follower].mapId = 2;
        std::uint32_t const openAt = t + 1000;
        t = Tick(e, w, r, io, t, t + 5000);
        e.ForgetGone([leader](std::uint32_t low) { return low == leader; });
        Require(e.Total(Cnt::FollowOtherMap) == 1 && e.Total(Cnt::FollowOtherMapMs) == t - openAt, "gone: counted at the last pass");
        Require(io.CountLines("event=other_map") == 0, "gone: no line before the next pass");
        w.status.erase(follower);
        t = Tick(e, w, r, io, t, t + 1000);
        Require(io.CountLines((" ms=" + std::to_string(t - 1000 - openAt) + " end=gone reason=-").c_str()) == 1, "gone: the line at the next pass");
    }
    {
        // A resume (> 120 s without a pass): the open episode ends at the last pass before the gap (the base skips the gap).
        Engine e;
        World w;
        FakeIo io;
        Rules const r = QuestOtherMapRules();
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t t = FormQuestPair(e, w, r, io, 1000, leader, follower);
        w.status[follower].mapId = 2;
        std::uint32_t const openAt = t + 1000;
        t = Tick(e, w, r, io, t, t + 5000);
        std::uint64_t const base = e.Total(Cnt::FollowQuestMs);
        Refresh(w, t + 200000);
        Run(e, w, r, io, t + 200000, true);
        Require(e.Total(Cnt::FollowOtherMap) == 1 && e.Total(Cnt::FollowOtherMapMs) == t - openAt &&
            io.CountLines((" ms=" + std::to_string(t - openAt) + " end=resume reason=-").c_str()) == 1, "resume: closed at the last pass");
        Require(e.Total(Cnt::FollowQuestMs) == base, "resume: the base skips the gap");
    }
    {
        // The minute2 tail at the largest values stays far inside the buffer.
        MinuteCounts m;
        for (auto& v : m.c)
            v = ~std::uint64_t(0);
        for (auto& v : m.leave)
            v = ~std::uint64_t(0);
        m.skipUnknown30m = ~std::uint64_t(0);
        m.otherMapMaxMs = ~std::uint64_t(0);
        m.otherMapOpen = ~std::uint64_t(0);
        m.otherMapOpenMaxMs = ~std::uint64_t(0);
        char buf[2048];
        int const n = FormatMinute2(buf, sizeof(buf), m);
        Require(n > 0 && std::size_t(n) < sizeof(buf) && EndsWith(buf, " follow_other_map_open_max_ms=18446744073709551615"),
            "minute2 at the largest values: complete, ends with follow_other_map_open_max_ms");
    }
}

// T30-1f (R9 V3): BotGroups.Manager.AckTimeoutSeconds - the key read (clamp, default) and the deadline it sets in the engine.
void TestAckTimeoutKey()
{
    Require(ClampAckTimeoutSeconds(-5) == 10 && ClampAckTimeoutSeconds(0) == 10 && ClampAckTimeoutSeconds(9) == 10,
        "AckTimeoutSeconds below 10 acts like 10");
    Require(ClampAckTimeoutSeconds(10) == 10 && ClampAckTimeoutSeconds(15) == 15 && ClampAckTimeoutSeconds(20) == 20,
        "AckTimeoutSeconds 10..20 is kept");
    Require(ClampAckTimeoutSeconds(21) == 20 && ClampAckTimeoutSeconds(std::int64_t(0x7FFFFFFF)) == 20,
        "AckTimeoutSeconds above 20 acts like 20");
    Require(AckTimeoutMs(0) == 10000 && AckTimeoutMs(15) == 15000 && AckTimeoutMs(4000000000u) == 20000,
        "AckTimeoutMs: seconds to ms, clamped again");
    Require(Rules().ackTimeoutSeconds == kAckTimeoutSecondsDefault && AckTimeoutMs(Rules().ackTimeoutSeconds) == kAckTimeoutMs,
        "the default is the old fixed 10 s");

    // The R9 case: both Enters answered 11.3 s after they went out (a far-move wait chunk). 10 s: both time out first.
    {
        Engine e;
        World w;
        FakeIo io;
        Rules const r = AdhocRules();
        std::uint32_t const sent = FormAdhocPair(e, w, r, io, 1000);
        Tick(e, w, r, io, sent, sent + 11000);
        Require(e.Total(Cnt::AckTimeout) == 2 && e.TotalLeave(EndReason::AckTimeout) == 2, "10 s: the 11 s answers come too late");
    }
    // 15 s: the same answers apply and the group forms.
    {
        Engine e;
        World w;
        FakeIo io;
        Rules r = AdhocRules();
        r.ackTimeoutSeconds = 15;
        std::uint32_t const sent = FormAdhocPair(e, w, r, io, 1000);
        std::uint32_t t = Tick(e, w, r, io, sent, sent + 11000);
        Require(e.Total(Cnt::AckTimeout) == 0, "15 s: no timeout at 11 s");
        t += 300;
        Refresh(w, t);
        w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
        Run(e, w, r, io, t);
        Require(e.Total(Cnt::AckApp) == 2 && e.Total(Cnt::AckTimeout) == 0 && e.Total(Cnt::Formed) == 1,
            "15 s: the 11.3 s acks apply, the group forms");
    }
    // 15 s without any answer: no timeout at exactly 15 s, both one pass later (fail closed as before).
    {
        Engine e;
        World w;
        FakeIo io;
        Rules r = AdhocRules();
        r.ackTimeoutSeconds = 15;
        std::uint32_t const sent = FormAdhocPair(e, w, r, io, 1000);
        std::uint32_t t = Tick(e, w, r, io, sent, sent + 15000);
        Require(e.Total(Cnt::AckTimeout) == 0, "15 s: no timeout at exactly 15 s");
        Tick(e, w, r, io, t, t + 1000);
        Require(e.Total(Cnt::AckTimeout) == 2 && Posts(io, Verb::Exit) == 2, "15 s: then both time out, an Exit each");
    }
}

// T30-1f (OB-10 12.11.2026): at the largest deadline (20 s) the Exit chain - Exit 1, deadline, Exit 2 one pass later, its
// deadline (exit_failed) - ends before the orphan grace, with room for the GROUP handler's 10 s view interval; nothing answers.
void TestAckTimeoutOrphanGrace()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    r.ackTimeoutSeconds = kAckTimeoutSecondsMax;
    std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
    std::uint32_t exit1At = 0, exit2At = 0, failAt = 0, exit1 = 0;
    for (int i = 0; i < 120 && !failAt; ++i)
    {
        t += 1000;
        Refresh(w, t);
        Run(e, w, r, io, t);
        std::uint32_t const seq = SeqOf(io, 1, Verb::Exit);
        if (seq && !exit1)
        {
            exit1 = seq;
            exit1At = t;
        }
        else if (seq && seq != exit1 && !exit2At)
            exit2At = t;
        if (io.CountLines("[GroupMgr] event=exit_failed bot=1"))
            failAt = t;
    }
    Require(exit1At && exit2At && failAt, "20 s: Exit 1, the retry and exit_failed all happen");
    Require(exit2At - exit1At > AckTimeoutMs(kAckTimeoutSecondsMax), "20 s: the Exit deadline follows the key (no retry before 20 s)");
    Require(exit2At - exit1At <= AckTimeoutMs(kAckTimeoutSecondsMax) + 2000, "20 s: the retry one pass after the first deadline");
    Require(failAt - exit1At + 10000 <= kOrphanGraceMs, "20 s: the retry's deadline ends inside the orphan grace (+10 s view)");
    Require(e.Total(Cnt::ExitPending) >= 1 && e.Total(Cnt::ExitFailed) >= 1, "20 s: exit_pending, then exit_failed");
}
}

// ---- T33-1: the meeting lever (design T33 2.3-2.5; owner F1, F3, F7, F12-F16 = (a); OB-00 13.11. (a): Gather.Lever) ----------
Rules LeverQuestRules()
{
    Rules r = QuestRulesOnly();
    r.timers.rendezvousMinutes = 10;
    return r;
}

// T33-1 silent trap (OB-00 20.11.2026, R3): the reasons of the load note "[GroupMgr] lever_inert".
void TestGatherLeverInertReasons()
{
    // args: lever, gather, manager, types, supervisor, arbiter
    Require(LeverInertReasons(1, 2, 1, 3, 1, 2) == 0, "the T33-1 profile with arbiter 2 acts: no note");
    Require(LeverInertReasons(0, 2, 0, 0, 0, 0) == 0 && LeverInertReasons(1, 0, 0, 0, 0, 0) == 0,
        "lever off (0, or Gather 0 after the clamp): no note");
    Require(LeverInertReasons(1, 1, 0, 3, 1, 2) == kLeverInertManager, "Manager 0");
    Require(LeverInertReasons(1, 1, 4, 3, 1, 2) == kLeverInertManager, "Manager unknown (4)");
    Require(LeverInertReasons(1, 1, 1, 3, 0, 2) == kLeverInertSupervisor, "Supervisor 0");
    Require(LeverInertReasons(1, 2, 1, 3, 1, 1) == kLeverInertArbiter, "Arbiter 1 at load (T33-1 + console enforce)");
    Require(LeverInertReasons(1, 1, 1, 1, 1, 2) == kLeverInertNoQuest, "Types ADHOC only");
    Require(LeverInertReasons(1, 2, 3, 3, 1, 2) == kLeverInertCohorts && LeverInertReasons(1, 3, 1, 3, 2, 2) == kLeverInertCohorts,
        "Gather B with manager A only, Gather A with supervisor B only");
    Require(LeverInertReasons(1, 1, 2, 3, 3, 2) == kLeverInertCohorts && LeverInertReasons(1, 1, 3, 3, 2, 2) == kLeverInertCohorts,
        "Gather all, manager B with supervisor A only (and reverse): no candidate (OB-60 R3)");
    Require(LeverInertReasons(1, 2, 2, 3, 2, 2) == 0 && LeverInertReasons(1, 1, 2, 3, 1, 2) == 0 && LeverInertReasons(1, 3, 1, 3, 3, 2) == 0,
        "overlapping cohorts act");
    Require(!LeverInertHard(0) && !LeverInertHard(kLeverInertArbiter) && LeverInertHard(kLeverInertArbiter | kLeverInertManager) &&
        LeverInertHard(kLeverInertCohorts), "only the arbiter alone is soft (lever_pending)");
    Require(LeverInertReasons(1, 1, 0, 0, 0, 0) == (kLeverInertManager | kLeverInertSupervisor | kLeverInertArbiter | kLeverInertNoQuest),
        "the dist defaults plus Lever 1 / Gather 1: four reasons");
    Require(std::strcmp(LeverInertName(kLeverInertManager), "manager_off") == 0 &&
        std::strcmp(LeverInertName(kLeverInertSupervisor), "supervisor_off") == 0 &&
        std::strcmp(LeverInertName(kLeverInertArbiter), "arbiter_not_2_until_enforce") == 0 &&
        std::strcmp(LeverInertName(kLeverInertNoQuest), "types_no_quest") == 0 &&
        std::strcmp(LeverInertName(kLeverInertCohorts), "cohorts_disjoint") == 0 &&
        LeverInertName(0) == nullptr && LeverInertName(3) == nullptr && LeverInertName(32) == nullptr, "one name per reason bit");
}

// The pure parts: the key, the arm, the ladder, the mask.
void TestGatherLeverPure()
{
    Require(GatherLeverValid(0) && GatherLeverValid(1) && !GatherLeverValid(2) && !GatherLeverValid(0xFFFFFFFFu), "Gather.Lever: 0 and 1 only");
    Require(EffectiveGatherLever(1, 0) == 0 && EffectiveGatherLever(1, 2) == 1 && EffectiveGatherLever(0, 2) == 0 &&
        EffectiveGatherLever(2, 1) == 0, "the lever needs Gather != 0 and exactly 1");
    Require(GatherApplies(2, 1, GroupType::Quest, 3) && !GatherApplies(2, 1, GroupType::Quest, 4) && GatherApplies(3, 1, GroupType::Quest, 4) &&
        !GatherApplies(3, 1, GroupType::Quest, 3) && GatherApplies(1, 1, GroupType::Quest, 4), "the arm by the leader's guid (2 odd, 3 even, 1 all)");
    Require(!GatherApplies(1, 1, GroupType::Adhoc, 3) && !GatherApplies(1, 0, GroupType::Quest, 3) && !GatherApplies(0, 1, GroupType::Quest, 3),
        "QUEST only (F2 (a)), Lever 1 only, Gather != 0 only");
    Require(NextRung(Fallback::Walk, RungFacts()) == Fallback::Dissolve, "v1 ladder: walk -> dissolve (O6 (a), no hearthstone)");
    RungFacts h;
    h.hearthOn = true;
    h.hearthUseful = true;
    Require(NextRung(Fallback::Walk, h) == Fallback::Hearthstone && NextRung(Fallback::Hearthstone, h) == Fallback::Dissolve,
        "the hearthstone only with its own switch and useful (T33-3)");
    for (Fallback c : { Fallback::Walk, Fallback::HiddenHop, Fallback::Teleport, Fallback::Hearthstone, Fallback::Dissolve })
        Require(NextRung(c, h) != Fallback::HiddenHop && NextRung(c, h) != Fallback::Teleport &&
            NextRung(c, RungFacts()) == Fallback::Dissolve, "never a hidden hop or a teleport");
    ai::quest_groups::GroupFacts f;
    f.phase = ai::quest_groups::Phase::Rendezvous;
    f.formedAt = 1000;
    f.phaseSince = 1000;
    f.lastProgress = 1000;
    f.now = 1600;
    f.members = 2;
    ai::quest_groups::Timers t;
    t.rendezvousMinutes = 10;
    Require(ai::quest_groups::Decide(f, t).dissolve == ai::quest_groups::Dissolve::RendezvousTimeout, "unmasked: S7's rendezvous timeout at 10 min");
    Require(ai::quest_groups::Decide(MaskRendezvous(f), t).dissolve == ai::quest_groups::Dissolve::None &&
        ai::quest_groups::Decide(MaskRendezvous(f), t).next == ai::quest_groups::Phase::Rendezvous, "masked: the rendezvous branch never fires");
    f.gathered = true;
    Require(ai::quest_groups::Decide(MaskRendezvous(f), t).next == ai::quest_groups::Phase::Goal, "masked: gathered still goes to Goal");
    f.gathered = false;
    f.allComplete = true;
    Require(ai::quest_groups::Decide(MaskRendezvous(f), t).next == ai::quest_groups::Phase::TurnIn, "masked: all complete still goes to TurnIn");
    f.allComplete = false;
    f.realPlayer = true;
    Require(ai::quest_groups::Decide(MaskRendezvous(f), t).dissolve == ai::quest_groups::Dissolve::RealPlayer, "masked: the safety rules stay");
}

// 3.1, F1 (a): a meeting group's Enter carries b15 = 1 and kind a (follow); Lever 0 (or a leader outside the arm) packs T30's.
void TestGatherLeverEnter()
{
    for (std::uint32_t lever = 0; lever <= 1; ++lever)
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = lever;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        FormQuestPair(e, w, LeverQuestRules(), io, 1000, leader, follower);
        std::size_t enters = 0;
        for (auto const& p : io.posts)
        {
            DirectiveBits const d = UnpackDirective(p.second.b);
            if (d.verb != Verb::Enter)
                continue;
            ++enters;
            Require(d.gatherFlag == (lever == 1) && d.gatherKind == kGatherKindFollow, "Enter: b15 only with the lever, kind a (follow)");
        }
        Require(enters == 2, "both Enters checked");
        Require(io.CountLines("[GroupMgr] event=gather_open group=") == lever && e.MeetingsOpen() == lever && e.Lever().open == lever,
            "a meeting opens at formed only with the lever");
        Require(lever == 0 || io.CountLines(" type=quest mode=follow ") == 1, "gather_open names type quest and mode follow");
    }
    // Gather 2 (cohort B, odd leaders) with Lever 1: a group of an even leader gets no meeting.
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 2;
        w.lever = 1;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        FormQuestPair(e, w, LeverQuestRules(), io, 1000, leader, follower);
        bool const odd = (leader & 1u) != 0;
        Require(e.MeetingsOpen() == (odd ? 1u : 0u), "Gather 2: the meeting only for an odd leader (F8 (a))");
        for (auto const& p : io.posts)
            if (UnpackDirective(p.second.b).verb == Verb::Enter)
                Require(UnpackDirective(p.second.b).gatherFlag == odd, "Gather 2: b15 by the leader's cohort");
    }
}

// OB-00 13.11. (a): Gather != 0 with Lever 0 is the shadow alone - the engine posts and writes exactly what it does with Gather 0
// (a whole QUEST group life up to its rendezvous_timeout), while the shadow measures the same groups.
void TestGatherLeverShadowOnly()
{
    Rules const r = LeverQuestRules();
    FakeIo ioOff;
    FakeIo ioShadow;
    Engine eOff;
    Engine eShadow;
    World wOff;
    World wShadow;
    wShadow.gather = 2;
    wShadow.lever = 0;
    GatherShadow shadow;
    std::vector<std::string> shadowLines;
    // One pass of both worlds, the shadow after the Lever 0 engine (as RunGather after RunDirectives), from the first pass on (the
    // shadow measures only groups it saw forming).
    auto both = [&](std::uint32_t t)
    {
        Refresh(wOff, t);
        Refresh(wShadow, t);
        Run(eOff, wOff, r, ioOff, t);
        Run(eShadow, wShadow, r, ioShadow, t);
        ShadowInput in;
        in.nowMs = t;
        in.mgrMs = 1u + std::uint64_t(t - wShadow.originMs);
        in.gather = wShadow.gather;
        in.rendezvousMinutes = r.timers.rendezvousMinutes;
        in.rules = LeverRules();
        in.status = &wShadow.status;
        in.places = &wShadow.places;
        in.swept = &eShadow.Swept();
        in.gatherLever = wShadow.lever;
        in.lever = &eShadow.Lever();
        in.leverMeetings = eShadow.MeetingsOpen();
        shadow.Pass(eShadow.Groups(), in, [&shadowLines](char const* line) { shadowLines.emplace_back(line); });
    };
    std::uint32_t t = 1000;
    SetQuestPair(wOff, t, -1);
    SetQuestPair(wShadow, t, -1);
    both(t);
    Require(ioOff.joins.size() == 1 && ioShadow.joins.size() == 1, "one QUEST join each");
    std::uint32_t const leader = ioOff.joins[0].inviter;
    std::uint32_t const follower = ioOff.joins[0].invitee;
    SetPlace(wShadow, leader, t, 0.0f, 0.0f);
    SetPlace(wShadow, follower, t, 100.0f, 0.0f);
    t += 1000;
    for (World* w : { &wOff, &wShadow })
    {
        w->outcomes.push_back(Outcome(follower, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(*w, follower, t, 88, leader, 2);
        SetEdge(*w, leader, t, 88, leader, 2);
    }
    both(t);
    t += 1000;
    wOff.acks.push_back(AckFor(leader, SeqOf(ioOff, leader, Verb::Enter), mi::kAckApplied));
    wOff.acks.push_back(AckFor(follower, SeqOf(ioOff, follower, Verb::Enter), mi::kAckApplied));
    wShadow.acks.push_back(AckFor(leader, SeqOf(ioShadow, leader, Verb::Enter), mi::kAckApplied));
    wShadow.acks.push_back(AckFor(follower, SeqOf(ioShadow, follower, Verb::Enter), mi::kAckApplied));
    both(t);
    Require(eOff.Total(Cnt::Formed) == 1 && eShadow.Total(Cnt::Formed) == 1, "both formed");
    std::uint32_t const end = t + 700000;
    while (t < end)
    {
        t += 1000;
        both(t);
    }
    Require(eOff.TotalLeave(EndReason::RendezvousTimeout) == 2 && eShadow.TotalLeave(EndReason::RendezvousTimeout) == 2,
        "both end by T30's rendezvous_timeout");
    Require(ioOff.lines == ioShadow.lines, "Lever 0: the same engine lines as Gather 0");
    Require(ioOff.posts.size() == ioShadow.posts.size(), "Lever 0: the same number of directives");
    for (std::size_t i = 0; i < ioOff.posts.size(); ++i)
        Require(ioOff.posts[i].first == ioShadow.posts[i].first && ioOff.posts[i].second.a == ioShadow.posts[i].second.a &&
            ioOff.posts[i].second.b == ioShadow.posts[i].second.b && ioOff.posts[i].second.c == ioShadow.posts[i].second.c &&
            ioOff.posts[i].second.mapId == ioShadow.posts[i].second.mapId, "Lever 0: byte-equal directives");
    Require(ioShadow.CountLines("event=gather_open") == 0 && eShadow.Lever().open == 0, "Lever 0: no meeting");
    std::size_t phase = 0;
    std::size_t lever0 = 0;
    for (std::string const& l : shadowLines)
    {
        phase += l.find("[GroupMgr] event=phase group=") != std::string::npos ? 1 : 0;
        lever0 += l.find(" lever=0 lever_open=0 ") != std::string::npos ? 1 : 0;
    }
    Require(phase >= 1 && lever0 >= 10, "Lever 0: the shadow measures (event=phase, minute3 with lever=0)");
}

// The meeting of a pair: the T33 verdict on the places replaces T30's gathered; the one deadline on the manager clock; the
// rendezvous branch of Decide masked, so T30's wall clock never ends it.
void TestGatherLeverMeeting()
{
    Rules const r = LeverQuestRules();
    // The places far apart, the wall clock 30 s ahead of the manager clock: T30 alone would end the group at 10 min wall time;
    // the lever ends it at 10 min on the manager clock, exactly, with one gather_end.
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = 1;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t const formed = FormQuestPair(e, w, r, io, 1000, leader, follower);
        SetPlace(w, leader, formed, 0.0f, 0.0f);
        SetPlace(w, follower, formed, 100.0f, 0.0f);
        // A world gap after 60 s: the wall clock runs 30 s ahead of the manager clock from then on.
        std::uint32_t t = Tick(e, w, r, io, formed, formed + 60000);
        w.clockLagMs = 30000;
        t = Tick(e, w, r, io, t, formed + 629000);
        Require(e.Groups().size() == 1 && e.TotalLeave(EndReason::RendezvousTimeout) == 0 && e.MeetingsOpen() == 1,
            "masked: no end at 10 min wall time, none before the deadline on the manager clock");
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 2 && e.Lever().endTimeout == 1 && e.Lever().ended == 1 &&
            e.Lever().gathered == 0, "the deadline: rendezvous_timeout exactly at RendezvousMinutes on the manager clock");
        Require(io.CountLines("[GroupMgr] event=gather_end group=") == 1 && io.CountLines(" reason=rendezvous_timeout arrived=0/1 ms=600000") == 1,
            "one gather_end with its reason, arrived 0 of 1, ms on the manager clock");
    }
    // T33 judges the places, not the statuses: the statuses 10 yd apart (T30 would see gathered), the places 100 yd: no meeting
    // yet; then the follower's place within 30 yd: gathered, Goal, one event=arrived and one event=gathered.
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = 1;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t const formed = FormQuestPair(e, w, r, io, 1000, leader, follower);
        w.status[follower].x = w.status[leader].x + 10.0f;
        w.status[follower].y = w.status[leader].y;
        SetPlace(w, leader, formed, 0.0f, 0.0f);
        SetPlace(w, follower, formed, 100.0f, 0.0f);
        std::uint32_t t = Tick(e, w, r, io, formed, formed + 20000);
        Require(e.Groups().begin()->second.phase == ai::quest_groups::Phase::Rendezvous && e.MeetingsOpen() == 1,
            "the statuses close, the places far: not gathered");
        SetPlace(w, follower, t, 20.0f, 0.0f);
        w.status[follower].mapId = 1;
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.Groups().begin()->second.phase == ai::quest_groups::Phase::Goal && e.MeetingsOpen() == 0 && e.Lever().gathered == 1 &&
            e.Lever().arrived == 1 && e.Lever().ended == 0, "the place within 30 yd: gathered, Goal");
        Require(io.CountLines("[GroupMgr] event=arrived group=") == 1 && io.CountLines(" late=0 dead=0") == 1 &&
            io.CountLines("[GroupMgr] event=gathered group=") == 1 && io.CountLines(" members=2") >= 1, "one arrived, one gathered line");
        Tick(e, w, r, io, t, t + 700000);
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 0 && e.Lever().ended == 0, "gathered: one meeting per group, no deadline after it");
    }
    // Without the lever the same statuses gather at once by T30's own rule (the comparison above).
    {
        Engine e;
        World w;
        FakeIo io;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t const formed = FormQuestPair(e, w, r, io, 1000, leader, follower);
        w.status[follower].x = w.status[leader].x + 10.0f;
        w.status[follower].y = w.status[leader].y;
        Tick(e, w, r, io, formed, formed + 2000);
        Require(e.Groups().begin()->second.phase == ai::quest_groups::Phase::Goal, "Lever 0: T30 gathers on the statuses");
    }
    // F12 (a): a dead follower at the point counts as there (dead=1); F15 (a): a place on another map is not there.
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = 1;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t const formed = FormQuestPair(e, w, r, io, 1000, leader, follower);
        SetPlace(w, leader, formed, 0.0f, 0.0f);
        SetPlace(w, follower, formed, 5.0f, 0.0f, 2);
        std::uint32_t t = Tick(e, w, r, io, formed, formed + 5000);
        Require(e.MeetingsOpen() == 1 && e.Lever().arrived == 0, "F15 (a): another map is not there");
        SetPlace(w, follower, t, 5.0f, 0.0f, 1);
        mi::StatusFlags fl = mi::UnpackFlags(w.status[follower].flags);
        fl.alive = false;
        w.status[follower].flags = mi::PackFlags(fl);
        Tick(e, w, r, io, t, t + 1000);
        Require(e.Lever().gathered == 1 && io.CountLines(" late=0 dead=1") == 1, "F12 (a): dead at the point counts as there");
    }
}

// F13 (a) and K1-4: four bots. Join 4 waits while the meeting is open; an arrived member that walks off again counts
// arrived_lost; after gathered join 4 goes, its Enter carries b15, and it gets its own deadline from its ack - out alone with
// gather_timeout (the group stays), or arrived late=1.
void TestGatherLeverLateMembers()
{
    for (int arrive = 0; arrive <= 1; ++arrive)
    {
        Rules const r = LeverQuestRules();
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = 1;
        std::uint32_t t = 1000;
        for (std::uint32_t b = 1; b <= 4; ++b)
        {
            SetStatus(w, b, t, 30.0f * float(b - 1), 0.0f, 300, -1);
            SetEdge(w, b, t);
            SetWish(w, b, t, 300, 30.0f * float(b - 1), 0.0f);
        }
        Run(e, w, r, io, t);
        Require(io.joins.size() == 1 && e.Groups().size() == 1 && e.Groups().begin()->second.m.size() == 4, "one QUEST group of four, one join");
        std::uint32_t const leader = io.joins[0].inviter;
        std::uint32_t const a = io.joins[0].invitee;
        t += 1000;
        Refresh(w, t);
        w.outcomes.push_back(Outcome(a, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, a, t, 88, leader, 2);
        SetEdge(w, leader, t, 88, leader, 2);
        Run(e, w, r, io, t);
        Require(io.joins.size() == 2 && io.joins[1].groupId == 88, "join 3 queued with the core id before the group formed");
        std::uint32_t const b = io.joins[1].invitee;
        std::uint32_t c = 0;
        for (std::uint32_t x = 1; x <= 4; ++x)
            if (x != leader && x != a && x != b)
                c = x;
        SetPlace(w, leader, t, 0.0f, 0.0f);
        SetPlace(w, a, t, 200.0f, 0.0f);
        SetPlace(w, b, t, 200.0f, 0.0f);
        SetPlace(w, c, t, 300.0f, 0.0f);
        // Formed (two acked) in the pass that also confirms join 3: its Enter goes out, join 4 is held from now on. The verdict
        // judges the acked followers only (T30's set): a far away keeps the meeting open.
        t += 1000;
        Refresh(w, t);
        w.acks.push_back(AckFor(leader, SeqOf(io, leader, Verb::Enter), mi::kAckApplied));
        w.acks.push_back(AckFor(a, SeqOf(io, a, Verb::Enter), mi::kAckApplied));
        w.outcomes.push_back(Outcome(b, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
        SetEdge(w, b, t, 88, leader, 3);
        SetEdge(w, leader, t, 88, leader, 3);
        SetEdge(w, a, t, 88, leader, 3);
        Run(e, w, r, io, t);
        Require(e.Total(Cnt::Formed) == 1 && e.MeetingsOpen() == 1, "formed: the meeting is open");
        Require(io.joins.size() == 2 && e.Lever().joinHeld == 1, "F13 (a): join 4 held while the meeting is open");
        Require(UnpackDirective(io.posts.back().second.b).gatherFlag && io.posts.back().first == b, "join 3's Enter carries b15");
        t += 1000;
        Refresh(w, t);
        w.acks.push_back(AckFor(b, SeqOf(io, b, Verb::Enter), mi::kAckApplied));
        Run(e, w, r, io, t);
        t = Tick(e, w, r, io, t, t + 5000);
        Require(e.Lever().arrived == 0 && e.MeetingsOpen() == 1, "b acked before gathered: judged with the group, nobody there yet");
        SetPlace(w, a, t, 10.0f, 0.0f);
        t = Tick(e, w, r, io, t, t + 5000);
        Require(e.Lever().arrived == 1 && io.joins.size() == 2 && e.Lever().joinHeld == 1, "a arrived, b not: still open, join 4 held (counted once)");
        SetPlace(w, a, t, 100.0f, 0.0f);
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.Lever().arrivedLost == 1 && e.MeetingsOpen() == 1, "a walks off before gathered: arrived_lost");
        SetPlace(w, a, t, 10.0f, 0.0f);
        SetPlace(w, b, t, 20.0f, 0.0f);
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.Lever().gathered == 1 && e.Lever().arrived == 2 && e.MeetingsOpen() == 0, "a and b there: gathered (counted once each)");
        Require(io.joins.size() == 3 && io.joins[2].invitee == c, "after gathered join 4 goes");
        t += 1000;
        Refresh(w, t);
        w.outcomes.push_back(Outcome(c, leader, go::OpKind::Join, go::ManagerOpResult::Executed));
        for (std::uint32_t x : { leader, a, b, c })
            SetEdge(w, x, t, 88, leader, 4);
        Run(e, w, r, io, t);
        Require(io.posts.back().first == c && UnpackDirective(io.posts.back().second.b).gatherFlag, "join 4's Enter carries b15");
        t += 1000;
        Refresh(w, t);
        w.acks.push_back(AckFor(c, SeqOf(io, c, Verb::Enter), mi::kAckApplied));
        Run(e, w, r, io, t);
        std::uint32_t const acked = t;
        if (arrive)
        {
            t = Tick(e, w, r, io, t, t + 30000);
            SetPlace(w, c, t, 25.0f, 0.0f);
            t = Tick(e, w, r, io, t, t + 1000);
            Require(e.Lever().arrivedLate == 1 && io.CountLines(" late=1 dead=0") == 1, "the late member arrived: late=1");
            Tick(e, w, r, io, t, acked + 700000);
            Require(e.Lever().memberTimeout == 0 && e.TotalLeave(EndReason::GatherTimeout) == 0, "arrived: no own deadline any more");
        }
        else
        {
            t = Tick(e, w, r, io, t, acked + 599000);
            Require(e.TotalLeave(EndReason::GatherTimeout) == 0, "the late member's own deadline: not before RendezvousMinutes from its ack");
            Tick(e, w, r, io, t, acked + 600000);
            Require(e.TotalLeave(EndReason::GatherTimeout) == 1 && e.Lever().memberTimeout == 1, "the late member out alone: gather_timeout");
            Require(e.Groups().size() == 1 && e.Groups().begin()->second.state == GroupState::Active, "the group stays (>= 2 live)");
            Require(io.CountLines("[GroupMgr] event=leave group=") == 1 && io.CountLines(" reason=gather_timeout ") == 1,
                "one leave line with gather_timeout");
        }
        Require(e.Lever().ended == 0, "gathered meetings have no gather_end");
    }
}

// 2.8 switch-off: the lever off closes an open meeting (gather_end switch_off) and the group goes on under T30 (its wall-clock
// rendezvous timeout from formed). 2.5 resume: a resumed pass gives open meetings a fresh deadline.
void TestGatherLeverSwitchOffResume()
{
    Rules const r = LeverQuestRules();
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = 1;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t const formed = FormQuestPair(e, w, r, io, 1000, leader, follower);
        SetPlace(w, leader, formed, 0.0f, 0.0f);
        SetPlace(w, follower, formed, 100.0f, 0.0f);
        std::uint32_t t = Tick(e, w, r, io, formed, formed + 60000);
        w.lever = 0;
        t = Tick(e, w, r, io, t, t + 1000);
        Require(e.MeetingsOpen() == 0 && e.Lever().switchOff == 1 && e.Lever().ended == 1 && e.Groups().size() == 1 &&
            io.CountLines(" reason=switch_off arrived=0/1 ") == 1, "switch-off: gather_end switch_off, the group goes on");
        w.lever = 1;
        t = Tick(e, w, r, io, t, t + 5000);
        Require(e.MeetingsOpen() == 0 && e.Lever().open == 1, "switched on again: the group gets no new meeting");
        Tick(e, w, r, io, t, formed + 601000);
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 2 && e.Lever().endTimeout == 0, "then T30's own rendezvous timeout");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        w.gather = 1;
        w.lever = 1;
        std::uint32_t leader = 0;
        std::uint32_t follower = 0;
        std::uint32_t const formed = FormQuestPair(e, w, r, io, 1000, leader, follower);
        SetPlace(w, leader, formed, 0.0f, 0.0f);
        SetPlace(w, follower, formed, 100.0f, 0.0f);
        std::uint32_t t = Tick(e, w, r, io, formed, formed + 300000);
        t += 1000;
        Refresh(w, t);
        Run(e, w, r, io, t, true);
        std::uint32_t const resumedAt = t;
        Require(e.Lever().resume == 1 && e.MeetingsOpen() == 1, "resume: counted, the meeting stays open");
        t = Tick(e, w, r, io, t, resumedAt + 599000);
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 0, "resume: the fresh deadline runs from the resumed pass");
        Tick(e, w, r, io, t, resumedAt + 600000);
        Require(e.TotalLeave(EndReason::RendezvousTimeout) == 2 && e.Lever().endTimeout == 1, "resume: then the deadline");
    }
}

// ---- twow-repo#751 part A (T34; design notes v0.2/v0.3, OB-10 + CLI-Projekt 06.12.2026): the DUNGEON manager side ----------
// One allowlisted dungeon (map 36, Alliance, bossTop 20 -> band 20-23), its meeting point at (0, 0) on map 1 (the bots' map in
// SetStatus), entrance trigger 78, exit trigger 119 at (5, 6) inside.
DungeonMapInfo const kTestDungeon = [] {
    DungeonMapInfo d;
    d.info.map = 36;
    d.info.teamMask = kTeamAlliance;
    d.info.bossTop = 20;
    d.info.meetingMap = 1;
    d.info.hasMeeting = true;
    d.info.mx = 0.0f;
    d.info.my = 0.0f;
    d.entranceTrigger = 78;
    d.exitTrigger = 119;
    d.exitX = 5.0f;
    d.exitY = 6.0f;
    return d;
}();

Rules DungeonTestRules(bool live)
{
    Rules r;
    r.mode = 1;
    r.types = kTypeDungeon;
    r.statusSeconds = 10;
    r.intervalMs = 1000;
    r.dungeonOn = live;
    r.dungeonInfos = &kTestDungeon;
    r.dungeonInfoCount = 1;
    return r;
}

constexpr std::uint32_t kDTank = 11;
constexpr std::uint32_t kDHealer = 12;
constexpr std::uint32_t kDCore = 99;

// Bots 11 (tank), 12 (healer), 13-15 (dps), level 20, ungrouped, 10-40 yd from the meeting point.
void SetDungeonFive(World& w, std::uint32_t t)
{
    for (std::uint32_t low = kDTank; low <= 15; ++low)
    {
        SetStatus(w, low, t, float(low - 10) * 8.0f, 0.0f);
        w.status[low].level = 20;
        w.status[low].role = std::uint8_t(low == kDTank ? Role::Tank : low == kDHealer ? Role::Healer : Role::Dps);
        SetEdge(w, low, t);
    }
}

// One pass with the bots' answers to the last pass: every new join executed (core group kDCore, the tank leads, the edges of
// the joined show the size), every new Enter / Update applied.
struct DungeonDriver
{
    std::size_t joinsSeen = 0;
    std::size_t postsSeen = 0;
    std::vector<std::uint32_t> joined;
    bool edges = true;   // false: the edges are the test's own (the end)
    bool acks = true;

    std::uint32_t Step(Engine& e, World& w, Rules const& r, FakeIo& io, std::uint32_t t)
    {
        t += 1000;
        Refresh(w, t);
        for (; joinsSeen < io.joins.size(); ++joinsSeen)
        {
            w.outcomes.push_back(Outcome(io.joins[joinsSeen].invitee, io.joins[joinsSeen].inviter, go::OpKind::Join,
                go::ManagerOpResult::Executed));
            joined.push_back(io.joins[joinsSeen].invitee);
        }
        if (edges && !joined.empty())
        {
            std::uint32_t const members = std::uint32_t(joined.size()) + 1;
            SetEdge(w, kDTank, t, kDCore, kDTank, members);
            for (std::uint32_t low : joined)
                SetEdge(w, low, t, kDCore, kDTank, members);
        }
        for (; postsSeen < io.posts.size(); ++postsSeen)
        {
            Verb const v = UnpackDirective(io.posts[postsSeen].second.b).verb;
            if (acks && (v == Verb::Enter || v == Verb::Update))
                w.acks.push_back(AckFor(io.posts[postsSeen].first, io.posts[postsSeen].second.a, mi::kAckApplied));
        }
        Run(e, w, r, io, t);
        return t;
    }
};

std::size_t LegPosts(FakeIo const& io, DungeonLeg leg)
{
    std::size_t n = 0;
    for (auto const& p : io.posts)
    {
        DirectiveBits const d = UnpackDirective(p.second.b);
        n += d.verb == Verb::Update && d.type == GroupType::Dungeon && d.leg == std::uint8_t(leg) ? 1 : 0;
    }
    return n;
}

// Forms the five and drives them to Ready (5 acked, the leader's edge shows 5). Returns the time of the Ready pass.
std::uint32_t DungeonToReady(Engine& e, World& w, Rules const& r, FakeIo& io, DungeonDriver& d, std::uint32_t t)
{
    SetDungeonFive(w, t);
    Run(e, w, r, io, t);
    Require(io.CountLines("event=dungeon_form group=") == 1 && io.CountLines(" leader=11 map=36 min=20 max=23 healer=12 dps=13,14,15") == 1,
        "T34: one DUNGEON group, the tank leads, the band of bossTop 20");
    for (int i = 0; i < 40 && io.readies.empty(); ++i)
        t = d.Step(e, w, r, io, t);
    Require(io.readies.size() == 1 && io.readies[0].core == kDCore && io.readies[0].map == 36 && io.readies[0].minLevel == 20 &&
        io.readies[0].maxLevel == 23, "T34: Ready posted once 5 are acked and the leader's edge shows 5");
    return t;
}

// Default 0 / key 0 (brief hard rule): with Types without bit 4 the T34 inputs change no line - the same lines as a plain run,
// none of them names a dungeon. The dungeon type on but the gate not live: no DUNGEON group, minute2 ends with the tail.
void TestDungeonKeyZero()
{
    auto script = [](bool withT34Inputs, std::vector<std::string>& out) {
        Engine e;
        World w;
        FakeIo io;
        Rules r = AdhocRules();
        if (withT34Inputs)
        {
            r.dungeonOn = true;   // the gate as the game would never set it without bit 4: Types decides
            r.dungeonInfos = &kTestDungeon;
            r.dungeonInfoCount = 1;
        }
        std::uint32_t t = FormAdhocPair(e, w, r, io, 1000);
        if (withT34Inputs)
        {
            w.status[1].role = std::uint8_t(Role::Tank);
            w.dungeonBot.entryEnter = 3;
            w.runEnds.push_back(RunEndIn{kDCore, 1, DungeonEnd::Ended});
        }
        Tick(e, w, r, io, t, t + 125000);
        out = io.lines;
    };
    std::vector<std::string> plain;
    std::vector<std::string> t34;
    script(false, plain);
    script(true, t34);
    Require(plain == t34, "T34 key 0: the same lines with the T34 inputs as without");
    for (std::string const& l : t34)
        Require(l.find("dungeon") == std::string::npos && l.find("event=orphan") == std::string::npos, "T34 key 0: no dungeon line or field");

    Engine e;
    World w;
    FakeIo io;
    Rules const r = DungeonTestRules(false);
    SetDungeonFive(w, 1000);
    Tick(e, w, r, io, 1000, 63000);
    Require(io.joins.empty() && io.readies.empty() && io.CountLines("event=dungeon_form") == 0, "T34 not live: no DUNGEON group");
    Require(io.CountLines("[GroupMgr] minute2 ") == 1 && io.CountLines(" dungeon_live=0 dungeon_formed=0") == 1 &&
        io.CountLines(" dungeon_disband_orphan=0") == 1, "T34 type on: minute2 ends with the dungeon tail (live 0)");
}

// Forming -> Ready -> legs 1-3 -> Started -> hold (only once the leg 4 is posted to ALL) -> RunEnd -> leg 5 for those inside ->
// all out -> the group ends -> leaves -> Sweep posts the group-gone (only there, only once).
void TestDungeonRun()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
    Require(e.Groups().size() == 1, "T34: one group");
    std::uint32_t const serial = e.Groups().begin()->first;
    Require(io.readies[0].serial == serial && io.CountLines("event=dungeon_ready group=") == 1, "T34: the Ready line");
    // Review rm 6: the four joins all go to the tank (the QUEST join path: inviter = the tank), no quest, no T33 meeting.
    Require(io.joins.size() == 4, "T34: four joins for the five");
    for (JoinCall const& j : io.joins)
        Require(j.inviter == kDTank && j.type == GroupType::Dungeon && j.questId == 0 && j.invitee > kDTank && j.invitee <= 15,
            "T34: each join with inviter = the tank, type DUNGEON, quest 0");
    Require(io.CountLines("event=gather_open") == 0 && io.CountLines("event=gathered") == 0, "T34: no meeting for a DUNGEON group");
    // The leader stands at the meeting point (8 yd): wave 1 to all five, c = the entrance trigger, the meeting point's map.
    Require(LegPosts(io, DungeonLeg::Wave1) == 5 && LegPosts(io, DungeonLeg::Wave2) == 0, "T34: leg 2 to all five");
    for (auto const& p : io.posts)
        if (UnpackDirective(p.second.b).verb == Verb::Update)
            Require(p.second.c == 78 && p.second.mapId == 1 && UnpackDirective(p.second.b).serial == std::uint16_t(serial),
                "T34: legs 1-3 carry the entrance trigger and the meeting point");
    t = d.Step(e, w, r, io, t);
    Require(e.Total(Cnt::AckApp) >= 10 && io.readies.size() == 1, "T34: the Update acks applied, Ready not posted again");
    // Wave 2 only after the leader's status shows the dungeon map.
    w.status[kDTank].mapId = 36;
    t = d.Step(e, w, r, io, t);
    Require(LegPosts(io, DungeonLeg::Wave2) == 5, "T34: leg 3 once the leader is inside");
    Require(!e.View().InRunHold(kDCore, serial), "T34: no hold before Started");
    // Started, but one member's ring is full: no hold until the leg 4 reached all five.
    for (std::uint32_t low = 12; low <= 15; ++low)
        w.status[low].mapId = 36;
    w.runStarted.push_back(RunStartedIn{kDCore, serial});
    io.dropFor = 13;
    t = d.Step(e, w, r, io, t);
    Require(LegPosts(io, DungeonLeg::Hold) == 4 && !e.View().InRunHold(kDCore, serial) && io.CountLines("event=dungeon_hold") == 0,
        "T34: leg 4 to four of five - no hold yet");
    io.dropFor = 0;
    t = d.Step(e, w, r, io, t);
    Require(LegPosts(io, DungeonLeg::Hold) == 5 && e.View().InRunHold(kDCore, serial) && !e.View().InRunHold(kDCore, serial + 1) &&
        !e.View().InRunHold(kDCore + 1, serial) && io.CountLines("state=on") == 1, "T34: the hold once all five have leg 4");
    // A RunEnd of another serial is stale; the right one releases the hold and starts the way out; a duplicate does nothing.
    w.runEnds.push_back(RunEndIn{kDCore, serial + 7, DungeonEnd::Ended});
    t = d.Step(e, w, r, io, t);
    Require(e.View().InRunHold(kDCore, serial), "T34: a stale RunEnd keeps the hold");
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    t = d.Step(e, w, r, io, t);
    Require(!e.View().InRunHold(kDCore, serial) && io.CountLines("event=dungeon_run_end") == 1 && io.CountLines("state=off") == 1,
        "T34: RunEnd releases the hold once");
    Require(LegPosts(io, DungeonLeg::Exit) == 5, "T34: leg 5 to every member whose status shows the dungeon map");
    for (auto const& p : io.posts)
        if (UnpackDirective(p.second.b).leg == std::uint8_t(DungeonLeg::Exit) && UnpackDirective(p.second.b).verb == Verb::Update)
            Require(p.second.c == 119 && p.second.mapId == 36, "T34: leg 5 carries the exit trigger");
    // Out: statuses on the meeting map, received after the RunEnd -> the group ends; nothing posted to B before the Sweep.
    for (std::uint32_t low = kDTank; low <= 15; ++low)
        w.status[low].mapId = 1;
    t = d.Step(e, w, r, io, t);
    Require(io.CountLines("event=dungeon_end group=") == 1 && io.CountLines("reason=dungeon_run_end bucket=ended ready=1") == 1,
        "T34: all out -> the group ends with the RunEnd's bucket");
    Require(io.gones.empty(), "T34: no group-gone post while members are still in the core group");
    // The leaves: the edges show no group any more -> everybody left -> Sweep -> the group-gone post, once.
    d.edges = false;
    for (std::uint32_t low = kDTank; low <= 15; ++low)
    {
        SetEdge(w, low, t);
        w.status[low].role = 0;   // no role: no second DUNGEON group in the rest of the minute
    }
    for (int i = 0; i < 20 && !e.Groups().empty(); ++i)
        t = d.Step(e, w, r, io, t);
    Require(e.Groups().empty() && io.gones.size() == 1 && io.gones[0].core == kDCore && io.gones[0].serial == serial,
        "T34: Sweep posts the group-gone once");
    // A RunEnd after the group is gone: the group-gone again (B may have missed it), nothing else.
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    t = d.Step(e, w, r, io, t);
    Require(io.gones.size() == 2 && io.CountLines("event=dungeon_run_end") == 1, "T34: a late RunEnd re-posts the group-gone");
    Tick(e, w, r, io, t, t + 61000);
    Require(io.CountLines(" dungeon_live=1 dungeon_formed=1") == 1 && io.CountLines(" dungeon_hold_on=1 dungeon_hold_off=1") == 1 &&
        io.CountLines(" dungeon_stale_runend=1") == 1 && io.CountLines(" dungeon_gone_posted=1 dungeon_gone_repost=1") == 1 &&
        io.CountLines(" dungeon_disband_ended=1") == 1, "T34: minute2 counts the run");
}

// Before Ready: a lost member ends the group (not_ready_lost) and its five wait their retry cooldown (review rm 5); a group
// stuck forming is not ended by kFormingMaxSec but by the 300 s Ready deadline (not_ready_timeout, review rm 6); neither posts
// Ready nor the group-gone. B's box full: Ready again.
void TestDungeonNotReady()
{
    {
        Engine e;
        World w;
        FakeIo io;
        io.joinOk = false;
        Rules const r = DungeonTestRules(true);
        SetDungeonFive(w, 1000);
        std::uint32_t t = Tick(e, w, r, io, 1000, 20000);
        Require(io.CountLines("reason=dungeon_not_ready bucket=not_ready_lost ready=0") == 1 && io.readies.empty(),
            "T34: a join refused before Ready -> not_ready_lost");
        t = Tick(e, w, r, io, t, t + 60000);   // the roles stay: only the retry cooldown keeps the five from forming again
        Require(io.gones.empty() && io.CountLines(" dungeon_disband_not_ready_lost=1") == 1, "T34: no group-gone without Ready");
        Require(io.CountLines("event=dungeon_form group=") == 1, "T34: the five of a group that ended before Ready wait (cooldown)");
        Tick(e, w, r, io, t, 1000 + (30 * 60 + 60) * 1000);
        Require(io.CountLines("event=dungeon_form group=") == 2, "T34: after retryCooldownSec_ they are candidates again");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        Rules const r = DungeonTestRules(true);
        SetDungeonFive(w, 1000);
        std::uint32_t t = Tick(e, w, r, io, 1000, 1000 + (kFormingMaxSec + 5) * 1000);   // the join never executes
        Require(io.CountLines("event=dungeon_end") == 0 && io.CountLines("reason=join_stale") == 0,
            "T34: kFormingMaxSec does not end a forming DUNGEON group (its Ready deadline wins)");
        t = Tick(e, w, r, io, t, 1000 + (kDungeonReadyMaxSec - 5) * 1000);
        Require(io.CountLines("event=dungeon_end") == 0, "T34: still forming before the 300 s Ready deadline");
        t = Tick(e, w, r, io, t, 1000 + (kDungeonReadyMaxSec + 2) * 1000);
        Require(io.CountLines("reason=dungeon_not_ready bucket=not_ready_timeout ready=0") == 1 && io.readies.empty(),
            "T34: stuck forming -> the 300 s Ready deadline, bucket not_ready_timeout");
        Tick(e, w, r, io, t, t + 60000);
        Require(io.gones.empty(), "T34: no group-gone without Ready");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        io.readyOk = false;
        Rules const r = DungeonTestRules(true);
        SetDungeonFive(w, 1000);
        Run(e, w, r, io, 1000);
        std::uint32_t t = 1000;
        for (int i = 0; i < 30; ++i)
            t = d.Step(e, w, r, io, t);
        Require(io.readies.empty() && LegPosts(io, DungeonLeg::Wave1) == 0, "T34: B's box full - no Ready, no travel");
        io.readyOk = true;
        t = d.Step(e, w, r, io, t);
        Require(io.readies.size() == 1, "T34: Ready posted again next pass");
    }
}

// The minute2 budget: the dungeon tail alone fits whole; with every other tail on the line stays below 2048 and ends on a whole
// field (AppendDungeon writes whole fields only).
void TestDungeonMinute2Budget()
{
    MinuteCounts m;
    for (std::size_t i = 0; i < kDungeonEnds; ++i)
        m.dungeonDisband[i] = 7;
    m.dungeonFormed = 7;
    m.dungeonStaleStarted = 7;
    m.dungeonLegResend = 7;
    char buf[2048];
    int n = FormatMinute2(buf, sizeof(buf), m);
    std::string const base(buf);
    n = AppendDungeon(buf, sizeof(buf), n, m, true);
    std::string const alone(buf);
    Require(alone.compare(0, base.size(), base) == 0 && alone.find(" dungeon_live=1 dungeon_formed=7") != std::string::npos &&
        EndsWith(alone, " dungeon_disband_orphan=7 dungeon_stale_started=7 dungeon_leg_resend=7") && alone.size() < sizeof(buf),
        "T34: the dungeon tail alone fits whole (review rm 9 / rb-1 fields appended after the buckets)");
    n = FormatMinute2(buf, sizeof(buf), m);
    n = AppendLeadCheck(buf, sizeof(buf), n, m);
    n = AppendLeadReach(buf, sizeof(buf), n, m);
    AppendKeep(buf, sizeof(buf), n, m);
    std::size_t const before = std::strlen(buf);
    AppendDungeon(buf, sizeof(buf), int(before), m, true);
    std::string const all(buf);
    std::size_t const lastSpace = all.rfind(' ');
    std::size_t const eq = all.find('=', lastSpace);
    Require(all.size() < sizeof(buf) && lastSpace != std::string::npos && eq != std::string::npos && eq + 1 < all.size() &&
        all.find_first_not_of("0123456789", eq + 1) == std::string::npos, "T34: every tail on - below 2048, a whole last field");
    Require(all.size() > before && all.find(" dungeon_live=1") == before, "T34: the dungeon tail follows the others");
}

// ---- twow-repo#751 part A (T34): the cases of the round-0 manager review (rm 2-9, rb-1; OB-10/CLI-Projekt 06.12.2026) -------
// Ready, all five inside (status map 36), Started drained: the hold is on. Returns the time; serial = the group's.
std::uint32_t DungeonToHold(Engine& e, World& w, Rules const& r, FakeIo& io, DungeonDriver& d, std::uint32_t t, std::uint32_t& serial)
{
    t = DungeonToReady(e, w, r, io, d, t);
    serial = e.Groups().begin()->first;
    for (std::uint32_t low = kDTank; low <= 15; ++low)
        w.status[low].mapId = 36;
    w.runStarted.push_back(RunStartedIn{kDCore, serial});
    t = d.Step(e, w, r, io, t);
    Require(e.View().InRunHold(kDCore, serial), "T34: the hold on (all five inside, Started drained)");
    return t;
}

std::size_t UpdatesTo(FakeIo const& io, std::uint32_t low)
{
    std::size_t n = 0;
    for (auto const& p : io.posts)
        n += p.first == low && UnpackDirective(p.second.b).verb == Verb::Update ? 1 : 0;
    return n;
}

// Plan 3.11 / OB-10 Q7 (a): the cold-start orphan window - inside it a bot-only core group is an orphan (one line per core id,
// a second sighting adds none, counted once); after the window, or with the Dungeon type off: foreign_group as before.
void TestDungeonOrphan()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const r = DungeonTestRules(false);   // the type on (the window needs it), the gate not live: no DUNGEON group
    SetStatus(w, 1, 1000, 0.0f, 0.0f, 0);
    SetStatus(w, 2, 1000, 10.0f, 0.0f, 0);
    SetEdge(w, 1, 1000, 50, 1, 2);
    SetEdge(w, 2, 1000, 50, 1, 2);
    Run(e, w, r, io, 1000);
    Require(e.TotalLeave(EndReason::Orphan) == 2 && e.TotalLeave(EndReason::ForeignGroup) == 0 &&
        io.CountLines("[GroupMgr] event=orphan core=50 members=2 in_dungeon=0 action=dissolve") == 1,
        "T34 orphan window: a bot-only core group at cold start is an orphan, one line per core id");
    std::uint32_t t = Tick(e, w, r, io, 1000, 1000 + kLeaveConfirmMs + 5000);
    Require(e.TotalLeave(EndReason::Orphan) == 4 && io.CountLines("event=orphan core=50") == 1,
        "T34 orphan window: a second sighting queues the leaves again, no second line");
    t = Tick(e, w, r, io, t, 62000);
    Require(io.CountLines(" dungeon_disband_orphan=1") == 1, "T34 orphan window: counted once (minute2)");
    t = Tick(e, w, r, io, t, 1000 + (kOrphanWindowSec + 5) * 1000);
    SetStatus(w, 3, t, 500.0f, 0.0f, 0);
    SetStatus(w, 4, t, 510.0f, 0.0f, 0);
    SetEdge(w, 3, t, 60, 3, 2);
    SetEdge(w, 4, t, 60, 3, 2);
    std::uint64_t const foreign = e.TotalLeave(EndReason::ForeignGroup);
    Tick(e, w, r, io, t, t + 3000);
    Require(e.TotalLeave(EndReason::ForeignGroup) >= foreign + 2 && io.CountLines("event=orphan") == 1,
        "T34 after the orphan window: foreign_group, no orphan line");

    Engine e2;
    World w2;
    FakeIo io2;
    SetStatus(w2, 1, 1000, 0.0f, 0.0f, 0);
    SetStatus(w2, 2, 1000, 10.0f, 0.0f, 0);
    SetEdge(w2, 1, 1000, 50, 1, 2);
    SetEdge(w2, 2, 1000, 50, 1, 2);
    Run(e2, w2, AdhocRules(), io2, 1000);
    Require(e2.TotalLeave(EndReason::ForeignGroup) == 2 && e2.TotalLeave(EndReason::Orphan) == 0 &&
        io2.CountLines("event=orphan") == 0, "T34 type off: foreign_group as before, no orphan");
}

// After Ready only part B's RunEnd and A's backstops end the group: stale statuses and a leader on another map do not; the
// gate off gives switch_off; Types 0 too, and the minute2 tail stays while the group is held (rm 8); 7200 s give no_run_end.
// twow-repo#751 part A (T34, OB-10 Q-A (a)): members inside at the switch-off - with Types still on (only the gate off, the handler takes
// directives) the way out first (leg 5, the hold off), then switch_off; with Types 0 the end as before plus ONE
// switch_off_inside line naming them (dungeon_exit_stuck).
void TestDungeonAfterReady()
{
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
        w.status[kDTank].mapId = 36;   // the leader changes the map
        for (int i = 0; i < 90; ++i)
        {
            t += 1000;
            Run(e, w, r, io, t);   // no refresh: every status and edge goes stale (silent members)
        }
        Require(e.Groups().size() == 1 && io.CountLines("event=dungeon_end") == 0 && io.leaves.empty(),
            "T34 after Ready: stale statuses and the leader on another map end nothing");
        Rules const off = DungeonTestRules(false);
        t += 1000;
        Refresh(w, t);
        Run(e, w, off, io, t);
        Require(io.CountLines("event=dungeon_end") == 0 && LegPosts(io, DungeonLeg::Exit) == 0,
            "T34 M3 (a): the gate off with the leader inside and Types on - no end, the way out starts");
        t += 1000;
        Refresh(w, t);
        Run(e, w, off, io, t);
        Require(LegPosts(io, DungeonLeg::Exit) == 1 && LegPosts(io, DungeonLeg::Hold) == 4 && io.CountLines("event=dungeon_end") == 0,
            "T34 M3 (a): leg 5 to the member inside, leg 4 to the four outside");
        w.status[kDTank].mapId = 1;
        t += 1000;
        Refresh(w, t);
        Run(e, w, off, io, t);
        Require(io.CountLines("reason=switch_off bucket=switch_off ready=1") == 1 && io.CountLines("state=switch_off_inside") == 0,
            "T34 M3 (a): all out -> the end with switch_off, no switch_off_inside line");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t serial = 0;
        std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
        Rules const off = DungeonTestRules(false);   // part B off: the gate drops, Types keeps bit 4
        t = d.Step(e, w, off, io, t);
        Require(!e.View().InRunHold(kDCore, serial) && io.CountLines("event=dungeon_end") == 0 && io.CountLines("state=off") == 1,
            "T34 M3 (a): the hold off at the switch, the group stays for the way out");
        t = d.Step(e, w, off, io, t);
        Require(LegPosts(io, DungeonLeg::Exit) == 5, "T34 M3 (a): leg 5 to the five inside");
        for (std::uint32_t low = kDTank; low <= 15; ++low)
            w.status[low].mapId = 1;
        t = d.Step(e, w, off, io, t);
        Require(io.CountLines("reason=switch_off bucket=switch_off ready=1") == 1 && io.CountLines("event=dungeon_exit_stuck") == 0,
            "T34 M3 (a): all out -> switch_off, nobody stuck");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t serial = 0;
        std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
        Rules off = DungeonTestRules(true);
        off.types = kTypeAdhoc;   // only the Dungeon bit off: Types != 0, the handler still takes directives
        t = d.Step(e, w, off, io, t);
        Require(!e.View().InRunHold(kDCore, serial) && io.CountLines("event=dungeon_end") == 0 && io.CountLines("state=off") == 1,
            "T34 M3 (a) Dungeon bit off: the hold off at the switch, the group stays for the way out");
        t = d.Step(e, w, off, io, t);
        Require(LegPosts(io, DungeonLeg::Exit) == 5, "T34 M3 (a) Dungeon bit off: leg 5 to the five inside");
        for (std::uint32_t low = kDTank; low <= 15; ++low)
            w.status[low].mapId = 1;
        t = d.Step(e, w, off, io, t);
        Require(io.CountLines("reason=switch_off bucket=switch_off ready=1") == 1 && io.CountLines("event=dungeon_exit_stuck") == 0 &&
            io.CountLines("state=switch_off_inside") == 0, "T34 M3 (a) Dungeon bit off: all out -> switch_off, nobody stuck");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t serial = 0;
        std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
        std::size_t const exits = LegPosts(io, DungeonLeg::Exit);
        Rules off = DungeonTestRules(true);
        off.types = 0;   // below arbiter 2 the live Types are 0: the handler takes nothing
        t = d.Step(e, w, off, io, t);
        std::string const inside = "[GroupMgr] state=switch_off_inside group=99 serial=" + std::to_string(serial) + " bots=11,12,13,14,15";
        Require(io.CountLines(inside.c_str()) == 1 && io.CountLines("reason=switch_off bucket=switch_off ready=1") == 1 &&
            LegPosts(io, DungeonLeg::Exit) == exits, "T34 M3 (b): Types 0 with five inside - the end as before, one line naming them");
        Tick(e, w, off, io, t, t + 61000);
        Require(io.CountLines("state=switch_off_inside") == 1 && io.CountLines(" dungeon_exit_stuck=5 dungeon_exit_dead=0") == 1,
            "T34 M3 (b): the line once, the five counted in dungeon_exit_stuck");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
        Rules off = DungeonTestRules(true);
        off.types = 0;
        Tick(e, w, off, io, t, t + 61000);
        Require(io.CountLines("reason=switch_off bucket=switch_off ready=1") == 1, "T34: Types 0 ends the group (switch_off)");
        Require(io.CountLines(" dungeon_live=0 ") >= 1 && io.CountLines(" dungeon_disband_switch_off=1") == 1,
            "T34 review rm 8: the minute2 tail stays while the switched-off DUNGEON group is held (its switch_off printed)");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t serial = 0;
        std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
        t = Tick(e, w, r, io, t, t + (kDungeonRunMaxSec - 30) * 1000);
        Require(io.CountLines("event=dungeon_end") == 0 && e.View().InRunHold(kDCore, serial),
            "T34: held without a RunEnd up to the backstop");
        Tick(e, w, r, io, t, t + 60000);
        Require(io.CountLines("reason=dungeon_no_run_end bucket=no_run_end ready=1") == 1 && !e.View().InRunHold(kDCore, serial),
            "T34: kDungeonRunMaxSec after Ready without a RunEnd -> no_run_end, the hold off");
    }
}

// Review rm 2: a RunEnd drained in a resumed pass releases the hold but ends nothing; members without a status are pending
// (no leg 5 without a status showing the dungeon map); once their statuses show them inside they get leg 5, outside: the end.
void TestDungeonRunEndResumed()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t serial = 0;
    std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
    std::size_t const exits = LegPosts(io, DungeonLeg::Exit);
    w.status.clear();   // the resume cleared the tables: no status, no edge
    w.edges.clear();
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Wipe});
    t += 200000;
    Run(e, w, r, io, t, true);
    Require(io.CountLines("event=dungeon_run_end") == 1 && !e.View().InRunHold(kDCore, serial) &&
        io.CountLines("event=dungeon_end") == 0 && LegPosts(io, DungeonLeg::Exit) == exits,
        "T34 review rm 2: a RunEnd on a resumed pass releases the hold, ends nothing, no leg 5 without a status");
    for (int i = 0; i < 60; ++i)
    {
        t += 1000;
        Run(e, w, r, io, t);
    }
    Require(io.CountLines("event=dungeon_end") == 0, "T34 review rm 2: members without a status are pending, no end");
    t += 1000;
    for (std::uint32_t low = kDTank; low <= 15; ++low)
    {
        SetStatus(w, low, t, 0.0f, 0.0f);
        w.status[low].mapId = 36;
    }
    Run(e, w, r, io, t);
    Require(LegPosts(io, DungeonLeg::Exit) == exits + 5 && io.CountLines("event=dungeon_end") == 0,
        "T34: their statuses show them inside -> leg 5");
    t += 1000;
    for (std::uint32_t low = kDTank; low <= 15; ++low)
        SetStatus(w, low, t, 0.0f, 0.0f);   // map 1: outside, received after the RunEnd
    Run(e, w, r, io, t);
    Require(io.CountLines("reason=dungeon_run_end bucket=wipe ready=1") == 1, "T34: all outside -> the group ends, B's bucket");
}

// Review rm 3/7: at the RunEnd leg 5 only to the members inside, leg 4 to those outside with an entry leg; a member still
// inside past its exit wait (from its leg-5 Update) is dungeon_exit_stuck; a dead one inside dungeon_exit_dead (once).
void TestDungeonExitLegs()
{
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
        std::uint32_t const serial = e.Groups().begin()->first;
        w.status[kDTank].mapId = 36;   // only the leader got in
        t = d.Step(e, w, r, io, t);
        Require(LegPosts(io, DungeonLeg::Wave2) == 5, "T34: wave 2 once the leader is inside");
        w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::GatherTimeout});
        t = d.Step(e, w, r, io, t);
        Require(LegPosts(io, DungeonLeg::Exit) == 1 && LegPosts(io, DungeonLeg::Hold) == 4,
            "T34 review rm 3: at the RunEnd leg 5 only to the member inside, leg 4 (no move, no portal) to the four outside");
        t = d.Step(e, w, r, io, t);
        Require(io.CountLines("event=dungeon_end") == 0 && LegPosts(io, DungeonLeg::Hold) == 4 && LegPosts(io, DungeonLeg::Exit) == 1,
            "T34: the four are out, the leader still inside - no end, nothing sent again");
        w.status[kDTank].mapId = 1;
        t = d.Step(e, w, r, io, t);
        Require(io.CountLines("reason=dungeon_run_end bucket=gather_timeout ready=1") == 1, "T34: the leader out -> the end");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t serial = 0;
        std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
        mi::StatusFlags f = mi::UnpackFlags(w.status[13].flags);
        f.alive = false;
        w.status[13].flags = mi::PackFlags(f);
        w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
        t = d.Step(e, w, r, io, t);
        std::uint32_t const runEndAt = t;
        Require(LegPosts(io, DungeonLeg::Exit) == 5, "T34: leg 5 to the five inside (the dead one too)");
        t = Tick(e, w, r, io, t, runEndAt + DungeonExitWaitSec(10) * 1000 - 5000);
        Require(io.CountLines("event=dungeon_end") == 0 && LegPosts(io, DungeonLeg::Exit) == 5,
            "T34 review rm 7: no end within the exit wait from the leg-5 Update");
        t = Tick(e, w, r, io, t, runEndAt + DungeonExitWaitSec(10) * 1000 + 5000);
        Require(io.CountLines("event=dungeon_exit_stuck group=") == 1 && io.CountLines(" inside=5 unknown=0") == 1 &&
            io.CountLines("reason=dungeon_run_end bucket=ended ready=1") == 1, "T34: still inside after the wait -> exit_stuck, the end");
        Tick(e, w, r, io, t, t + 61000);
        Require(io.CountLines(" dungeon_exit_dead=1") == 1 && io.CountLines(" dungeon_exit_stuck=5 dungeon_exit_dead=0") == 1,
            "T34: minute2 counts the dead member once and the stuck ones");
    }
}

// Review rm 6 / rb-1 / rm 9, CLI-Projekt 4: refused leg Updates - leg_unknown (dungeon_leg_reject) and dungeon_off are counted
// and not sent again; arbiter_off is never sent again (review rv 2); any other refusal (3/20) gets its leg again one status
// period (10 s) after its last Update at the earliest, at most 3 times per member and leg (dungeon_leg_resend counts the
// resends). No Update ack changes a member's state, its ack or the leader. A Started of no READY group: dungeon_stale_started.
void TestDungeonUpdateAcks()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
    std::uint32_t const readyAt = t;   // the leg Updates went out in this pass (updateSentMs)
    std::uint32_t const serial = e.Groups().begin()->first;
    d.acks = false;   // the test answers the leg Updates itself
    Require(UpdatesTo(io, 12) == 1 && UpdatesTo(io, 14) == 1, "T34: one leg Update per member at Ready");
    w.acks.push_back(AckFor(12, SeqOf(io, 12, Verb::Update), mi::kAckRefused, kAckReasonLegUnknown));
    w.acks.push_back(AckFor(13, SeqOf(io, 13, Verb::Update), mi::kAckRefused, kAckReasonDungeonOff));
    w.acks.push_back(AckFor(14, SeqOf(io, 14, Verb::Update), mi::kAckRefused, 20));   // 3/20: not in GROUP
    w.acks.push_back(AckFor(15, SeqOf(io, 15, Verb::Update), mi::kAckApplied));
    w.acks.push_back(AckFor(kDTank, SeqOf(io, kDTank, Verb::Update), mi::kAckRefused, kAckReasonArbiterOff));
    w.runStarted.push_back(RunStartedIn{kDCore, serial + 3});
    t = d.Step(e, w, r, io, t);
    Require(UpdatesTo(io, 14) == 1 && UpdatesTo(io, 12) == 1 && UpdatesTo(io, 13) == 1 && UpdatesTo(io, 15) == 1 &&
        UpdatesTo(io, kDTank) == 1, "T34 M1: no resend in the pass of the refusal");
    while (t < readyAt + 9000)
        t = d.Step(e, w, r, io, t);
    Require(UpdatesTo(io, 14) == 1, "T34 M1: no resend within StatusSeconds of the last Update");
    t = d.Step(e, w, r, io, t);
    Require(t == readyAt + 10000 && UpdatesTo(io, 14) == 2, "T34 M1: the refused leg again one status period after its Update");
    // The bot keeps refusing: two more resends, each one status period after the last, then none.
    for (int k = 0; k < 40; ++k)
    {
        if (k == 0 || k == 10 || k == 20)
            w.acks.push_back(AckFor(14, SeqOf(io, 14, Verb::Update), mi::kAckRefused, 20));
        t = d.Step(e, w, r, io, t);
    }
    Require(UpdatesTo(io, 14) == 4 && UpdatesTo(io, kDTank) == 1 && UpdatesTo(io, 12) == 1 && UpdatesTo(io, 13) == 1 &&
        UpdatesTo(io, 15) == 1, "T34 M1: at most 3 resends per member and leg; leg_unknown, dungeon_off and arbiter_off none");
    ManagedGroup const& g = e.Groups().begin()->second;
    bool same = g.leaderLow == kDTank && g.m.size() == kDungeonSize && !e.View().InRunHold(kDCore, serial);
    for (Member const& m : g.m)
        same = same && m.state == MemberState::Acked && m.ackKnown;
    Require(same, "T34 CLI-Projekt 4: Update acks (applied or refused) leave every member Acked, the leader unchanged");
    Tick(e, w, r, io, t, t + 61000);
    Require(io.CountLines(" dungeon_leg_reject=1 dungeon_off=1 dungeon_stale_runend=0") == 1 &&
        io.CountLines(" dungeon_stale_started=1 dungeon_leg_resend=3") == 1,
        "T34: minute2 dungeon_leg_reject, dungeon_off, dungeon_stale_started (not stale_runend), dungeon_leg_resend (3 resends)");
}

// Review rm 4: a silent DUNGEON member gets its leave op (never the quiet path), and the group-gone waits while a member is
// held with staleGroupId == the core (leave_unconfirmed), at most kLeaveConfirmMs after the sweep.
void TestDungeonGoneWait()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t serial = 0;
    std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
    w.status[15].mapId = 1;   // member 15 is outside already
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    t = d.Step(e, w, r, io, t);
    t = d.Step(e, w, r, io, t);   // 15's status after the RunEnd shows it outside; from now on it posts nothing (silent)
    // Only 11-14 keep posting; 15's status and edge go stale. No leave outcome ever comes back.
    auto pass = [&](bool out) {
        t += 1000;
        for (std::uint32_t low = kDTank; low <= 14; ++low)
        {
            w.status[low].receivedMs = t;
            w.status[low].mapId = out ? 1u : 36u;
            w.edges[low].receivedMs = t;
        }
        Run(e, w, r, io, t);
    };
    for (int i = 0; i < 40; ++i)
        pass(false);
    pass(true);
    Require(io.CountLines("reason=dungeon_run_end bucket=ended ready=1") == 1, "T34: all out -> the end");
    for (int i = 0; i < 10; ++i)
        pass(true);
    bool left15 = false;
    for (LeaveCall const& l : io.leaves)
        left15 = left15 || (l.bot == 15 && l.groupId == kDCore);
    Require(left15 && e.Total(Cnt::LeaveSilent) == 0, "T34 review rm 4: the silent DUNGEON member gets its leave op");
    for (int i = 0; i < 300 && !e.Groups().empty(); ++i)
        pass(true);
    Require(e.Groups().empty() && io.gones.empty() && io.CountLines("event=leave_unconfirmed") >= 1,
        "T34 review rm 4: all marked left (leave_unconfirmed) - the group-gone waits for the members held in the core");
    // twow-repo#751 part A (T34, review rv 5): a late RunEnd of the pair while its group-gone waits - no repost, no stale count (GoneWaiting).
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    pass(true);
    Require(io.gones.empty() && e.Minute().dungeonStaleRunEnd == 0 && e.Minute().dungeonGoneRepost == 0,
        "T34 M5: a RunEnd while the group-gone waits posts nothing and is not stale");
    for (int i = 0; i < 45; ++i)
        pass(true);
    Require(io.gones.size() == 1 && io.gones[0].serial == serial, "T34 review rm 4: the group-gone after kLeaveConfirmMs at most");
    Tick(e, w, r, io, t, t + 61000);
    Require(io.CountLines(" dungeon_stale_runend=1") == 0 && io.CountLines(" dungeon_gone_repost=1") == 0 &&
        io.CountLines(" dungeon_gone_posted=1") == 1, "T34 M5: minute2 shows the one group-gone, no repost, no stale RunEnd");
}

// twow-repo#751 part A (T34, review rv 2/5): a member that keeps refusing its leg 5 gets it again at most 3 times, each one status period
// after the last, and its exit wait still runs from its first leg 5 (DungeonExitWaitSec); DungeonExitCapSec ends a way out whose
// leg-5 Updates start late (members first seen inside long after the RunEnd keep a wait running).
std::size_t ExitsTo(FakeIo const& io, std::uint32_t low)
{
    std::size_t n = 0;
    for (auto const& p : io.posts)
    {
        DirectiveBits const b = UnpackDirective(p.second.b);
        n += p.first == low && b.verb == Verb::Update && b.leg == std::uint8_t(DungeonLeg::Exit) ? 1 : 0;
    }
    return n;
}

void TestDungeonExitRefused()
{
    for (int cap = 0; cap < 2; ++cap)
    {
        Engine e;
        World w;
        FakeIo io;
        DungeonDriver d;
        Rules const r = DungeonTestRules(true);
        std::uint32_t serial = 0;
        std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
        std::size_t seen = d.postsSeen;
        // One pass: every new Update answered in the next pass - applied, but member 13 refuses (3/20) every one.
        auto pass = [&]() {
            t += 1000;
            Refresh(w, t);
            for (; seen < io.posts.size(); ++seen)
            {
                std::uint32_t const low = io.posts[seen].first;
                if (UnpackDirective(io.posts[seen].second.b).verb == Verb::Update)
                    w.acks.push_back(AckFor(low, io.posts[seen].second.a, low == 13 ? mi::kAckRefused : mi::kAckApplied,
                        std::uint8_t(low == 13 ? 20 : 0)));
            }
            Run(e, w, r, io, t);
        };
        if (cap)
        {
            w.status[14].mapId = 1;   // outside at the RunEnd: no leg 5, out from the next pass
            w.status[15].mapId = 1;
        }
        w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
        pass();
        std::uint32_t const runEndAt = t;
        if (!cap)
        {
            Require(ExitsTo(io, 13) == 1 && LegPosts(io, DungeonLeg::Exit) == 5, "T34 M1: leg 5 to the five inside");
            while (t < runEndAt + 9000)
                pass();
            Require(ExitsTo(io, 13) == 1, "T34 M1: a refused leg 5 not again within StatusSeconds");
            pass();
            Require(ExitsTo(io, 13) == 2, "T34 M1: the refused leg 5 again one status period after its Update");
            while (t < runEndAt + DungeonExitWaitSec(10) * 1000)
                pass();
            Require(ExitsTo(io, 13) == 4 && ExitsTo(io, 11) == 1 && io.CountLines("event=dungeon_end") == 0,
                "T34 M1: 3 resends at most; no end within the exit wait from the first leg 5");
            pass();
            Require(io.CountLines("event=dungeon_exit_stuck group=") == 1 && io.CountLines(" inside=5 unknown=0") == 1 &&
                io.CountLines("reason=dungeon_run_end bucket=ended ready=1") == 1,
                "T34 M1: the resends did not restart the wait - the end at DungeonExitWaitSec, before the cap");
            continue;
        }
        while (t < runEndAt + 299000)
            pass();
        Require(LegPosts(io, DungeonLeg::Exit) == 3 + 3 && io.CountLines("event=dungeon_end") == 0,
            "T34 M5: leg 5 to the three inside (13 refused three times more), the two outside are out");
        w.status[15].mapId = 36;   // 15 inside again, 300 s after the RunEnd: its leg 5 and its wait start now
        pass();
        Require(ExitsTo(io, 15) == 1, "T34 M5: leg 5 to the member first seen inside late");
        while (t < runEndAt + 609000)
            pass();
        w.status[14].mapId = 36;   // 14 inside again at 610 s: its wait would run to 930 s
        pass();
        while (t < runEndAt + DungeonExitCapSec(10) * 1000)
            pass();
        Require(ExitsTo(io, 14) == 1 && ExitsTo(io, 13) == 4 && io.CountLines("event=dungeon_end") == 0,
            "T34 M5: waits still running up to DungeonExitCapSec");
        pass();
        Require(io.CountLines("event=dungeon_exit_stuck group=") == 1 && io.CountLines(" inside=5 unknown=0") == 1 &&
            io.CountLines("reason=dungeon_run_end bucket=ended ready=1") == 1, "T34 M5: DungeonExitCapSec after the RunEnd ends it");
    }
}

// twow-repo#751 part A (T34, OB-10 Q-B): one dungeon_inside line per member, in the first pass its status shows the dungeon map - its
// instance from its own posts (the GatherPlace on the dungeon map, the Status has none), the leader's from the same pass.
// leader_instance=unknown without a fresh leader status on the dungeon map, and then no split; no place: instance unknown, no
// split. dungeon_entry_split = both known and different.
void TestDungeonInsideLine()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
    std::uint32_t const serial = e.Groups().begin()->first;
    std::string const head = "[GroupMgr] event=dungeon_inside group=99 serial=" + std::to_string(serial);
    auto inside = [&](std::uint32_t low, std::uint32_t instance) {
        w.status[low].mapId = 36;
        if (instance)
        {
            SetPlace(w, low, t, 0.0f, 0.0f, 36);
            w.places[low].place.instanceId = instance;
        }
    };
    inside(kDTank, 7);
    inside(12, 8);   // another instance than the leader's: a split
    inside(13, 0);   // no place: instance unknown, no split
    t = d.Step(e, w, r, io, t);
    Require(io.CountLines((head + " bot=11 map=36 instance=7 leader_instance=7").c_str()) == 1 &&
        io.CountLines((head + " bot=12 map=36 instance=8 leader_instance=7").c_str()) == 1 &&
        io.CountLines((head + " bot=13 map=36 instance=unknown leader_instance=7").c_str()) == 1 &&
        io.CountLines("event=dungeon_inside") == 3, "T34 M4: one line per member first shown inside, the instances of this pass");
    w.status[kDTank].mapId = 1;   // the leader outside: no fresh leader status on the dungeon map in this pass
    inside(14, 9);
    t = d.Step(e, w, r, io, t);
    Require(io.CountLines((head + " bot=14 map=36 instance=9 leader_instance=unknown").c_str()) == 1 &&
        io.CountLines("event=dungeon_inside") == 4, "T34 M4: leader_instance unknown - no split");
    w.status[kDTank].mapId = 36;
    t = d.Step(e, w, r, io, t);
    t = d.Step(e, w, r, io, t);
    Require(io.CountLines("event=dungeon_inside") == 4, "T34 M4: exactly once per member");
    Tick(e, w, r, io, t, t + 61000);
    Require(io.CountLines(" dungeon_entry_inside=4 dungeon_entry_split=1 ") == 1,
        "T34 M4: minute2 dungeon_entry_inside 4, dungeon_entry_split 1 (member 12 only)");
}

// twow-repo#751 part A (T34, review rm 8): the minute2 dungeon tail ends after the type is switched off with nothing held - the minute of
// the switch still prints it (the latch of the last line with the type on), the next minute2 is the line as before.
void TestDungeonTailOff()
{
    Engine e;
    World w;
    FakeIo io;
    Rules const on = DungeonTestRules(false);   // the type on, the gate not live: nothing held
    Rules off = DungeonTestRules(false);
    off.types = kTypeAdhoc;                      // the Dungeon bit off; Types != 0 keeps the minute lines
    Run(e, w, on, io, 1000);
    std::uint32_t t = Tick(e, w, on, io, 1000, 61000);
    Tick(e, w, off, io, t, 181000);
    std::vector<std::string> m2;
    for (std::string const& l : io.lines)
        if (l.compare(0, 19, "[GroupMgr] minute2 ") == 0)
            m2.push_back(l);
    Require(m2.size() == 3 && m2[0].find(" dungeon_live=0 ") != std::string::npos &&
        m2[1].find(" dungeon_live=0 ") != std::string::npos && m2[2].find("dungeon_") == std::string::npos,
        "T34 M5: the tail in the minute of the switch, none in the next one (type off, nothing held)");
}

// twow-repo#751 part A (T34, review rm 5): the DUNGEON retry cooldown entries stay while they run and the minute sweep drops them after.
void TestDungeonCooldownSweep()
{
    Engine e;
    World w;
    FakeIo io;
    io.joinOk = false;
    Rules const r = DungeonTestRules(true);
    SetDungeonFive(w, 1000);
    std::uint32_t t = Tick(e, w, r, io, 1000, 20000);
    Require(io.CountLines("reason=dungeon_not_ready bucket=not_ready_lost ready=0") == 1 && e.DungeonCooldowns() == 5,
        "T34 M5: the five of a group ended before Ready in their cooldown");
    for (std::uint32_t low = kDTank; low <= 15; ++low)
        w.status[low].role = 0;   // no candidates any more: the entries only run out
    t = Tick(e, w, r, io, t, 1000 + (30 * 60 - 60) * 1000);
    Require(e.DungeonCooldowns() == 5, "T34 M5: kept while the cooldown runs");
    Tick(e, w, r, io, t, 1000 + (30 * 60 + 130) * 1000);
    Require(e.DungeonCooldowns() == 0, "T34 M5: the minute sweep drops them once they ran out");
}

// twow-repo#751 part A (T34, review rm 6): key-0 byte golden. An idle minute with Types 3 (ADHOC + QUEST, no Dungeon bit) gives exactly the
// minute / minute2 lines of origin/main 257c4000. The expected strings are written out by reading that commit's FormatMinute /
// FormatMinute2 and its CntName / EndReasonName order (61 passes: the first one at 1000 opens the minute, the line at 61000),
// not by running it.
void TestDungeonKeyZeroGolden()
{
    Engine e;
    World w;
    FakeIo io;
    Rules r = AdhocRules();
    r.types = kTypeAdhoc | kTypeQuest;
    Run(e, w, r, io, 1000);
    Tick(e, w, r, io, 1000, 61000);
    std::string const minute =
        "[GroupMgr] minute types=3 passes=61 cand_adhoc=0 cand_quest=0 cand_busy=0 cand_zone_hold=0 wishes=0"
        " no_supervisor=0 stale_snap=0 key_overflow=0 op_join_q=0 op_join_refused=0 op_leave_q=0 op_leave_refused=0"
        " exec_join=0 fail_join=0 stale_join=0 exec_leave=0 fail_leave=0 stale_leave=0 joined=0 join_failed=0"
        " join_stale=0 formed=0 dir_sent=0 dir_dropped=0 ack_rcv=0 ack_app=0 ack_ref=0 ack_timeout=0 ack_stale=0"
        " exit_pending=0 exit_failed=0 left=0 leave_unconfirmed=0 orphan=0 ext_left=0 dissolved=0 foreign=0"
        " skip_unknown=0 skip_s7=0 gap_suspend=0 exit_skipped=0 leave_silent=0 leave_bg_wait=0 lines_dropped=0"
        " gap_ms_max=0 pass_us_max=0 groups=0 members=0 silent=0 owned=0 wish_blocked=0";
    std::string const minute2 =
        "[GroupMgr] minute2 leave_quest_turned_in=0 leave_objective_done=0 leave_group_done=0 leave_instance=0"
        " leave_leader_other_map=0 leave_out_of_range=0 leave_level_window=0 leave_idle=0 leave_turned_in=0"
        " leave_rendezvous_timeout=0 leave_no_progress=0 leave_max_time=0 leave_turnin_wait=0 leave_leader_lost=0"
        " leave_leader_stuck=0 leave_real_player=0 leave_too_small=0 leave_abandoned=0 leave_join_failed=0"
        " leave_join_stale=0 leave_op_refused=0 leave_ack_timeout=0 leave_ack_refused=0 leave_directive_dropped=0"
        " leave_no_supervisor=0 leave_switch_off=0 leave_foreign_group=0 leave_orphan=0 leave_ext_left=0"
        " leave_bot_left_done=0 leave_bot_left_lost=0 leave_bot_left_off=0 leave_gather_timeout=0 osc=0 self_left=0"
        " skip_unknown_30m=0 left_stale=0 follow_other_map=0 follow_other_map_600=0 follow_other_map_ms=0"
        " follow_quest_ms=0 follow_other_map_short=0 follow_other_map_max_ms=0 follow_other_map_open=0"
        " follow_other_map_open_max_ms=0";
    Require(io.lines.size() == 2 && io.lines[0] == minute && io.lines[1] == minute2,
        "T34 M5 key 0: the minute and minute2 lines byte-identical to origin/main 257c4000");
}

// twow-repo#751 part A (T34, review rv 4, CLI-GRP 06.12.2026): the pass in which the gate drops moves no leg forward. The
// leader's status shows the dungeon map in that very pass (with the gate on: leg 3 to all five), yet no leg-3 Update goes
// out; the switch-off way out follows (leg 5 inside, leg 4 outside), never a leg 3.
void TestDungeonGateDropNoForwardLeg()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t t = DungeonToReady(e, w, r, io, d, 1000);
    Require(LegPosts(io, DungeonLeg::Wave1) == 5 && LegPosts(io, DungeonLeg::Wave2) == 0, "T34 rv 4: leg 2 to all five at Ready");
    t = d.Step(e, w, r, io, t);
    w.status[kDTank].mapId = 36;   // the leader enters in the pass the gate drops
    Rules const off = DungeonTestRules(false);   // part B off: Types keeps bit 4 (the handler still takes directives)
    t = d.Step(e, w, off, io, t);
    Require(LegPosts(io, DungeonLeg::Wave2) == 0 && LegPosts(io, DungeonLeg::Exit) == 0 && io.CountLines("event=dungeon_end") == 0,
        "T34 rv 4: the gate off - no leg 3 in the switch pass, no end (the way out starts)");
    t = d.Step(e, w, off, io, t);
    Require(LegPosts(io, DungeonLeg::Wave2) == 0 && LegPosts(io, DungeonLeg::Exit) == 1 && LegPosts(io, DungeonLeg::Hold) == 4,
        "T34 rv 4: then leg 5 to the leader inside and leg 4 to the four outside - never a leg 3");
}

// twow-repo#751 part A (T34, review rv 5, CLI-GRP 06.12.2026): part B's RunEnd after a switch-off way out started (OB-10 Q-A
// (a)) is stale - counted in dungeon_stale_runend, one dungeon_run_end line with stale=1 and B's bucket, the group's bucket
// kept switch_off; a second RunEnd in the same pass and a later repeat add nothing; the end stays switch_off.
void TestDungeonRunEndAfterSwitchOff()
{
    Engine e;
    World w;
    FakeIo io;
    DungeonDriver d;
    Rules const r = DungeonTestRules(true);
    std::uint32_t serial = 0;
    std::uint32_t t = DungeonToHold(e, w, r, io, d, 1000, serial);
    Rules off = DungeonTestRules(true);
    off.types = kTypeAdhoc;   // only the Dungeon bit off: Types != 0, the switch-off way out
    t = d.Step(e, w, off, io, t);
    Require(io.CountLines("event=dungeon_end") == 0 && io.CountLines("event=dungeon_run_end") == 0 && io.CountLines("state=off") == 1,
        "T34 rv 5: the switch-off way out, no end and no run_end yet");
    Require(t < 50000 && e.Minute().dungeonStaleRunEnd == 0, "T34 rv 5: still the first minute (the counts are this minute's)");
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Ended});
    t = d.Step(e, w, off, io, t);
    std::string const late = "[GroupMgr] event=dungeon_run_end group=" + std::to_string(serial) +
        " core=99 bucket=switch_off started=1 stale=1 b_bucket=ended";
    Require(io.CountLines(late.c_str()) == 1 && io.CountLines("event=dungeon_run_end") == 1 && e.Minute().dungeonStaleRunEnd == 1,
        "T34 rv 5: the first RunEnd stale with one line (the bucket kept), the second in the pass adds nothing");
    w.runEnds.push_back(RunEndIn{kDCore, serial, DungeonEnd::Wipe});
    t = d.Step(e, w, off, io, t);
    Require(io.CountLines("event=dungeon_run_end") == 1 && e.Minute().dungeonStaleRunEnd == 1, "T34 rv 5: a later repeat adds nothing");
    for (std::uint32_t low = kDTank; low <= 15; ++low)
        w.status[low].mapId = 1;
    t = d.Step(e, w, off, io, t);
    Require(io.CountLines("reason=switch_off bucket=switch_off ready=1") == 1 && t < 60000,
        "T34 rv 5: all out -> the end keeps switch_off");
}

// ---- V2 guild observation (#548 design note G3; QuestGroups.Manager.GuildForm, default 0) ------------------------------------
// The QUEST pair of FormQuestPair (bots 1 and 2, quest 300) with the wishes' guilds set before the forming pass (SetWish leaves
// guildId 0), formed at 3000, then on to 62000 so one minute2 line (at 61000) holds the formed group.
void GuildFormQuestRun(Rules const& r, std::uint32_t guild1, std::uint32_t guild2, FakeIo& io)
{
    Engine e;
    World w;
    SetQuestPair(w, 1000, -1);
    w.wishes[1].wish.guildId = guild1;
    w.wishes[2].wish.guildId = guild2;
    Run(e, w, r, io, 1000);
    Require(io.joins.size() == 1 && io.joins[0].inviter == 1 && io.joins[0].invitee == 2,
        "GuildForm: bot 1 leads (equal open objectives: the lower guid), bot 2 joins");
    Refresh(w, 2000);
    w.outcomes.push_back(Outcome(2, 1, go::OpKind::Join, go::ManagerOpResult::Executed));
    SetEdge(w, 2, 2000, 88, 1, 2);
    SetEdge(w, 1, 2000, 88, 1, 2);
    Run(e, w, r, io, 2000);
    Refresh(w, 3000);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, 3000);
    Require(e.Total(Cnt::Formed) == 1, "GuildForm: the QUEST group formed");
    Tick(e, w, r, io, 3000, 62000);
    Require(io.CountLines("[GroupMgr] event=formed") == 1 && io.CountLines("[GroupMgr] minute2 ") == 1,
        "GuildForm: one formed line, one minute2 line");
}

// The ADHOC pair (FormAdhocPair), both Enters acked at 3000, then on to 62000 (one minute2 line).
void GuildFormAdhocRun(Rules const& r, FakeIo& io)
{
    Engine e;
    World w;
    std::uint32_t const t1 = FormAdhocPair(e, w, r, io, 1000);
    Refresh(w, t1 + 1000);
    w.acks.push_back(AckFor(1, SeqOf(io, 1, Verb::Enter), mi::kAckApplied));
    w.acks.push_back(AckFor(2, SeqOf(io, 2, Verb::Enter), mi::kAckApplied));
    Run(e, w, r, io, t1 + 1000);
    Require(e.Total(Cnt::Formed) == 1, "GuildForm: the ADHOC group formed");
    Tick(e, w, r, io, t1 + 1000, 62000);
    Require(io.CountLines("[GroupMgr] event=formed") == 1 && io.CountLines("[GroupMgr] minute2 ") == 1,
        "GuildForm ADHOC: one formed line, one minute2 line");
}

// The key-1 run against the key-0 run of the same world: every line byte-identical, except the formed line and the minute2 line,
// which are the key-0 line plus exactly the given tail. The key-0 run carries none of the new fields.
void RequireGuildFormTails(FakeIo const& off, FakeIo const& on, std::string const& formedTail, std::string const& minuteTail)
{
    Require(off.CountLines(" form_size=") == 0 && off.CountLines(" form_same_guild=") == 0 && off.CountLines(" leader_guild=") == 0 &&
        off.CountLines("gform_") == 0, "GuildForm 0: no new field on any line");
    Require(off.lines.size() == on.lines.size(), "GuildForm: the same lines with the key on and off");
    std::size_t formed = 0;
    std::size_t minute2 = 0;
    for (std::size_t i = 0; i < off.lines.size(); ++i)
    {
        std::string const& a = off.lines[i];
        std::string const& b = on.lines[i];
        if (a.rfind("[GroupMgr] event=formed ", 0) == 0)
        {
            Require(b == a + formedTail, "GuildForm: the formed line = the key-0 line + the tail");
            ++formed;
        }
        else if (a.rfind("[GroupMgr] minute2 ", 0) == 0)
        {
            Require(b == a + minuteTail, "GuildForm: minute2 = the key-0 line + the gform_ fields at its end (no dungeon tail here)");
            ++minute2;
        }
        else
            Require(a == b, "GuildForm: every other line byte-identical");
    }
    Require(formed == 1 && minute2 == 1, "GuildForm: one formed and one minute2 line compared");
}

// GuildForm 0: the formed and minute2 lines byte-identical (as before); 1: the QUEST formed line ends with the initial list's
// facts and minute2 with the gform_ sums, for a guilded leader (same guild / other guild) and an unguilded leader; ADHOC
// groups add nothing (minute2 prints the fields, all 0).
void TestGuildForm()
{
    Rules off = QuestRulesOnly();
    off.timers.rendezvousMinutes = 60;   // the follower 100 yd away stays in Rendezvous for the whole run
    Rules on = off;
    on.guildForm = true;
    {
        FakeIo a;
        FakeIo b;
        GuildFormQuestRun(off, 7, 7, a);
        GuildFormQuestRun(on, 7, 7, b);
        RequireGuildFormTails(a, b, " form_size=2 form_same_guild=1 leader_guild=1",
            " gform_q=1 gform_followers=1 gform_same=1 gform_noguild_q=0 gform_noguild_followers=0");
    }
    {
        FakeIo a;
        FakeIo b;
        GuildFormQuestRun(off, 7, 9, a);
        GuildFormQuestRun(on, 7, 9, b);
        RequireGuildFormTails(a, b, " form_size=2 form_same_guild=0 leader_guild=1",
            " gform_q=1 gform_followers=1 gform_same=0 gform_noguild_q=0 gform_noguild_followers=0");
    }
    {
        FakeIo a;
        FakeIo b;
        GuildFormQuestRun(off, 0, 7, a);
        GuildFormQuestRun(on, 0, 7, b);
        RequireGuildFormTails(a, b, " form_size=2 form_same_guild=0 leader_guild=0",
            " gform_q=0 gform_followers=0 gform_same=0 gform_noguild_q=1 gform_noguild_followers=1");
    }
    {
        Rules adhocOff = AdhocRules();
        Rules adhocOn = adhocOff;
        adhocOn.guildForm = true;
        FakeIo a;
        FakeIo b;
        GuildFormAdhocRun(adhocOff, a);
        GuildFormAdhocRun(adhocOn, b);
        RequireGuildFormTails(a, b, "", " gform_q=0 gform_followers=0 gform_same=0 gform_noguild_q=0 gform_noguild_followers=0");
    }
}

// AppendGuildForm alone: the five fields in their order at the end; with every other tail on the line stays below 2048, ends on a
// whole field, and the gform_ fields come before the dungeon tail.
void TestGuildFormMinute2()
{
    MinuteCounts m;
    m.gformQuest = 3;
    m.gformFollowers = 7;
    m.gformSame = 4;
    m.gformNoGuildQuest = 2;
    m.gformNoGuildFollowers = 5;
    for (std::size_t i = 0; i < kDungeonEnds; ++i)
        m.dungeonDisband[i] = 7;
    char buf[2048];
    int n = FormatMinute2(buf, sizeof(buf), m);
    std::string const base(buf);
    int const n2 = AppendGuildForm(buf, sizeof(buf), n, m);
    std::string const alone(buf);
    Require(n2 > n && alone == base + " gform_q=3 gform_followers=7 gform_same=4 gform_noguild_q=2 gform_noguild_followers=5",
        "GuildForm: the five fields appended in order");
    n = FormatMinute2(buf, sizeof(buf), m);
    n = AppendLeadCheck(buf, sizeof(buf), n, m);
    n = AppendLeadReach(buf, sizeof(buf), n, m);
    AppendKeep(buf, sizeof(buf), n, m);
    AppendGuildForm(buf, sizeof(buf), int(std::strlen(buf)), m);
    AppendDungeon(buf, sizeof(buf), int(std::strlen(buf)), m, true);
    std::string const all(buf);
    std::size_t const lastSpace = all.rfind(' ');
    std::size_t const eq = all.find('=', lastSpace);
    Require(all.size() < sizeof(buf) && lastSpace != std::string::npos && eq != std::string::npos && eq + 1 < all.size() &&
        all.find_first_not_of("0123456789", eq + 1) == std::string::npos, "GuildForm: every tail on - below 2048, a whole last field");
    std::size_t const g = all.find(" gform_q=3");
    std::size_t const d = all.find(" dungeon_live=1");
    Require(g != std::string::npos && (d == std::string::npos || g < d), "GuildForm: the gform_ fields before the dungeon tail");
}

// ---- V2 G3 GuildFill (AiPlayerbot.DungeonRun.GuildFill, default 0; spec V2-G3-SPEC-20261208) ----------------------------------
// The guild facts of one bot's edge as the bot posts them with the key on (known, the guild id, the player-guild flag).
void SetEdgeGuild(World& w, std::uint32_t low, std::uint32_t guild, bool playerGuild = false, bool known = true)
{
    w.edges[low].edge.guildKnown = known;
    w.edges[low].edge.guildId = guild;
    w.edges[low].edge.playerGuild = playerGuild;
}

// SetDungeonFive plus bot 16: a dps of level 20 at 48 yd (the farthest), ungrouped.
void SetDungeonSix(World& w, std::uint32_t t)
{
    SetDungeonFive(w, t);
    SetStatus(w, 16, t, 48.0f, 0.0f);
    w.status[16].level = 20;
    w.status[16].role = std::uint8_t(Role::Dps);
    SetEdge(w, 16, t);
}

// Tank 11 guild 7, healer 12 a mercenary, dps 13 in a player guild (9), dps 14 / 15 mercenaries, dps 16 guild 7.
void SetGuildFillFacts(World& w)
{
    SetEdgeGuild(w, 11, 7);
    SetEdgeGuild(w, 12, 0);
    SetEdgeGuild(w, 13, 9, true);
    SetEdgeGuild(w, 14, 0);
    SetEdgeGuild(w, 15, 0);
    SetEdgeGuild(w, 16, 7);
}

std::string FirstLine(FakeIo const& io, char const* needle)
{
    for (std::string const& l : io.lines)
        if (l.find(needle) != std::string::npos)
            return l;
    return std::string();
}

// GuildFill 0: the guild facts in the edges change no line (the same lines with and without them) and add no fill_ field; the
// pick is today's (the player-guild dps 13 is taken).
void TestDungeonGuildFillKeyZero()
{
    auto script = [](bool withGuildFacts, std::vector<std::string>& out) {
        Engine e;
        World w;
        FakeIo io;
        Rules r = DungeonTestRules(true);
        r.dungeonGuildFill = false;
        SetDungeonSix(w, 1000);
        if (withGuildFacts)
            SetGuildFillFacts(w);
        Run(e, w, r, io, 1000);
        Tick(e, w, r, io, 1000, 65000);
        out = io.lines;
    };
    std::vector<std::string> plain;
    std::vector<std::string> facts;
    script(false, plain);
    script(true, facts);
    Require(plain == facts, "GuildFill key 0: the same lines with the guild facts as without");
    std::string form;
    for (std::string const& l : facts)
    {
        Require(l.find("fill_") == std::string::npos, "GuildFill key 0: no fill_ field");
        if (form.empty() && l.find("[GroupMgr] event=dungeon_form ") != std::string::npos)
            form = l;
    }
    Require(EndsWith(form, " leader=11 map=36 min=20 max=23 healer=12 dps=13,14,15 near=6"),
        "GuildFill key 0: the dungeon_form line as before (the nearest three dps)");
}

// GuildFill 1: the same-guild dps 16 (the farthest) first, then the nearest mercenaries; the player-guild dps 13 is skipped (and
// not near=, D4); the line ends with the fill_ fields. An edge without the guild facts (posted before the key went on) makes no
// DUNGEON candidate (fail closed); with no guild facts at all nothing forms.
void TestDungeonGuildFill()
{
    Rules r = DungeonTestRules(true);
    r.dungeonGuildFill = true;
    {
        Engine e;
        World w;
        FakeIo io;
        SetDungeonSix(w, 1000);
        SetGuildFillFacts(w);
        Run(e, w, r, io, 1000);
        std::string const form = FirstLine(io, "[GroupMgr] event=dungeon_form ");
        Require(form.find("[GroupMgr] event=dungeon_form group=") == 0 &&
            EndsWith(form, " leader=11 map=36 min=20 max=23 healer=12 dps=16,14,15 near=5 fill_same=1 fill_merc=3 fill_other=0"
                " fill_excluded_player_guild=1 leader_guild=1"), "GuildFill: the same guild first, the player guild skipped, the fill_ tail");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        SetDungeonSix(w, 1000);
        SetGuildFillFacts(w);
        SetEdgeGuild(w, 13, 0);                  // 13 a mercenary now
        SetEdgeGuild(w, 14, 0, false, false);    // 14's last edge came before the key: no guild facts
        Run(e, w, r, io, 1000);
        Require(EndsWith(FirstLine(io, "[GroupMgr] event=dungeon_form "), " healer=12 dps=16,13,15 near=5 fill_same=1 fill_merc=3"
            " fill_other=0 fill_excluded_player_guild=0 leader_guild=1"), "GuildFill: an edge without the guild facts is no candidate");
    }
    {
        Engine e;
        World w;
        FakeIo io;
        SetDungeonSix(w, 1000);
        Run(e, w, r, io, 1000);
        Require(io.CountLines("event=dungeon_form") == 0 && io.joins.empty(), "GuildFill: no guild facts at all - no DUNGEON group");
    }
}

int main()
{
    TestDirectiveBits();
    TestLegBits();
    TestGatherBits();
    TestReasons();
    TestCandidate();
    TestTypesZero();
    TestAdhocAcked();
    TestAckTimeoutFailClosed();
    TestJoinClock();
    TestGapRule();
    TestResume();
    TestDirectiveDropped();
    TestExitRetry();
    TestSwitchOff();
    TestForeignGroup();
    TestQuestAttempts();
    TestWishLeftover();
    TestMinuteLine();
    TestWrap();
    TestFormingNoAttempt();
    TestWishSkipBlocked();   // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1)
    TestWishSkipQueueHold();   // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1)
    TestQuestViewKey();
    TestLeaveEdgeLag();
    TestGapSameMs();
    TestGapStaleAnchor();
    TestExitNoSupervisor();
    TestEndWhileJoinQueued();
    TestCohort();
    TestSilentMember();
    TestRealPlayerLeaving();
    TestSerialAcrossOffOn();
    TestSerialLow16();
    TestAckStale();
    TestSwitchOffExits();
    TestFinalFlush();
    TestManagedSerialView();
    TestLeftReasons();
    TestLeadCheckForm();
    TestLeadCheckMinute2();
    TestLeadReach();
    TestAckWord();
    TestSelfLeft();
    TestEliteFormFloor();
    TestLeftAckStale();
    TestOsc();
    TestLeftQuest();
    TestSkipUnknownLong();
    TestFollowOtherMap();
    TestAckTimeoutKey();
    TestAckTimeoutOrphanGrace();
    TestGatherLeverPure();
    TestGatherLeverInertReasons();
    TestGatherLeverEnter();
    TestGatherLeverShadowOnly();
    TestGatherLeverMeeting();
    TestGatherLeverLateMembers();
    TestGatherLeverSwitchOffResume();
    TestDungeonKeyZero();         // twow-repo#751 part A (T34)
    TestDungeonRun();             // twow-repo#751 part A (T34)
    TestDungeonNotReady();        // twow-repo#751 part A (T34)
    TestDungeonMinute2Budget();   // twow-repo#751 part A (T34)
    TestDungeonOrphan();          // twow-repo#751 part A (T34, review rm 6)
    TestDungeonAfterReady();      // twow-repo#751 part A (T34, review rm 6/8)
    TestDungeonRunEndResumed();   // twow-repo#751 part A (T34, review rm 2)
    TestDungeonExitLegs();        // twow-repo#751 part A (T34, review rm 3/7)
    TestDungeonUpdateAcks();      // twow-repo#751 part A (T34, review rb-1/rm 9)
    TestDungeonGoneWait();        // twow-repo#751 part A (T34, review rm 4)
    TestDungeonExitRefused();     // twow-repo#751 part A (T34, review rv 2/5)
    TestDungeonInsideLine();      // twow-repo#751 part A (T34, OB-10 Q-B)
    TestDungeonTailOff();         // twow-repo#751 part A (T34, review rm 8)
    TestDungeonCooldownSweep();   // twow-repo#751 part A (T34, review rm 5)
    TestDungeonKeyZeroGolden();   // twow-repo#751 part A (T34, review rm 6)
    TestDungeonGateDropNoForwardLeg();    // twow-repo#751 part A (T34, review rv 4)
    TestDungeonRunEndAfterSwitchOff();    // twow-repo#751 part A (T34, review rv 5)
    TestGuildForm();                      // V2 guild observation (#548 G3)
    TestGuildFormMinute2();               // V2 guild observation (#548 G3)
    TestDungeonGuildFillKeyZero();        // V2 G3 GuildFill
    TestDungeonGuildFill();               // V2 G3 GuildFill
    std::cout << "group_directive_policy_tests: OK\n";
    return 0;
}
