#pragma once

#include "GroupDirectivePolicy.h"
#include "ManagerInboxPolicy.h"
#include "SupervisorPolicy.h"

#include <cstddef>
#include <cstdint>

// A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): the pure rules of the bot
// side of the group manager (design A3-S3-T02-ENTWURF.md v0.4.3 section 7, build spec A3-S3-T02GROUP-BAUSPEC.md 2.2 with the
// recheck of 11.11.). The check order and the ack per verb, the R4 choice of the newest directive, the orphan clock, the goal end,
// the R-c class of the live target, the move kind, the follower step, the close ring, the self-exit lock and the left retry. No
// game type, no config, no lock, no log: SupervisorGroup.cpp feeds the facts in and does the writes. Included only by
// SupervisorGroup.cpp and t/supervisor_group_policy_tests.cpp, never by Supervisor.h (whose members stay plain fields; the
// functions below that keep state take those fields by reference, the structs are the test's view of the same fields).
// One source for states and reasons: kAckApplied / kAckRefused (ManagerInboxPolicy.h), the kAckReason constants
// (GroupDirectivePolicy.h) and std::uint8_t(Deny) for 1-7; no number literal stands for an ack state or reason here.
namespace ai::supervisor
{
// ---- clocks ----------------------------------------------------------------------------------------------------------------
constexpr std::uint32_t kGroupCheckMs = 1000;    // goal end, goal_close, follower check, adoption: at most once per second
constexpr std::uint32_t kOrphanAskMs = 10000;    // the one view question of the handler: at most once per 10 s

// now has reached at on the 32-bit ms clock (unsigned difference, wraps).
inline bool ClockReached(std::uint32_t nowMs, std::uint32_t atMs)
{
    return std::uint32_t(nowMs - atMs) < 0x80000000u;
}

// A period gate on one plain field: true when due (nextMs 0 = due at once), then the next is periodMs later (never 0).
inline bool PeriodDue(std::uint32_t& nextMs, std::uint32_t nowMs, std::uint32_t periodMs)
{
    if (nextMs != 0 && !ClockReached(nowMs, nextMs))
        return false;
    nextMs = nowMs + periodMs;
    if (nextMs == 0)
        nextMs = 1;
    return true;
}

// ---- verbs (design 7.4 HandleMail, 7.5) ---------------------------------------------------------------------------------------
// The handler names the verbs by class only: Enter, Change (the T33 verb 2), Exit; None and 4-15 are Bad (the manager never
// sends them, UnpackDirective reads b0-3 unchecked).
enum class VerbClass : std::uint8_t
{
    Bad,
    Enter,
    Change,
    Exit,
};

inline VerbClass ClassifyVerb(group_mgr::Verb v)
{
    std::uint8_t const raw = std::uint8_t(v);
    if (raw == std::uint8_t(group_mgr::Verb::Enter))
        return VerbClass::Enter;
    if (raw == std::uint8_t(group_mgr::Verb::Exit))
        return VerbClass::Exit;
    if (raw > std::uint8_t(group_mgr::Verb::Enter) && raw < std::uint8_t(group_mgr::Verb::Exit))
        return VerbClass::Change;
    return VerbClass::Bad;
}

// R4: only the newest GroupDirective of one drain counts. Returns its index (n = none); superseded = the older directives (no
// ack for them).
inline std::size_t NewestDirective(Event const* mail, std::size_t n, std::size_t& superseded)
{
    std::size_t newest = n;
    std::size_t directives = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        if (mail[i].kind != EventKind::GroupDirective)
            continue;
        newest = i;
        ++directives;
    }
    superseded = directives ? directives - 1 : 0;
    return newest;
}

// ---- acks (design 7.5) ------------------------------------------------------------------------------------------------------
struct AckDecision
{
    std::uint8_t state;
    std::uint8_t reason;
};

inline AckDecision AckOk()
{
    return AckDecision{manager_inbox::kAckApplied, std::uint8_t(Deny::None)};
}

inline AckDecision AckNo(std::uint8_t reason)
{
    return AckDecision{manager_inbox::kAckRefused, reason};
}

inline AckDecision AckNo(Deny reason)
{
    return AckNo(std::uint8_t(reason));
}

inline bool AckApplied(AckDecision a)
{
    return a.state == manager_inbox::kAckApplied;
}

// A verb 0 or 4-15: 3/2 NotAMode, no state change, no write.
inline AckDecision BadVerbAck()
{
    return AckNo(Deny::NotAMode);
}

// twow-repo#751 part A (T34, design note v0.3 section 3; OB-10 (4) + CLI-Projekt 3, 06.12.2026): c is a quest id only for the
// types Adhoc and Quest; for Dungeon it is an areatrigger id. Every quest-id reader of c / groupQuest_ is gated by this.
inline bool QuestGoalType(std::uint8_t type)
{
    return type == std::uint8_t(group_mgr::GroupType::Adhoc) || type == std::uint8_t(group_mgr::GroupType::Quest);
}

inline bool DungeonType(std::uint8_t type)
{
    return type == std::uint8_t(group_mgr::GroupType::Dungeon);
}

// twow-repo#751 part A (T34, design note v0.3 section 3, review rb-7): the key and value of c in the handler's lines. A DUNGEON
// group prints trigger=<its areatrigger id>; Adhoc / Quest print their old key with the goal quest (lines byte-identical).
inline char const* GoalKey(std::uint8_t type, char const* questKey)
{
    return DungeonType(type) ? "trigger" : questKey;
}

