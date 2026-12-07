#include "playerbot/playerbot.h"
#include "playerbot/SupervisorEnforce.h"
#include "playerbot/Supervisor.h"
#include "playerbot/SupervisorShadow.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/KeepTogetherPolicy.h"   // twow-repo#627 keep-together: Hold, the leash step and its counts
#include "playerbot/GroupManagerView.h"     // twow-repo#627 keep-together: group_mgr::OwnsBot
#include "playerbot/QuestGroupWorld.h"      // twow-repo#627 keep-together: quest_groups::Complete / TurnedIn
#include "playerbot/BotSlots.h"             // twow-repo#627 keep-together: SameMapObject
#include "playerbot/PlannerWrite.h"         // twow-repo#561 yield: Writes, YieldClose, YieldReset
#include "Group/Group.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2, default 0): the enforcing gate on the live travel target and the probe
// (AiPlayerbot.Supervisor.ArbiterProbe, default 0). The pure rules are in ArbiterLanePolicy.h (unit test
// t/supervisor_policy_tests.cpp); counts and lines go through the shadow (SupervisorShadow.h CountEnforce / EmitEnforceLine).
namespace ai::supervisor
{
namespace
{
constexpr std::uint32_t kProbeIntervalMs = 600000;   // at most one probe per bot every 10 minutes

// The null target, the same rule as the shadow's (SupervisorShadow.cpp IsNullDest).
bool IsNullDest(TravelDestination const* dest)
{
    return !dest || dynamic_cast<NullTravelDestination const*>(dest) != nullptr;
}

// The line text of a destination as the shadow writes it (SupervisorShadow.cpp FillName): "<short name>:<entry>:<quest id|0>",
// the null target "idle:0:0". Only while the destination is alive (inside the write that holds it).
void DestName(char* buf, std::size_t n, TravelDestination const* dest)
{
    if (IsNullDest(dest))
    {
        std::snprintf(buf, n, "%s", "idle:0:0");
        return;
    }
    std::uint32_t questId = 0;
    if (auto const* quest = dynamic_cast<QuestTravelDestination const*>(dest))
        questId = quest->GetQuestId();
    std::string name = dest->GetShortName();
    for (char& c : name)
        if (c == ' ' || c == ':' || c == '=')
            c = '_';
    std::snprintf(buf, n, "%s:%d:%u", name.empty() ? "-" : name.c_str(), int(dest->GetEntry()), questId);
}

// The bot's supervisor when the gate may act: an AI with a bot, the bot's own map thread (checked before the supervisor is read),
// a supervisor, enforcement on. nullptr = allow.
Supervisor* EnforcingSupervisor(PlayerbotAI* ai)
{
    if (!ai || !ai->GetBot() || !OnOwnThread(ai))
        return nullptr;
    Supervisor* const supervisor = ai->GetSupervisor();
    return supervisor && supervisor->EnforceOn() ? supervisor : nullptr;
}

// The live travel target of the bot (the value TargetValue.h marks live).
TravelTarget* LiveTarget(PlayerbotAI* ai)
{
    AiObjectContext* const context = ai->GetAiObjectContext();
    return context ? context->GetValue<TravelTarget*>("travel target")->Get() : nullptr;
}

// One denied write: counted (deny, or deny_probe during the probe) and one ev=deny line from the shared budget. dest and status
// are the live target's, the one the owner keeps.
void Denied(PlayerbotAI* ai, Supervisor const& supervisor, TravelTarget* target, WriterId writer, Lane held, char const* site)
{
    Player* const bot = ai->GetBot();
    std::uint32_t const guid = bot->GetGUIDLow();
    bool const probe = supervisor.InProbe();
    CountEnforce(guid, probe ? EnforceCount::DenyProbe : EnforceCount::Deny);
    char dest[kDestNameSize];
    DestName(dest, sizeof(dest), target->GetDestination());
    char buf[512];
    int const w = std::snprintf(buf, sizeof(buf), "[Supervisor] bot=%u name=%.40s cohort=%c arbiter=2 ev=deny writer=%s owner=%s "
        "site=%s%s status=%s dest=%.96s", guid, bot->GetName(), cohort::Letter(guid), WriterName(writer), LaneName(held),
        probe ? "probe:" : "", site ? site : "-", StatusName(std::uint8_t(target->GetStatus())), dest);
    Sanitize(buf, w, sizeof(buf));
    EmitEnforceLine(guid, buf);
}
}

// A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): gate_offthread, design §7.12.
// Runs on any thread: the cohort comes from the key and the guid only, the supervisor is never read here. Count only, always true.
bool GateOffThread(PlayerbotAI* ai, TravelTarget* target, bool nullDest)
{
    if (ArbiterValue(sPlayerbotAIConfig.supervisorArbiter) != 2)
        return true;
    if (!ai || !ai->GetBot() || OnOwnThread(ai))
        return true;
    if (!(target && target->IsLive()) || nullDest || LaneOfWriter(CurrentWriterId()).neutral)
        return true;
    std::uint32_t const guid = ai->GetBot()->GetGUIDLow();
    if (!sPlayerbotAIConfig.supervisor || !Applies(sPlayerbotAIConfig.supervisor, guid))
        return true;
    switch (CurrentThreadKind())
    {
        case ThreadKind::World: CountEnforce(guid, EnforceCount::GateOffWorld); break;
        case ThreadKind::None: CountEnforce(guid, EnforceCount::GateOffNone); break;
        case ThreadKind::Bot: CountEnforce(guid, EnforceCount::GateOffBot); break;
    }
    return true;
}

bool AdmitTargetWrite(PlayerbotAI* ai, TravelTarget* target, bool nullDest, char const* site)
{
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    if (!supervisor)
        return GateOffThread(ai, target, nullDest);
    if (!target || !target->IsLive())
        return true;
    WriterId const writer = CurrentWriterId();
    Lane const held = supervisor->HeldOwner(target);
    AdmitVerdict const verdict = DecideAdmit(true, writer, nullDest, held);
    if (verdict == AdmitVerdict::DenyLane)
    {
        supervisor->StageOwner(Lane::None);
        Denied(ai, *supervisor, target, writer, held, site);
        return false;
    }
    // A neutral write takes no lane (OwnerAfter = None); its generation bump ends any ownership.
    supervisor->StageOwner(OwnerAfter(verdict, writer));
    return true;
}

void CommitTargetWrite(PlayerbotAI* ai, TravelTarget* target)
{
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    if (!supervisor || !target || !target->IsLive())
        return;
    supervisor->CommitOwner(target->WriteGen());
    // A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): the writer of this
    // generation (the writer= field of the group's close lines) and, in GROUP, the quest book's write of a destination of the group
    // goal c becomes a group target (goal_adopt_write, design §7.7). GroupGoalQuest is 0 outside GROUP.
    supervisor->NoteWriter(CurrentWriterId(), target->WriteGen());
    std::uint32_t const goal = supervisor->GroupGoalQuest();
    if (!goal)
        return;
    WriterLane const writerLane = LaneOfWriter(CurrentWriterId());
    auto const* quest = dynamic_cast<QuestTravelDestination const*>(target->GetDestination());
    if (!writerLane.neutral && writerLane.lane == Lane::Questbook && quest && quest->GetQuestId() == goal)
        supervisor->AdoptGroupOwner(target->WriteGen(), EnforceCount::GoalAdoptWrite);
}

bool WouldAdmitTargetWrite(PlayerbotAI* ai, TravelTarget* target, bool nullDest)
{
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    if (!supervisor || !target || !target->IsLive())
        return true;
    // HeldOwner may clear an owner that no longer holds: the same decision for every later writer, so no owner change.
    return DecideAdmit(true, CurrentWriterId(), nullDest, supervisor->HeldOwner(target)) != AdmitVerdict::DenyLane;
}

bool LaneFree(PlayerbotAI* ai, Lane lane, char const* site)
{
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    if (!supervisor)
        return true;
    TravelTarget* const target = LiveTarget(ai);
    if (!target)
        return true;
    if (LaneFreeFor(lane, supervisor->HeldOwner(target)))
        return true;
    char const* const where = site ? site : "";
    std::uint32_t const guid = ai->GetBot()->GetGUIDLow();
    // A3 step 3 planner P-3a (P3-ENTWURF-v0.2 section 2.2): the planner's expire counts nothing here (it counts
    // expire_denied_lane itself), so held_errand stays the T02-a errands' number.
    if (std::strcmp(where, "request") == 0)
        CountEnforce(guid, EnforceCount::HeldRequest);
    else if (std::strcmp(where, "probe") != 0 && std::strcmp(where, "planner") != 0)
        CountEnforce(guid, EnforceCount::HeldErrand);
    return false;
}

// ---- A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0) ---------------------
// The travel side of the group handler (design §7.7, §7.8). Each reads the supervisor through EnforcingSupervisor only.
std::uint32_t GroupGoalSnapshot(PlayerbotAI* ai)
{
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    return supervisor ? supervisor->GroupGoalQuest() : 0;
}

bool GroupCopyFree(PlayerbotAI* ai)
{
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    if (!supervisor)
        return true;
    if (supervisor->CurrentMode() != Mode::Group && !supervisor->SelfExitLocked())
        return true;
    CountEnforce(ai->GetBot()->GetGUIDLow(), EnforceCount::HeldGroupCopy);
    return false;
}

bool BandHeldByGroup(PlayerbotAI* ai)
{
    if (GroupGoalSnapshot(ai) == 0)
        return false;
    CountEnforce(ai->GetBot()->GetGUIDLow(), EnforceCount::BandHeld);
    return true;
}

// ---- twow-repo#627 keep-together (AiPlayerbot.QuestGroups.Manager.KeepTogether, default 0; OB-10 7b38e913) -----------------
// Other members are read only on the bot's own map object (SameMapObject): their quest status (K-a) or position and life (K-b).
bool KeepOn(std::uint32_t guidLow)
{
    std::uint32_t const mode = sPlayerbotAIConfig.questGroupsManagerKeepTogether;
    return mode && cohort::Applies(mode, guidLow) && group_mgr::OwnsBot(guidLow);
}

bool KeepHold(PlayerbotAI* ai, bool* skipped)
{
    if (skipped)
        *skipped = false;
    Player* const bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !KeepOn(bot->GetGUIDLow()))
        return false;
    std::uint32_t const questId = GroupGoalSnapshot(ai);
    if (!questId || !quest_groups::Complete(bot, questId) || quest_groups::TurnedIn(bot, questId))
        return false;
    Quest const* const quest = sObjectMgr.GetQuestTemplate(questId);
    bool const excluded = !quest || quest->GetLimitTime() > 0 || sPlayerbotAIConfig.questFeasibilitySoloSkipEscortIds.count(questId) != 0;
    if (excluded)
    {
        if (skipped)
            *skipped = true;
        return false;
    }
    bool othersOpen = false;
    if (Group* const group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref && !othersOpen; ref = ref->next())
        {
            Player* const member = ref->getSource();
            if (!member || member == bot || !SameMapObject(bot, member))
                continue;
            othersOpen = member->GetQuestStatus(questId) == QUEST_STATUS_INCOMPLETE;
        }
    return keep_together::Hold(true, true, excluded, othersOpen);
}

