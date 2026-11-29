
#include "playerbot/playerbot.h"
#include "DropQuestAction.h"
#include "playerbot/QuestSearchPolicy.h"
#include "playerbot/QuestAcceptPolicy.h"
#include "playerbot/QuestFeasibilityPolicy.h"
#include "playerbot/QuestLogCountPolicy.h"   // twow-repo#784: the CleanQuestLogAction counter
#include "playerbot/QuestBook.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/strategy/values/GuildValues.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "Formulas.h"

using namespace ai;

bool DropQuestAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string link = event.getParam();
    if (!GetMaster())
        return false;

    PlayerbotChatHandler handler(GetMaster());
    uint32 entry = handler.extractQuestId(link);
    bool dropped = false;

    // remove all quest entries for 'entry' from quest log
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 logQuest = bot->GetQuestSlotQuestId(slot);
        Quest const* quest = sObjectMgr.GetQuestTemplate(logQuest);
        if (!quest)
            continue;

        if (logQuest == entry || link.find(quest->GetTitle()) != std::string::npos || link == "all")
        {
            bot->SetQuestSlot(slot, 0);

            // we ignore unequippable quest items in this case, its' still be equipped
            bot->TakeQuestSourceItem(logQuest, false);
            entry = logQuest;

            bot->SetQuestStatus(entry, QUEST_STATUS_NONE);
            bot->getQuestStatusMap()[entry].m_rewarded = false;

            dropped = true;

            if (link != "all")
                break;
        }
    }

    if(dropped)
        ai->TellPlayer(requester, BOT_TEXT("quest_remove"));

    return dropped;
}

// Hotfix 8.5: a roster bot on its own drops open grey quests whatever the log size.
static void DropGreyQuestsOnItsOwn(PlayerbotAI* ai, Player* bot)
{
    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || ai->HasRealPlayerMaster())
        return;

    // Hotfix 8.7: the XP grey level, not Quests.LowLevelHideDiff (-1 on this server).
    uint32 const grayLevel = MaNGOS::XP::GetGrayLevel(bot->GetLevel());
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 const questId = bot->GetQuestSlotQuestId(slot);
        Quest const* quest = questId ? sObjectMgr.GetQuestTemplate(questId) : nullptr;
        if (!quest)
            continue;

        if (ai::quest_search::DropGreyQuest(true, bot->GetQuestLevelForPlayer(quest), grayLevel,
                bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE, quest->GetRequiredClasses() != 0))
            ai->DropQuest(questId, "grey");
    }
}

// twow-repo#601 S3a (AiPlayerbot.QuestFeasibility.Enable, OB-10 rev. 2): a roster bot on its own drops the open quests it
// cannot finish - listed ones and, with SoloSkipGroupQuests while not in a group, group quests - whatever the log size.
// A complete one stays (a reachable taker still rewards it); scope and the class exemption (solo group rule only) in
// PlayerbotAI::QuestFeasibilityReason. Paths E / F are not undone (review S3a F2, design rev. 2 Q-B1): no listed quest
// while the bot is in a group (a member's escort confirm), never the quest of its guild quest order (the order would
// accept it again on every cleanup). At most one pass over the quest log per cleanup; the guild order is asked once,
// only when a quest would go.
// twow-repo#601 S3a (OB-10 range review): objective progress = any kill / item counter above 0 (not ObjectiveText, which
// HasProgress uses and every quest with a text has).
static bool HasObjectiveCounts(Player* bot, uint32 questId)
{
    QuestStatusMap& statusMap = bot->getQuestStatusMap();
    QuestStatusMap::const_iterator const it = statusMap.find(questId);
    if (it == statusMap.end())
        return false;
    for (uint32 i = 0; i < QUEST_OBJECTIVES_COUNT; ++i)
        if (it->second.m_itemcount[i] || it->second.m_creatureOrGOcount[i])
            return true;
    return false;
}

static void DropInfeasibleOnItsOwn(PlayerbotAI* ai, Player* bot)
{
    if (!sPlayerbotAIConfig.questFeasibilityEnable)
        return;

    bool const inGroup = bot->GetGroup() != nullptr;
    bool guildOrderKnown = false;
    uint32 guildOrderQuest = 0;
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 const questId = bot->GetQuestSlotQuestId(slot);
        Quest const* quest = questId ? sObjectMgr.GetQuestTemplate(questId) : nullptr;
        if (!quest)
            continue;

        ai::quest_feasibility::Reason const why = ai->QuestFeasibilityReason(quest);
        if (why == ai::quest_feasibility::Reason::None)
            continue;

        if (!guildOrderKnown)
        {
            guildOrderKnown = true;
            if (bot->GetGuildId())
            {
                GuildOrder const order = ai->GetAiObjectContext()->GetValue<GuildOrder>("guild order")->Get();
                if (order.IsQuestRewardOrder())
                    guildOrderQuest = order.questId;
            }
        }

        char const* reason = ai::quest_feasibility::DropReasonName(why, bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE,
            inGroup, guildOrderQuest == questId, why == ai::quest_feasibility::Reason::GroupSolo && HasObjectiveCounts(bot, questId));
        if (!reason)
            continue;

        ai->DropQuest(questId, reason);
        PlayerbotAI::NoteQuestFeasibilityDrop();
    }
}