inline std::uint32_t GoalValue(std::uint8_t type, std::uint32_t quest, std::uint32_t trigger)
{
    return DungeonType(type) ? trigger : quest;
}

// twow-repo#751 part A (T34, CLI-Projekt condition 2, 06.12.2026): the Dungeon gate as the bot sees it - Types bit 4 (sanitized)
// and part B's start hook registered. The arbiter / handler checks stay EnterCheck's own (3/22 first).
inline bool DungeonGateLive(std::uint32_t types, bool startHookRegistered)
{
    return group_mgr::TypeOn(types, group_mgr::GroupType::Dungeon) && startHookRegistered;
}

// The facts of an Enter, read by the caller on the bot thread. inGroup = mode GROUP (with its held group); sameSerial = the held
// group has the directive's serial; roleNotByHandler = the bot's own quest group role is not 0 and the handler did not set it;
// startZoneHold = the start zone holds at the event's anchor (R8); goalInLog/goalDone/goalTurnedIn = c in the quest log, its
// objectives complete, already turned in; focusQuest = the player focus quest (0 = none); c = the directive's quest id.
// twow-repo#751 part A (T34): dungeonGate = DungeonGateLive; leg = DungeonLegOf(type, b9-12) (total decoding); foreignMaster =
// ForeignMaster of the bot's own master guid (CLI-Projekt (c), read by the caller for a DUNGEON Enter only).
struct EnterFacts
{
    bool arbiter2 = false;
    bool handlerOn = false;
    std::uint8_t type = 0;
    bool inGroup = false;
    bool sameSerial = false;
    bool inRescue = false;
    bool roleNotByHandler = false;
    bool startZoneHold = false;
    bool goalInLog = false;
    bool goalDone = false;
    bool goalTurnedIn = false;
    std::uint32_t focusQuest = 0;
    std::uint32_t c = 0;
    bool dungeonGate = false;
    group_mgr::DungeonLeg leg = group_mgr::DungeonLeg::Follow;
    bool foreignMaster = false;
};

// twow-repo#751 part A (T34, CLI-Projekt (c) 06.12.2026): the master rules of a DUNGEON group, on the bot's own master guid (its low
// guid, 0 = no master; never a Player read on another map). ForeignMaster: a master is set and it is neither the core group's
// leader (coreLeaderLow) nor, on a move, the held group's leader whose follow the handler set (heldLeaderLow with roleByHandler:
// the move's UndoFollow clears that one first). UndoClearsMaster: Adhoc / Quest clear the master as before; a DUNGEON group only
// when the master is the leader of its own group (leaderLow), so a master GROUP did not set is left alone.
inline bool ForeignMaster(std::uint32_t masterLow, std::uint32_t coreLeaderLow, std::uint32_t heldLeaderLow, bool roleByHandler)
{
    return masterLow != 0 && masterLow != coreLeaderLow && !(roleByHandler && masterLow == heldLeaderLow);
}

inline bool UndoClearsMaster(std::uint8_t type, std::uint32_t masterLow, std::uint32_t leaderLow)
{
    return !DungeonType(type) || (masterLow != 0 && masterLow == leaderLow);
}

// The checks of an Enter in this order: 3/22 arbiter_off (Arbiter != 2 or the handler switch off), 3/2 (a type other than
// Adhoc, Quest and Dungeon), 3/29 dungeon_off (Dungeon with its gate off), 3/30 leg_unknown (fail closed: a leg 6..15 or a leg on a
// non-Dungeon type), 3/7 (RESCUE), the idempotent 2/0 (GROUP, same serial), then (1) 3/21 legacy_group_role, (2) 3/16
// start_zone_hold, (3) 3/24 goal_not_in_log (fail closed: c 0, not in the log, complete or turned in), (4) 3/25 focus_conflict.
// A Dungeon Enter skips (3) and (4): its c is an areatrigger id (twow-repo#751 part A, CLI-Projekt 06.12.2026). twow-repo#751 part A
// (T34, CLI-Projekt (c)): a Dungeon Enter with a foreign master is 3/31 foreign_master, after the idempotent 2/0 and before (1),
// so only while the gate is on (3/29 comes first); Adhoc / Quest never read the fact.
// 2/0 otherwise: outside GROUP the caller then asks Decide (AckFromDecide), in GROUP with another serial it moves.
inline AckDecision EnterCheck(EnterFacts const& f)
{
    if (!f.arbiter2 || !f.handlerOn)
        return AckNo(group_mgr::kAckReasonArbiterOff);
    bool const dungeon = DungeonType(f.type);
    if (!QuestGoalType(f.type) && !dungeon)
        return AckNo(Deny::NotAMode);
    if (dungeon && !f.dungeonGate)
        return AckNo(group_mgr::kAckReasonDungeonOff);
    if (f.leg == group_mgr::DungeonLeg::Unknown)
        return AckNo(group_mgr::kAckReasonLegUnknown);
    if (f.inRescue)
        return AckNo(Deny::RescueFirst);
    if (f.inGroup && f.sameSerial)
        return AckOk();
    if (dungeon && f.foreignMaster)
        return AckNo(group_mgr::kAckReasonForeignMaster);
    if (f.roleNotByHandler)
        return AckNo(group_mgr::kAckReasonLegacyGroupRole);
    if (f.startZoneHold)
        return AckNo(group_mgr::kAckReasonStartZoneHold);
    if (dungeon)
        return AckOk();
    if (f.c == 0 || !f.goalInLog || f.goalDone || f.goalTurnedIn)
        return AckNo(group_mgr::kAckReasonGoalNotInLog);
    if (f.focusQuest != 0 && f.focusQuest != f.c)
        return AckNo(group_mgr::kAckReasonFocusConflict);
    return AckOk();
}