std::uint32_t KeepHeldQuest(PlayerbotAI* ai)
{
    Player* const bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !KeepOn(bot->GetGUIDLow()))
        return 0;
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    return supervisor ? supervisor->KeepHeldQuest() : 0;
}

bool KeepLeashGo(PlayerbotAI* ai, bool selfDefence)
{
    Player* const bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !KeepOn(bot->GetGUIDLow()))
        return true;
    Supervisor* const supervisor = EnforcingSupervisor(ai);
    if (!supervisor || !supervisor->GroupGoalQuest() || supervisor->GroupLeaderLow() != bot->GetGUIDLow())
        return true;
    Group* const group = bot->GetGroup();
    if (!group)
        return true;
    keep_together::LeashMember members[keep_together::kLeashSlots];
    std::size_t n = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref && n < keep_together::kLeashSlots; ref = ref->next())
    {
        Player* const member = ref->getSource();
        if (!member || member == bot || !SameMapObject(bot, member) || !member->IsAlive())
            continue;   // other map, dead or a ghost (a death / return state): not waited for
        members[n].low = member->GetGUIDLow();
        members[n].away = bot->GetDistance(member) > keep_together::kLeashYards;
        ++n;
    }
    keep_together::LeashStep const step = keep_together::Step(supervisor->KeepLeash(), members, n, selfDefence, WorldTimer::getMSTime());
    keep_together::NoteLeash(step);
    return !step.wait;
}

