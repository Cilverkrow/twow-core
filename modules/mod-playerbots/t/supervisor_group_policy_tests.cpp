// A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): the pure rules of the bot
// side of the group manager (SupervisorGroupPolicy.h; design A3-S3-T02-ENTWURF.md v0.4.3 section 7, items of 7.14 item 4, build
// spec A3-S3-T02GROUP-BAUSPEC.md 2.2 with the recheck of 11.11.). The header names no game type, so this suite compiles it
// standalone. The game side (SupervisorGroup.cpp: the one ack, left and view call, the writes, the follower) is pinned by
// t/contracts.d/a3s3_supervisor_group_source_contract_tests.cmake. The Bot struct below is a caller model of GroupTick and
// HandleMail built only from the pure functions (design 7.4 order); it is not the game code.

#include "SupervisorGroupPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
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

using namespace ai::supervisor;
namespace gm = ai::group_mgr;
namespace mi = ai::manager_inbox;

Cadence const kCad = FullRate(60000, 10000);
gm::Verb const kChangeVerb = gm::Verb(2);   // the T33 verb, by value

bool IsAck(AckDecision a, std::uint8_t state, std::uint8_t reason)
{
    return a.state == state && a.reason == reason;
}

std::uint8_t const kNone = std::uint8_t(Deny::None);

Event Directive(std::uint32_t seq, gm::Verb verb, std::uint16_t serial, std::uint32_t quest,
    gm::GroupType type = gm::GroupType::Quest, bool gatherFlag = false, std::uint8_t gatherKind = 0)
{
    gm::DirectiveBits d;
    d.verb = verb;
    d.type = type;
    d.serial = serial;
    d.gatherFlag = gatherFlag;
    d.gatherKind = gatherKind;
    if (verb == gm::Verb::Exit)
        d.reason = gm::EndReason::NoProgress;
    return gm::MakeDirective(seq, d, quest, 1, 10.0f, 20.0f, 0);
}

Event Other(EventKind kind)
{
    Event e;
    e.kind = kind;
    return e;
}

// ---- the two bodies of GroupHandlerOn (BAUSPEC 0.3), as model functions -------------------------------------------------------
std::uint32_t g_handlerKey = 0;   // model of AiPlayerbot.Supervisor.GroupHandler (Q4 (b)/(c) only)

bool HandlerOnA(std::uint32_t guidLow)   // Q4 (a), built now
{
    (void)guidLow;
    return true;
}

bool HandlerOnB(std::uint32_t guidLow)   // Q4 (b)/(c), only on the owner's word
{
    return g_handlerKey && ai::cohort::Applies(g_handlerKey, guidLow);
}

// ---- the caller model ---------------------------------------------------------------------------------------------------------
struct Bot
{
    // switch and identity
    std::uint32_t guid = 11;
    std::uint32_t arbiter = 2;
    bool (*handlerOn)(std::uint32_t) = HandlerOnA;
    // the supervisor's plain members (Supervisor.h)
    Mode mode = Mode::Quest;
    bool hasPendingDir = false;
    Event pendingDir;
    bool groupHeld = false;
    std::uint16_t groupSerial = 0;
    std::uint32_t groupQuest = 0;
    std::uint8_t groupType = 0;   // twow-repo#751 part A (T34): the held group's type (QuestGoal gate of the getters below)
    std::uint32_t leaderLow = 0;
    std::uint8_t gatherKind = 0;
    bool gatherFlag = false;
    bool rescueByGroup = false;
    bool adoptDue = false;
    bool roleByHandler = false;
    std::uint8_t followPhase = 0;
    bool leaderFar = false;
    bool everNear = false;
    bool selfCounted = false;
    std::uint32_t orphanFalseSinceMs = 0;
    std::uint32_t orphanNextAskMs = 0;
    std::uint32_t nextSecondMs = 0;
    std::uint16_t selfExitSerial = 0;
    std::uint32_t selfExitSinceMs = 0;
    std::uint16_t leftRetrySerial = 0;
    std::uint8_t leftRetryReason = 0;
    std::uint32_t closeAtMs[kCloseRingSlots] = {};
    std::uint8_t closeHead = 0;
    std::uint8_t closeUsed = 0;
    bool closeBurst = false;
    bool closeWarn = false;
    ArbiterGrpMinute cnt;
    // the world as the bot thread sees it
    bool alive = true;
    bool managed = true;
    bool inLog = true;
    bool complete = false;
    bool turnedIn = false;
    std::uint32_t coreLeader = 0;
    bool leaderNear = true;
    bool intact = false;
    std::uint8_t role = 0;
    LiveClass live = LiveClass::None;
    bool groupOwns = false;
    bool postOk = true;
    bool writeOk = true;
    std::uint32_t focus = 0;
    bool startZoneHold = false;
    // what the model did
    std::vector<AckDecision> acks;
    std::vector<std::uint8_t> lefts;        // left posts that returned true, by reason
    std::vector<Mode> modeAtLeft;           // the mode when the left was posted
    int undo = 0;
    int makeFollower = 0;
    int makeTurnIn = 0;
    int asks = 0;
    int modeLines = 0;
    int followChecks = 0;

    std::uint32_t N(GrpField f) const
    {
        return cnt.v[std::size_t(f)];
    }

    void Count(GrpField f)
    {
        ++cnt.v[std::size_t(f)];
    }

    // As Supervisor.h: a quest id only for Adhoc / Quest (QuestGoal() = QuestGoalType(groupType_), twow-repo#751 part A, T34).
    std::uint32_t GroupGoalQuest() const
    {
        return mode == Mode::Group && QuestGoalType(groupType) ? groupQuest : 0;
    }

    std::uint32_t KeepHeldQuest(bool keepHeld) const
    {
        return mode == Mode::Group && keepHeld && QuestGoalType(groupType) ? groupQuest : 0;
    }

    bool Switch(Mode to, Requester who)
    {
        TransitionResult const r = Decide(mode, to, who, Phase::Plan, 3600000, kCad);
        if (r.allowed)
            mode = r.to;
        return r.allowed;
    }

    void TakeMailModel(Event const* mail, std::size_t n)
    {
        std::size_t superseded = 0;
        std::size_t const newest = NewestDirective(mail, n, superseded);
        for (std::size_t i = 0; i < n; ++i)
            if (mail[i].kind == EventKind::GroupDirective)
            {
                gm::DirectiveBits const d = gm::UnpackDirective(mail[i].b);
                VerbClass const v = ClassifyVerb(d.verb);
                Count(DirField(v));
                if (GatherKindUndefined(v, d.gatherKind))
                    Count(GrpField::GatherKind3);
            }
        for (std::size_t i = 0; i < superseded; ++i)
            Count(GrpField::Superseded);
        if (newest < n)
        {
            pendingDir = mail[newest];
            hasPendingDir = true;
        }
    }

    void Mail(Event const& e)
    {
        TakeMailModel(&e, 1);
    }

    void Unfollow()
    {
        role = 0;
        roleByHandler = false;
        followPhase = std::uint8_t(FollowPhase::None);
        leaderFar = false;
        intact = false;
        ++undo;
    }

    void FollowCheck()
    {
        ++followChecks;
        bool const near = leaderLow != 0 && leaderNear;
        FollowPhase const phase = FollowPhase(followPhase);
        if (FollowSelfEdge(phase, near, everNear, selfCounted))
        {
            Count(GrpField::FollowSelf);
            selfCounted = true;
        }
        if (near)
            everNear = true;
        FollowDecision const d = FollowStep(phase, near, intact, complete, leaderFar);
        if (d.makeTurnIn)
        {
            ++makeTurnIn;
            Count(GrpField::FollowTurnin);
        }
        if (d.makeFollower)
        {
            ++makeFollower;
            intact = true;
            Count(GrpField::FollowMake);
        }
        // As SupervisorGroup.cpp FollowCheck: leader_far only after the leader was near once (else follow_self, exclusive).
        if (d.countLeaderFar && everNear)
            Count(GrpField::LeaderFar);
        leaderFar = d.leaderFar;
        followPhase = std::uint8_t(d.newPhase);
    }

    void StartFollow()
    {
        role = 1;
        roleByHandler = true;
        followPhase = std::uint8_t(FollowPhase::Follow);
        FollowCheck();
    }

    void Close(RcClose what, std::uint32_t now)
    {
        if (what == RcClose::None)
            return;
        Count(what == RcClose::Expire ? GrpField::GoalClose : GrpField::PrepCancel);
        live = LiveClass::None;
        CloseEdges const e = ClosePush(closeAtMs, closeHead, closeUsed, closeBurst, closeWarn, now);
        if (e.burstEdge)
            Count(GrpField::CloseBurst);
        if (e.warnEdge)
            Count(GrpField::CloseWarn);
    }

    // LeaveGroupMode: rescueBranch = the RESCUE branch (no group target close, no Decide).
    void Leave(bool rescueBranch)
    {
        if (roleByHandler)
            Unfollow();
        if (!rescueBranch && groupOwns)
        {
            groupOwns = false;
            live = LiveClass::None;
        }
        groupHeld = false;
        groupSerial = 0;
        groupQuest = 0;
        groupType = 0;
        leaderLow = 0;
        followPhase = std::uint8_t(FollowPhase::None);
        OrphanReset(orphanFalseSinceMs, orphanNextAskMs);
        adoptDue = false;
        everNear = false;
        selfCounted = false;
        leaderFar = false;
        ++modeLines;
    }

    void Release()   // GroupRelease
    {
        if (groupHeld)
            Leave(mode == Mode::Rescue);
    }

    void Entry(gm::DirectiveBits const& d, Event const& e, std::uint32_t now, bool move)
    {
        std::uint32_t const newLeader = coreLeader;
        if (move && MoveUndoFollowFirst(roleByHandler, newLeader == guid, newLeader == leaderLow,
                FollowPhase(followPhase) == FollowPhase::Follow))
            Unfollow();
        groupHeld = true;
        groupSerial = d.serial;
        groupQuest = e.c;
        groupType = std::uint8_t(d.type);
        gatherKind = d.gatherKind;
        gatherFlag = d.gatherFlag;
        leaderLow = newLeader;
        OrphanReset(orphanFalseSinceMs, orphanNextAskMs);
        adoptDue = true;
        everNear = false;
        selfCounted = false;
        leaderFar = false;
        Close(RcCheck(live, true), now);
        if (ChooseMove(gatherFlag, gatherKind, leaderLow == guid) == MoveKind::Follow)
        {
            // A move to another leader undid the follow above (Unfollow: intact = false); the same leader keeps its follow set.
            if (roleByHandler)
                FollowCheck();
            else
                StartFollow();
        }
    }

    void SendLeft(std::uint16_t serial, std::uint8_t reason)
    {
        modeAtLeft.push_back(mode);
        if (postOk)
        {
            Count(GrpField::Left);
            lefts.push_back(reason);
        }
        else
            LeftArm(leftRetrySerial, leftRetryReason, serial, reason);
    }

    void Apply(Event const& e, std::uint32_t now)
    {
        gm::DirectiveBits const d = gm::UnpackDirective(e.b);
        VerbClass const vc = ClassifyVerb(d.verb);
        bool const arbiter2 = arbiter == 2;
        bool const on = handlerOn(guid);
        bool const same = groupHeld && d.serial == groupSerial;
        AckDecision ack = BadVerbAck();
        ExitClass exitKind = ExitClass::ExitStale;
        switch (vc)
        {
            case VerbClass::Enter:
            {
                EnterFacts f;
                f.arbiter2 = arbiter2;
                f.handlerOn = on;
                f.type = std::uint8_t(d.type);
                f.inGroup = mode == Mode::Group;
                f.sameSerial = same;
                f.inRescue = mode == Mode::Rescue;
                f.roleNotByHandler = role != 0 && !roleByHandler;
                f.startZoneHold = startZoneHold;
                f.goalInLog = inLog;
                f.goalDone = complete;
                f.goalTurnedIn = turnedIn;
                f.focusQuest = focus;
                f.c = e.c;
                ack = EnterCheck(f);
                if (EnterIdempotent(f))
                    break;
                if (EnterIsMove(f))
                {
                    if (AckApplied(ack))
                        Entry(d, e, now, true);
                    else
                    {
                        Leave(false);
                        Switch(Mode::Quest, Requester::Self);
                    }
                    break;
                }
                if (!AckApplied(ack))
                    break;
                ack = AckFromDecide(Decide(mode, Mode::Group, Requester::GroupMgr, Phase::Plan, 3600000, kCad));
                if (!AckApplied(ack))
                    break;
                if (!writeOk)   // write first, then commit: a failed own write rolls back
                {
                    ack = AckNo(gm::kAckReasonLaneBusy);
                    break;
                }
                mode = Mode::Group;
                Entry(d, e, now, false);
                break;
            }
            case VerbClass::Change:
            {
                ChangeFacts c;
                c.arbiter2 = arbiter2;
                c.handlerOn = on;
                c.inGroup = mode == Mode::Group;
                c.sameSerial = same;
                ack = ChangeCheck(c);
                if (AckApplied(ack))
                {
                    gatherKind = d.gatherKind;
                    gatherFlag = d.gatherFlag;
                }
                break;
            }
            case VerbClass::Exit:
            {
                ExitDecision const x = ExitCheck(mode == Mode::Group && groupHeld, mode == Mode::Rescue && groupHeld, same);
                ack = x.ack;
                exitKind = x.kind;
                if (LeftCancel(leftRetrySerial, leftRetryReason, d.serial))
                    Count(GrpField::LeftCancel);
                if (SelfExitEnds(selfExitSerial, selfExitSinceMs, now, d.serial))
                    selfExitSerial = 0;
                if (x.kind == ExitClass::ExitApplied)
                {
                    Leave(false);
                    Switch(Mode::Quest, Requester::GroupMgr);
                }
                else if (x.kind == ExitClass::ExitInRescue)
                    Leave(true);
                break;
            }
            case VerbClass::Bad:
                break;
        }
        // SendAck: exactly one ack; the decision counts also when the post fails.
        acks.push_back(ack);
        Count(AckOutcomeField(vc, ack, exitKind));
        GrpField rf = GrpField::Count;
        if (!AckApplied(ack) && ReasonField(ack.reason, rf))
            Count(rf);
        if (!postOk)
            Count(AckDropField(vc));
    }

