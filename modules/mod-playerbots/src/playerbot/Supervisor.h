#pragma once

#include "playerbot/SupervisorPolicy.h"
#include "playerbot/SupervisorShadow.h"
#include "playerbot/ArbiterLanePolicy.h"
#include "playerbot/PlannerShadow.h"
#include "playerbot/KeepTogetherPolicy.h"   // twow-repo#627 keep-together: the leader's leash state

#include <cstddef>
#include <cstdint>

class Player;
class PlayerbotAI;

namespace ai
{
class TravelTarget;
}

// A3 step 3 (ADR-0041 + amendment 2026-11-06, OB-00 06.11.2026; AiPlayerbot.Supervisor, default 0): one supervisor per bot, on
// the bot's map thread (PlayerbotAI::UpdateAI, in the engine pass). Design: ws-00/projekt-durchleuchtung/A3-S3-ENTWURF.md
// (c98e6ded). The instance exists only while the switch applies to the bot; Tick counts the engine passes and, with
// AiPlayerbot.Supervisor.Arbiter = 1 (behaviour pair 1, default 0), runs the arbiter shadow, which only watches the live travel
// target (SupervisorShadow.h). Below Arbiter 2 it writes nothing of the bot: no travel target, no status, no delay, no strategy,
// except T02-GROUP's GroupTick in the one tick of a switch away from 2, which leaves a held group (LeaveGroupMode).
// A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2, default 0; design A3-S3-T02-ENTWURF.md v0.3): the supervisor keeps the
// lane that owns the live travel target (the gate in SupervisorEnforce.cpp admits or denies the writes on it), sets its mode
// via SupervisorPolicy::Decide on the arming and disarming edges, and runs the probe (AiPlayerbot.Supervisor.ArbiterProbe).
// The cadence floor comes in its own pair, behind this switch and with its own A/B (ADR-0041 rules 1 and 3). The group mode
// (T02-GROUP, SupervisorGroup.cpp) and the group manager T30 are one lever with one A/B (AiPlayerbot.BotGroups.Manager.Types
// at Arbiter 2): the owner's exception to rules 1 and 3 for Q4 (a) (10.11.2026, relayed by OB-00); the T30 A/B is the
// T02-GROUP A/B. Legacy writers are deleted only after adoption.
namespace ai::supervisor
{
// A3 R9 / R2 wiring pair R9-2 (twow-repo#575, R9 v5 3): the supervisor is the sink of the bot's progress meter; it asks the
// planner and returns its verdict. The two bodies live in PlannerShadow.cpp with the planner. Before P-3 no verdict acts (D1).
class Supervisor : public ai::replan::IReplanSink
{
public:
    explicit Supervisor(PlayerbotAI* ai);
    ~Supervisor();   // out of line in Supervisor.cpp: PlayerbotAI.h holds a unique_ptr to the incomplete type

    // R9-2: the planner's answer to a stall or a relocation of the live target (Keep with group_member or respawn_wait, else
    // Replan planner_choice). Read only; bot thread (the planner tick).
    ai::replan::Verdict OnStall(ai::replan::StallEvent const& e) override;
    ai::replan::Verdict OnRelocate(ai::replan::RelocationEvent const& e) override;

    Supervisor(Supervisor const&) = delete;
    Supervisor& operator=(Supervisor const&) = delete;

    // Once per engine pass while the switch applies: the counter, the mail, then the arbiter shadow (shadowOn = arbiter >= 1) closes
    // the bundle of the pass before. arbiter is the gate's value (ArbiterValue: 0 off, 1 shadow, 2 enforce). A3 step 3 T02-a:
    // enforce = arbiter == 2; its edges set the mode (arming: Passive -> Quest in the quest book scope; disarming: -> Passive),
    // then the probe runs (AiPlayerbot.Supervisor.ArbiterProbe = 1, probe bots only). Below 2 nothing is written to the bot,
    // except T02-GROUP's GroupTick in the one tick of a switch away from 2, which leaves a held group (LeaveGroupMode).
    void Tick(std::uint32_t nowMs, std::uint32_t arbiter);

    // The switch no longer applies (reload 1 -> 0, or the bot left the cohort): leave the travel target as it is; the shadow
    // closes its open bundle. A3 step 3 T02-a: the lane owner and the enforcement state are dropped, the mode stays. The caller
    // drops the instance right after. T02-GROUP: a held group is left first (GroupRelease).
    void Release();