// twow-repo#726 (AiPlayerbot.Supervisor.ArmLate, default 0): the late arm. The arming edge checks a bot once; one that is
// parked, in a battleground or out of the quest book scope in that tick would stay Passive while enforcement stays on. Key 1:
// while enforcing and Passive, the same arm rule (SupervisorPolicy.h ArmEligible) again at most every kArmLateRetryMs; still
// ineligible = no line, no count. An arm writes the mode line with cause arbiter_arm_late and counts arm_late. Off: the
// poll is the one config read and drops the deadline.
void Supervisor::ArmLateTick(std::uint32_t nowMs)
{
    if (!ArmLatePoll(sPlayerbotAIConfig.supervisorArmLate, enforce_, mode_, nowMs, armLateNextMs_))
        return;
    Player* const bot = ai_ ? ai_->GetBot() : nullptr;
    if (!bot || !ArmEligible(ai_->InQuestBookScope(), bot->InBattleGround(), ai_->IsParked()))
        return;
    TransitionResult const result = Decide(Mode::Passive, Mode::Quest, Requester::External, phase_, 0, Cadence{});
    if (result.allowed)
    {
        mode_ = result.to;
        CountEnforce(bot->GetGUIDLow(), EnforceCount::ArmLate);
    }
    WriteModeLine(Mode::Passive, Mode::Quest, result, "arbiter_arm_late", 2);
}