    void Tick(std::uint32_t now)
    {
        // step 0
        if (mode != Mode::Rescue)
            rescueByGroup = false;
        bool const arbiter2 = arbiter == 2;
        // step 8 (right after the owner sample of step 2, which this model leaves out)
        if (mode != Mode::Group && mode != Mode::Rescue && !hasPendingDir && leftRetrySerial == 0 && selfExitSerial == 0)
            return;
        // step 3
        HandlerLeave const hl = HandlerLeaveCause(arbiter2, handlerOn(guid), groupHeld);
        if (hl != HandlerLeave::None)
        {
            if (hl == HandlerLeave::HandlerOff)
                Count(GrpField::HandlerOff);
            if (mode == Mode::Group)
            {
                Leave(false);
                Switch(Mode::Quest, Requester::Self);
            }
            else
                Leave(true);
        }
        if (SelfExitEnds(selfExitSerial, selfExitSinceMs, now, 0))
            selfExitSerial = 0;
        // step 4
        if (hasPendingDir)
        {
            hasPendingDir = false;
            Apply(pendingDir, now);
        }
        // step 5
        if (leftRetrySerial != 0)
        {
            std::uint8_t const reason = leftRetryReason;
            LeftStep const s = LeftRetryDone(leftRetrySerial, leftRetryReason, postOk);
            if (s == LeftStep::Sent)
            {
                Count(GrpField::Left);
                lefts.push_back(reason);
            }
            else if (s == LeftStep::Dropped)
                Count(GrpField::LeftDrop);
        }
        // step 6
        if (mode == Mode::Group && groupHeld)
        {
            if (PeriodDue(nextSecondMs, now, kGroupCheckMs))
            {
                GoalEnd const end = ClassifyGoal(turnedIn, inLog);
                if (end != GoalEnd::None)
                {
                    std::uint16_t const serial = groupSerial;   // the leave forgets the group: keep the serial for the left
                    Leave(false);
                    Switch(Mode::Quest, Requester::Self);
                    Count(end == GoalEnd::Done ? GrpField::GoalDone : GrpField::GoalLost);
                    SendLeft(serial, GoalEndReason(end));
                    selfExitSerial = serial;
                    selfExitSinceMs = now;
                    return;
                }
                Close(RcCheck(live, false), now);
                if (roleByHandler && FollowPhase(followPhase) == FollowPhase::Follow)
                    FollowCheck();
                AdoptKind const a = AdoptCheck(adoptDue, live, groupOwns);
                if (a != AdoptKind::None)
                {
                    Count(a == AdoptKind::Enter ? GrpField::GoalAdoptEnter : GrpField::CrossKeep);
                    groupOwns = true;
                }
            }
            if (OrphanAskTake(orphanNextAskMs, now))
            {
                ++asks;
                if (OrphanStep(orphanFalseSinceMs, now, managed))
                {
                    Count(GrpField::Orphan);
                    Leave(false);
                    Switch(Mode::Quest, Requester::Self);
                }
            }
        }
        else if (mode == Mode::Rescue && groupHeld && !alive && OrphanAskTake(orphanNextAskMs, now))
        {
            ++asks;
            if (OrphanStep(orphanFalseSinceMs, now, managed))
            {
                Count(GrpField::Orphan);
                Leave(true);
            }
        }
        // step 7
        if (mode == Mode::Group && !alive)
        {
            Switch(Mode::Rescue, Requester::Self);
            OrphanReset(orphanFalseSinceMs, orphanNextAskMs);
            rescueByGroup = true;
            Count(GrpField::RescueIn);
        }
        else if (mode == Mode::Rescue)
        {
            bool managedNow = false;
            if (rescueByGroup && alive && groupHeld)
            {
                ++asks;   // the fresh first question after the revival, outside the 10 s gate
                managedNow = managed;
            }
            switch (RescueReturn(rescueByGroup, alive, groupHeld, managedNow))
            {
                case RescueEnd::ToGroup:
                    Switch(Mode::Group, Requester::Self);
                    OrphanResetAsked(orphanFalseSinceMs, orphanNextAskMs, now);   // the fresh question is this window's ask
                    Close(RcCheck(live, true), now);
                    if (roleByHandler && FollowPhase(followPhase) == FollowPhase::Follow)
                        FollowCheck();
                    adoptDue = true;
                    Count(GrpField::RescueGroup);
                    break;
                case RescueEnd::ToQuestLeave:
                    Leave(true);
                    Switch(Mode::Quest, Requester::Self);
                    rescueByGroup = false;
                    Count(GrpField::RescueBack);
                    break;
                case RescueEnd::ToQuestNoGroup:
                    Switch(Mode::Quest, Requester::Self);
                    rescueByGroup = false;
                    ++modeLines;   // ev=mode cause=rescue_end
                    Count(GrpField::RescueBack);
                    break;
                case RescueEnd::Stay:
                    break;
            }
        }
    }
};

// A follower bot (guid 11) whose core leader is guid 13, entered into QUEST group serial 7 on quest 500 at t = 1000.
Bot Entered(std::uint32_t& t)
{
    Bot b;
    b.coreLeader = 13;
    t = 1000;
    b.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    b.Tick(t);
    Require(b.acks.size() == 1 && IsAck(b.acks[0], mi::kAckApplied, kNone), "Enter: 2/0");
    Require(b.mode == Mode::Group && b.groupHeld && b.groupSerial == 7 && b.GroupGoalQuest() == 500, "Enter: GROUP with goal c");
    return b;
}

// ---- pure functions -------------------------------------------------------------------------------------------------------------
void TestClassifyVerb()
{
    for (std::uint32_t v = 0; v < 16; ++v)
    {
        VerbClass const c = ClassifyVerb(gm::Verb(v));
        VerbClass const want = v == 1 ? VerbClass::Enter : v == 2 ? VerbClass::Change : v == 3 ? VerbClass::Exit : VerbClass::Bad;
        Require(c == want, "ClassifyVerb for 0-15: 1 Enter, 2 Change, 3 Exit, else Bad");
        // the verb survives the bits: the class of the unpacked directive is the class of the raw verb
        gm::DirectiveBits d;
        d.verb = gm::Verb(v);
        d.serial = 3;
        Require(ClassifyVerb(gm::UnpackDirective(gm::PackDirective(d)).verb) == want, "the class survives Pack/Unpack");
    }
    Require(DirField(VerbClass::Enter) == GrpField::DirEnter && DirField(VerbClass::Change) == GrpField::DirUpdate &&
        DirField(VerbClass::Exit) == GrpField::DirExit && DirField(VerbClass::Bad) == GrpField::DirBad, "the dir_* field per class");
}

void TestNewestDirective()
{
    std::size_t sup = 99;
    Require(NewestDirective(nullptr, 0, sup) == 0 && sup == 0, "an empty drain: none");
    Event mail[6];
    mail[0] = Other(EventKind::QuestAccepted);
    mail[1] = Directive(1, gm::Verb::Enter, 7, 500);
    mail[2] = Other(EventKind::CombatStart);
    mail[3] = Directive(2, gm::Verb::Exit, 7, 500);
    mail[4] = Directive(3, gm::Verb::Enter, 8, 600);
    mail[5] = Other(EventKind::TravelStatus);
    Require(NewestDirective(mail, 1, sup) == 1 && sup == 0, "no directive: index n");
    Require(NewestDirective(mail, 2, sup) == 1 && sup == 0, "one directive: itself, none superseded");
    Require(NewestDirective(mail, 4, sup) == 3 && sup == 1, "two directives: the newest, one superseded");
    Require(NewestDirective(mail, 6, sup) == 4 && sup == 2, "three directives: the newest, two superseded");
    Event four[4] = {Directive(1, gm::Verb::Enter, 7, 1), Directive(2, gm::Verb::Exit, 7, 1), Directive(3, gm::Verb::Enter, 9, 2),
        Directive(4, gm::Verb::Exit, 9, 2)};
    Require(NewestDirective(four, 4, sup) == 3 && sup == 3, "four directives: the last, three superseded");

    Bot b;
    b.TakeMailModel(four, 4);
    Require(b.N(GrpField::DirEnter) == 2 && b.N(GrpField::DirExit) == 2 && b.N(GrpField::Superseded) == 3, "HandleMail counts");
    Require(b.hasPendingDir && b.pendingDir.a == 4 && b.acks.empty() && b.mode == Mode::Quest, "HandleMail keeps the newest, writes nothing");
    Require(b.N(GrpField::GatherKind3) == 0, "kind a directives: no gather_kind3");
}

// gather_kind3 (T33 design v1.3 Nachtrag 2): an Enter or Change of kind 3 (any flag) counts once in HandleMail, superseded or not;
// it is applied (no ack 3) and moves as kind a. An Exit (packs no kind) and the defined kinds never count.
void TestGatherKind3()
{
    Require(kGatherUndefined == 3 && GatherKindUndefined(VerbClass::Enter, 3) && GatherKindUndefined(VerbClass::Change, 3),
        "kind 3 on Enter and Change");
    for (std::uint8_t kind = 0; kind < 3; ++kind)
        Require(!GatherKindUndefined(VerbClass::Enter, kind) && !GatherKindUndefined(VerbClass::Change, kind), "kinds a, b, c: no count");
    Require(!GatherKindUndefined(VerbClass::Exit, 3) && !GatherKindUndefined(VerbClass::Bad, 3), "Exit and Bad: no count");

    // the kind survives the drain: two Enters of kind 3 (flag 1 and flag 0, the first superseded) and an Exit built with kind 3
    Event mail[3] = {Directive(1, gm::Verb::Enter, 7, 500, gm::GroupType::Quest, true, kGatherUndefined),
        Directive(2, gm::Verb::Enter, 7, 500, gm::GroupType::Quest, false, kGatherUndefined),
        Directive(3, gm::Verb::Exit, 7, 500, gm::GroupType::Quest, false, kGatherUndefined)};
    Bot m;
    m.TakeMailModel(mail, 3);
    Require(m.N(GrpField::GatherKind3) == 2 && m.N(GrpField::DirEnter) == 2 && m.N(GrpField::DirExit) == 1 &&
        m.N(GrpField::Superseded) == 2, "both kind 3 Enters count (one superseded), the Exit does not");

    // an Enter of kind 3 with flag 1: applied 2/0, the member follows the leader as with kind a, counted once
    Bot b;
    b.coreLeader = 13;
    b.Mail(Directive(1, gm::Verb::Enter, 7, 500, gm::GroupType::Quest, true, kGatherUndefined));
    b.Tick(1000);
    Require(b.acks.size() == 1 && IsAck(b.acks[0], mi::kAckApplied, kNone) && b.mode == Mode::Group && b.groupHeld &&
        b.gatherKind == kGatherUndefined && b.role == 1 && b.roleByHandler && b.N(GrpField::GatherKind3) == 1 &&
        b.N(GrpField::EnterOk) == 1, "Enter kind 3: 2/0, follows as kind a, gather_kind3 1");

    // a Change of kind 3 in GROUP: applied 2/0 (no ack 3), still following, counted again
    b.Mail(Directive(2, kChangeVerb, 7, 500, gm::GroupType::Quest, true, kGatherUndefined));
    b.Tick(1100);
    Require(b.acks.size() == 2 && IsAck(b.acks.back(), mi::kAckApplied, kNone) && b.mode == Mode::Group && b.role == 1 &&
        b.N(GrpField::UpdateOk) == 1 && b.N(GrpField::UpdateRef) == 0 && b.N(GrpField::GatherKind3) == 2,
        "Change kind 3: 2/0, follows, gather_kind3 2");
}

void TestEnterOrder()
{
    EnterFacts f;
    f.arbiter2 = true;
    f.handlerOn = true;
    f.type = std::uint8_t(gm::GroupType::Quest);
    f.goalInLog = true;
    f.c = 500;
    Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone), "all checks pass: 2/0 (Decide next)");
    // every check failing at once: the first in the order wins, then peel one at a time
    EnterFacts g = f;
    g.arbiter2 = false;
    g.type = std::uint8_t(gm::kGroupTypes);   // twow-repo#751 part A (T34): Dungeon is a mode now; 3 is the type the manager lacks
    g.inRescue = true;
    g.roleNotByHandler = true;
    g.startZoneHold = true;
    g.goalInLog = false;
    g.focusQuest = 9;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonArbiterOff), "3/22 first");
    g.arbiter2 = true;
    g.handlerOn = false;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonArbiterOff), "handler off: 3/22");
    g.handlerOn = true;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, std::uint8_t(Deny::NotAMode)), "then 3/2 (type)");
    g.type = std::uint8_t(gm::GroupType::Adhoc);
    Require(IsAck(EnterCheck(g), mi::kAckRefused, std::uint8_t(Deny::RescueFirst)), "then 3/7 (RESCUE)");
    g.inRescue = false;
    g.inGroup = true;
    g.sameSerial = true;
    Require(IsAck(EnterCheck(g), mi::kAckApplied, kNone) && EnterIdempotent(g), "then the idempotent 2/0");
    g.sameSerial = false;
    Require(EnterIsMove(g) && !EnterIdempotent(g), "another serial in GROUP is a move");
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonLegacyGroupRole), "(1) 3/21");
    g.roleNotByHandler = false;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonStartZoneHold), "(2) 3/16");
    g.startZoneHold = false;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonGoalNotInLog), "(3) 3/24 not in the log");
    g.goalInLog = true;
    g.goalDone = true;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonGoalNotInLog), "(3) 3/24 complete");
    g.goalDone = false;
    g.goalTurnedIn = true;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonGoalNotInLog), "(3) 3/24 turned in");
    g.goalTurnedIn = false;
    g.c = 0;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonGoalNotInLog), "(3) 3/24 without c (fail closed)");
    g.c = 500;
    Require(IsAck(EnterCheck(g), mi::kAckRefused, gm::kAckReasonFocusConflict), "(4) 3/25");
    g.focusQuest = 500;
    Require(IsAck(EnterCheck(g), mi::kAckApplied, kNone), "focus on c: 2/0");
    g.type = std::uint8_t(gm::kGroupTypes);
    g.sameSerial = true;
    Require(!EnterIdempotent(g), "a bad type is never idempotent");
    g.type = std::uint8_t(gm::GroupType::Dungeon);
    Require(!EnterIdempotent(g), "a Dungeon group with its gate off is never idempotent (T34)");

    // Decide mapped to the ack
    Require(IsAck(AckFromDecide(Decide(Mode::Quest, Mode::Group, Requester::GroupMgr, Phase::Plan, 0, kCad)), mi::kAckApplied, kNone),
        "QUEST -> GROUP: 2/0");
    Require(IsAck(AckFromDecide(Decide(Mode::Passive, Mode::Group, Requester::GroupMgr, Phase::Plan, 0, kCad)), mi::kAckRefused,
        std::uint8_t(Deny::PassiveHold)), "PASSIVE: 3/4");
    Require(IsAck(AckFromDecide(Decide(Mode::Rescue, Mode::Group, Requester::GroupMgr, Phase::Plan, 0, kCad)), mi::kAckRefused,
        std::uint8_t(Deny::RescueFirst)), "RESCUE: 3/7");
    Require(IsAck(AckFromDecide(Decide(Mode::Quest, Mode::Group, Requester::GroupMgr, Phase::RegroupRest, 0, kCad)), mi::kAckRefused,
        std::uint8_t(Deny::Phase)), "RegroupRest outside GROUP: 3/6");
    Require(IsAck(BadVerbAck(), mi::kAckRefused, std::uint8_t(Deny::NotAMode)), "a bad verb: 3/2");
}