    std::uint64_t Ticks() const { return ticks_; }
    Mode CurrentMode() const { return mode_; }
    Phase CurrentPhase() const { return phase_; }

    // Behaviour pair 1: the arbiter shadow of this bot (SupervisorShadow.h; used under its file-local mutex only).
    ShadowState& Shadow() { return shadow_; }

    // ---- A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2, default 0): the lane owner, bot thread only --------------------
    // Enforcement acts on a bot only while arbiter 2 is armed and the bot left Passive (ArmEnforce moves only the questbook-scope
    // bots to Quest; a Passive bot - real-player master, battleground, parked - writes as before, no owner, no deny, no probe).
    // twow-repo#561 yield (AiPlayerbot.Supervisor.YieldPlayerMaster, default 0): a yielding bot (it follows a real player) is not
    // enforced either - no gate, no probe, no planner write (Writes reads this); at key 0 yield_ stays false.
    bool EnforceOn() const { return enforce_ && mode_ != Mode::Passive && !yield_; }
    bool InProbe() const { return inProbe_; }
    // The lane that holds the live target now (ArbiterLanePolicy.h OwnerHolds with the target's write generation, status and
    // destination; a group owner holds in group mode, and during the probe). An owner that no longer holds is cleared here.
    Lane HeldOwner(ai::TravelTarget* target);
    // The lane owns the target for the write generation gen.
    void SetOwner(Lane lane, std::uint32_t gen);
    // Two steps, so a write that never happens (the #485 parked refusal runs after the gate) leaves no owner: the gate stages the
    // lane of an admitted write (None for a neutral one), the write commits it with the generation it created (SupervisorEnforce.h).
    void StageOwner(Lane lane) { stagedOwner_ = lane; staged_ = true; }
    void CommitOwner(std::uint32_t gen)
    {
        if (!staged_)
            return;
        staged_ = false;
        if (stagedOwner_ != Lane::None)
            SetOwner(stagedOwner_, gen);
    }

    // ---- A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0) ----------------
    // Read by SupervisorEnforce.cpp through EnforcingSupervisor only (own bot thread). twow-repo#751 part A (T34, design note v0.3
    // section 3, CLI-Projekt 3): a quest id only for the types Adhoc and Quest (QuestGoal); a DUNGEON group has no goal quest.
    std::uint32_t GroupGoalQuest() const { return mode_ == Mode::Group && QuestGoal() ? groupQuest_ : 0; }
    // twow-repo#627 keep-together (QuestGroups.Manager.KeepTogether): the core group leader of the GROUP hold, and the K-b leash state.
    std::uint32_t GroupLeaderLow() const { return mode_ == Mode::Group ? leaderLow_ : 0; }
    ai::keep_together::LeashState& KeepLeash() { return keepLeash_; }
    std::uint32_t KeepHeldQuest() const { return mode_ == Mode::Group && keepHeld_ && QuestGoal() ? groupQuest_ : 0; }
    // twow-repo#751 part A (T34, OB-10 1a 06.12.2026): the held group (GROUP, or RESCUE with a held group) is a DUNGEON group. Read
    // by PlayerbotAI::PostManagerStatus on the bot's own thread (its GatherPlace post with Gather 0). SupervisorGroup.cpp.
    bool HoldsDungeonGroup() const;
    bool SelfExitLocked() const { return selfExitSerial_ != 0; }
    void NoteWriter(WriterId writer, std::uint32_t gen) { lastWriter_ = writer; lastWriterGen_ = gen; }
    void AdoptGroupOwner(std::uint32_t gen, EnforceCount why);   // SupervisorGroup.cpp; the only group lane owner write

    // ---- A3 step 3 planner P-2b (AiPlayerbot.Planner, default 0; A3-S3-PLANER-ENTWURF.md v0.3) ------------------------------
    // The planner state for the shadow comparison after SetBestTarget (ai::planner_shadow::NoteChoice, PlannerShadow.cpp), bot
    // thread only; and the writer of the last admitted write (overwritten_shadow).
    ai::planner::PlanState& Plan() { return plan_; }
    WriterId LastWriter() const { return lastWriter_; }
    // A3 step 3 planner P-3a (P3-ENTWURF-v0.2 section 2.6): the planner's QUEST <-> GRIND switch, Decide(mode_, to,
    // Requester::Planner, phase_, dwellMs, minDwell = Planner.MinDwellSec) and its ev=mode line (cause=planner). Defined in
    // PlannerWrite.cpp; called only by the planner tick (PlannerShadow.cpp) for a writing bot after a pick change.
    TransitionResult PlannerMode(Mode to, std::uint32_t dwellMs, std::uint32_t arbiter);

private:
    // Mailbox pair: takes this bot's mail, oldest first, once per tick; the mailbox counts it (GroupDirective separately).
    // T02-GROUP: the drained events go to HandleMail (SupervisorGroup.cpp), which only keeps the newest group directive.
    void TakeMail();