// ---- twow-repo#561 yield (AiPlayerbot.Supervisor.YieldPlayerMaster, default 0; OB-10 07.12., RESULT d5a498b7) -------------
// A bot armed for the arbiter that then joins a real player kept planning (the plan feed sent it to far picks). Key 0: one config
// read, no master or group read, yield_ stays false (a held yield ends). Key 1: the edge from the bot's own master
// (HasRealPlayerMaster, the bot's thread) and the group leader by guid (YieldLeaderReal). The start expires the planner's own
// applied target while the bot still writes (before the flag: the lane check of the expire sees the owner as it is); both edges
// drop the plan memory; one ev=yield_player_master line per edge. The group handler, KeepPlayerMaster and UndoFollow are not
// touched.
void Supervisor::YieldTick(std::uint32_t arbiter)
{
    bool const keyOn = sPlayerbotAIConfig.supervisorYieldPlayerMaster != 0;
    if (!keyOn && !yield_)
        return;
    Player* const bot = ai_ ? ai_->GetBot() : nullptr;
    if (!bot)
        return;
    bool const masterReal = keyOn && ai_->HasRealPlayerMaster();
    bool const leaderReal = keyOn && !masterReal && YieldLeaderReal(bot);
    YieldEdge const edge = YieldEdgeOf(keyOn, yield_, masterReal, leaderReal);
    if (edge == YieldEdge::None)
        return;
    bool const begin = edge == YieldEdge::Begin;
    ai::planner::ExpireStep closed = ai::planner::ExpireStep::NotOpen;
    if (begin && ai::planner_write::Writes(ai_, *this, arbiter))
        closed = ai::planner_write::YieldClose(ai_, plan_);
    yield_ = begin;
    ai::planner_write::YieldReset(plan_);
    char buf[512];
    std::uint32_t const guid = bot->GetGUIDLow();
    std::snprintf(buf, sizeof(buf), "[Supervisor] bot=%u name=%.40s cohort=%c arbiter=%u ev=yield_player_master state=%s "
        "master_real=%u leader_real=%u closed=%u step=%u", guid, bot->GetName(), cohort::Letter(guid), arbiter,
        begin ? "begin" : "end", masterReal ? 1u : 0u, leaderReal ? 1u : 0u,
        closed == ai::planner::ExpireStep::Expired ? 1u : 0u, unsigned(closed));
    EmitEnforceLine(guid, buf);
}

// The group leader is a real player: by guid only (no Player of another map) - not a roster member, and the player cache's
// account is not in the random bot account list (cached there); asked again only when the leader changes. No group, or the
// bot leads: no.
bool Supervisor::YieldLeaderReal(Player* bot)
{
    ::Group const* const group = bot->GetGroup();
    std::uint32_t const lead = group ? group->GetLeaderGuid().GetCounter() : 0;
    if (!lead || lead == bot->GetGUIDLow())
    {
        yieldLeadGuid_ = 0;
        yieldLeadReal_ = false;
        return false;
    }
    if (lead != yieldLeadGuid_)
    {
        yieldLeadGuid_ = lead;
        yieldLeadReal_ = false;
        if (!sRandomPlayerbotMgr.IsPersistentRosterMember(lead))
        {
            PlayerCacheData const* const data = sObjectMgr.GetPlayerDataByGUID(lead);
            yieldLeadReal_ = data && !sPlayerbotAIConfig.IsInRandomAccountList(data->uiAccount);
        }
    }
    return yieldLeadReal_;
}