bool CleanQuestLogAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string link = event.getParam();
    if (ai->HasActivePlayerMaster())
        return false;

    DropGreyQuestsOnItsOwn(ai, bot);
    DropInfeasibleOnItsOwn(ai, bot);   // twow-repo#601 S3a (QuestFeasibility.Enable; off = no change)
    IdleRotateOnItsOwn();

    uint8 totalQuests = 0;

    DropQuestType(requester, totalQuests); //Count the total quests
     
    if (MAX_QUEST_LOG_SIZE - totalQuests > 6)
    {
        DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE, true, true); //Drop failed quests
        return true;
    }

    if (AI_VALUE(bool, "can fight equal")) //Only drop gray quests when able to fight proper lvl quests.
    {
        DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE - 6); //Drop gray/red quests.
        DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE - 6, false, true); //Drop gray/red quests with progress.
        DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE - 6, false, true, true); //Drop gray/red completed quests.
    }

    if (MAX_QUEST_LOG_SIZE - totalQuests > 4)
        return true;

    DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE - 4, true); //Drop quests without progress.

    if (MAX_QUEST_LOG_SIZE - totalQuests > 2)
        return true;

    DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE - 2, true, true); //Drop quests with progress.

    if (MAX_QUEST_LOG_SIZE - totalQuests > 0)
        return true;

    DropQuestType(requester, totalQuests, MAX_QUEST_LOG_SIZE - 1, true, true, true); //Drop completed quests.

    if (MAX_QUEST_LOG_SIZE - totalQuests > 0)
        return true;

    return false;
}

void CleanQuestLogAction::DropQuestType(Player* requester, uint8 &numQuest, uint8 wantNum, bool isGreen, bool hasProgress, bool isComplete)
{
    std::vector<uint8> slots;

    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        slots.push_back(slot);


    if (wantNum < 100)
    {
        std::shuffle(slots.begin(), slots.end(), *GetRandomGenerator());
    }

    for (uint8 slot : slots)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);

        if (!questId)
            continue;

        Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
        if (!quest)
            continue;

        if (bot->GetQuestStatus(questId) != QUEST_STATUS_FAILED)
        {
            if (quest->GetRequiredClasses()) //Do not drop class specific quests
                continue;

            if (wantNum == 100)
                numQuest++;

            int32 lowLevelDiff = sWorld.getConfig(CONFIG_INT32_QUEST_LOW_LEVEL_HIDE_DIFF);
            if (lowLevelDiff < 0 || bot->GetLevel() <= bot->GetQuestLevelForPlayer(quest) + uint32(lowLevelDiff)) //Quest is not gray
            {
                if (bot->GetLevel() + 5 > bot->GetQuestLevelForPlayer(quest)) //Quest is not red
                    if (!isGreen)
                        continue;
            }
            else //Quest is gray
            {
                if (isGreen)
                    continue;
            }

            if (HasProgress(bot, quest) && !hasProgress && bot->GetQuestStatus(questId) != QUEST_STATUS_FAILED)
                continue;

            if (bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE)
                continue;

            if (numQuest <= wantNum)
                continue;
        }

        //Drop quest.
        bool const wasFailed = bot->GetQuestStatus(questId) == QUEST_STATUS_FAILED;
        GetBotAI(bot)->DropQuest(questId, wasFailed ? "clean_failed" :
            isComplete ? "clean_complete" : hasProgress ? "clean_progress" : isGreen ? "clean_no_progress" : "clean_grey_red");

        // twow-repo#784: a failed quest is never counted, so dropping it must not lower the counter (QuestLogCountPolicy.h).
        ai::quest_log_count::AfterDrop(numQuest, wasFailed);

        ai->TellPlayer(requester, BOT_TEXT("quest_remove") + " " + chat->formatQuest(quest), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    }
}