    // A3 step 3 T02-a: the arming (false -> true) and disarming (true -> false) edges of enforcement, and the mode line of a Decide.
    void ArmEnforce();
    void DisarmEnforce(std::uint32_t arbiter);
    // twow-repo#726 (AiPlayerbot.Supervisor.ArmLate, default 0): the late arm, every tick after the edges. Defined in
    // SupervisorEnforce.cpp (the key is read there); its first statement is the key and state poll (SupervisorPolicy.h
    // ArmLatePoll): off = one config read. On: while enforcing and Passive, the arm rule again at most every 5 s.
    void ArmLateTick(std::uint32_t nowMs);
    // edgeLine: R9b V12, only the disarming edge's line goes outside the line budget (EmitEdgeLine, SupervisorShadow.h).
    void WriteModeLine(Mode from, Mode to, TransitionResult const& result, char const* cause, std::uint32_t arbiter,
        bool edgeLine = false);
    // A3 step 3 T02-a: the probe (AiPlayerbot.Supervisor.ArbiterProbe). Defined in SupervisorEnforce.cpp next to the gate it
    // tests; at arbiter 2 it tries three denied writes as Select under a group owner, at 1 it only counts the paired control.
    void ProbeTick(std::uint32_t nowMs, std::uint32_t arbiter);
    // A3 step 3 planner P-2b (AiPlayerbot.Planner, default 0): the planner, the last statement of Tick. Defined in
    // PlannerShadow.cpp (config, log and the game reads live there). Off: one config read. On: the snapshot comparison every
    // tick (also in Group, Rest and Passive, so no old event fires on the return), a plan only in Quest or Grind on an event or
    // after MaxIdleSec. It writes nothing of the bot: [Plan] and [PlanMin] lines and its own state only. P-3a (Planner = 2 with
    // Planner.WriteCohort, default 0): a writing bot acts through PlannerWrite.cpp only (expire, PlannerMode).
    void PlanTick(std::uint32_t nowMs, std::uint32_t arbiter);
    // twow-repo#561 yield (AiPlayerbot.Supervisor.YieldPlayerMaster, default 0; OB-10 07.12., RESULT d5a498b7): once per tick
    // after GroupTick; defined in SupervisorEnforce.cpp (the key is read there). Off: one config read (no master or group read). On: the yield edge (SupervisorPolicy.h YieldEdgeOf) from
    // the bot's real player master and the group leader (by guid, YieldLeaderReal); while yielding Tick skips PlanTick and
    // EnforceOn is false. The start expires the planner's own applied target (PlannerWrite.cpp YieldClose); one line per edge.
    void YieldTick(std::uint32_t arbiter);
    bool YieldLeaderReal(Player* bot);