// GROUP with the same serial: nothing to do, 2/0.
inline bool EnterIdempotent(EnterFacts const& f)
{
    return f.inGroup && f.sameSerial && AckApplied(EnterCheck(f));
}

// GROUP with another serial: the move (checks (1)-(4) without Decide; refused = leave the old group first).
inline bool EnterIsMove(EnterFacts const& f)
{
    return f.inGroup && !f.sameSerial;
}

// Decide(cur, Group, GroupMgr) as an ack: allowed 2/0, else 3/<Deny> (PassiveHold 4, Phase 6, RescueFirst 7, ...).
inline AckDecision AckFromDecide(TransitionResult const& r)
{
    return r.allowed ? AckOk() : AckNo(r.reason);
}

// The facts of a Change (T33): pointOtherMap / pointStartZoneHold only for a gather point (gatherFlag 1, kind b or c), else false.
// twow-repo#751 part A (T34): leg = DungeonLegOf(type, b9-12) of the Update (a Dungeon group's point facts stay false: its anchor
// is the leg's, never a gather point); dungeonHeld = the held group is a DUNGEON group; inRescueHeld = RESCUE with a held group.
struct ChangeFacts
{
    bool arbiter2 = false;
    bool handlerOn = false;
    bool inGroup = false;
    bool sameSerial = false;
    bool pointOtherMap = false;
    bool pointStartZoneHold = false;
    group_mgr::DungeonLeg leg = group_mgr::DungeonLeg::Follow;
    bool dungeonHeld = false;
    bool inRescueHeld = false;
};

// twow-repo#751 part A (T34, review rb-1, CLI-GRP 06.12.2026): a held DUNGEON group takes its same-serial leg Update in RESCUE too
// (a leg 5 that meets a dead member is kept, never lost): only stored there; the move follows at RESCUE -> GROUP (ApplyMove).
inline bool ChangeDeferredInRescue(ChangeFacts const& f)
{
    return f.dungeonHeld && f.inRescueHeld && !f.inGroup;
}

// 3/22 arbiter_off, 3/20 no_open_group (not in GROUP, or another serial; RESCUE only for a held DUNGEON group, see above), 3/30
// leg_unknown (twow-repo#751 part A: fail closed, no movement), 3/19 gather_other_map, 3/16 start_zone_hold, else 2/0. A
// same-serial Update changes only what the caller applies (DungeonLegApply for a Dungeon group); a new serial is never an Update
// (3/20, the manager sends an Enter).
inline AckDecision ChangeCheck(ChangeFacts const& f)
{
    if (!f.arbiter2 || !f.handlerOn)
        return AckNo(group_mgr::kAckReasonArbiterOff);
    if (!(f.inGroup || ChangeDeferredInRescue(f)) || !f.sameSerial)
        return AckNo(group_mgr::kAckReasonNoOpenGroup);
    if (f.leg == group_mgr::DungeonLeg::Unknown)
        return AckNo(group_mgr::kAckReasonLegUnknown);
    if (f.pointOtherMap)
        return AckNo(group_mgr::kAckReasonGatherOtherMap);
    if (f.pointStartZoneHold)
        return AckNo(group_mgr::kAckReasonStartZoneHold);
    return AckOk();
}

// The own write of an applied Update was denied (wrote false): a gather Update rolls back and answers 3/23 lane_busy. A DUNGEON
// leg Update keeps its new leg, c and anchor and stays 2/0 (twow-repo#751 part A, review rb-1): the once-per-second leg step
// writes again, and a rolled back leg would never be sent again by the manager.
inline bool ChangeRollsBack(bool dungeonHeld, bool wrote)
{
    return !wrote && !dungeonHeld;
}

// twow-repo#751 part A (T34, CLI-Projekt (1), 06.12.2026): a same-serial Update of a held DUNGEON group moves only on a real leg
// change (legChanged = DungeonLegApply's result). The same leg again is a no-op: 2/0, no move, no write, no role change. A gather
// Update (T33) moves as before.
inline bool LegUpdateMoves(bool dungeonHeld, bool legChanged)
{
    return !dungeonHeld || legChanged;
}

// An Exit is always 2/0. ExitApplied: GROUP with the same serial (leave, Decide(Group, Quest, GroupMgr)); ExitInRescue: RESCUE
// with a held group of the same serial (the RESCUE branch of the leave, no Decide while dead); ExitStale: anything else.
enum class ExitClass : std::uint8_t
{
    ExitApplied,
    ExitInRescue,
    ExitStale,
};

struct ExitDecision
{
    AckDecision ack;
    ExitClass kind;
};

inline ExitDecision ExitCheck(bool inGroup, bool inRescueHeld, bool sameSerial)
{
    if (inGroup && sameSerial)
        return ExitDecision{AckOk(), ExitClass::ExitApplied};
    if (inRescueHeld && sameSerial)
        return ExitDecision{AckOk(), ExitClass::ExitInRescue};
    return ExitDecision{AckOk(), ExitClass::ExitStale};
}