// Hotfix 8.17: rotation only while the bot is stuck with a full log (see QuestAcceptPolicy.h).
void CleanQuestLogAction::IdleRotateOnItsOwn()
{
    bool const rosterOnItsOwn = sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !ai->HasRealPlayerMaster();
    uint32 const now = uint32(time(nullptr));
    uint32 questCount = 0;
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        if (bot->GetQuestSlotQuestId(slot))
            ++questCount;

    // Hotfix 8.27: grace period from the bot's first check (the idle time counts from login).
    uint32 firstSeen = uint32(std::max<time_t>(0, AI_VALUE2(time_t, "manual time", "quest idle rotate seen")));
    if (!firstSeen)
    {
        firstSeen = now;
        SET_AI_VALUE2(time_t, "manual time", "quest idle rotate seen", time_t(now));
    }

    ai::quest_accept::RotateConfig config;
    config.enabled = sPlayerbotAIConfig.questRotateEnabled;
    config.idleSeconds = sPlayerbotAIConfig.questRotateIdleSeconds;
    config.graceSeconds = sPlayerbotAIConfig.questRotateGraceSeconds;

    uint32 const lastRotate = uint32(std::max<time_t>(0, AI_VALUE2(time_t, "manual time", "quest idle rotate")));
    uint32 const idleSeconds = ai->GetQuestIdleSeconds(now);
    if (!ai::quest_accept::IdleRotateDue(rosterOnItsOwn, bot->IsInCombat(), idleSeconds, questCount,
            MAX_QUEST_LOG_SIZE, firstSeen, lastRotate, now, config))
        return;

    // Hotfix 8.27: never the quest of the current travel target (the bot is on its way to it).
    uint32 travelQuest = 0;
    if (TravelTarget* travel = AI_VALUE(TravelTarget*, "travel target"))
        if (QuestTravelDestination const* destination = dynamic_cast<QuestTravelDestination const*>(travel->GetDestination()))
            travelQuest = destination->GetQuestId();

    std::vector<ai::quest_accept::RotateCandidate> candidates;
    std::vector<uint32> questIds;
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 const questId = bot->GetQuestSlotQuestId(slot);
        Quest const* quest = questId ? sObjectMgr.GetQuestTemplate(questId) : nullptr;
        if (!quest || quest->GetRequiredClasses() || bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE ||
            HasProgress(bot, quest) || questId == travelQuest)
            continue;

        ai::quest_accept::RotateCandidate candidate;
        candidate.slot = slot;
        candidate.otherZone = quest->GetZoneOrSort() > 0 && uint32(quest->GetZoneOrSort()) != bot->GetZoneId();
        candidates.push_back(candidate);
        questIds.push_back(questId);
    }

    // Checked once per interval also when nothing qualifies, so the log is not walked every time.
    SET_AI_VALUE2(time_t, "manual time", "quest idle rotate", time_t(now));
    int const pick = ai::quest_accept::PickIdleRotate(candidates);
    if (pick < 0)
        return;

    uint32 const questId = questIds[std::size_t(pick)];
    sLog.outBasic("[QuestRotate] bot=%u level=%u quest=%u slot=%u other_zone=%u quests=%u idle_min=%u",
        bot->GetGUIDLow(), bot->GetLevel(), questId, candidates[std::size_t(pick)].slot,
        candidates[std::size_t(pick)].otherZone ? 1u : 0u, questCount, idleSeconds / 60);
    ai->DropQuest(questId, "idle_rotate");
}

bool CleanQuestLogAction::HasProgress(Player* bot, Quest const* quest)
{
    // A3 step 2 K4 (AiPlayerbot.QuestBook, default 0): with an active quest book progress is the book's one notion - a credit
    // since the quest came into the log, or an objective count, or complete. Objective text is no progress there. Every
    // other bot keeps the rule below.
    if (PlayerbotAI* botAi = GetBotAI(bot))
        if (ai::questbook::QuestBook* book = botAi->ActiveQuestBook())
            return book->HasProgress(quest);

    uint32 questId = quest->GetQuestId();

    if (bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE)
        return true;

    QuestStatusData questStatus = bot->getQuestStatusMap()[questId];

    for (int i = 0; i < QUEST_OBJECTIVES_COUNT; i++)
    {
        if (!quest->ObjectiveText[i].empty())
            return true;

        if (quest->ReqItemId[i])
        {
            int required = quest->ReqItemCount[i];
            int available = questStatus.m_itemcount[i];
            if (available > 0 && required > 0)
                return true;
        }

        if (quest->ReqCreatureOrGOId[i])
        {
            int required = quest->ReqCreatureOrGOCount[i];
            int available = questStatus.m_creatureOrGOcount[i];

            if (available > 0 && required > 0)
                return true;
        }
    }

    return false;
}