void TestChangeExit()
{
    ChangeFacts c;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonArbiterOff), "Change at Arbiter != 2: 3/22");
    c.arbiter2 = true;
    c.handlerOn = true;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "Change outside GROUP (also RESCUE): 3/20");
    c.inGroup = true;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "Change of another serial: 3/20");
    c.sameSerial = true;
    c.pointOtherMap = true;
    c.pointStartZoneHold = true;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonGatherOtherMap), "point on another map: 3/19");
    c.pointOtherMap = false;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonStartZoneHold), "point outside the start zone: 3/16");
    c.pointStartZoneHold = false;
    Require(IsAck(ChangeCheck(c), mi::kAckApplied, kNone), "Change in GROUP, same serial: 2/0");

    for (int m = 0; m < 8; ++m)
    {
        ExitDecision const x = ExitCheck((m & 1) != 0, (m & 2) != 0, (m & 4) != 0);
        Require(IsAck(x.ack, mi::kAckApplied, kNone), "an Exit is always 2/0");
    }
    Require(ExitCheck(true, false, true).kind == ExitClass::ExitApplied, "GROUP, same serial: applied");
    Require(ExitCheck(false, true, true).kind == ExitClass::ExitInRescue, "RESCUE with the group: in rescue");
    Require(ExitCheck(true, false, false).kind == ExitClass::ExitStale && ExitCheck(false, false, false).kind == ExitClass::ExitStale &&
        ExitCheck(false, true, false).kind == ExitClass::ExitStale, "anything else: stale");
}

void TestAckFields()
{
    AckDecision const ok = AckOk();
    AckDecision const no = AckNo(gm::kAckReasonGoalNotInLog);
    Require(AckOutcomeField(VerbClass::Enter, ok, ExitClass::ExitStale) == GrpField::EnterOk &&
        AckOutcomeField(VerbClass::Enter, no, ExitClass::ExitStale) == GrpField::EnterRef, "enter_ok / enter_ref");
    Require(AckOutcomeField(VerbClass::Change, ok, ExitClass::ExitStale) == GrpField::UpdateOk &&
        AckOutcomeField(VerbClass::Change, no, ExitClass::ExitStale) == GrpField::UpdateRef, "update_ok / update_ref");
    Require(AckOutcomeField(VerbClass::Exit, ok, ExitClass::ExitApplied) == GrpField::ExitOk &&
        AckOutcomeField(VerbClass::Exit, ok, ExitClass::ExitInRescue) == GrpField::ExitOk &&
        AckOutcomeField(VerbClass::Exit, ok, ExitClass::ExitStale) == GrpField::ExitStale, "exit_ok / exit_stale");
    Require(AckOutcomeField(VerbClass::Bad, BadVerbAck(), ExitClass::ExitStale) == GrpField::BadRef, "bad_ref");
    Require(AckDropField(VerbClass::Exit) == GrpField::AckDropExit && AckDropField(VerbClass::Enter) == GrpField::AckDropEnter &&
        AckDropField(VerbClass::Change) == GrpField::AckDropEnter && AckDropField(VerbClass::Bad) == GrpField::AckDropEnter,
        "ack_drop_exit for Exit only, ack_drop_enter for the rest");
    for (std::uint32_t r = 0; r < 256; ++r)
    {
        GrpField f = GrpField::Count;
        bool const has = ReasonField(std::uint8_t(r), f);
        bool const want = (r >= 1 && r <= 7) || r == 16 || (r >= 19 && r <= 25);
        Require(has == want, "a reason field for 1-7, 16, 19-25 only");
        if (r >= 1 && r <= 7)
            Require(f == GrpField::RDeny, "1-7: r_deny");
    }
    GrpField f = GrpField::Count;
    Require(ReasonField(gm::kAckReasonStartZoneHold, f) && f == GrpField::R16, "r16");
    Require(ReasonField(gm::kAckReasonGatherOtherMap, f) && f == GrpField::R19, "r19");
    Require(ReasonField(gm::kAckReasonNoOpenGroup, f) && f == GrpField::R20, "r20");
    Require(ReasonField(gm::kAckReasonLegacyGroupRole, f) && f == GrpField::R21, "r21");
    Require(ReasonField(gm::kAckReasonArbiterOff, f) && f == GrpField::R22, "r22");
    Require(ReasonField(gm::kAckReasonLaneBusy, f) && f == GrpField::R23, "r23");
    Require(ReasonField(gm::kAckReasonGoalNotInLog, f) && f == GrpField::R24, "r24");
    Require(ReasonField(gm::kAckReasonFocusConflict, f) && f == GrpField::R25, "r25");
    Require(!ReasonField(gm::kAckReasonGoalDone, f) && !ReasonField(gm::kAckReasonGoalLost, f), "26/27 are left reasons only");
}

void TestOrphanClock()
{
    OrphanClock c;
    Require(OrphanAskTake(c, 5000), "the first question is due at once");
    Require(!OrphanAskTake(c, 5000 + kOrphanAskMs - 1) && OrphanAskTake(c, 5000 + kOrphanAskMs), "then every 10 s");
    Require(!OrphanStep(c, 10000, false), "the first false starts the clock");
    Require(!OrphanStep(c, 10000 + gm::kOrphanGraceMs - 1, false), "not before the grace");
    Require(OrphanStep(c, 10000 + gm::kOrphanGraceMs, false), "orphan after kOrphanGraceMs false in a row");
    OrphanClock d;
    Require(!OrphanStep(d, 0, false) && d.falseSinceMs != 0, "a false at clock 0 still starts the clock");
    Require(!OrphanStep(d, 30000, true) && d.falseSinceMs == 0, "a true resets the run");
    Require(!OrphanStep(d, 40000, false) && !OrphanStep(d, 40000 + gm::kOrphanGraceMs - 1, false), "a new run starts over");
    // across the clock wrap
    OrphanClock w;
    Require(!OrphanStep(w, 0xFFFFF000u, false) && OrphanStep(w, 0xFFFFF000u + gm::kOrphanGraceMs, false), "the grace across the wrap");
    // RESCUE entry or exit resets both: the first question after the revival is fresh
    OrphanClock r;
    OrphanAskTake(r, 1000);
    OrphanStep(r, 1000, false);
    OrphanReset(r);
    Require(r.falseSinceMs == 0 && r.nextAskMs == 0 && OrphanAskTake(r, 1001), "reset: fresh question, no running clock");
    std::uint32_t since = 5;
    std::uint32_t next = 6;
    OrphanReset(since, next);
    Require(since == 0 && next == 0, "the plain-field reset");
    since = 5;
    next = 0;
    OrphanResetAsked(since, next, 20000);
    Require(since == 0 && next == 20000 + kOrphanAskMs && !OrphanAskTake(next, 20000 + kOrphanAskMs - 1) &&
        OrphanAskTake(next, 20000 + kOrphanAskMs), "RESCUE -> GROUP: the fresh question counts, the next one 10 s later");
    std::uint32_t gate = 0;
    Require(PeriodDue(gate, 0xFFFFFC18u, kGroupCheckMs) && gate == 0x00000000u + 1u, "a period gate never stores 0");
}

void TestGoalEnd()
{
    Require(ClassifyGoal(true, false) == GoalEnd::Done && ClassifyGoal(true, true) == GoalEnd::Done, "turned in: done");
    Require(ClassifyGoal(false, false) == GoalEnd::Lost, "neither in the log nor turned in: lost");
    Require(ClassifyGoal(false, true) == GoalEnd::None, "in the log: none");
    Require(GoalEndReason(GoalEnd::Done) == gm::kAckReasonGoalDone && GoalEndReason(GoalEnd::Lost) == gm::kAckReasonGoalLost,
        "26 goal_done, 27 goal_lost");
}

void TestLiveClass()
{
    Require(ClassifyLive(false, false, false, false, 0, 500) == LiveClass::None, "no target");
    Require(ClassifyLive(true, true, false, true, 77, 500) == LiveClass::Prepare, "PREPARE");
    Require(ClassifyLive(true, false, false, true, 77, 500) == LiveClass::None, "a closed target");
    Require(ClassifyLive(true, false, true, true, 77, 500) == LiveClass::QuestOther, "quest != c");
    Require(ClassifyLive(true, false, true, true, 500, 500) == LiveClass::QuestGoal, "quest = c");
    Require(ClassifyLive(true, false, true, false, 0, 500) == LiveClass::NonQuest, "non-quest");
    Require(RcCheck(LiveClass::QuestOther, true) == RcClose::Expire && RcCheck(LiveClass::QuestOther, false) == RcClose::Expire,
        "quest != c: expired at entry and in the 1/s check");
    Require(RcCheck(LiveClass::Prepare, true) == RcClose::Cancel && RcCheck(LiveClass::Prepare, false) == RcClose::None,
        "PREPARE: cancelled at entry only");
    Require(RcCheck(LiveClass::QuestGoal, true) == RcClose::None && RcCheck(LiveClass::NonQuest, true) == RcClose::None &&
        RcCheck(LiveClass::None, true) == RcClose::None, "c, non-quest and nothing stay");

    bool due = true;
    Require(AdoptCheck(due, LiveClass::QuestGoal, false) == AdoptKind::Enter && !due, "the first check after an entry: goal_adopt_enter");
    Require(AdoptCheck(due, LiveClass::QuestGoal, false) == AdoptKind::Cross, "later: cross_keep");
    due = true;
    Require(AdoptCheck(due, LiveClass::NonQuest, false) == AdoptKind::None && !due, "adoptDue is cleared in any case");
    due = true;
    Require(AdoptCheck(due, LiveClass::QuestGoal, true) == AdoptKind::None && !due, "Group already holds it: nothing");
}

void TestChooseMove()
{
    for (std::uint8_t kind = 0; kind < 4; ++kind)
    {
        Require(ChooseMove(false, kind, true) == MoveKind::LeaderTravel && ChooseMove(false, kind, false) == MoveKind::Follow,
            "flag 0: the leader travels, the others follow (any kind)");
    }
    Require(ChooseMove(true, kGatherFollow, true) == MoveKind::LeaderTravel && ChooseMove(true, kGatherFollow, false) == MoveKind::Follow,
        "kind a: as flag 0");
    Require(ChooseMove(true, kGatherAtLeader, true) == MoveKind::LeaderTravel && ChooseMove(true, kGatherAtLeader, false) ==
        MoveKind::PointGo, "kind b: leader travels, the others go to the point");
    Require(ChooseMove(true, kGatherMeet, true) == MoveKind::PointGo && ChooseMove(true, kGatherMeet, false) == MoveKind::PointGo &&
        ChooseMove(true, kGatherMeet, true, true) == MoveKind::PointWait && ChooseMove(true, kGatherMeet, false, true) == MoveKind::PointGo,
        "kind c: all go to the point, the leader waits there");
    Require(ChooseMove(true, kGatherUndefined, false) == MoveKind::Follow && ChooseMove(true, kGatherUndefined, true) ==
        MoveKind::LeaderTravel && ChooseMove(true, kGatherUndefined, true, true) == MoveKind::LeaderTravel,
        "kind 3 (undefined): as kind a");
}

void TestFollowStep()
{
    FollowDecision d = FollowStep(FollowPhase::None, true, false, false, false);
    Require(!d.makeFollower && !d.makeTurnIn && !d.countLeaderFar && d.newPhase == FollowPhase::None, "not following: nothing");
    d = FollowStep(FollowPhase::Follow, true, false, false, false);
    Require(d.makeFollower && !d.countLeaderFar && d.newPhase == FollowPhase::Follow && !d.leaderFar, "near, broken: MakeFollower");
    d = FollowStep(FollowPhase::Follow, true, true, false, false);
    Require(!d.makeFollower, "near, intact: nothing");
    d = FollowStep(FollowPhase::Follow, false, false, false, false);
    Require(!d.makeFollower && d.countLeaderFar && d.leaderFar, "near -> far: leader_far once, no MakeFollower");
    d = FollowStep(FollowPhase::Follow, false, false, false, true);
    Require(!d.makeFollower && !d.countLeaderFar && d.leaderFar, "still far: not counted again");
    d = FollowStep(FollowPhase::Follow, true, false, false, true);
    Require(d.makeFollower && !d.leaderFar, "far -> near: follow again");
    d = FollowStep(FollowPhase::Follow, false, false, true, false);
    Require(d.makeTurnIn && d.newPhase == FollowPhase::TurnIn && !d.makeFollower && !d.countLeaderFar, "complete: TurnIn");
    d = FollowStep(FollowPhase::TurnIn, true, false, true, false);
    Require(!d.makeTurnIn && !d.makeFollower && d.newPhase == FollowPhase::TurnIn, "TurnIn once, no follower check afterwards");
    Require(FollowSelfEdge(FollowPhase::Follow, false, false, false), "a follower without a near leader so far: follow_self");
    Require(!FollowSelfEdge(FollowPhase::Follow, false, false, true) && !FollowSelfEdge(FollowPhase::Follow, false, true, false) &&
        !FollowSelfEdge(FollowPhase::Follow, true, false, false) && !FollowSelfEdge(FollowPhase::None, false, false, false),
        "follow_self once, never after the leader was near, never for a non-follower");
    Require(MoveUndoFollowFirst(true, true, false, true) && MoveUndoFollowFirst(true, true, true, true) &&
        !MoveUndoFollowFirst(false, true, false, true), "a follower that becomes the leader undoes the follow first");
    Require(MoveUndoFollowFirst(true, false, false, true), "a move to another leader undoes the old group's follow first");
    Require(MoveUndoFollowFirst(true, false, true, false), "a move out of TurnIn undoes the follow first (the phase starts over)");
    Require(!MoveUndoFollowFirst(true, false, true, true) && !MoveUndoFollowFirst(false, false, false, false),
        "the same leader, still Follow: the follow set stands; no follow by the handler: nothing to undo");
}

void TestCloseRing()
{
    CloseRing r;
    std::uint32_t burstEdges = 0;
    std::uint32_t warnEdges = 0;
    for (std::uint32_t i = 0; i < 4; ++i)
    {
        CloseEdges const e = ClosePush(r, 1000 + i * 1000);
        Require(!e.burstEdge && !e.warnEdge, "fewer than 5 closes: no edge");
    }
    CloseEdges e = ClosePush(r, 5000);
    Require(e.warnEdge && !e.burstEdge && r.warn, "the 5th close in 600 s: warn edge");
    e = ClosePush(r, 6000);
    Require(!e.warnEdge, "warn once per crossing");
    // a loop: one close per second
    for (std::uint32_t i = 0; i < 40; ++i)
    {
        e = ClosePush(r, 7000 + i * 1000);
        burstEdges += e.burstEdge ? 1 : 0;
        warnEdges += e.warnEdge ? 1 : 0;
    }
    Require(burstEdges == 1 && warnEdges == 0 && r.burst, "30 closes in 60 s: one burst edge");
    // quiet for 11 minutes, then one close: both flags fall back; a new crossing counts again
    e = ClosePush(r, 7000 + 40 * 1000 + 660000);
    Require(!e.burstEdge && !e.warnEdge && !r.burst && !r.warn, "the flags fall back below the thresholds");
    std::uint32_t const base = 7000 + 40 * 1000 + 700000;
    std::uint32_t again = 0;
    for (std::uint32_t i = 0; i < 30; ++i)
        again += ClosePush(r, base + i * 100).burstEdge ? 1 : 0;
    Require(again == 1, "a second crossing counts again");
    // the 60 s window: 29 closes 2 s apart, then the 30th 58 s or 60 s after the first
    CloseRing s;
    bool any = false;
    for (std::uint32_t i = 0; i < 29; ++i)
        any = ClosePush(s, 100000 + i * 2000).burstEdge || any;
    Require(!any && !s.burst, "29 closes in 60 s: no burst");
    CloseRing late = s;
    Require(ClosePush(s, 158000).burstEdge && s.burst, "the 30th close 58 s after the first: burst");
    Require(!ClosePush(late, 160000).burstEdge && !late.burst, "60 s after the first, the first is out of the window: 29, no burst");
}