// ---- counters (design 7.11): which GrpField a directive, its ack and its reason count ------------------------------------------
inline GrpField DirField(VerbClass v)
{
    switch (v)
    {
        case VerbClass::Enter: return GrpField::DirEnter;
        case VerbClass::Change: return GrpField::DirUpdate;
        case VerbClass::Exit: return GrpField::DirExit;
        case VerbClass::Bad: break;
    }
    return GrpField::DirBad;
}

// The decided ack (also when its post fails): enter_ok/enter_ref, update_ok/update_ref, exit_ok/exit_stale, bad_ref.
inline GrpField AckOutcomeField(VerbClass v, AckDecision a, ExitClass exitKind)
{
    switch (v)
    {
        case VerbClass::Enter: return AckApplied(a) ? GrpField::EnterOk : GrpField::EnterRef;
        case VerbClass::Change: return AckApplied(a) ? GrpField::UpdateOk : GrpField::UpdateRef;
        case VerbClass::Exit: return exitKind == ExitClass::ExitStale ? GrpField::ExitStale : GrpField::ExitOk;
        case VerbClass::Bad: break;
    }
    return GrpField::BadRef;
}

// A failed ack post: ack_drop_exit for the ack of an Exit, ack_drop_enter for every other (Enter, Change, a bad verb).
inline GrpField AckDropField(VerbClass v)
{
    return v == VerbClass::Exit ? GrpField::AckDropExit : GrpField::AckDropEnter;
}

// The reason field of a refusal: r_deny for 1-7, r16, r19-r25; false for 0 and every other value.
inline bool ReasonField(std::uint8_t reason, GrpField& out)
{
    if (reason >= std::uint8_t(Deny::SameMode) && reason <= std::uint8_t(Deny::RescueFirst))
    {
        out = GrpField::RDeny;
        return true;
    }
    switch (reason)
    {
        case group_mgr::kAckReasonStartZoneHold: out = GrpField::R16; return true;
        case group_mgr::kAckReasonGatherOtherMap: out = GrpField::R19; return true;
        case group_mgr::kAckReasonNoOpenGroup: out = GrpField::R20; return true;
        case group_mgr::kAckReasonLegacyGroupRole: out = GrpField::R21; return true;
        case group_mgr::kAckReasonArbiterOff: out = GrpField::R22; return true;
        case group_mgr::kAckReasonLaneBusy: out = GrpField::R23; return true;
        case group_mgr::kAckReasonGoalNotInLog: out = GrpField::R24; return true;
        case group_mgr::kAckReasonFocusConflict: out = GrpField::R25; return true;
        default: break;
    }
    return false;
}

// The run equation of design 7.11 (R9 veto): L = enter_ok + enter_ref + update_ok + update_ref + exit_ok + exit_stale + bad_ref,
// R = dir_enter + dir_update + dir_exit + dir_bad - superseded; over a run 0 <= R - L <= R of the last printed minute.
inline std::int64_t GrpRight(ArbiterGrpMinute const& g)
{
    auto const v = [&g](GrpField f) { return std::int64_t(g.v[std::size_t(f)]); };
    return v(GrpField::DirEnter) + v(GrpField::DirUpdate) + v(GrpField::DirExit) + v(GrpField::DirBad) - v(GrpField::Superseded);
}

inline std::int64_t GrpLeft(ArbiterGrpMinute const& g)
{
    auto const v = [&g](GrpField f) { return std::int64_t(g.v[std::size_t(f)]); };
    return v(GrpField::EnterOk) + v(GrpField::EnterRef) + v(GrpField::UpdateOk) + v(GrpField::UpdateRef) + v(GrpField::ExitOk) +
        v(GrpField::ExitStale) + v(GrpField::BadRef);
}

inline bool GrpBalanced(ArbiterGrpMinute const& sum, ArbiterGrpMinute const& last)
{
    std::int64_t const open = GrpRight(sum) - GrpLeft(sum);
    return open >= 0 && open <= GrpRight(last);
}

// ---- the arbiter / handler switch (design 7.4 step 3) ---------------------------------------------------------------------------
// A held group (GROUP, or RESCUE with a remembered group) is left silently when Arbiter != 2 (ArbiterOff, the one tick of a
// switch away from 2) or when GroupHandlerOn is false (HandlerOff, counted handler_off; unreachable under Q4 (a)). No left (Q5).
enum class HandlerLeave : std::uint8_t
{
    None,
    ArbiterOff,
    HandlerOff,
};

inline HandlerLeave HandlerLeaveCause(bool arbiter2, bool handlerOn, bool groupHeld)
{
    if (!groupHeld)
        return HandlerLeave::None;
    if (!arbiter2)
        return HandlerLeave::ArbiterOff;
    return handlerOn ? HandlerLeave::None : HandlerLeave::HandlerOff;
}

// ---- RESCUE (design 7.4 step 7, 7.5) ------------------------------------------------------------------------------------------
// Alive again in RESCUE that this handler entered (rescueByGroup): with a held group the fresh view answer decides (ToGroup
// counts rescue_group; ToQuestLeave leaves the group, rescue_back); without a held group back to Quest (rescue_back, ev=mode
// cause rescue_end). Stay: not this handler's RESCUE, or still dead.
enum class RescueEnd : std::uint8_t
{
    Stay,
    ToGroup,
    ToQuestLeave,
    ToQuestNoGroup,
};