    // ---- A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0) ----------------
    // The bot side of the group manager, defined in SupervisorGroup.cpp (design A3-S3-T02-ENTWURF.md v0.4.3 section 7), bot
    // thread only. HandleMail is the last statement of TakeMail and only keeps the newest group directive; GroupTick runs right
    // after the shadow hand-over and answers it; GroupRelease (first statement of Release) leaves a held group; LeaveGroupMode is
    // the one full reset; PeekOwner is HeldOwner without clearing the owner (the owner sample).
    void HandleMail(Event const* mail, std::size_t n);
    void GroupTick(std::uint32_t nowMs, std::uint32_t arbiter);
    void GroupRelease();
    void LeaveGroupMode(char const* cause);
    Lane PeekOwner(ai::TravelTarget* target) const;
    // Helpers of SupervisorGroup.cpp (state and reason as numbers: the ack constants live in the pure group headers).
    std::uint16_t AnswerDirective(Event const& e, std::uint32_t arbiter);
    void EnterGroup(Event const& e, bool arbiter2, bool handlerOn, std::uint8_t& state, std::uint8_t& reason);
    void ChangeGroup(Event const& e, bool arbiter2, bool handlerOn, std::uint8_t& state, std::uint8_t& reason);
    void SendAck(Event const& e, std::uint8_t state, std::uint8_t reason);
    void SendLeft(std::uint16_t serial, std::uint8_t reason, bool retry);
    void CloseLive(ai::TravelTarget* target, std::uint8_t status, char const* cause, bool loop);
    bool ManagedNow();
    void StartFollow();
    void FollowCheck();
    void KeepTick(std::uint32_t nowMs, std::uint32_t arbiter);   // twow-repo#627 keep-together K-a edges (SupervisorGroup.cpp)
    void UndoFollow();
    bool ApplyMove();
    bool PointWrite();
    // twow-repo#751 part A (T34, design note v0.3 sections 1-4 and 6, default 0): the one point write at a given place (PointWrite
    // = the anchor), the leg of a DUNGEON group at its application (from ApplyMove) and once per second in GROUP (GroupTick), the
    // entrance / exit trigger and its line, the type gate of every quest-id reader (QuestGoal).
    bool PointWriteAt(std::uint32_t mapId, float x, float y, float z, bool groundZ);
    bool DungeonLegMove(bool atApply, std::uint32_t nowMs);
    bool DungeonTrigger(bool atApply, char const* what);
    void DungeonLegLine(char const* what, char const* result);
    bool QuestGoal() const;
    void ApplyGoalRule(ai::TravelTarget* target);
    void ForgetGroup();
    void GroupToQuest(Requester who, char const* cause);
    void CommitMode(TransitionResult const& result, Mode from, Mode to, Requester who, char const* cause);
    void GroupModeLine(Mode from, Mode to, TransitionResult const& result, Requester who, char const* cause);