void TestSelfExitAndLeft()
{
    Require(!SelfExitEnds(0, 0, 999999, 0), "no lock: nothing ends");
    Require(SelfExitEnds(7, 1000, 1001, 7), "an Exit with the same serial ends the lock");
    Require(!SelfExitEnds(7, 1000, 1001, 8) && !SelfExitEnds(7, 1000, 1000 + gm::kOrphanGraceMs - 1, 0), "another serial, in time");
    Require(SelfExitEnds(7, 1000, 1000 + gm::kOrphanGraceMs, 0), "the lock ends after kOrphanGraceMs");

    LeftRetry r;
    Require(LeftRetryDone(r, true) == LeftStep::None && !LeftCancel(r, 7), "nothing pending");
    LeftArm(r, 7, gm::kAckReasonGoalDone);
    Require(r.pending && !LeftCancel(r, 8) && r.pending, "an Exit of another serial does not cancel");
    Require(LeftCancel(r, 7) && !r.pending && LeftRetryDone(r, false) == LeftStep::None, "an Exit of the same serial cancels");
    LeftArm(r, 7, gm::kAckReasonGoalLost);
    Require(LeftRetryDone(r, true) == LeftStep::Sent && !r.pending, "the retry posts once: left");
    LeftArm(r, 7, gm::kAckReasonGoalLost);
    Require(LeftRetryDone(r, false) == LeftStep::Dropped && !r.pending, "a second false: left_drop");
    std::uint16_t serial = 0;
    std::uint8_t reason = 0;
    LeftArm(serial, reason, 9, gm::kAckReasonGoalDone);
    Require(serial == 9 && reason == gm::kAckReasonGoalDone && LeftCancel(serial, reason, 9) && serial == 0 && reason == 0,
        "the plain-field left retry");
}

void TestGrpBalanced()
{
    ArbiterGrpMinute sum;
    ArbiterGrpMinute last;
    Require(GrpBalanced(sum, last), "nothing: balanced");
    sum.v[std::size_t(GrpField::DirEnter)] = 5;
    sum.v[std::size_t(GrpField::DirExit)] = 4;
    sum.v[std::size_t(GrpField::DirBad)] = 1;
    sum.v[std::size_t(GrpField::Superseded)] = 1;
    sum.v[std::size_t(GrpField::EnterOk)] = 3;
    sum.v[std::size_t(GrpField::EnterRef)] = 1;
    sum.v[std::size_t(GrpField::ExitOk)] = 2;
    sum.v[std::size_t(GrpField::ExitStale)] = 1;
    sum.v[std::size_t(GrpField::BadRef)] = 1;
    sum.v[std::size_t(GrpField::AckDropEnter)] = 2;   // a subset of the left side, not added
    Require(GrpRight(sum) == 9 && GrpLeft(sum) == 8, "R = 5 + 4 + 1 - 1, L = 3 + 1 + 2 + 1 + 1");
    Require(!GrpBalanced(sum, last), "one open answer with an empty last minute: not balanced");
    last.v[std::size_t(GrpField::DirExit)] = 1;
    Require(GrpBalanced(sum, last), "the open one stands in the last printed minute: balanced");
    sum.v[std::size_t(GrpField::ExitOk)] = 4;
    Require(!GrpBalanced(sum, last), "the left side ahead of the right: never balanced");
}

// ---- the caller model ---------------------------------------------------------------------------------------------------------
void TestEnterFollowerAndLeader()
{
    std::uint32_t t = 0;
    Bot f = Entered(t);
    Require(f.leaderLow == 13 && f.role == 1 && f.roleByHandler && FollowPhase(f.followPhase) == FollowPhase::Follow,
        "a follower: role 1 by the handler, phase Follow");
    Require(f.makeFollower == 1 && f.N(GrpField::FollowMake) == 1 && f.N(GrpField::EnterOk) == 1 && f.N(GrpField::DirEnter) == 1,
        "MakeFollower at Enter (counted follow_make)");
    // at most one follower check per second: 30 ticks of 100 ms
    int const before = f.followChecks;
    for (int i = 1; i <= 30; ++i)
        f.Tick(t + std::uint32_t(i) * 100);
    Require(f.followChecks - before <= 3 && f.followChecks - before >= 2, "the follower check runs at most once per second");
    Require(f.makeFollower == 1, "an intact follow set is not made again");
    f.intact = false;   // ResetStrategies elsewhere lifted the set
    f.Tick(t + 5000);
    Require(f.makeFollower == 2 && f.N(GrpField::FollowMake) == 2, "a broken set is made again at the next check");

    Bot l;
    l.guid = 13;
    l.coreLeader = 13;
    l.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    l.Tick(1000);
    Require(l.mode == Mode::Group && l.role == 0 && !l.roleByHandler && l.makeFollower == 0 && l.followChecks == 0,
        "the leader: no role, no master, no follow set from the handler");
}

void TestFollowerStates()
{
    std::uint32_t t = 0;
    Bot f = Entered(t);
    // leader far: counted once per near -> far edge
    f.leaderNear = false;
    for (int i = 1; i <= 5; ++i)
        f.Tick(t + std::uint32_t(i) * 1000);
    Require(f.N(GrpField::LeaderFar) == 1 && f.makeFollower == 1, "leader far: one leader_far, no MakeFollower");
    f.leaderNear = true;
    f.intact = false;
    f.Tick(t + 6000);
    f.leaderNear = false;
    f.Tick(t + 7000);
    Require(f.N(GrpField::LeaderFar) == 2 && f.makeFollower == 2, "near again, then far again: a second edge");
    Require(f.N(GrpField::FollowSelf) == 0, "the leader was near at Enter: no follow_self");
    // complete: TurnIn once, no follower check afterwards
    f.leaderNear = true;
    f.complete = true;
    f.Tick(t + 8000);
    f.Tick(t + 9000);
    Require(f.makeTurnIn == 1 && f.N(GrpField::FollowTurnin) == 1 && FollowPhase(f.followPhase) == FollowPhase::TurnIn,
        "complete: TurnIn once");
    int const checks = f.followChecks;
    f.Tick(t + 10000);
    Require(f.followChecks == checks, "no follower check after TurnIn");
    // Exit undoes the follow (also after TurnIn)
    f.Mail(Directive(2, gm::Verb::Exit, 7, 500));
    f.Tick(t + 11000);
    Require(f.mode == Mode::Quest && !f.groupHeld && f.undo == 1 && f.role == 0 && FollowPhase(f.followPhase) == FollowPhase::None,
        "Exit: UndoFollow, back to QUEST");
    Require(f.N(GrpField::ExitOk) == 1 && IsAck(f.acks.back(), mi::kAckApplied, kNone), "Exit: 2/0");

    // leader 0 (no core group at Enter): follow_self once, no MakeFollower, never leader_far (that one needs a near leader first)
    Bot s;
    s.coreLeader = 0;
    s.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    s.Tick(1000);
    for (int i = 1; i <= 5; ++i)
        s.Tick(1000 + std::uint32_t(i) * 1000);
    Require(s.mode == Mode::Group && s.role == 1 && s.makeFollower == 0 && s.N(GrpField::FollowSelf) == 1 &&
        s.N(GrpField::LeaderFar) == 0, "leader 0: the bot searches c itself, follow_self once, no leader_far");
    // a leader never near: the same
    Bot n;
    n.coreLeader = 13;
    n.leaderNear = false;
    n.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    n.Tick(1000);
    n.Tick(2000);
    Require(n.N(GrpField::FollowSelf) == 1 && n.makeFollower == 0, "a leader never near: follow_self once");
    n.leaderNear = true;
    n.Tick(3000);
    Require(n.makeFollower == 1 && n.N(GrpField::FollowSelf) == 1, "the leader comes near: the follow set, no second follow_self");
}

void TestUndoPaths()
{
    std::uint32_t t = 0;
    // orphan
    Bot o = Entered(t);
    o.managed = false;
    for (std::uint32_t s = 1; s <= 80; ++s)
        o.Tick(t + s * 1000);
    Require(o.N(GrpField::Orphan) == 1 && o.mode == Mode::Quest && o.undo == 1 && !o.groupHeld, "orphan: leave, undo, QUEST");
    Require(o.asks >= 7 && o.asks <= 9, "the view is asked at most once per 10 s");
    // goal end
    Bot g = Entered(t);
    g.turnedIn = true;
    g.Tick(t + 1000);
    Require(g.undo == 1 && g.mode == Mode::Quest && g.N(GrpField::GoalDone) == 1, "goal end: undo, QUEST");
    // arbiter switch 2 -> 1
    Bot a = Entered(t);
    a.arbiter = 1;
    a.Tick(t + 100);
    Require(a.undo == 1 && a.mode == Mode::Quest && !a.groupHeld && a.N(GrpField::HandlerOff) == 0 && a.lefts.empty(),
        "arbiter 2 -> 1: leave silently, undo, no left, no handler_off");
    // move: follower -> leader
    Bot m = Entered(t);
    m.coreLeader = 11;   // the bot itself leads the new group
    m.Mail(Directive(2, gm::Verb::Enter, 9, 600));
    m.Tick(t + 2000);
    Require(IsAck(m.acks.back(), mi::kAckApplied, kNone) && m.groupSerial == 9 && m.GroupGoalQuest() == 600 && m.leaderLow == 11,
        "move accepted: the new group, the new leader");
    Require(m.undo == 1 && m.role == 0 && !m.roleByHandler, "move follower -> leader: the follow is undone first");
    // move follower -> follower out of TurnIn (same leader): the old phase must not survive into the new group
    Bot ti = Entered(t);
    ti.complete = true;
    ti.Tick(t + 1000);
    Require(ti.makeTurnIn == 1 && FollowPhase(ti.followPhase) == FollowPhase::TurnIn, "c complete: TurnIn");
    ti.complete = false;   // c' of the new group is open
    ti.Mail(Directive(2, gm::Verb::Enter, 9, 600));
    ti.Tick(t + 2000);
    Require(IsAck(ti.acks.back(), mi::kAckApplied, kNone) && ti.groupSerial == 9 && ti.undo == 1 && ti.roleByHandler &&
        FollowPhase(ti.followPhase) == FollowPhase::Follow && ti.makeFollower == 2,
        "move out of TurnIn: the follow undone and started again for the new group");
    // move follower -> follower with a far new leader: no longer following the old leader, the bot searches c' itself
    Bot nf = Entered(t);
    nf.coreLeader = 14;
    nf.leaderNear = false;
    nf.Mail(Directive(2, gm::Verb::Enter, 9, 600));
    nf.Tick(t + 2000);
    Require(IsAck(nf.acks.back(), mi::kAckApplied, kNone) && nf.leaderLow == 14 && nf.undo == 1 && nf.roleByHandler &&
        nf.makeFollower == 1 && nf.N(GrpField::FollowSelf) == 1 && nf.N(GrpField::LeaderFar) == 0,
        "move to a far new leader: the old follow undone, follow_self");
    // move follower -> follower, the same leader still followed: the follow set stands
    Bot sl = Entered(t);
    sl.Mail(Directive(2, gm::Verb::Enter, 9, 600));
    sl.Tick(t + 2000);
    Require(IsAck(sl.acks.back(), mi::kAckApplied, kNone) && sl.groupSerial == 9 && sl.undo == 0 && sl.roleByHandler &&
        sl.makeFollower == 1, "move with the same leader: no undo, no second follow set");
    // move refused: leave the old group
    Bot r = Entered(t);
    r.inLog = false;
    r.Mail(Directive(2, gm::Verb::Enter, 9, 600));
    r.Tick(t + 2000);
    Require(IsAck(r.acks.back(), mi::kAckRefused, gm::kAckReasonGoalNotInLog) && r.mode == Mode::Quest && !r.groupHeld && r.undo == 1,
        "move refused: leave, QUEST, 3/24");
    Require(r.N(GrpField::EnterRef) == 1 && r.N(GrpField::R24) == 1, "counted enter_ref and r24");
    // the same serial again: idempotent
    Bot i = Entered(t);
    i.Mail(Directive(5, gm::Verb::Enter, 7, 500));
    i.Tick(t + 3000);
    Require(IsAck(i.acks.back(), mi::kAckApplied, kNone) && i.groupSerial == 7 && i.makeFollower == 1 && i.undo == 0,
        "Enter of the same serial: 2/0, nothing changes");
}

void TestRefusals()
{
    Bot b;
    b.arbiter = 1;
    b.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    b.Tick(1000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonArbiterOff) && b.N(GrpField::R22) == 1 && b.mode == Mode::Quest,
        "Arbiter != 2: 3/22");
    b.arbiter = 2;
    b.mode = Mode::Rescue;
    b.Mail(Directive(2, gm::Verb::Enter, 7, 500));
    b.Tick(2000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, std::uint8_t(Deny::RescueFirst)) && b.N(GrpField::RDeny) == 1, "RESCUE: 3/7");
    b.mode = Mode::Passive;
    b.Mail(Directive(3, gm::Verb::Enter, 7, 500));
    b.Tick(3000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, std::uint8_t(Deny::PassiveHold)) && b.N(GrpField::RDeny) == 2, "PASSIVE: 3/4");
    b.mode = Mode::Quest;
    b.role = 1;   // S7 or BOT-12
    b.Mail(Directive(4, gm::Verb::Enter, 7, 500));
    b.Tick(4000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonLegacyGroupRole) && b.N(GrpField::R21) == 1, "a legacy role: 3/21");
    b.role = 0;
    b.startZoneHold = true;
    b.Mail(Directive(5, gm::Verb::Enter, 7, 500));
    b.Tick(5000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonStartZoneHold) && b.N(GrpField::R16) == 1, "start zone: 3/16");
    b.startZoneHold = false;
    b.focus = 99;
    b.Mail(Directive(6, gm::Verb::Enter, 7, 500));
    b.Tick(6000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonFocusConflict) && b.N(GrpField::R25) == 1, "focus: 3/25");
    b.focus = 0;
    b.Mail(Directive(7, gm::Verb::Enter, 7, 500, gm::GroupType::Dungeon));
    b.Tick(7000);
    // twow-repo#751 part A (T34, CLI-Projekt 2): the model's gate is off (no Types bit 4 / no start hook): 3/29, no reason field
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonDungeonOff) && b.mode == Mode::Quest && !b.groupHeld,
        "a dungeon type with its gate off: 3/29");
    b.writeOk = false;
    b.Mail(Directive(8, gm::Verb::Enter, 7, 500));
    b.Tick(8000);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonLaneBusy) && b.mode == Mode::Quest && !b.groupHeld &&
        b.N(GrpField::R23) == 1, "a failed own write: rolled back, 3/23");
    b.writeOk = true;
    // the verbs 0 and 4-15: 3/2, dir_bad and bad_ref, nothing changes
    for (std::uint32_t v = 4; v < 16; ++v)
    {
        gm::DirectiveBits d;
        d.verb = gm::Verb(v);
        d.serial = 7;
        b.Mail(gm::MakeDirective(100 + v, d, 500, 1, 0.0f, 0.0f, 0));
        b.Tick(9000 + v);
    }
    gm::DirectiveBits none;
    none.serial = 7;
    b.Mail(gm::MakeDirective(200, none, 500, 1, 0.0f, 0.0f, 0));
    b.Tick(9100);
    Require(b.N(GrpField::DirBad) == 13 && b.N(GrpField::BadRef) == 13 && b.mode == Mode::Quest, "13 bad verbs: 3/2 each");
    Require(IsAck(b.acks.back(), mi::kAckRefused, std::uint8_t(Deny::NotAMode)), "a bad verb: 3/2");
    // Change outside GROUP: 3/20; Exit outside GROUP: stale
    b.Mail(Directive(300, kChangeVerb, 7, 500));
    b.Tick(9200);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonNoOpenGroup) && b.N(GrpField::UpdateRef) == 1 &&
        b.N(GrpField::DirUpdate) == 1 && b.N(GrpField::R20) == 1, "a Change outside GROUP: 3/20");
    b.Mail(Directive(301, gm::Verb::Exit, 7, 500));
    b.Tick(9300);
    Require(IsAck(b.acks.back(), mi::kAckApplied, kNone) && b.N(GrpField::ExitStale) == 1, "an Exit outside GROUP: 2/0 stale");
    // the run equation holds over the whole sequence (single minute: nothing left open)
    Require(GrpBalanced(b.cnt, ArbiterGrpMinute()), "one ack per answered directive");
}