inline RescueEnd RescueReturn(bool rescueByGroup, bool alive, bool groupHeld, bool managed)
{
    if (!rescueByGroup || !alive)
        return RescueEnd::Stay;
    if (!groupHeld)
        return RescueEnd::ToQuestNoGroup;
    return managed ? RescueEnd::ToGroup : RescueEnd::ToQuestLeave;
}

// ---- orphan clock (design 7.9) ----------------------------------------------------------------------------------------------
// falseSinceMs: since when the view answers false (0 = it did not); nextAskMs: the next view question (0 = at once). Reset on
// every RESCUE entry and exit and on Enter, so the first question after a revival is fresh.
struct OrphanClock
{
    std::uint32_t falseSinceMs = 0;
    std::uint32_t nextAskMs = 0;
};

// The 10 s question gate (the caller asks the view only when this is true).
inline bool OrphanAskTake(std::uint32_t& nextAskMs, std::uint32_t nowMs)
{
    return PeriodDue(nextAskMs, nowMs, kOrphanAskMs);
}

inline bool OrphanAskTake(OrphanClock& clock, std::uint32_t nowMs)
{
    return OrphanAskTake(clock.nextAskMs, nowMs);
}

// One answer of the view: true once it was false for kOrphanGraceMs (GroupManagerPolicy.h) in a row.
inline bool OrphanStep(std::uint32_t& falseSinceMs, std::uint32_t nowMs, bool managed)
{
    if (managed)
    {
        falseSinceMs = 0;
        return false;
    }
    if (falseSinceMs == 0)
    {
        falseSinceMs = nowMs ? nowMs : 1;
        return false;
    }
    return std::uint32_t(nowMs - falseSinceMs) >= group_mgr::kOrphanGraceMs;
}

inline bool OrphanStep(OrphanClock& clock, std::uint32_t nowMs, bool managed)
{
    return OrphanStep(clock.falseSinceMs, nowMs, managed);
}

inline void OrphanReset(std::uint32_t& falseSinceMs, std::uint32_t& nextAskMs)
{
    falseSinceMs = 0;
    nextAskMs = 0;
}

inline void OrphanReset(OrphanClock& clock)
{
    OrphanReset(clock.falseSinceMs, clock.nextAskMs);
}

// twow-repo#561 (AiPlayerbot.Supervisor.KeepPlayerMaster, default 0; bug fix, default 1 after acceptance + OB-10): UndoFollow
// undoes the handler's own follow. A follower that lost its managed core group can accept a real player's invite (G8 declines
// only bot inviters) before the Exit or orphan step runs; that accept makes the player its master. With the key on, such a
// master and the strategies of that join stay (no SetMaster(nullptr), no LeaveReset); the role and the handler state still go.
// realPlayerMaster is read only with the key on (key 0: no read, byte-identical).
struct UndoFollowPlan
{
    bool clearMaster = true;
    bool leaveReset = true;
    bool kept = false;   // one [Supervisor] ev=keep_player_master line
};

inline UndoFollowPlan PlanUndoFollow(bool keyOn, bool realPlayerMaster)
{
    UndoFollowPlan p;
    if (keyOn && realPlayerMaster)
    {
        p.clearMaster = false;
        p.leaveReset = false;
        p.kept = true;
    }
    return p;
}

// RESCUE -> GROUP after the fresh view question of the revival: the false run starts over, and that question counts as the ask
// of its window (the next one is due kOrphanAskMs later, not in the next pass).
inline void OrphanResetAsked(std::uint32_t& falseSinceMs, std::uint32_t& nextAskMs, std::uint32_t nowMs)
{
    OrphanReset(falseSinceMs, nextAskMs);
    PeriodDue(nextAskMs, nowMs, kOrphanAskMs);
}

// ---- goal end (design 7.9) --------------------------------------------------------------------------------------------------
enum class GoalEnd : std::uint8_t
{
    None,
    Done,
    Lost,
};

inline GoalEnd ClassifyGoal(bool turnedIn, bool inLog)
{
    if (turnedIn)
        return GoalEnd::Done;
    return inLog ? GoalEnd::None : GoalEnd::Lost;
}

// The left reason of a goal end: 26 goal_done, 27 goal_lost (the only reasons of a left, Q5 (a)).
inline std::uint8_t GoalEndReason(GoalEnd end)
{
    return end == GoalEnd::Done ? group_mgr::kAckReasonGoalDone : group_mgr::kAckReasonGoalLost;
}

// ---- R-c: the live target against the group goal c (design 7.7) ----------------------------------------------------------------
// None: no target or not open; Prepare: a search started before (status PREPARE); QuestOther / QuestGoal: an open quest
// destination of another quest / of c; NonQuest: any other open target (grind, gather, vendor, ...; allowed, sampled nonquest).
enum class LiveClass : std::uint8_t
{
    None,
    Prepare,
    QuestOther,
    QuestGoal,
    NonQuest,
};

inline LiveClass ClassifyLive(bool hasTarget, bool prepare, bool open, bool questDest, std::uint32_t questId, std::uint32_t c)
{
    if (!hasTarget)
        return LiveClass::None;
    if (prepare)
        return LiveClass::Prepare;
    if (!open)
        return LiveClass::None;
    if (!questDest)
        return LiveClass::NonQuest;
    return questId == c ? LiveClass::QuestGoal : LiveClass::QuestOther;
}

// What R-c closes. At an entry (Enter, accepted move, RESCUE -> GROUP): an open quest target != c expires (cause group_goal,
// goal_close) and a PREPARE is cancelled (status none, cause group_prepare, prep_cancel). The once-per-second check in GROUP
// closes only the quest target != c (goal_close).
enum class RcClose : std::uint8_t
{
    None,
    Expire,
    Cancel,
};