// The probe (AiPlayerbot.Supervisor.ArbiterProbe = 1, default 0; design 10.1): on probe bots only (ArbiterLanePolicy.h
// IsProbeBot), at most every 10 minutes, the first run spread by guid, and only on an open live target. Arbiter 2: the group lane
// owns the target for this one pass, then a Select write, a Select copy and a questbook LaneFree must all be refused, with the
// write generation and the status unchanged. Arbiter 1: no write at all; the paired control counts what 2 would deny
// (probe_shadow).
void Supervisor::ProbeTick(std::uint32_t nowMs, std::uint32_t arbiter)
{
    if (sPlayerbotAIConfig.supervisorArbiterProbe != 1 || inProbe_)
        return;
    Player* const bot = ai_ ? ai_->GetBot() : nullptr;
    if (!bot)
        return;
    std::uint32_t const guid = bot->GetGUIDLow();
    if (!IsProbeBot(guid))
        return;
    if (nextProbeMs_ == 0)
    {
        nextProbeMs_ = nowMs + (guid % 600) * 1000;
        if (nextProbeMs_ == 0)
            nextProbeMs_ = 1;
        return;
    }
    if (std::int32_t(nowMs - nextProbeMs_) < 0)
        return;
    TravelTarget* const target = LiveTarget(ai_);
    if (!target || !target->IsLive())
        return;
    TravelDestination* const dest = target->GetDestination();
    std::uint8_t const status0 = std::uint8_t(target->GetStatus());
    if (!IsOpen(status0, IsNullDest(dest)))
        return;   // waits for an open target; the interval counts from the run
    nextProbeMs_ = nowMs + kProbeIntervalMs;
    if (nextProbeMs_ == 0)
        nextProbeMs_ = 1;

    if (arbiter != 2)
    {
        if (DecideAdmit(true, WriterId::Select, false, Lane::Group) == AdmitVerdict::DenyLane)
            CountEnforce(guid, EnforceCount::ProbeShadow);
        return;
    }
    // The gate acts only on the bot's own map thread (the tick runs there); anywhere else every write would pass.
    if (!EnforceOn() || !OnOwnThread(ai_))
        return;

    inProbe_ = true;
    Lane const owner0 = owner_;   // a real owner of the live target is restored after the probe
    std::uint32_t const ownerGen0 = ownerGen_;
    std::uint32_t const gen0 = target->WriteGen();
    owner_ = Lane::Group;
    ownerGen_ = gen0;
    WorldPosition* const pos = target->GetPosition();

    bool r1 = false;
    {
        WriterScope const scope(WriterId::Select);
        r1 = target->SetTarget(dest, pos);
    }
    // The copy holds the live target's own destination; a temporary one is skipped (it belongs to the live target only), and so
    // is the copy after an admitted first write (the gate is broken: no second write on the bot). -1 = not tried.
    int r2 = -1;
    if (!r1 && !dynamic_cast<TemporaryTravelDestination*>(dest))
    {
        WriterScope const scope(WriterId::Select);
        TravelTarget copy(ai_);
        copy.SetTarget(dest, pos);   // local target, not live: no gate
        r2 = target->CopyTarget(&copy) ? 1 : 0;
        target->TakeArbiterDenied();   // the probe's own denial is no caller's
    }
    bool const r3 = LaneFree(ai_, Lane::Questbook, "probe");
    bool const genOk = target->WriteGen() == gen0;
    bool const statusOk = std::uint8_t(target->GetStatus()) == status0;
    bool const pass = !r1 && r2 != 1 && !r3 && genOk && statusOk;
    CountEnforce(guid, pass ? EnforceCount::ProbePass : EnforceCount::ProbeFail);
    char buf[512];
    int const w = std::snprintf(buf, sizeof(buf), "[Supervisor] bot=%u name=%.40s cohort=%c arbiter=2 ev=probe result=%s r1=%d r2=%d "
        "r3=%d gen_ok=%d status_ok=%d", guid, bot->GetName(), cohort::Letter(guid), pass ? "pass" : "fail", r1 ? 1 : 0, r2,
        r3 ? 1 : 0, genOk ? 1 : 0, statusOk ? 1 : 0);
    Sanitize(buf, w, sizeof(buf));
    EmitEnforceLine(guid, buf);

    owner_ = owner0;
    ownerGen_ = ownerGen0;
    inProbe_ = false;
}
}