void TestChangeInGroup()
{
    std::uint32_t t = 0;
    Bot b = Entered(t);
    b.Mail(Directive(2, kChangeVerb, 7, 500, gm::GroupType::Quest, true, kGatherMeet));
    b.Tick(t + 100);
    Require(IsAck(b.acks.back(), mi::kAckApplied, kNone) && b.gatherFlag && b.gatherKind == kGatherMeet && b.N(GrpField::UpdateOk) == 1,
        "a Change in GROUP of the same serial: 2/0, the new kind");
    b.Mail(Directive(3, kChangeVerb, 8, 500));
    b.Tick(t + 200);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "a Change of another serial: 3/20");
}

void TestRescue()
{
    std::uint32_t t = 0;
    // death in GROUP, back with the view true
    Bot b = Entered(t);
    b.alive = false;
    b.Tick(t + 100);
    Require(b.mode == Mode::Rescue && b.rescueByGroup && b.N(GrpField::RescueIn) == 1 && b.role == 1 && b.roleByHandler,
        "death in GROUP: RESCUE, role and follow kept");
    Require(b.orphanNextAskMs == 0 && b.orphanFalseSinceMs == 0, "the orphan clock is reset at the RESCUE entry");
    b.Mail(Directive(2, gm::Verb::Enter, 9, 600));
    b.Tick(t + 200);
    Require(IsAck(b.acks.back(), mi::kAckRefused, std::uint8_t(Deny::RescueFirst)) && b.groupSerial == 7, "Enter in RESCUE: 3/7");
    b.Mail(Directive(3, kChangeVerb, 7, 500));
    b.Tick(t + 300);
    Require(IsAck(b.acks.back(), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "Change in RESCUE: 3/20");
    b.live = LiveClass::QuestOther;   // a quest target != c made while dead
    b.intact = false;
    b.alive = true;
    int const asks = b.asks;
    b.Tick(t + 400);
    Require(b.mode == Mode::Group && b.N(GrpField::RescueGroup) == 1 && b.asks == asks + 1, "alive, view true: back to GROUP");
    Require(b.N(GrpField::GoalClose) == 1 && b.live == LiveClass::None, "R-c at the return: the target != c closed");
    Require(b.makeFollower == 2 && b.adoptDue, "the follower check at once; the adoption is due");
    b.Tick(t + 1400);
    Require(b.asks == asks + 1, "no second view question in the pass after the return (the fresh one counts)");
    b.Tick(t + 400 + kOrphanAskMs);
    Require(b.asks == asks + 2, "the next view question 10 s after the fresh one");

    // death in GROUP, back with the view false: rescue_back
    Bot c = Entered(t);
    c.alive = false;
    c.Tick(t + 100);
    c.managed = false;
    c.alive = true;
    c.Tick(t + 200);
    Require(c.mode == Mode::Quest && !c.groupHeld && c.undo == 1 && c.N(GrpField::RescueBack) == 1, "view false: QUEST, rescue_back");

    // Exit while dead, then revive: QUEST, and the next Enter gets 2/0 (not 3/7)
    Bot e = Entered(t);
    e.alive = false;
    e.Tick(t + 100);
    e.Mail(Directive(2, gm::Verb::Exit, 7, 500));
    e.Tick(t + 200);
    Require(IsAck(e.acks.back(), mi::kAckApplied, kNone) && e.N(GrpField::ExitOk) == 1 && !e.groupHeld && e.mode == Mode::Rescue &&
        e.undo == 1, "Exit while dead: 2/0, group forgotten, no Decide while dead");
    e.alive = true;
    e.Tick(t + 300);
    Require(e.mode == Mode::Quest && !e.rescueByGroup && e.N(GrpField::RescueBack) == 1, "revived without a group: QUEST");
    e.Mail(Directive(3, gm::Verb::Enter, 8, 500));
    e.Tick(t + 400);
    Require(IsAck(e.acks.back(), mi::kAckApplied, kNone) && e.mode == Mode::Group, "the next Enter: 2/0");

    // orphan while dead: forget only; revive -> QUEST
    Bot o = Entered(t);
    o.alive = false;
    o.Tick(t + 100);
    o.managed = false;
    for (std::uint32_t s = 1; s <= 80; ++s)
        o.Tick(t + 100 + s * 1000);
    Require(o.N(GrpField::Orphan) == 1 && !o.groupHeld && o.mode == Mode::Rescue, "orphan while dead: the group forgotten");
    o.alive = true;
    o.Tick(t + 90000);
    Require(o.mode == Mode::Quest && o.N(GrpField::RescueBack) == 1, "revived: QUEST");

    // arbiter 2 -> 1 while dead: the group forgotten; the disarm edge sets PASSIVE; the flag is false at the next tick; a later
    // foreign RESCUE is not ended at the revival
    Bot a = Entered(t);
    a.alive = false;
    a.Tick(t + 100);
    a.arbiter = 1;
    a.Tick(t + 200);
    Require(!a.groupHeld && a.mode == Mode::Rescue && a.undo == 1 && a.lefts.empty(), "arbiter 2 -> 1 while dead: forgotten, no left");
    a.mode = Mode::Passive;   // DisarmEnforce: RESCUE -> PASSIVE (External)
    a.Tick(t + 300);
    Require(!a.rescueByGroup, "the flag is false at the next tick");
    a.arbiter = 2;
    a.mode = Mode::Rescue;    // a foreign RESCUE (funnel), not this handler's
    a.alive = true;
    a.Tick(t + 400);
    Require(a.mode == Mode::Rescue && a.N(GrpField::RescueBack) == 0, "a foreign RESCUE is not ended at the revival");
}

void TestGoalEndAndLeft()
{
    std::uint32_t t = 0;
    // done: leave first, then left 26, lock; the Exit after it is stale and ends the lock
    Bot d = Entered(t);
    d.turnedIn = true;
    d.Tick(t + 1000);
    Require(d.mode == Mode::Quest && d.lefts.size() == 1 && d.lefts[0] == gm::kAckReasonGoalDone && d.modeAtLeft[0] == Mode::Quest,
        "goal done: GROUP left before the left 26");
    Require(d.selfExitSerial == 7 && d.N(GrpField::GoalDone) == 1 && d.N(GrpField::Left) == 1, "the self-exit lock with the serial");
    d.Mail(Directive(2, gm::Verb::Exit, 7, 500));
    d.Tick(t + 2000);
    Require(d.N(GrpField::ExitStale) == 1 && d.selfExitSerial == 0, "the Exit after the left: stale, the lock ends");
    // lost: 27
    Bot l = Entered(t);
    l.inLog = false;
    l.Tick(t + 1000);
    Require(l.lefts.size() == 1 && l.lefts[0] == gm::kAckReasonGoalLost && l.N(GrpField::GoalLost) == 1, "goal lost: left 27");
    // the lock ends by itself after kOrphanGraceMs
    l.Tick(t + 1000 + gm::kOrphanGraceMs);
    Require(l.selfExitSerial == 0, "the lock ends after the grace without an Exit");
    // a failed left, then an Exit of the same serial in the next tick: left_cancel, no retry
    Bot c = Entered(t);
    c.postOk = false;
    c.turnedIn = true;
    c.Tick(t + 1000);
    Require(c.lefts.empty() && c.leftRetrySerial == 7, "the left post failed: retry armed");
    c.postOk = true;
    c.Mail(Directive(2, gm::Verb::Exit, 7, 500));
    c.Tick(t + 1100);
    Require(c.N(GrpField::LeftCancel) == 1 && c.lefts.empty() && c.N(GrpField::Left) == 0 && c.leftRetrySerial == 0,
        "the Exit cancels the retry");
    // a failed left, retried in the next tick: sent, or dropped on a second false
    Bot r = Entered(t);
    r.postOk = false;
    r.turnedIn = true;
    r.Tick(t + 1000);
    r.postOk = true;
    r.Tick(t + 1100);
    Require(r.N(GrpField::Left) == 1 && r.lefts.size() == 1 && r.leftRetrySerial == 0, "the retry posts once: left");
    Bot x = Entered(t);
    x.postOk = false;
    x.turnedIn = true;
    x.Tick(t + 1000);
    x.Tick(t + 1100);
    Require(x.N(GrpField::LeftDrop) == 1 && x.N(GrpField::Left) == 0 && x.leftRetrySerial == 0, "a second false: left_drop");
    x.Tick(t + 1200);
    Require(x.N(GrpField::LeftDrop) == 1, "no third try");
}

void TestAdoptAndClose()
{
    Bot b;
    b.coreLeader = 11;   // the leader
    b.live = LiveClass::QuestGoal;   // an open target of c from before the Enter
    b.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    b.Tick(1000);   // the Enter (step 4) sets adoptDue, the 1/s check of the same tick (step 6) adopts
    Require(b.N(GrpField::GoalClose) == 0 && b.live == LiveClass::QuestGoal, "R-c keeps a target of c");
    Require(b.N(GrpField::GoalAdoptEnter) == 1 && b.groupOwns && !b.adoptDue, "the first check adopts it once: goal_adopt_enter");
    b.Tick(1500);
    Require(b.N(GrpField::GoalAdoptEnter) == 1 && b.N(GrpField::CrossKeep) == 0, "held by Group: nothing more");
    b.groupOwns = false;   // a foreign write on c
    b.Tick(2000);
    Require(b.N(GrpField::CrossKeep) == 1 && b.N(GrpField::GoalAdoptEnter) == 1, "later: cross_keep");
    // a PREPARE at the Enter is cancelled, a quest target != c expires
    Bot p;
    p.coreLeader = 11;
    p.live = LiveClass::Prepare;
    p.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    p.Tick(1000);
    Require(p.N(GrpField::PrepCancel) == 1 && p.N(GrpField::GoalClose) == 0, "PREPARE at the Enter: prep_cancel");
    // a writer that sets a target != c again and again: goal_close each second, one close_burst edge, one close_warn edge
    for (std::uint32_t s = 1; s <= 40; ++s)
    {
        p.live = LiveClass::QuestOther;
        p.Tick(1000 + s * 1000);
    }
    Require(p.N(GrpField::GoalClose) == 40 && p.N(GrpField::CloseWarn) == 1, "the close loop: goal_close per second, warn once");
    Require(p.N(GrpField::CloseBurst) == 1, "41 closes in 41 s cross 30 in 60 s once: one close_burst");
}

void TestAckDrop()
{
    Bot b;
    b.coreLeader = 13;
    b.postOk = false;
    b.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    b.Tick(1000);
    Require(b.N(GrpField::EnterOk) == 1 && b.N(GrpField::AckDropEnter) == 1 && b.mode == Mode::Group, "a lost Enter ack: answered, ack_drop_enter");
    b.Mail(Directive(2, gm::Verb::Exit, 7, 500));
    b.Tick(1100);
    Require(b.N(GrpField::ExitOk) == 1 && b.N(GrpField::AckDropExit) == 1 && b.N(GrpField::AckDropEnter) == 1, "a lost Exit ack: ack_drop_exit");
    Require(b.N(GrpField::AckDropEnter) <= b.N(GrpField::EnterOk) + b.N(GrpField::EnterRef) + b.N(GrpField::UpdateOk) +
        b.N(GrpField::UpdateRef) + b.N(GrpField::BadRef) && b.N(GrpField::AckDropExit) <= b.N(GrpField::ExitOk) + b.N(GrpField::ExitStale),
        "the drops are subsets of their answers");
    Require(GrpBalanced(b.cnt, ArbiterGrpMinute()), "a dropped ack still counts as answered");
}

void TestReleaseAndHandler()
{
    // GroupRelease without a group: no effect
    Bot q;
    q.live = LiveClass::NonQuest;
    q.Release();
    Require(q.mode == Mode::Quest && q.live == LiveClass::NonQuest && q.modeLines == 0 && q.undo == 0, "Release without a group: nothing");
    std::uint32_t t = 0;
    Bot g = Entered(t);
    g.Release();
    Require(!g.groupHeld && g.undo == 1 && g.modeLines == 1 && g.lefts.empty(), "Release with a group: leave, no left");

    // GroupHandlerOn, both bodies
    for (std::uint32_t guid = 0; guid < 8; ++guid)
        Require(HandlerOnA(guid), "Q4 (a): always true");
    g_handlerKey = 0;
    Require(!HandlerOnB(1) && !HandlerOnB(2), "Q4 (b)/(c) key 0: off");
    g_handlerKey = 1;
    Require(HandlerOnB(1) && HandlerOnB(2), "key 1: all");
    g_handlerKey = 2;
    Require(HandlerOnB(1) && !HandlerOnB(2), "key 2: cohort B (odd)");
    g_handlerKey = 3;
    Require(!HandlerOnB(1) && HandlerOnB(2), "key 3: cohort A (even)");
    // the off path (only reachable under Q4 (b)/(c)): Enter 3/22; a held group is left silently, counted handler_off
    g_handlerKey = 0;
    Bot h;
    h.handlerOn = HandlerOnB;
    h.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    h.Tick(1000);
    Require(IsAck(h.acks.back(), mi::kAckRefused, gm::kAckReasonArbiterOff) && h.mode == Mode::Quest, "handler off: Enter 3/22");
    g_handlerKey = 1;
    Bot k;
    k.coreLeader = 13;
    k.handlerOn = HandlerOnB;
    k.Mail(Directive(1, gm::Verb::Enter, 7, 500));
    k.Tick(1000);
    Require(k.mode == Mode::Group, "handler on: GROUP");
    g_handlerKey = 0;
    k.Tick(1100);
    Require(k.mode == Mode::Quest && !k.groupHeld && k.undo == 1 && k.N(GrpField::HandlerOff) == 1 && k.lefts.empty(),
        "handler switched off: leave silently, handler_off, no left");
    g_handlerKey = 0;
}

// ---- twow-repo#751 part A (T34, design note v0.3 sections 1-4 and 6; OB-10 + CLI-Projekt conditions 1-5, 06.12.2026) ----------
EnterFacts DungeonEnter()
{
    EnterFacts f;
    f.arbiter2 = true;
    f.handlerOn = true;
    f.type = std::uint8_t(gm::GroupType::Dungeon);
    f.dungeonGate = true;
    f.leg = gm::DungeonLeg::Follow;
    f.c = 4711;   // an areatrigger id, never in the quest log
    return f;
}

void TestDungeonEnter()
{
    // the gate as the bot sees it: Types bit 4 (sanitized) AND part B's start hook
    Require(DungeonGateLive(gm::kTypeDungeon, true) && DungeonGateLive(gm::kTypesActive, true), "gate: Dungeon type on + hook = live");
    Require(!DungeonGateLive(gm::kTypeDungeon, false), "gate: no start hook = off");
    Require(!DungeonGateLive(gm::kTypeAdhoc | gm::kTypeQuest, true) && !DungeonGateLive(0, true), "gate: Types without bit 4 = off");
    Require(QuestGoalType(std::uint8_t(gm::GroupType::Adhoc)) && QuestGoalType(std::uint8_t(gm::GroupType::Quest)) &&
        !QuestGoalType(std::uint8_t(gm::GroupType::Dungeon)) && !QuestGoalType(std::uint8_t(gm::kGroupTypes)),
        "c is a quest id for Adhoc / Quest only");

    // gate on: 2/0 with c not in the log and a focus elsewhere (checks (3)/(4) skipped)
    EnterFacts f = DungeonEnter();
    f.goalInLog = false;
    f.goalDone = true;
    f.goalTurnedIn = true;
    f.focusQuest = 99;
    Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone), "Dungeon, gate on: 2/0, (3)/(4) skipped");
    f.c = 0;
    Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone), "Dungeon: c 0 is not a goal_not_in_log (no quest id)");
    f.c = 4711;
    // gate off: 3/29 dungeon_off, after 3/22 and before everything else
    f.dungeonGate = false;
    f.inRescue = true;
    f.roleNotByHandler = true;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonDungeonOff), "Dungeon, gate off: 3/29");
    f.arbiter2 = false;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonArbiterOff), "arbiter off still first: 3/22");
    f.arbiter2 = true;
    f.dungeonGate = true;
    // (1) and (2) still apply
    Require(IsAck(EnterCheck(f), mi::kAckRefused, std::uint8_t(Deny::RescueFirst)), "Dungeon in RESCUE: 3/7");
    f.inRescue = false;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonLegacyGroupRole), "Dungeon (1): 3/21");
    f.roleNotByHandler = false;
    f.startZoneHold = true;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonStartZoneHold), "Dungeon (2): 3/16");
    f.startZoneHold = false;
    Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone), "Dungeon all clear: 2/0");
    // the Quest path is unchanged by the gate fields
    EnterFacts q = f;
    q.type = std::uint8_t(gm::GroupType::Quest);
    q.dungeonGate = false;
    Require(IsAck(EnterCheck(q), mi::kAckRefused, gm::kAckReasonGoalNotInLog), "Quest: (3) still applies, gate ignored");

    // the total leg decoding: 0..5 on Dungeon are legs, 6..15 and any leg on another type are 3/30 (no movement)
    for (std::uint8_t raw = 0; raw < 16; ++raw)
    {
        EnterFacts d = DungeonEnter();
        d.leg = gm::DungeonLegOf(gm::GroupType::Dungeon, raw);
        bool const known = raw <= 5;
        Require(known ? IsAck(EnterCheck(d), mi::kAckApplied, kNone) : IsAck(EnterCheck(d), mi::kAckRefused, gm::kAckReasonLegUnknown),
            "Dungeon leg 0..5 known, 6..15 3/30");
        Require(known || DungeonMoveOf(d.leg) == DungeonMove::None, "an unknown leg moves nothing");
        EnterFacts o = DungeonEnter();
        o.type = std::uint8_t(gm::GroupType::Quest);
        o.goalInLog = true;
        o.c = 500;
        o.leg = gm::DungeonLegOf(gm::GroupType::Quest, raw);
        Require(raw == 0 ? IsAck(EnterCheck(o), mi::kAckApplied, kNone) : IsAck(EnterCheck(o), mi::kAckRefused, gm::kAckReasonLegUnknown),
            "a leg on a Quest directive: 3/30");
    }
    // review rb-8 (CLI-GRP 06.12.2026): 3/30 comes before 3/7 (RESCUE) and before the idempotent 2/0 (GROUP, same serial)
    EnterFacts r = DungeonEnter();
    r.leg = gm::DungeonLegOf(gm::GroupType::Dungeon, 9);
    r.inRescue = true;
    Require(IsAck(EnterCheck(r), mi::kAckRefused, gm::kAckReasonLegUnknown), "Unknown leg in RESCUE: 3/30 before 3/7");
    r.inRescue = false;
    r.inGroup = true;
    r.sameSerial = true;
    Require(IsAck(EnterCheck(r), mi::kAckRefused, gm::kAckReasonLegUnknown) && !EnterIdempotent(r) && !EnterIsMove(r),
        "Unknown leg in GROUP, same serial: 3/30 before the idempotent 2/0");
    EnterFacts rq = r;
    rq.type = std::uint8_t(gm::GroupType::Quest);
    rq.goalInLog = true;
    rq.c = 500;
    rq.leg = gm::DungeonLegOf(gm::GroupType::Quest, 1);
    Require(IsAck(EnterCheck(rq), mi::kAckRefused, gm::kAckReasonLegUnknown) && !EnterIdempotent(rq),
        "a leg on a Quest Enter in GROUP, same serial: 3/30 before the idempotent 2/0");
    rq.inGroup = false;
    rq.sameSerial = false;
    rq.inRescue = true;
    Require(IsAck(EnterCheck(rq), mi::kAckRefused, gm::kAckReasonLegUnknown), "a leg on a Quest Enter in RESCUE: 3/30 before 3/7");
    // the wire: b9-12 of a non-Dungeon Enter decode to Unknown; a Dungeon Enter carries its leg
    gm::DirectiveBits w;
    w.verb = gm::Verb::Enter;
    w.type = gm::GroupType::Quest;
    w.serial = 7;
    gm::DirectiveBits const qd = gm::UnpackDirective(gm::PackDirective(w) | (3u << 9));
    Require(gm::DungeonLegOf(qd.type, qd.leg) == gm::DungeonLeg::Unknown, "raw leg bits on a Quest Enter: Unknown");
    w.type = gm::GroupType::Dungeon;
    w.leg = std::uint8_t(gm::DungeonLeg::Wave2);
    gm::DirectiveBits const dd = gm::UnpackDirective(gm::PackDirective(w));
    Require(gm::DungeonLegOf(dd.type, dd.leg) == gm::DungeonLeg::Wave2, "a Dungeon Enter carries its leg");
    Require(gm::AckReasonName(gm::kAckReasonDungeonOff) == std::string("dungeon_off") &&
        gm::AckReasonName(gm::kAckReasonLegUnknown) == std::string("leg_unknown"), "ack reason names 29 / 30");
    GrpField rf = GrpField::Count;
    Require(!ReasonField(gm::kAckReasonDungeonOff, rf) && !ReasonField(gm::kAckReasonLegUnknown, rf),
        "29 / 30 add no grp field (key 0 byte-identical)");
}