inline RcClose RcCheck(LiveClass live, bool atEntry)
{
    if (live == LiveClass::QuestOther)
        return RcClose::Expire;
    if (live == LiveClass::Prepare && atEntry)
        return RcClose::Cancel;
    return RcClose::None;
}

// The adoption of an open target of c as Group (design 7.7): the first check after an entry (adoptDue) counts
// goal_adopt_enter, a later one cross_keep; adoptDue is cleared by the first check in any case. Nothing when the target is not
// an open quest destination of c or Group already holds it.
enum class AdoptKind : std::uint8_t
{
    None,
    Enter,
    Cross,
};

inline AdoptKind AdoptCheck(bool& adoptDue, LiveClass live, bool groupOwns)
{
    bool const due = adoptDue;
    adoptDue = false;
    if (live != LiveClass::QuestGoal || groupOwns)
        return AdoptKind::None;
    return due ? AdoptKind::Enter : AdoptKind::Cross;
}

// ---- move kind (design 7.6, Q8 (a)) -----------------------------------------------------------------------------------------
// b13-14 gatherKind: 0 kind a (follow), 1 kind b (point at the leader's place), 2 kind c (meeting point); 3 is not defined and
// moves as kind a with no ack 3 (an ack 3 would end the group by ack_refused), counted gather_kind3 (T33 design v1.3 Nachtrag 2,
// CLI-GRP 11.11.: the manager never packs kind 3). b15 gatherFlag 0: the leader travels by the quest book to c, the others follow
// the leader (T30, until T33-0).
constexpr std::uint8_t kGatherFollow = 0;
constexpr std::uint8_t kGatherAtLeader = 1;
constexpr std::uint8_t kGatherMeet = 2;
constexpr std::uint8_t kGatherUndefined = 3;

// gather_kind3: a taken Enter or Change (an Exit packs no kind) whose kind is 3, any gather flag. Counted in HandleMail, once per
// directive, superseded or not; the kind still moves as kind a (ChooseMove).
inline bool GatherKindUndefined(VerbClass v, std::uint8_t gatherKind)
{
    return (v == VerbClass::Enter || v == VerbClass::Change) && gatherKind == kGatherUndefined;
}

enum class MoveKind : std::uint8_t
{
    LeaderTravel,
    Follow,
    PointGo,
    PointWait,
};

inline MoveKind ChooseMove(bool gatherFlag, std::uint8_t gatherKind, bool isLeader, bool atPoint = false)
{
    if (gatherFlag && gatherKind == kGatherAtLeader)
        return isLeader ? MoveKind::LeaderTravel : MoveKind::PointGo;
    if (gatherFlag && gatherKind == kGatherMeet)
        return isLeader && atPoint ? MoveKind::PointWait : MoveKind::PointGo;
    return isLeader ? MoveKind::LeaderTravel : MoveKind::Follow;
}

// ---- follower (design 7.6, b15 = 0 and kind a) --------------------------------------------------------------------------------
// The follower check, at most once per second, at Enter and at RESCUE -> GROUP. leaderNear = the leader is found and on the
// bot's own map object (and leaderLow != 0); intact = the follow set still stands. In Follow: complete -> TurnIn once
// (makeTurnIn, follow_turnin; no follower check afterwards); leader far -> no follow set, leader_far only on the near -> far
// edge (wasFar = the last check's leaderFar; countLeaderFar is also true at the first far check after an entry, and the caller
// counts it only once the leader was near in this membership, else follow_self, FollowSelfEdge); near and broken -> makeFollower
// (follow_make).
enum class FollowPhase : std::uint8_t
{
    None,
    Follow,
    TurnIn,
};

struct FollowDecision
{
    bool makeFollower = false;
    bool makeTurnIn = false;
    bool countLeaderFar = false;
    FollowPhase newPhase = FollowPhase::None;
    bool leaderFar = false;    // the new value of the caller's leaderFar
};

inline FollowDecision FollowStep(FollowPhase phase, bool leaderNear, bool intact, bool complete, bool wasFar)
{
    FollowDecision d;
    d.newPhase = phase;
    d.leaderFar = wasFar;
    if (phase != FollowPhase::Follow)
        return d;
    if (complete)
    {
        d.makeTurnIn = true;
        d.newPhase = FollowPhase::TurnIn;
        d.leaderFar = false;
        return d;
    }
    d.leaderFar = !leaderNear;
    if (!leaderNear)
    {
        d.countLeaderFar = !wasFar;
        return d;
    }
    d.makeFollower = !intact;
    return d;
}

// Recheck 11.11. (5): a follower whose leader is 0 or was never near since the entry gets no follow set; it keeps its own target
// and searches the group goal c itself (the snapshot filter holds). Counted follow_self once per membership: everNear = a check
// of this membership found the leader near, counted = follow_self already counted for it.
inline bool FollowSelfEdge(FollowPhase phase, bool leaderNear, bool everNear, bool counted)
{
    return phase == FollowPhase::Follow && !leaderNear && !everNear && !counted;
}