    PlayerbotAI* ai_;
    Mode mode_ = Mode::Passive;
    Phase phase_ = Phase::Plan;
    std::uint64_t ticks_ = 0;
    // A3 step 3 planner P-2b (AiPlayerbot.Planner, default 0): the planner state (PlannerShadow.h; R5 target memory included),
    // bot thread only. It replaces the unused scaffold slot of the R5 target memory.
    ai::planner::PlanState plan_;
    ShadowState shadow_;
    // A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2, default 0).
    bool enforce_ = false;
    Lane owner_ = Lane::None;
    std::uint32_t ownerGen_ = 0;
    Lane stagedOwner_ = Lane::None;
    bool staged_ = false;
    bool inProbe_ = false;
    std::uint32_t nextProbeMs_ = 0;   // 0 = not scheduled yet
    std::uint32_t armLateNextMs_ = 0;   // twow-repo#726: the late arm's retry deadline, 0 = not scheduled
    bool yield_ = false;                 // twow-repo#561 yield: the bot follows a real player (no plan, no lane, no gate)
    std::uint32_t yieldLeadGuid_ = 0;    // the group leader the cached answer belongs to (0 = none)
    bool yieldLeadReal_ = false;         // that leader's account is not a random bot account
    // A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): plain fields, bot thread.
    // The mailbox registration (R10): the guid and the token of this instance (0 = not registered).
    std::uint32_t mailGuid_ = 0;
    std::uint32_t mailToken_ = 0;
    // The newest directive HandleMail took; GroupTick answers it in the same tick.
    bool hasPendingDir_ = false;
    Event pendingDir_{};
    // The held group (GROUP, or RESCUE with a held group): serial, seq, type, the goal quest c, objective, anchor, gather bits.
    std::uint16_t groupSerial_ = 0;
    std::uint32_t groupSeq_ = 0;
    std::uint8_t groupType_ = 0;
    std::uint32_t groupQuest_ = 0;
    std::int8_t groupObjective_ = -1;
    std::uint32_t groupMap_ = 0;
    float groupX_ = 0.0f;
    float groupY_ = 0.0f;
    std::uint8_t gatherKind_ = 0;
    bool gatherFlag_ = false;
    bool gatherDone_ = false;         // an Update cleared the gather flag after it was set (done = 1: no more following)
    std::uint32_t leaderLow_ = 0;     // the core group leader at Enter (0 = none); re-read only on an accepted move
    // twow-repo#751 part A (T34): the leg of a DUNGEON group (DungeonLeg, b9-12) and its c (an areatrigger id: the entrance on legs
    // 1-3, the exit on leg 5; groupQuest_ stays 0 for this type); the leg clock (game ms at the leg's start, leg 5 homebind);
    // the trigger one-shot of this arrival, the trigger line still waiting for the landing, the homebind done once.
    std::uint8_t groupLeg_ = 0;
    std::uint32_t groupTrigger_ = 0;
    // twow-repo#751 part A (T34, OB-10 Q-B): the core group id read at the accepted Enter / move (0 = none), printed as group= in
    // the bot's dungeon lines.
    std::uint32_t groupCoreId_ = 0;
    std::uint32_t legSinceMs_ = 0;
    bool legFired_ = false;
    bool legLinePending_ = false;
    bool legHomebound_ = false;
    bool groupHeld_ = false;
    std::uint32_t groupArbiter_ = 0;  // the arbiter value of the running GroupTick (for the lines)
    // Flags: RESCUE entered by the handler; the one adoption after Enter; the follower role is the handler's.
    bool rescueByGroup_ = false;
    bool adoptDue_ = false;
    bool roleByHandler_ = false;
    std::uint8_t followPhase_ = 0;    // FollowPhase (SupervisorGroupPolicy.h): 0 none, 1 follow, 2 turn-in
    bool leaderFar_ = false;
    bool leaderSeen_ = false;         // the leader was near once in this hold (follow_self vs leader_far)
    bool followSelf_ = false;         // follow_self counted in this hold
    bool leadBegun_ = false;
    // twow-repo#627 H-NP0 (QuestGroups.Manager.LeadCheck): the leader's counted ms without a goal target in this hold, and the
    // game ms of the last check (0 = none yet).
    std::uint32_t noLeadMs_ = 0;
    std::uint32_t noLeadLastMs_ = 0;
    // twow-repo#627 keep-together (QuestGroups.Manager.KeepTogether): the K-a hold of this GROUP hold (held = keep_helper line
    // written, since = its game ms; skipped = keep_hold_skip counted once) and the K-b leash state (KeepLeashGo).
    bool keepHeld_ = false;
    bool keepSkipped_ = false;
    std::uint32_t keepHeldSinceMs_ = 0;
    ai::keep_together::LeashState keepLeash_;
    // Clocks (game ms; 0 = due now).
    std::uint32_t orphanFalseSinceMs_ = 0;
    std::uint32_t orphanNextAskMs_ = 0;
    std::uint32_t nextSecondMs_ = 0;
    std::uint32_t nextSampleMin_ = 0;
    // The left report and the self-exit lock.
    std::uint16_t selfExitSerial_ = 0;
    std::uint32_t selfExitSinceMs_ = 0;
    std::uint16_t leftRetrySerial_ = 0;
    std::uint8_t leftRetryReason_ = 0;   // 0 = no retry pending
    // The writer of the last admitted own-thread write (CommitTargetWrite) and its write generation.
    WriterId lastWriter_ = WriterId::Unknown;
    std::uint32_t lastWriterGen_ = 0;
    // The close ring of this bot (goal_close + prep_cancel times, CloseRing in SupervisorGroupPolicy.h).
    std::uint32_t closeAtMs_[32] = {};
    std::uint8_t closeHead_ = 0;
    std::uint8_t closeUsed_ = 0;
    bool closeBurst_ = false;
    bool closeWarn_ = false;
};

// The module-wide mailbox (design section 1.10), keyed by the bot's low guid: other threads (the group manager on the world
// thread, the bot brain's answer thread) only know the guid; no pointer to a Supervisor or PlayerbotAI leaves the bot's thread.
// Defined by the mailbox pair in SupervisorMail.cpp (pure rules SupervisorMailPolicy.h, contract
// a3s3_supervisor_mailbox_source_contract_tests.cmake): Drain only in Supervisor::TakeMail (the tick), Forget only in ~PlayerbotAI
// (logout and every other AI teardown). Post has no caller in that pair; the group manager's directives (T30) are the first.
// T02-GROUP registers the bot (RegisterMail in GroupTick, UnregisterMail in ~Supervisor): Post opens a ring only for a
// registered guid; the unregister holds a token, so a late teardown of an old instance never drops a newer registration.
bool Post(std::uint32_t guidLow, Event const& event);              // fixed ring per guid under a mutex; full -> dropped
std::size_t Drain(std::uint32_t guidLow, Event* out, std::size_t max);   // bot thread only, from the tick
void Forget(std::uint32_t guidLow);                                 // logout / AI teardown: drop the ring
bool MailWaiting();                                                 // any ring holds an event (one atomic load, no lock)
std::uint32_t RegisterMail(std::uint32_t guidLow);                  // bot thread, first GroupTick: the token (0 = guid 0)
void UnregisterMail(std::uint32_t guidLow, std::uint32_t token);    // ~Supervisor: only while the token is still the guid's
}