void TestDungeonUpdate()
{
    // a same-serial Update: ChangeCheck 2/0, only the leg and c change (DungeonLegApply); ack, role and membership are not
    // its parameters
    ChangeFacts c;
    c.arbiter2 = true;
    c.handlerOn = true;
    c.inGroup = true;
    c.sameSerial = true;
    c.leg = gm::DungeonLeg::Meeting;
    Require(IsAck(ChangeCheck(c), mi::kAckApplied, kNone), "same-serial leg Update: 2/0");
    c.leg = gm::DungeonLegOf(gm::GroupType::Dungeon, 9);
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonLegUnknown), "an Update with an unknown leg: 3/30");
    c.leg = gm::DungeonLegOf(gm::GroupType::Quest, 2);
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonLegUnknown), "an Update with a leg on Quest: 3/30");
    c.leg = gm::DungeonLeg::Meeting;
    c.sameSerial = false;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "a new serial is never an Update: 3/20");
    c.sameSerial = true;
    c.inGroup = false;
    Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "an Update outside GROUP: 3/20");

    // a new serial as an Enter in GROUP is the move path, the same serial the idempotent 2/0
    EnterFacts f = DungeonEnter();
    f.inGroup = true;
    f.sameSerial = true;
    Require(EnterIdempotent(f) && !EnterIsMove(f), "Dungeon Enter, same serial: idempotent");
    f.sameSerial = false;
    Require(!EnterIdempotent(f) && EnterIsMove(f), "Dungeon Enter, new serial: the move");

    // DungeonLegApply: the leg clock and the one-shots
    DungeonLegState s;
    s.leg = std::uint8_t(gm::DungeonLeg::Follow);
    s.legSinceMs = 1000;
    Require(DungeonLegApply(s, gm::DungeonLeg::Meeting, 4711, 2000) && s.leg == 1 && s.trigger == 4711 && s.legSinceMs == 2000,
        "leg 0 -> 1: leg, c and the clock change");
    s.fired = true;
    s.homebound = true;
    Require(!DungeonLegApply(s, gm::DungeonLeg::Meeting, 4711, 3000) && s.legSinceMs == 2000 && s.fired && s.homebound,
        "the same leg and c again: nothing changes (no clock restart, one-shot kept)");
    Require(!DungeonLegApply(s, gm::DungeonLeg::Meeting, 4712, 4000) && s.trigger == 4712 && !s.fired && s.homebound &&
        s.legSinceMs == 2000, "a new c alone: the trigger one-shot re-arms, the clock runs on");
    s.fired = true;
    Require(DungeonLegApply(s, gm::DungeonLeg::Exit, 99, 5000) && s.leg == 5 && !s.fired && !s.homebound && s.legSinceMs == 5000,
        "a new leg: clock restart, one-shots re-armed");
}

void TestDungeonLeg()
{
    // what the bot itself does per leg; the run hold (4) and Unknown write no follow and no move (CLI-Projekt 5)
    Require(DungeonMoveOf(gm::DungeonLeg::Follow) == DungeonMove::Follow, "leg 0: follow");
    Require(DungeonMoveOf(gm::DungeonLeg::Meeting) == DungeonMove::Point, "leg 1: the anchor");
    Require(DungeonMoveOf(gm::DungeonLeg::Wave1) == DungeonMove::Entry && DungeonMoveOf(gm::DungeonLeg::Wave2) == DungeonMove::Entry,
        "legs 2/3: entry");
    Require(DungeonMoveOf(gm::DungeonLeg::Hold) == DungeonMove::None, "leg 4: no follow, no move");
    Require(DungeonMoveOf(gm::DungeonLeg::Exit) == DungeonMove::Exit, "leg 5: exit");
    Require(DungeonMoveOf(gm::DungeonLeg::Unknown) == DungeonMove::None, "unknown: no movement");

    // own facts only: outside a dungeon the bot's map never counts as the dungeon map (map 0 is a continent)
    Require(OwnDungeonMap(true, 36) == 36 && OwnDungeonMap(false, 0) == kNoDungeonMap && OwnDungeonMap(false, 36) == kNoDungeonMap,
        "OwnDungeonMap");

    // leg 5 fallback: kExitHomebindSec after the leg started, still inside and alive, once
    std::uint32_t const due = gm::kExitHomebindSec * 1000u;
    Require(!ExitHomebindDue(gm::DungeonLeg::Exit, true, true, false, 1000, 1000 + due - 1), "homebind: not before the clock");
    Require(ExitHomebindDue(gm::DungeonLeg::Exit, true, true, false, 1000, 1000 + due), "homebind: due at the clock");
    Require(!ExitHomebindDue(gm::DungeonLeg::Exit, true, true, true, 1000, 1000 + 2 * due), "homebind: once");
    Require(!ExitHomebindDue(gm::DungeonLeg::Exit, false, true, false, 1000, 1000 + due), "homebind: not when already outside");
    Require(!ExitHomebindDue(gm::DungeonLeg::Exit, true, false, false, 1000, 1000 + due), "homebind: a dead bot releases first");
    Require(!ExitHomebindDue(gm::DungeonLeg::Hold, true, true, false, 1000, 1000 + due), "homebind: leg 5 only");
    Require(ExitHomebindDue(gm::DungeonLeg::Exit, true, true, false, 0xFFFFFF00u, 0xFFFFFF00u + due), "homebind: clock wrap");
}