// An accepted move with a follow the handler set: undo it first (as an Exit, without a mode change) when the bot itself leads
// the new group, when the new group has another leader (master and follow set belong to the old one; a far new leader must not
// leave the bot following the old leader, recheck 5), or when the old group's follow phase is over (TurnIn: the new group's
// follower check would never run). The caller's ApplyMove then starts the follow afresh. Same leader, still Follow: it stands.
inline bool MoveUndoFollowFirst(bool roleByHandler, bool newIsLeader, bool sameLeader, bool stillFollow)
{
    return roleByHandler && (newIsLeader || !sameLeader || !stillFollow);
}

// ---- the DUNGEON leg (twow-repo#751 part A, T34; design note v0.3 sections 1, 2, 4, 6; OB-10 + CLI-Projekt 06.12.2026) ------
// The bot's own facts only (section 4): Inside = the bot's own map is a dungeon map. NextEntryStep compares the bot's map with the
// dungeon map, so outside a dungeon the caller passes kNoDungeonMap (a map id 0 would be Eastern Kingdoms).
constexpr std::uint32_t kNoDungeonMap = 0xFFFFFFFFu;

inline std::uint32_t OwnDungeonMap(bool ownMapIsDungeon, std::uint32_t ownMap)
{
    return ownMapIsDungeon ? ownMap : kNoDungeonMap;
}

// The core's tolerance around an areatrigger box (HandleAreaTriggerOpcode: IsPointInAreaTriggerZone with delta 5): the bot fires
// only inside it, so the core never drops the trigger silently (design note v0.2 section 4, OB-10 review 05.12.).
constexpr float kTriggerToleranceYards = 5.0f;

// A same-serial Update (design note v0.3 section 2, CLI-Projekt 4): only the leg and c change here (the caller sets the anchor);
// ack, role and membership state are not parameters, so they cannot change. A new leg restarts the leg clock (leg 5: the homebind
// clock) and re-arms the one-shots; a new c alone re-arms the trigger's one-shot. Returns true when the leg changed.
inline bool DungeonLegApply(std::uint8_t& leg, std::uint32_t& trigger, std::uint32_t& legSinceMs, bool& fired, bool& homebound,
    group_mgr::DungeonLeg newLeg, std::uint32_t newTrigger, std::uint32_t nowMs)
{
    bool const legChanged = leg != std::uint8_t(newLeg);
    if (legChanged)
    {
        leg = std::uint8_t(newLeg);
        legSinceMs = nowMs;
        fired = false;
        homebound = false;
    }
    if (trigger != newTrigger)
    {
        trigger = newTrigger;
        fired = false;
    }
    return legChanged;
}

struct DungeonLegState
{
    std::uint8_t leg = 0;
    std::uint32_t trigger = 0;
    std::uint32_t legSinceMs = 0;
    bool fired = false;
    bool homebound = false;
};

inline bool DungeonLegApply(DungeonLegState& s, group_mgr::DungeonLeg newLeg, std::uint32_t newTrigger, std::uint32_t nowMs)
{
    return DungeonLegApply(s.leg, s.trigger, s.legSinceMs, s.fired, s.homebound, newLeg, newTrigger, nowMs);
}

// What the bot itself does on a leg (section 1): Follow = leg 0 like Adhoc (the leader writes no move); Point = leg 1, walk to
// the anchor; Entry = legs 2/3 (NextEntryStep); Exit = leg 5 (the exit trigger, then the homebind fallback); None = leg 4 run hold
// and Unknown: no follow, no move write (LegWritesNoMove, CLI-Projekt 5).
enum class DungeonMove : std::uint8_t
{
    None,
    Follow,
    Point,
    Entry,
    Exit,
};

inline DungeonMove DungeonMoveOf(group_mgr::DungeonLeg leg)
{
    if (group_mgr::LegWritesNoMove(leg))
        return DungeonMove::None;
    switch (leg)
    {
        case group_mgr::DungeonLeg::Follow: return DungeonMove::Follow;
        case group_mgr::DungeonLeg::Meeting: return DungeonMove::Point;
        case group_mgr::DungeonLeg::Wave1:
        case group_mgr::DungeonLeg::Wave2: return DungeonMove::Entry;
        case group_mgr::DungeonLeg::Exit: return DungeonMove::Exit;
        default: break;
    }
    return DungeonMove::None;
}

// twow-repo#751 part A (T34, CLI-Projekt (1), 06.12.2026): legs 1-5 hold no follow. Only the follow the handler set (roleByHandler)
// goes, once, at the leg's application (atApply: Enter / move, an Update with a new leg, RESCUE -> GROUP), before the step's
// write. The once-per-second step changes no role, and a role the handler did not set is left alone.
inline bool LegUndoesFollow(bool atApply, bool roleByHandler)
{
    return atApply && roleByHandler;
}

// twow-repo#751 part A (T34, design note v0.2 section 5 / v0.3 section 7; re-review r1 item 5): a fired trigger counts for the
// manager's dungeon_entry_enter only on an entry leg (2/3), never on the exit (5) or any other leg.
inline bool CountsEntryEnter(group_mgr::DungeonLeg leg)
{
    return DungeonMoveOf(leg) == DungeonMove::Entry;
}

// Leg 5 fallback (OB-10 (1)): kExitHomebindSec on leg 5, still on the dungeon map and alive -> the bot homebinds itself once, on
// its own thread. A dead bot is left to the normal death / release logic.
inline bool ExitHomebindDue(group_mgr::DungeonLeg leg, bool onDungeonMap, bool alive, bool homebound, std::uint32_t legSinceMs,
    std::uint32_t nowMs)
{
    return leg == group_mgr::DungeonLeg::Exit && onDungeonMap && alive && !homebound &&
        std::uint32_t(nowMs - legSinceMs) >= group_mgr::kExitHomebindSec * 1000u;
}

