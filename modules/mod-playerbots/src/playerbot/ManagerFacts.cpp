#include "playerbot/playerbot.h"
#include "playerbot/ManagerFacts.h"
#include "playerbot/AdhocGroupWorld.h"
#include "playerbot/GroupManagerView.h"   // T30-1: the key of a manager group (ManagedKeyOf)
#include "playerbot/QuestGroupPolicy.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "Group/Group.h"

#include <algorithm>

// A3 step 6 T30-0: every function here runs on the bot's own map thread inside PlayerbotAI::PostManagerStatus and reads only
// that bot: its flags, its travel target, its quest log and its own group's header (id, leader guid, size, type). No member
// list, no other Player*, no other bot's AI (M6; the contract pins it).
namespace ai::manager_facts
{
namespace
{
TravelTarget* Target(PlayerbotAI* ai)
{
    return ai->GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get();
}

// Taxi, teleport, a running S5a band trip or parked (design 3.1 b5; S7 skips the same bots, QuestGroupWorld.cpp Eligible and
// the band-trip test of its scan).
bool Busy(Player* bot, PlayerbotAI* ai)
{
    if (bot->IsTaxiFlying() || bot->IsBeingTeleported() || ai->IsParked())
        return true;
    TravelTarget* const target = Target(ai);
    return target && target->GetBandTripEnd() != 0;
}

// Open objectives of the bot's quest - the rule of QuestGroupWorld.cpp OpenObjectives (S7), for the bot alone (the contract
// pins the two expressions equal); dropOnly = some open objective is an item without a kill.
std::uint32_t OpenObjectives(Quest const* q, QuestStatusData const* st, bool& dropOnly)
{
    if (!q || !st || st->m_rewarded || st->m_status != QUEST_STATUS_INCOMPLETE)
        return 0;
    std::uint32_t open = 0;
    for (std::uint8_t i = 0; i < QUEST_OBJECTIVES_COUNT; ++i)
        if (st->m_itemcount[i] < q->ReqItemCount[i] || st->m_creatureOrGOcount[i] < q->ReqCreatureOrGOCount[i])
        {
            ++open;
            if (q->ReqItemCount[i] && !q->ReqCreatureOrGOCount[i])
                dropOnly = true;
        }
    return open;
}
}

manager_inbox::StatusFlags ReadFlags(Player* bot, PlayerbotAI* ai)
{
    manager_inbox::StatusFlags f;
    f.alliance = bot->GetTeam() == ALLIANCE;
    f.alive = bot->IsAlive();
    // G2 (T30-1): the candidate rule without the ownership test (IsCandidateBot adds "not owned by the manager").
    f.candidate = adhoc_group::CandidateFacts(bot);
    f.inBgQueue = bot->InBattleGroundQueue();
    f.dungeonMap = bot->GetMap()->IsDungeon();
    f.busy = Busy(bot, ai);
    f.startZoneHold = ai::zone_keep::StartZoneHolds(bot, ai);
    return f;
}

manager_inbox::KeyFacts ReadKey(Player* bot)
{
    manager_inbox::KeyFacts k;
    adhoc_group::ObjectiveKey key = adhoc_group::CurrentObjective(bot);
    // T30-1: a member of a manager group reports the group's key (its quest; its objective, none for QUEST), not its travel
    // target's, so the end rules follow the group's quest. The view answers false at once while the manager holds nobody.
    std::uint32_t groupQuest = 0;
    std::int8_t groupObjective = -1;
    Group* const own = bot->GetGroup();
    bool const managed = own && group_mgr::ManagedKeyOf(own->GetId(), groupQuest, groupObjective) && groupQuest;
    if (managed)
    {
        key.questId = groupQuest;
        key.objective = std::uint8_t(groupObjective >= 0 ? groupObjective : 0);
    }
    if (!key.IsValid())
        return k;
    k.questId = key.questId;
    k.objective = managed && groupObjective < 0 ? std::int8_t(-1) : std::int8_t(key.objective);
    QuestStatusData const* st = bot->GetQuestStatusData(key.questId);
    if (!st)
        k.questStatus = manager_inbox::kQuestNone;
    else if (st->m_rewarded)
        k.questStatus = manager_inbox::kQuestRewarded;
    else if (st->m_status == QUEST_STATUS_COMPLETE)
        k.questStatus = manager_inbox::kQuestComplete;
    else if (st->m_status == QUEST_STATUS_INCOMPLETE)
        k.questStatus = manager_inbox::kQuestIncomplete;
    if (k.objective < 0)
    {
        // A QUEST group: progress over every objective (S7 counts any objective's progress); done = the quest complete.
        k.objDone = k.questStatus == manager_inbox::kQuestComplete || k.questStatus == manager_inbox::kQuestRewarded;
        for (std::uint8_t i = 0; i < QUEST_OBJECTIVES_COUNT; ++i)
        {
            adhoc_group::ObjectiveKey part = key;
            part.objective = i;
            k.progress += adhoc_group::ObjectiveCounter(bot, part);
        }
        return k;
    }
    k.objDone = adhoc_group::ObjectiveDone(bot, key);
    k.progress = adhoc_group::ObjectiveCounter(bot, key);
    return k;
}

manager_inbox::EdgeFacts ReadEdge(Player* bot)
{
    manager_inbox::EdgeFacts e;
    e.invite = bot->GetGroupInvite() != nullptr;
    Group* const group = bot->GetGroup();
    if (!group)
        return e;
    e.groupId = group->GetId();
    e.leaderLow = group->GetLeaderGuid().GetCounter();
    e.members = group->GetMembersCount();
    e.leader = group->IsLeader(bot->GetObjectGuid());
    e.raid = group->IsRaidGroup();
    e.bgGroup = group->isBGGroup();
    return e;
}

bool ReadWish(Player* bot, PlayerbotAI* ai, manager_inbox::WishFacts& out)
{
    // The S7 scan's bot rule (QuestGroupWorld.cpp Eligible + "no group" + the band trip), plus parked (design 3.1 busy).
    if (!bot->IsAlive() || bot->GetGroup() || bot->InBattleGround() || bot->InBattleGroundQueue() || bot->GetMap()->IsDungeon() ||
        Busy(bot, ai))
        return false;
    TravelTarget* const target = Target(ai);
    // twow-repo#627 GRP2030 levers 1 and 2 (QuestGroups.Manager.WishScope / DeadQuestEnds, default 0): only for a bot of the
    // manager's cohort (OwnsBot; the other cohort keeps the old wish). Dead quests come from the manager's view (no other bot).
    // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1; QuestGroups.Manager.WishSkipBlocked, default 0): the same binding; the
    // quests the manager blocks for this bot (its view, QuestBlockedForWish) are skipped, so the next waiting quest is the wish.
    bool const owned = (sPlayerbotAIConfig.questGroupsManagerWishScope || sPlayerbotAIConfig.questGroupsManagerDeadQuestEnds ||
        sPlayerbotAIConfig.questGroupsManagerWishSkipBlocked) && group_mgr::OwnsBot(bot->GetGUIDLow());
    bool const scopeAll = owned && sPlayerbotAIConfig.questGroupsManagerWishScope;
    bool const skipDead = owned && sPlayerbotAIConfig.questGroupsManagerDeadQuestEnds;
    bool const skipBlocked = owned && sPlayerbotAIConfig.questGroupsManagerWishSkipBlocked;
    quest_groups::WishPick best;
    bool bestDrop = false;
    for (std::uint16_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        std::uint32_t const questId = bot->GetQuestSlotQuestId(slot);
        Quest const* q = questId ? sObjectMgr.GetQuestTemplate(questId) : nullptr;
        if (!q)
            continue;
        bool const help = quest_groups::IsGroupHelpQuest(q->GetType(), q->GetSuggestedPlayers(), sPlayerbotAIConfig.questGroupsSuggestedPlayers);
        if (!help && (!scopeAll || q->GetType() == quest_groups::QuestTypeDungeon || q->GetType() == quest_groups::QuestTypeRaid ||
            q->GetType() == quest_groups::QuestTypePvp))
            continue;
        if (skipDead && group_mgr::QuestDeadForWish(questId))
            continue;
        if (skipBlocked && group_mgr::QuestBlockedForWish(bot->GetGUIDLow(), questId))
            continue;
        QuestStatusData const* st = bot->GetQuestStatusData(questId);
        bool drop = false;
        quest_groups::QuestFacts f;
        f.incomplete = st && !st->m_rewarded && st->m_status == QUEST_STATUS_INCOMPLETE;
        f.classQuest = q->GetRequiredClasses() != 0;
        f.botLevel = bot->GetLevel();
        f.questLevel = q->GetQuestLevel() > 0 ? std::uint32_t(q->GetQuestLevel()) : f.botLevel;
        f.abandoned = target && target->IsStructurallyAbandoned(questId);
        f.openObjectives = OpenObjectives(q, st, drop);
        // WS30-ELITE-QUEST-01 E3 (QuestElite.Defer, default 0): a waiting scope quest above the bot's wish floor is not its wish, so
        // the bot wishes its next waiting quest (wish_skipped). Key 0: one config read.
        if (sPlayerbotAIConfig.questEliteDefer && quest_groups::Waits(f) && ai->EliteWishSkipped(questId))
            continue;
        // One wish per period: the waiting quest with the most open objectives (F3 (a)); ties keep the earlier log slot. GRP2030
        // WishScope 1: a group-help quest still wins; between normal quests the lowest id (QuestGroupPolicy.h BetterWish).
        if (!quest_groups::Waits(f) || !quest_groups::BetterWish(best, help, f.openObjectives, questId))
            continue;
        best.any = true;
        best.help = help;
        best.open = f.openObjectives;
        best.questId = questId;
        bestDrop = drop;
    }
    if (!best.any)
        return false;
    out = manager_inbox::WishFacts();
    out.questId = best.questId;
    out.openObjectives = best.open;
    out.dropOnly = bestDrop;
    out.level = std::uint8_t(std::min<std::uint32_t>(255, bot->GetLevel()));
    out.mapId = bot->GetMapId();
    out.x = bot->GetPositionX();
    out.y = bot->GetPositionY();
    out.guildId = bot->GetGuildId();
    return true;
}

group_mgr::PlaceFacts ReadPlace(Player* bot)
{
    group_mgr::PlaceFacts p;
    p.mapId = bot->GetMapId();
    p.instanceId = bot->GetInstanceId();
    p.instanceable = bot->GetMap()->Instanceable();
    p.x = bot->GetPositionX();
    p.y = bot->GetPositionY();
    p.z = bot->GetPositionZ();
    return p;
}
}