// twow-repo#751 part A (T34, review rb-1, CLI-GRP 06.12.2026): leg 5 while in RESCUE is kept; after revive the exit step runs. A
// held DUNGEON group takes its same-serial leg Update in RESCUE (2/0, only stored: ChangeGroup returns before the move), the
// revival (RESCUE -> GROUP) runs ApplyMove with the stored leg; a denied write keeps the leg (the per-second step writes again).
void TestDungeonRescueLeg()
{
    ChangeFacts c;
    c.arbiter2 = true;
    c.handlerOn = true;
    c.inGroup = false;   // dead: RESCUE with the held DUNGEON group
    c.inRescueHeld = true;
    c.dungeonHeld = true;
    c.sameSerial = true;
    c.leg = gm::DungeonLeg::Exit;
    Require(IsAck(ChangeCheck(c), mi::kAckApplied, kNone) && ChangeDeferredInRescue(c),
        "leg 5 in RESCUE: 2/0, stored, the move deferred to RESCUE -> GROUP");
    // the bot died in the run hold; the leg 5 Update arrives while it is dead
    DungeonLegState s;
    s.leg = std::uint8_t(gm::DungeonLeg::Hold);
    s.legSinceMs = 1000;
    Require(DungeonLegApply(s, c.leg, 4712, 5000) && s.leg == std::uint8_t(gm::DungeonLeg::Exit) && s.trigger == 4712 && !s.fired &&
        !s.homebound && s.legSinceMs == 5000, "leg 5 in RESCUE is kept: leg, exit trigger, clock");
    Require(RescueReturn(true, false, true, true) == RescueEnd::Stay && s.leg == std::uint8_t(gm::DungeonLeg::Exit),
        "still dead: RESCUE stays, leg 5 stays");
    // revived inside (a healer, a soulstone): back to GROUP, whose ApplyMove runs the stored leg
    Require(RescueReturn(true, true, true, true) == RescueEnd::ToGroup, "revived with the held group: RESCUE -> GROUP");
    Require(DungeonMoveOf(gm::DungeonLeg(s.leg)) == DungeonMove::Exit && !s.fired,
        "after revive the exit step runs (the exit trigger not yet fired)");
    std::uint32_t const due = gm::kExitHomebindSec * 1000u;
    Require(!ExitHomebindDue(gm::DungeonLeg(s.leg), true, true, s.homebound, s.legSinceMs, 5000 + due - 1) &&
        ExitHomebindDue(gm::DungeonLeg(s.leg), true, true, s.homebound, s.legSinceMs, 5000 + due),
        "the homebind fallback counts from the leg 5 Update, also when it came in RESCUE");

    // the limits: only a held DUNGEON group, only its serial, only a known leg, the arbiter first; GROUP moves at once
    ChangeFacts q = c;
    q.dungeonHeld = false;
    Require(IsAck(ChangeCheck(q), mi::kAckRefused, gm::kAckReasonNoOpenGroup) && !ChangeDeferredInRescue(q),
        "an Update in RESCUE for a Quest / Adhoc group: 3/20 as before");
    ChangeFacts n = c;
    n.sameSerial = false;
    Require(IsAck(ChangeCheck(n), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "another serial in RESCUE: 3/20");
    ChangeFacts u = c;
    u.leg = gm::DungeonLegOf(gm::GroupType::Dungeon, 9);
    Require(IsAck(ChangeCheck(u), mi::kAckRefused, gm::kAckReasonLegUnknown), "an Unknown leg in RESCUE: 3/30");
    ChangeFacts a = c;
    a.arbiter2 = false;
    Require(IsAck(ChangeCheck(a), mi::kAckRefused, gm::kAckReasonArbiterOff), "arbiter off in RESCUE: 3/22 first");
    ChangeFacts g = c;
    g.inGroup = true;
    g.inRescueHeld = false;
    Require(IsAck(ChangeCheck(g), mi::kAckApplied, kNone) && !ChangeDeferredInRescue(g), "the same leg Update in GROUP: 2/0, moves now");
    ChangeFacts o = c;
    o.inRescueHeld = false;
    Require(IsAck(ChangeCheck(o), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "a DUNGEON group neither in GROUP nor RESCUE: 3/20");

    // a denied own write: a gather Update rolls back (3/23), a DUNGEON leg Update keeps its leg (2/0)
    Require(ChangeRollsBack(false, false) && !ChangeRollsBack(false, true), "gather Update: rolled back only when the write is denied");
    Require(!ChangeRollsBack(true, false) && !ChangeRollsBack(true, true), "DUNGEON leg Update: the leg is kept on a denied write");
}

// twow-repo#751 part A (T34, review rb-7): a DUNGEON line prints trigger=<c>; Adhoc / Quest keep their key and goal quest.
void TestGoalLineKey()
{
    for (gm::GroupType type : {gm::GroupType::Adhoc, gm::GroupType::Quest})
    {
        std::uint8_t const t = std::uint8_t(type);
        Require(GoalKey(t, "quest") == std::string("quest") && GoalKey(t, "c") == std::string("c") && GoalValue(t, 500, 4711) == 500,
            "Adhoc / Quest lines: key and value as before T34");
    }
    std::uint8_t const d = std::uint8_t(gm::GroupType::Dungeon);
    Require(GoalKey(d, "quest") == std::string("trigger") && GoalKey(d, "c") == std::string("trigger") && GoalValue(d, 0, 4711) == 4711,
        "Dungeon lines: trigger=<c>");
}

// CLI-Projekt (06.12.2026): a positive test over ALL types. Adhoc and Quest with b9-12 = 0 move exactly as before T34: the leg
// decodes to Follow, the type is no DUNGEON type, so ApplyMove's leg dispatch (DungeonType && DungeonMoveOf != Follow; its text
// is pinned by the a3s3_supervisor_group contract, T34_DISPATCH) never takes them, and ChooseMove decides as before. The checks
// of Enter and Update and the line key are those of before T34. A DUNGEON group moves by its leg (design note v0.3 section 1).
void TestMoveAllTypes()
{
    for (gm::GroupType type : {gm::GroupType::Adhoc, gm::GroupType::Quest})
    {
        std::uint8_t const t = std::uint8_t(type);
        gm::DungeonLeg const leg = gm::DungeonLegOf(type, 0);
        bool const byLeg = DungeonType(t) && DungeonMoveOf(leg) != DungeonMove::Follow;   // the ApplyMove dispatch
        Require(leg == gm::DungeonLeg::Follow && DungeonMoveOf(leg) == DungeonMove::Follow && !byLeg && QuestGoalType(t) &&
            !gm::LegWritesNoMove(leg), "Adhoc / Quest, b9-12 = 0: no leg move, the quest goal reads stay on");
        // the move decision before T34 (ChooseMove, not touched by T34)
        for (std::uint8_t kind = 0; kind < 4; ++kind)
            Require(ChooseMove(false, kind, true) == MoveKind::LeaderTravel && ChooseMove(false, kind, false) == MoveKind::Follow,
                "Adhoc / Quest flag 0: the leader travels, the others follow");
        Require(ChooseMove(true, kGatherAtLeader, false) == MoveKind::PointGo && ChooseMove(true, kGatherMeet, true, true) ==
            MoveKind::PointWait && ChooseMove(true, kGatherMeet, true) == MoveKind::PointGo, "Adhoc / Quest gather points as before");
        // Enter: the leg field passes, checks (3)/(4) still apply
        EnterFacts f;
        f.arbiter2 = true;
        f.handlerOn = true;
        f.type = t;
        f.goalInLog = true;
        f.c = 500;
        f.leg = leg;
        Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone), "Adhoc / Quest Enter, b9-12 = 0: 2/0 as before");
        f.goalInLog = false;
        Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonGoalNotInLog), "Adhoc / Quest Enter: (3) as before");
        f.goalInLog = true;
        f.focusQuest = 9;
        Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonFocusConflict), "Adhoc / Quest Enter: (4) as before");
        // Update: GROUP same serial 2/0, RESCUE 3/20, a denied write rolls back - as before
        ChangeFacts c;
        c.arbiter2 = true;
        c.handlerOn = true;
        c.inGroup = true;
        c.sameSerial = true;
        c.leg = leg;
        Require(IsAck(ChangeCheck(c), mi::kAckApplied, kNone) && !ChangeDeferredInRescue(c), "Adhoc / Quest Update in GROUP: 2/0");
        c.inGroup = false;
        c.inRescueHeld = true;
        Require(IsAck(ChangeCheck(c), mi::kAckRefused, gm::kAckReasonNoOpenGroup), "Adhoc / Quest Update in RESCUE: 3/20 as before");
        Require(ChangeRollsBack(false, false), "Adhoc / Quest Update: a denied write rolls back (3/23) as before");
        Require(GoalKey(t, "quest") == std::string("quest") && GoalValue(t, 500, 4711) == 500, "Adhoc / Quest lines as before");
    }

    // DUNGEON: leg 0 follows like Adhoc (no leg move), legs 1-5 move by the leg, leg 4 and Unknown write no move
    struct LegCase
    {
        std::uint8_t raw;
        DungeonMove move;
        bool byLeg;
    };
    LegCase const legs[] = {
        {0, DungeonMove::Follow, false},
        {1, DungeonMove::Point, true},
        {2, DungeonMove::Entry, true},
        {3, DungeonMove::Entry, true},
        {4, DungeonMove::None, true},
        {5, DungeonMove::Exit, true},
    };
    std::uint8_t const d = std::uint8_t(gm::GroupType::Dungeon);
    for (LegCase const& k : legs)
    {
        gm::DungeonLeg const leg = gm::DungeonLegOf(gm::GroupType::Dungeon, k.raw);
        Require(DungeonMoveOf(leg) == k.move && (DungeonType(d) && DungeonMoveOf(leg) != DungeonMove::Follow) == k.byLeg &&
            gm::LegWritesNoMove(leg) == (k.raw == 4) && !QuestGoalType(d), "Dungeon legs 0..5 as specified");
    }
    for (std::uint8_t raw = 6; raw < 16; ++raw)
    {
        gm::DungeonLeg const leg = gm::DungeonLegOf(gm::GroupType::Dungeon, raw);
        Require(leg == gm::DungeonLeg::Unknown && DungeonMoveOf(leg) == DungeonMove::None && gm::LegWritesNoMove(leg),
            "Dungeon legs 6..15: Unknown, no move");
    }
}

// twow-repo#751 part A (T34, CLI-Projekt (1), 06.12.2026): UndoFollow runs only on a real leg change and only for a DUNGEON group;
// a same-serial, same-leg Update is a no-op (2/0, no move application, no write, clock and one-shots untouched). A caller model of
// SupervisorGroup.cpp's DUNGEON path from the pure functions, as the contract pins it: ChangeGroup (ChangeCheck, legChanged =
// DungeonLegApply, ChangeDeferredInRescue, LegUpdateMoves, then ApplyMove once), ApplyMove's leg dispatch (DungeonType &&
// DungeonMoveOf != Follow -> DungeonLegMove(true)), DungeonLegMove's one UndoFollow behind LegUndoesFollow.
struct LegModel
{
    DungeonLegState s;
    bool roleByHandler = false;
    int undo = 0;       // UndoFollow calls
    int applies = 0;    // DungeonLegMove(atApply = true): the leg's application with its write
    int follows = 0;    // leg 0: ApplyMove -> StartFollow
    // twow-repo#751 part A (T34, CLI-Projekt (c) 06.12.2026): the held type, the bot's own master low guid (0 = none), the held
    // group's leader; UndoFollow clears the master only by UndoClearsMaster.
    std::uint8_t type = std::uint8_t(gm::GroupType::Dungeon);
    std::uint32_t master = 0;
    std::uint32_t leader = 0;
    int masterClears = 0;

    void UndoFollowModel()
    {
        roleByHandler = false;
        ++undo;
        if (UndoClearsMaster(type, master, leader))
        {
            master = 0;
            ++masterClears;
        }
    }

    void LegMove(bool atApply)
    {
        if (atApply)
            ++applies;
        if (LegUndoesFollow(atApply, roleByHandler))
            UndoFollowModel();
    }

    void ApplyMoveModel()
    {
        if (DungeonType(std::uint8_t(gm::GroupType::Dungeon)) && DungeonMoveOf(gm::DungeonLeg(s.leg)) != DungeonMove::Follow)
        {
            LegMove(true);
            return;
        }
        ++follows;
        roleByHandler = true;
    }

    AckDecision Update(gm::DungeonLeg leg, std::uint32_t c, std::uint32_t now, bool inGroup = true)
    {
        ChangeFacts f;
        f.arbiter2 = true;
        f.handlerOn = true;
        f.inGroup = inGroup;
        f.sameSerial = true;
        f.leg = leg;
        f.dungeonHeld = true;
        f.inRescueHeld = !inGroup;
        AckDecision const checked = ChangeCheck(f);
        if (!AckApplied(checked))
            return checked;
        bool const legChanged = DungeonLegApply(s, leg, c, now);
        if (ChangeDeferredInRescue(f) || !LegUpdateMoves(f.dungeonHeld, legChanged))
            return checked;
        ApplyMoveModel();   // ChangeRollsBack(true, any) is false: the leg is kept, 2/0
        return checked;
    }
};

void TestDungeonSameLeg()
{
    LegModel m;
    m.ApplyMoveModel();   // the Enter on leg 0: the handler's follow
    Require(m.roleByHandler && m.follows == 1 && m.undo == 0, "leg 0 Enter: the handler follows the tank");
    AckDecision a = m.Update(gm::DungeonLeg::Meeting, 4711, 2000);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.undo == 1 && m.applies == 1 && !m.roleByHandler && m.s.leg == 1 &&
        m.s.legSinceMs == 2000, "leg 0 -> 1: one UndoFollow, one move application");
    m.s.fired = true;
    a = m.Update(gm::DungeonLeg::Meeting, 4711, 3000);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.undo == 1 && m.applies == 1 && m.s.legSinceMs == 2000 && m.s.fired,
        "the same Update twice: exactly one UndoFollow, no second move application or write, clock and one-shot untouched, 2/0");
    // even with a handler follow standing, only a leg change undoes it (not the roleByHandler_ guard alone)
    m.roleByHandler = true;
    a = m.Update(gm::DungeonLeg::Meeting, 4711, 3500);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.undo == 1 && m.applies == 1 && m.roleByHandler,
        "a same-leg Update changes no role");
    m.LegMove(false);
    Require(m.undo == 1 && m.roleByHandler && m.applies == 1, "the once-per-second leg step changes no role");
    a = m.Update(gm::DungeonLeg::Wave1, 4711, 4000);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.undo == 2 && m.applies == 2 && !m.roleByHandler && m.s.legSinceMs == 4000,
        "a real leg change (1 -> 2): one UndoFollow");
    // a role the handler did not set is left alone (no UndoFollow without roleByHandler_)
    a = m.Update(gm::DungeonLeg::Wave2, 4711, 5000);
    Require(m.undo == 2 && m.applies == 3, "a leg change without the handler's follow: no UndoFollow");
    // leg 5 resent by the manager: no second application, the homebind clock runs from the first
    a = m.Update(gm::DungeonLeg::Exit, 99, 6000);
    Require(m.applies == 4 && m.s.legSinceMs == 6000, "leg 5: applied once");
    a = m.Update(gm::DungeonLeg::Exit, 99, 7000);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.applies == 4 && m.s.legSinceMs == 6000 && m.undo == 2,
        "leg 5 again: no move, no clock restart");
    // in RESCUE a leg change is only stored; RESCUE -> GROUP applies it (its one UndoFollow there)
    m.roleByHandler = true;
    a = m.Update(gm::DungeonLeg::Hold, 0, 8000, false);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.applies == 4 && m.undo == 2 && m.s.leg == std::uint8_t(gm::DungeonLeg::Hold),
        "a leg change in RESCUE: stored, no move, no role change");
    m.ApplyMoveModel();
    Require(m.applies == 5 && m.undo == 3 && !m.roleByHandler, "RESCUE -> GROUP: the stored leg applied, one UndoFollow");
    // the rules themselves; a gather Update (T33) moves as before, LegUndoesFollow only at an application and only for the
    // handler's role
    Require(LegUpdateMoves(false, false) && LegUpdateMoves(false, true) && LegUpdateMoves(true, true) &&
        !LegUpdateMoves(true, false), "LegUpdateMoves: a DUNGEON Update moves only on a leg change");
    Require(LegUndoesFollow(true, true) && !LegUndoesFollow(false, true) && !LegUndoesFollow(true, false) &&
        !LegUndoesFollow(false, false), "LegUndoesFollow: at the application, the handler's follow only");
    // only DUNGEON reaches the leg path: Adhoc / Quest never take ApplyMove's leg dispatch (DungeonLegMove's two callers are both
    // behind DungeonType, contract)
    for (gm::GroupType type : {gm::GroupType::Adhoc, gm::GroupType::Quest})
        Require(!DungeonType(std::uint8_t(type)) && QuestGoalType(std::uint8_t(type)),
            "Adhoc / Quest: no leg path, no leg UndoFollow");
}