// ---- close ring (design 7.7 MAJOR 4) ----------------------------------------------------------------------------------------
// The last kCloseRingSlots closes of goal_close / prep_cancel of one bot. burst: >= 30 in the last 60 s (close_burst, HARM in the
// smoke test), warn: >= 5 in the last 600 s (close_warn, FINDING). Each edge is reported once per crossing; a flag falls back
// when a later push counts fewer than its threshold.
constexpr std::size_t kCloseRingSlots = 32;
constexpr std::uint32_t kCloseBurstCount = 30;
constexpr std::uint32_t kCloseBurstMs = 60000;
constexpr std::uint32_t kCloseWarnCount = 5;
constexpr std::uint32_t kCloseWarnMs = 600000;

struct CloseRing
{
    std::uint32_t atMs[kCloseRingSlots] = {};
    std::uint8_t head = 0;
    std::uint8_t used = 0;
    bool burst = false;
    bool warn = false;
};

struct CloseEdges
{
    bool burstEdge = false;
    bool warnEdge = false;
};

inline CloseEdges ClosePush(std::uint32_t (&atMs)[kCloseRingSlots], std::uint8_t& head, std::uint8_t& used, bool& burst, bool& warn,
    std::uint32_t nowMs)
{
    atMs[head % kCloseRingSlots] = nowMs;
    head = std::uint8_t((head + 1) % kCloseRingSlots);
    if (used < kCloseRingSlots)
        ++used;
    std::uint32_t inBurst = 0;
    std::uint32_t inWarn = 0;
    for (std::size_t i = 0; i < used; ++i)
    {
        std::uint32_t const age = nowMs - atMs[(head + kCloseRingSlots - 1 - i) % kCloseRingSlots];
        if (age < kCloseBurstMs)
            ++inBurst;
        if (age < kCloseWarnMs)
            ++inWarn;
    }
    CloseEdges e;
    bool const burstNow = inBurst >= kCloseBurstCount;
    bool const warnNow = inWarn >= kCloseWarnCount;
    e.burstEdge = burstNow && !burst;
    e.warnEdge = warnNow && !warn;
    burst = burstNow;
    warn = warnNow;
    return e;
}

inline CloseEdges ClosePush(CloseRing& ring, std::uint32_t nowMs)
{
    return ClosePush(ring.atMs, ring.head, ring.used, ring.burst, ring.warn, nowMs);
}

// ---- self exit (design 7.8, 7.9) --------------------------------------------------------------------------------------------
// The lock set with each left ends at an Exit of the same serial (exitSerial; 0 = no Exit in this tick) or kOrphanGraceMs after
// the left, whichever comes first. It does not ask the view. lockSerial 0 = no lock (a group serial is never 0 in its low 16
// bits, NextGroupSerial).
inline bool SelfExitEnds(std::uint16_t lockSerial, std::uint32_t lockSinceMs, std::uint32_t nowMs, std::uint16_t exitSerial)
{
    if (lockSerial == 0)
        return false;
    return exitSerial == lockSerial || std::uint32_t(nowMs - lockSinceMs) >= group_mgr::kOrphanGraceMs;
}

// ---- left retry (design 7.9, m3) ------------------------------------------------------------------------------------------------
// A left whose post failed is posted once more in the next tick (LeftRetryDone: Sent counts left, Dropped counts left_drop); an
// Exit of the same serial in step 4 before it cancels the retry (LeftCancel true: left_cancel). Plain fields: pending = serial != 0.
struct LeftRetry
{
    std::uint16_t serial = 0;
    std::uint8_t reason = 0;
    bool pending = false;
};

enum class LeftStep : std::uint8_t
{
    None,
    Sent,
    Dropped,
};

inline void LeftArm(std::uint16_t& serial, std::uint8_t& reason, std::uint16_t leftSerial, std::uint8_t leftReason)
{
    serial = leftSerial;
    reason = leftReason;
}

inline void LeftArm(LeftRetry& r, std::uint16_t leftSerial, std::uint8_t leftReason)
{
    LeftArm(r.serial, r.reason, leftSerial, leftReason);
    r.pending = leftSerial != 0;
}

inline bool LeftCancel(std::uint16_t& serial, std::uint8_t& reason, std::uint16_t exitSerial)
{
    if (serial == 0 || serial != exitSerial)
        return false;
    serial = 0;
    reason = 0;
    return true;
}

inline bool LeftCancel(LeftRetry& r, std::uint16_t exitSerial)
{
    if (!r.pending)
        return false;
    bool const cancelled = LeftCancel(r.serial, r.reason, exitSerial);
    r.pending = r.serial != 0;
    return cancelled;
}

// posted = the result of the retry post (call only when a retry is pending; None otherwise).
inline LeftStep LeftRetryDone(std::uint16_t& serial, std::uint8_t& reason, bool posted)
{
    if (serial == 0)
        return LeftStep::None;
    serial = 0;
    reason = 0;
    return posted ? LeftStep::Sent : LeftStep::Dropped;
}

inline LeftStep LeftRetryDone(LeftRetry& r, bool posted)
{
    if (!r.pending)
        return LeftStep::None;
    LeftStep const s = LeftRetryDone(r.serial, r.reason, posted);
    r.pending = false;
    return s;
}
}