// twow-repo#751 part A (T34, CLI-Projekt (c) 06.12.2026): the master of a DUNGEON member, compared on the bot's own master guid
// (low guid, 0 = none) with its group's leader. (i) a master that is the leader is cleared at leg 0 -> 1; a master GROUP did not
// set is left alone; Adhoc / Quest clear it as before. (ii) a foreign master refuses a DUNGEON Enter with 3/31 while the gate is
// on. (iii) the run hold writes no follow (and no master).
void TestDungeonMaster()
{
    std::uint32_t const leader = 11;
    std::uint32_t const foreign = 77;
    // the rules
    Require(UndoClearsMaster(std::uint8_t(gm::GroupType::Dungeon), leader, leader) &&
        !UndoClearsMaster(std::uint8_t(gm::GroupType::Dungeon), foreign, leader) &&
        !UndoClearsMaster(std::uint8_t(gm::GroupType::Dungeon), 0, 0) && !UndoClearsMaster(std::uint8_t(gm::GroupType::Dungeon), 0, leader),
        "UndoClearsMaster: a DUNGEON group clears only the master that is its leader");
    for (gm::GroupType type : {gm::GroupType::Adhoc, gm::GroupType::Quest})
        Require(UndoClearsMaster(std::uint8_t(type), foreign, leader) && UndoClearsMaster(std::uint8_t(type), 0, 0) &&
            UndoClearsMaster(std::uint8_t(type), leader, leader), "UndoClearsMaster: Adhoc / Quest clear the master as before");
    Require(!ForeignMaster(0, leader, 0, false) && !ForeignMaster(leader, leader, 0, false) && ForeignMaster(foreign, leader, 0, false) &&
        ForeignMaster(foreign, 0, 0, false), "ForeignMaster: a set master that is not the core leader (no core group: any master)");
    Require(!ForeignMaster(foreign, leader, foreign, true) && ForeignMaster(foreign, leader, foreign, false) &&
        ForeignMaster(foreign, leader, 12, true), "ForeignMaster: on a move the held leader the handler followed is not foreign");
    Require(ForeignMaster(foreign, leader, 0, true), "ForeignMaster: no held group (held leader 0) with the handler role set is still foreign");

    // (i) leg 0: the handler's follow (MakeFollower set the master to the leader); leg 0 -> 1 undoes the follow and clears it
    LegModel m;
    m.leader = leader;
    m.ApplyMoveModel();
    m.master = leader;
    gm::DungeonLeg const meeting = gm::DungeonLeg::Meeting;
    AckDecision a = m.Update(meeting, 4711, 2000);
    Require(IsAck(a, mi::kAckApplied, kNone) && m.undo == 1 && m.master == 0 && m.masterClears == 1,
        "(i) leg 0 -> 1: master == leader is cleared with the follow");
    // a master GROUP did not set (the inviter, not the leader) stays at the leg change
    LegModel n;
    n.leader = leader;
    n.ApplyMoveModel();
    n.master = foreign;
    a = n.Update(meeting, 4711, 2000);
    Require(IsAck(a, mi::kAckApplied, kNone) && n.undo == 1 && n.master == foreign && n.masterClears == 0,
        "(i) leg 0 -> 1: a foreign master is left alone");
    // Adhoc / Quest: the leave's UndoFollow clears any master as before (byte-identical)
    LegModel q;
    q.type = std::uint8_t(gm::GroupType::Quest);
    q.leader = leader;
    q.roleByHandler = true;
    q.master = foreign;
    q.UndoFollowModel();
    Require(q.master == 0 && q.masterClears == 1, "Quest: UndoFollow clears the master as before");

    // (ii) EnterCheck: a foreign master refuses a DUNGEON Enter (3/31), after the gate, the leg, RESCUE and the idempotent 2/0,
    // before (1)
    EnterFacts f = DungeonEnter();
    f.foreignMaster = true;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonForeignMaster), "(ii) a foreign master: 3/31");
    f.roleNotByHandler = true;
    f.startZoneHold = true;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonForeignMaster), "(ii) 3/31 before (1) 3/21 and (2) 3/16");
    f.roleNotByHandler = false;
    f.startZoneHold = false;
    f.dungeonGate = false;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonDungeonOff), "(ii) only while the gate is on: 3/29 first");
    f.dungeonGate = true;
    f.arbiter2 = false;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonArbiterOff), "(ii) 3/22 first");
    f.arbiter2 = true;
    f.inRescue = true;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, std::uint8_t(Deny::RescueFirst)), "(ii) RESCUE 3/7 first");
    f.inRescue = false;
    f.inGroup = true;
    f.sameSerial = true;
    Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone) && EnterIdempotent(f), "(ii) the held group again: the idempotent 2/0");
    f.sameSerial = false;
    Require(IsAck(EnterCheck(f), mi::kAckRefused, gm::kAckReasonForeignMaster) && EnterIsMove(f), "(ii) a move with a foreign master: 3/31");
    f.inGroup = false;
    f.foreignMaster = false;
    Require(IsAck(EnterCheck(f), mi::kAckApplied, kNone), "(ii) no master or the leader: 2/0");
    // Adhoc / Quest never read the fact (byte-identical answers)
    EnterFacts g = DungeonEnter();
    g.type = std::uint8_t(gm::GroupType::Quest);
    g.goalInLog = true;
    g.c = 500;
    EnterFacts h = g;
    h.foreignMaster = true;
    Require(IsAck(EnterCheck(g), mi::kAckApplied, kNone) && IsAck(EnterCheck(h), mi::kAckApplied, kNone),
        "(ii) Quest: a set master changes nothing");
    Require(gm::AckReasonName(gm::kAckReasonForeignMaster) == std::string("foreign_master"), "ack reason name 31");
    GrpField rf = GrpField::Count;
    Require(!ReasonField(gm::kAckReasonForeignMaster, rf), "31 adds no grp field (the [ArbiterGrp] line unchanged)");

    // (iii) the run hold writes no follow: leg 0 -> 4 undoes the handler's follow once (master == leader cleared), then the
    // once-per-second step on the hold sets no follow and writes no master
    LegModel h4;
    h4.leader = leader;
    h4.ApplyMoveModel();
    h4.master = leader;
    a = h4.Update(gm::DungeonLeg::Hold, 0, 2000);
    Require(IsAck(a, mi::kAckApplied, kNone) && h4.follows == 1 && h4.undo == 1 && !h4.roleByHandler && h4.master == 0,
        "(iii) leg 0 -> 4: the follow and the leader master go once");
    h4.LegMove(false);
    h4.LegMove(false);
    Require(h4.follows == 1 && h4.undo == 1 && h4.masterClears == 1 && !h4.roleByHandler && h4.applies == 1,
        "(iii) the hold step: no follow, no role, no master write");
    Require(DungeonMoveOf(gm::DungeonLeg::Hold) == DungeonMove::None && gm::LegWritesNoMove(gm::DungeonLeg::Hold),
        "(iii) the hold maps to no move (no follow, no write)");
}

// twow-repo#751 part A (T34, CLI-Projekt (2), 06.12.2026): a DUNGEON group triggers no keep-together, no focus and no lead.
// Supervisor.h GroupGoalQuest / KeepHeldQuest are (mode GROUP && QuestGoal()) with QuestGoal() = QuestGoalType(groupType_) (all
// pinned by the a3s3_supervisor_group contract): 0 for a DUNGEON group whatever c holds. Their readers (SupervisorEnforce.cpp,
// pinned too) are off on 0: GroupGoalSnapshot -> the TravelMgr focus filter and BandHeldByGroup, KeepHold (!questId), KeepHeldQuest
// (the request's held quest), KeepLeashGo (the leader's leash: no wait). GroupTick returns after the leg step, before KeepTick
// and the lead checks (lead_begin needs a QuestGoal live class, no_lead the type Quest).
void TestDungeonNoGoalReaders()
{
    std::uint8_t const d = std::uint8_t(gm::GroupType::Dungeon);
    Bot b;
    b.mode = Mode::Group;
    b.groupType = d;
    b.groupQuest = 4711;   // even a c in the field (the handler stores 0 for DUNGEON) reaches no reader
    Require(b.GroupGoalQuest() == 0 && b.KeepHeldQuest(true) == 0 && b.KeepHeldQuest(false) == 0,
        "DUNGEON in GROUP: GroupGoalQuest 0, KeepHeldQuest 0");
    std::uint32_t const snap = b.GroupGoalQuest();
    bool const focusFilter = snap != 0;   // TravelMgr: info.GetGroupGoalQuest() && GetQuestId() != it
    bool const keepHold = snap != 0;      // KeepHold: if (!questId || ...) return false
    bool const leashWaits = snap != 0;    // KeepLeashGo: !GroupGoalQuest() -> return true (go, no leash)
    Require(!focusFilter && !keepHold && !leashWaits, "DUNGEON: no focus filter, no keep-together hold, no leader leash");
    bool const questGoal = QuestGoalType(d);
    LiveClass const live = questGoal ? LiveClass::QuestGoal : LiveClass::None;
    Require(DungeonType(d) && !questGoal && live != LiveClass::QuestGoal && d != std::uint8_t(gm::GroupType::Quest),
        "DUNGEON: GroupTick runs the leg step only (no lead_begin, no no_lead, no KeepTick)");
    for (gm::GroupType type : {gm::GroupType::Adhoc, gm::GroupType::Quest})
    {
        Bot q;
        q.mode = Mode::Group;
        q.groupType = std::uint8_t(type);
        q.groupQuest = 500;
        Require(q.GroupGoalQuest() == 500 && q.KeepHeldQuest(true) == 500 && q.KeepHeldQuest(false) == 0 &&
            !DungeonType(q.groupType), "Adhoc / Quest in GROUP: the goal quest reaches its readers as before T34");
        q.mode = Mode::Quest;
        Require(q.GroupGoalQuest() == 0 && q.KeepHeldQuest(true) == 0, "outside GROUP: 0 as before");
    }
}

// twow-repo#751 part A (T34, re-review r1 item 5): NoteEntryEnter counts a fired trigger only on an entry leg (2/3), never on
// the exit (leg 5), the hold or any other leg (the call sits behind CountsEntryEnter in DungeonTrigger, contract-pinned).
void TestEntryEnterGate()
{
    for (std::uint8_t raw = 0; raw < 16; ++raw)
    {
        gm::DungeonLeg const leg = gm::DungeonLegOf(gm::GroupType::Dungeon, raw);
        Require(CountsEntryEnter(leg) == (raw == 2 || raw == 3), "dungeon_entry_enter: legs 2/3 only");
    }
    Require(!CountsEntryEnter(gm::DungeonLeg::Exit) && !CountsEntryEnter(gm::DungeonLeg::Hold) &&
        !CountsEntryEnter(gm::DungeonLeg::Meeting) && !CountsEntryEnter(gm::DungeonLeg::Follow) &&
        !CountsEntryEnter(gm::DungeonLeg::Unknown), "the exit trigger and every other leg never count an entry");
    for (gm::GroupType type : {gm::GroupType::Adhoc, gm::GroupType::Quest})
        Require(!CountsEntryEnter(gm::DungeonLegOf(type, 2)), "a leg on another type is Unknown: no entry count");
}

void TestEarlyReturn()
{
    // QUEST without a directive, a retry or a lock: GroupTick returns at once and changes nothing
    Bot b;
    b.alive = false;
    b.Tick(1000);
    Require(b.mode == Mode::Quest && b.N(GrpField::RescueIn) == 0 && b.asks == 0, "no group: nothing");
    // a foreign RESCUE never set by the handler is not ended
    b.mode = Mode::Rescue;
    b.alive = true;
    b.Tick(2000);
    Require(b.mode == Mode::Rescue, "a foreign RESCUE stays");
}

// twow-repo#561 (AiPlayerbot.Supervisor.KeepPlayerMaster): the undo plan of the handler's follow.
void TestKeepPlayerMaster()
{
    // key 0: as before, whatever the master is (the caller reads no master at key 0)
    for (bool real : {false, true})
    {
        UndoFollowPlan const p = PlanUndoFollow(false, real);
        Require(p.clearMaster && p.leaveReset && !p.kept, "key 0: master cleared, leave reset, no line");
    }
    // key 1, no real player master (the own leader, another bot or none): as before
    UndoFollowPlan const bot = PlanUndoFollow(true, false);
    Require(bot.clearMaster && bot.leaveReset && !bot.kept, "key 1, bot master: master cleared, leave reset");
    // key 1, a real player's master (invite accepted while the group was still held): master and join strategies stay
    UndoFollowPlan const real = PlanUndoFollow(true, true);
    Require(!real.clearMaster, "key 1, real player master: master stays");
    Require(!real.leaveReset, "key 1, real player master: no leave reset (the join strategies stay)");
    Require(real.kept, "key 1, real player master: one keep line");
    // negative probe: the plan never keeps the master without the key
    Require(PlanUndoFollow(false, true).clearMaster, "a real player master alone does not keep it (key required)");
}

// twow-repo#561 yield (AiPlayerbot.Supervisor.YieldPlayerMaster): the yield edge (SupervisorPolicy.h YieldEdgeOf).
void TestYieldEdge()
{
    // key 0: never a start, whatever the master and the leader are (the caller reads neither at key 0)
    for (bool master : {false, true})
        for (bool leader : {false, true})
            Require(YieldEdgeOf(false, false, master, leader) == YieldEdge::None, "key 0: no yield starts");
    // key 0 with a held yield (the key went off): the yield ends once
    Require(YieldEdgeOf(false, true, false, false) == YieldEdge::End, "key 0: a held yield ends");
    // key 1: a real player master or a real player leader starts it, each alone
    Require(YieldEdgeOf(true, false, true, false) == YieldEdge::Begin, "key 1, real player master: yield starts");
    Require(YieldEdgeOf(true, false, false, true) == YieldEdge::Begin, "key 1, real player leader: yield starts");
    Require(YieldEdgeOf(true, false, true, true) == YieldEdge::Begin, "key 1, both: yield starts");
    // key 1, neither (a bot master, a bot leader or none): no yield
    Require(YieldEdgeOf(true, false, false, false) == YieldEdge::None, "key 1, bot master and leader: no yield");
    // one edge per transition: a held yield with its reason still there writes nothing; it ends when both go
    Require(YieldEdgeOf(true, true, true, false) == YieldEdge::None, "key 1, held with a real master: no second start");
    Require(YieldEdgeOf(true, true, false, true) == YieldEdge::None, "key 1, held with a real leader: no second start");
    Require(YieldEdgeOf(true, true, false, false) == YieldEdge::End, "key 1, master and leader gone: the yield ends");
}
}

int main()
{
    TestClassifyVerb();
    TestNewestDirective();
    TestGatherKind3();
    TestEnterOrder();
    TestDungeonEnter();
    TestDungeonUpdate();
    TestDungeonLeg();
    TestDungeonRescueLeg();
    TestGoalLineKey();
    TestMoveAllTypes();
    TestDungeonSameLeg();
    TestDungeonMaster();
    TestDungeonNoGoalReaders();
    TestEntryEnterGate();
    TestChangeExit();
    TestAckFields();
    TestOrphanClock();
    TestGoalEnd();
    TestLiveClass();
    TestChooseMove();
    TestFollowStep();
    TestCloseRing();
    TestSelfExitAndLeft();
    TestGrpBalanced();
    TestEnterFollowerAndLeader();
    TestFollowerStates();
    TestUndoPaths();
    TestRefusals();
    TestChangeInGroup();
    TestRescue();
    TestGoalEndAndLeft();
    TestAdoptAndClose();
    TestAckDrop();
    TestReleaseAndHandler();
    TestEarlyReturn();
    TestYieldEdge();
    TestKeepPlayerMaster();
    std::cout << "supervisor_group_policy_tests: OK\n";
    return 0;
}
