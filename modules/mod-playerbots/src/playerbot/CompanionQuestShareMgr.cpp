#include "playerbot/playerbot.h"

#include "playerbot/CompanionQuestShareMgr.h"
#include "playerbot/CompanionQuestSharePolicy.h"
#include "playerbot/PlayerbotDatabaseContract.h"
#include "playerbot/strategy/actions/TalkToQuestGiverAction.h"

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <set>
#include <sstream>

using namespace ai;

namespace
{
char const* const kEventPrefix = "companion_quest_share:";
char const* const kTurnInEventPrefix = "companion_quest_turnin:";
char const* const kDataPrefix = "v=1;ender=";
uint32 const kRetryDelayMs = 5000;
uint32 const kObservationWriteAttempts = 3;

bool IsFoundationQuest(Quest const* quest)
{
    return quest && quest->IsActive() && !quest->IsRepeatable() &&
           !quest->IsAutoComplete() &&
           !quest->HasQuestFlag(QUEST_FLAGS_AUTO_REWARDED);
}

bool IsNativeRewarded(Player const* player, uint32 questId)
{
    QuestStatusData const* status = player ? player->GetQuestStatusData(questId) : nullptr;
    return status && status->m_rewarded;
}

bool HasExactShareDivider(Player const* bot, uint32 ownerGuid, uint32 questId)
{
    return bot && ownerGuid && questId &&
           bot->GetDividerGuid() == ObjectGuid(HIGHGUID_PLAYER, ownerGuid) &&
           bot->GetDividerQuestId() == questId;
}

void ClearExactShareDivider(Player* bot, uint32 ownerGuid, uint32 questId)
{
    if (HasExactShareDivider(bot, ownerGuid, questId))
        bot->ClearDividerGuid();
}

// Positive previous quests are the approved exception. A negative previous
// quest means "this quest must still be active" and remains a live structural
// gate. When positive and negative alternatives coexist, bypassing a positive
// alternative is already sufficient, matching the native OR relationship.
bool SatisfiesNonBypassedPreviousQuest(Player* bot, Quest const* quest)
{
    bool hasPositivePreviousQuest = false;
    bool hasNegativePreviousQuest = false;
    for (int32 previousQuest : quest->prevQuests)
    {
        hasPositivePreviousQuest |= previousQuest > 0;
        hasNegativePreviousQuest |= previousQuest < 0;
    }

    return hasPositivePreviousQuest || !hasNegativePreviousQuest ||
           bot->SatisfyQuestPreviousQuest(quest, false);
}
}

CompanionQuestShareMgr& CompanionQuestShareMgr::instance()
{
    static CompanionQuestShareMgr instance;
    return instance;
}

bool CompanionQuestShareMgr::SupportsQuest(Quest const* quest) const
{
    return IsFoundationQuest(quest);
}

std::string CompanionQuestShareMgr::EventName(uint32 questId) const
{
    return std::string(kEventPrefix) + std::to_string(questId);
}

std::string CompanionQuestShareMgr::TurnInEventName(uint32 questId) const
{
    return std::string(kTurnInEventPrefix) + std::to_string(questId);
}

bool CompanionQuestShareMgr::DecodeEventName(std::string const& event, uint32& questId) const
{
    size_t const prefixLength = std::strlen(kEventPrefix);
    if (event.compare(0, prefixLength, kEventPrefix) != 0 || event.size() == prefixLength)
        return false;

    char* end = nullptr;
    uint64 const value = std::strtoull(event.c_str() + prefixLength, &end, 10);
    if (!end || *end != '\0' || !value || value > std::numeric_limits<uint32>::max())
        return false;

    questId = uint32(value);
    return EventName(questId) == event;
}

std::string CompanionQuestShareMgr::EncodeData(ObjectGuid questEnder) const
{
    return std::string(kDataPrefix) + std::to_string(questEnder.GetRawValue());
}

ObjectGuid CompanionQuestShareMgr::DecodeQuestEnder(std::string const& data) const
{
    if (data.compare(0, std::strlen(kDataPrefix), kDataPrefix) != 0)
        return ObjectGuid();

    char* end = nullptr;
    uint64 raw = std::strtoull(data.c_str() + std::strlen(kDataPrefix), &end, 10);
    if (!end || *end != '\0')
        return ObjectGuid();
    return ObjectGuid(raw);
}

CompanionQuestShareLookup CompanionQuestShareMgr::Lookup(
    uint32 ownerGuid, uint32 botGuid, uint32 questId, CompanionQuestShareRecord& record) const
{
    record = CompanionQuestShareRecord();
    if (!ownerGuid || !botGuid || !questId)
        return CompanionQuestShareLookup::NotFound;

    std::string const event = EventName(questId);
    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT COUNT(*),MAX(`value`),MAX(`data`) FROM ",
        " WHERE `owner`='%u' AND `bot`='%u' AND `event`='%s'");
    auto result = CharacterDatabase.PQuery(sql.c_str(), ownerGuid, botGuid, event.c_str());
    if (!result)
    {
        sLog.outError("[CompanionQuestShare] Ledger lookup failed for owner %u bot %u quest %u.",
            ownerGuid, botGuid, questId);
        return CompanionQuestShareLookup::Error;
    }

    Field* fields = result->Fetch();
    uint32 const rowCount = fields[0].GetUInt32();
    if (!rowCount)
        return CompanionQuestShareLookup::NotFound;
    if (rowCount != 1)
    {
        sLog.outError("[CompanionQuestShare] Ledger key is not unique for owner %u bot %u quest %u.",
            ownerGuid, botGuid, questId);
        return CompanionQuestShareLookup::Error;
    }

    uint32 value = fields[1].GetUInt32();
    if (value < uint32(CompanionQuestShareState::PREPARED) ||
        value > uint32(CompanionQuestShareState::CLOSED_UNPARTICIPATED))
        return CompanionQuestShareLookup::Error;

    char const* data = fields[2].GetString();
    record.state = CompanionQuestShareState(value);
    record.ownerGuid = ownerGuid;
    record.botGuid = botGuid;
    record.questId = questId;
    record.questEnder = DecodeQuestEnder(data ? data : "");
    return CompanionQuestShareLookup::Found;
}

CompanionQuestShareLookup CompanionQuestShareMgr::LookupAnyOwner(
    uint32 botGuid, uint32 questId) const
{
    if (!botGuid || !questId)
        return CompanionQuestShareLookup::NotFound;

    std::string const event = EventName(questId);
    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT COUNT(*) FROM ",
        " WHERE `bot`='%u' AND `event`='%s'");
    auto result = CharacterDatabase.PQuery(sql.c_str(), botGuid, event.c_str());
    if (!result)
    {
        sLog.outError("[CompanionQuestShare] Cross-owner ledger lookup failed for bot %u quest %u.",
            botGuid, questId);
        return CompanionQuestShareLookup::Error;
    }

    // Any prior lifecycle row, including either terminal state, permanently
    // owns this bot/quest pair. This prevents a master change from admitting
    // a second reward lineage under another owner.
    return result->Fetch()[0].GetUInt32() ?
        CompanionQuestShareLookup::Found : CompanionQuestShareLookup::NotFound;
}

CompanionQuestShareLookup CompanionQuestShareMgr::LookupTurnIn(
    uint32 ownerGuid, uint32 questId, ObjectGuid& questEnder) const
{
    questEnder.Clear();
    if (!ownerGuid || !questId)
        return CompanionQuestShareLookup::NotFound;

    std::string const event = TurnInEventName(questId);
    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT COUNT(*),MAX(`value`),MAX(`data`) FROM ",
        " WHERE `owner`='%u' AND `bot`='%u' AND `event`='%s'");
    auto result = CharacterDatabase.PQuery(sql.c_str(), ownerGuid, ownerGuid, event.c_str());
    if (!result)
    {
        sLog.outError("[CompanionQuestShare] Turn-in marker lookup failed for owner %u quest %u.",
            ownerGuid, questId);
        return CompanionQuestShareLookup::Error;
    }

    Field* fields = result->Fetch();
    uint32 const rowCount = fields[0].GetUInt32();
    if (!rowCount)
        return CompanionQuestShareLookup::NotFound;
    if (rowCount != 1 ||
        fields[1].GetUInt32() != uint32(CompanionQuestShareState::PLAYER_REWARDED))
        return CompanionQuestShareLookup::Error;

    char const* data = fields[2].GetString();
    questEnder = DecodeQuestEnder(data ? data : "");
    if (!questEnder)
        return CompanionQuestShareLookup::Error;
    return CompanionQuestShareLookup::Found;
}

bool CompanionQuestShareMgr::LoadPending(
    uint32 botGuid, std::vector<CompanionQuestShareRecord>& records) const
{
    records.clear();
    if (!botGuid)
        return false;

    std::string const countSql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT COUNT(*) FROM ",
        " WHERE `bot`='%u' AND LEFT(`event`,'%u')='%s'"
        " AND `value` IN ('%u','%u','%u')");
    uint32 const prefixLength = uint32(std::strlen(kEventPrefix));
    auto countResult = CharacterDatabase.PQuery(countSql.c_str(),
        botGuid, prefixLength, kEventPrefix,
        uint32(CompanionQuestShareState::PREPARED),
        uint32(CompanionQuestShareState::PARTICIPATING),
        uint32(CompanionQuestShareState::PLAYER_REWARDED));
    if (!countResult)
    {
        sLog.outError("[CompanionQuestShare] Pending-count lookup failed for bot %u.", botGuid);
        return false;
    }

    uint32 const expectedCount = countResult->Fetch()[0].GetUInt32();
    if (!expectedCount)
        return true;

    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT `owner`,`event`,`value`,`data` FROM ",
        " WHERE `bot`='%u' AND LEFT(`event`,'%u')='%s'"
        " AND `value` IN ('%u','%u','%u')");
    auto result = CharacterDatabase.PQuery(sql.c_str(),
        botGuid, prefixLength, kEventPrefix,
        uint32(CompanionQuestShareState::PREPARED),
        uint32(CompanionQuestShareState::PARTICIPATING),
        uint32(CompanionQuestShareState::PLAYER_REWARDED));
    if (!result)
    {
        sLog.outError("[CompanionQuestShare] Pending-row lookup failed for bot %u.", botGuid);
        return false;
    }

    std::set<std::pair<uint32, uint32>> seenKeys;
    do
    {
        Field* fields = result->Fetch();
        uint32 const ownerGuid = fields[0].GetUInt32();
        char const* rawEvent = fields[1].GetString();
        char const* rawData = fields[3].GetString();
        uint32 questId = 0;
        uint32 const rawState = fields[2].GetUInt32();
        if (!ownerGuid || !rawEvent || !DecodeEventName(rawEvent, questId) ||
            !seenKeys.insert(std::make_pair(ownerGuid, questId)).second ||
            (rawState != uint32(CompanionQuestShareState::PREPARED) &&
             rawState != uint32(CompanionQuestShareState::PARTICIPATING) &&
             rawState != uint32(CompanionQuestShareState::PLAYER_REWARDED)))
        {
            sLog.outError("[CompanionQuestShare] Invalid or duplicate pending ledger row for bot %u.",
                botGuid);
            records.clear();
            return false;
        }

        CompanionQuestShareRecord record;
        record.state = CompanionQuestShareState(rawState);
        record.ownerGuid = ownerGuid;
        record.botGuid = botGuid;
        record.questId = questId;
        record.questEnder = DecodeQuestEnder(rawData ? rawData : "");
        records.push_back(record);
    }
    while (result->NextRow());

    if (records.size() != expectedCount)
    {
        sLog.outError("[CompanionQuestShare] Pending ledger changed during load for bot %u.", botGuid);
        records.clear();
        return false;
    }
    return true;
}

bool CompanionQuestShareMgr::StorePrepared(CompanionQuestShareRecord const& record) const
{
    if (!record.ownerGuid || !record.botGuid || !record.questId ||
        record.state != CompanionQuestShareState::PREPARED)
        return false;

    std::string const event = EventName(record.questId);
    std::string const data = EncodeData(record.questEnder);
    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "INSERT INTO ",
        " (`owner`,`bot`,`time`,`validIn`,`event`,`value`,`data`) "
        "VALUES ('%u','%u','%u','%u','%s','%u','%s') "
        // Never let a stale retry overwrite or downgrade a lifecycle row.
        "ON DUPLICATE KEY UPDATE `id`=`id`");

    if (CharacterDatabase.InTransaction())
        return CharacterDatabase.PExecute(sql.c_str(), record.ownerGuid, record.botGuid,
            uint32(std::time(nullptr)), uint32(std::numeric_limits<int32>::max()), event.c_str(),
            uint32(record.state), data.c_str());

    return CharacterDatabase.DirectPExecute(sql.c_str(), record.ownerGuid, record.botGuid,
        uint32(std::time(nullptr)), uint32(std::numeric_limits<int32>::max()), event.c_str(),
        uint32(record.state), data.c_str());
}

bool CompanionQuestShareMgr::TransitionRecord(CompanionQuestShareRecord const& record,
    CompanionQuestShareState expected, CompanionQuestShareState next,
    ObjectGuid questEnder, bool requireNoTurnIn) const
{
    if (!record.ownerGuid || !record.botGuid || !record.questId ||
        expected == next || next == CompanionQuestShareState::NONE)
        return false;

    std::string const event = EventName(record.questId);
    std::string const data = EncodeData(questEnder);
    std::string sql;
    if (requireNoTurnIn)
    {
        std::string const markerEvent = TurnInEventName(record.questId);
        std::string const& table = PlayerbotDatabaseContract::EventStoreTable();
        sql = "UPDATE " + table + " AS participant LEFT JOIN " + table +
            " AS turnin ON turnin.`owner`=participant.`owner`"
            " AND turnin.`bot`=participant.`owner`" 
            " AND turnin.`event`='%s' SET participant.`time`='%u',"
            "participant.`validIn`='%u',participant.`value`='%u',participant.`data`='%s'"
            " WHERE participant.`owner`='%u' AND participant.`bot`='%u'"
            " AND participant.`event`='%s' AND participant.`value`='%u'"
            " AND turnin.`id` IS NULL";
        return CharacterDatabase.DirectPExecute(sql.c_str(), markerEvent.c_str(),
            uint32(std::time(nullptr)), uint32(std::numeric_limits<int32>::max()),
            uint32(next), data.c_str(), record.ownerGuid, record.botGuid,
            event.c_str(), uint32(expected));
    }

    sql = PlayerbotDatabaseContract::EventStoreSql(
        "UPDATE ",
        " SET `time`='%u',`validIn`='%u',`value`='%u',`data`='%s'"
        " WHERE `owner`='%u' AND `bot`='%u' AND `event`='%s' AND `value`='%u'");
    return CharacterDatabase.DirectPExecute(sql.c_str(), uint32(std::time(nullptr)),
        uint32(std::numeric_limits<int32>::max()), uint32(next), data.c_str(),
        record.ownerGuid, record.botGuid, event.c_str(), uint32(expected));
}

bool CompanionQuestShareMgr::IsPending(PlayerbotAI* ai, uint32 questId) const
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !questId)
        return false;

    // Do not depend on a currently live master here. A shared companion that
    // leaves the party or temporarily loses its owner must still be barred
    // from the native independent turn-in path.
    std::string const event = EventName(questId);
    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT COUNT(*),SUM(`value` IN ('%u','%u','%u','%u'))," 
        "SUM(`value` IS NULL OR `value` NOT IN ('%u','%u','%u','%u','%u')) FROM ",
        " WHERE `bot`='%u' AND `event`='%s'");
    auto result = CharacterDatabase.PQuery(sql.c_str(),
        uint32(CompanionQuestShareState::PREPARED),
        uint32(CompanionQuestShareState::PARTICIPATING),
        uint32(CompanionQuestShareState::PLAYER_REWARDED),
        uint32(CompanionQuestShareState::CLOSED_UNPARTICIPATED),
        uint32(CompanionQuestShareState::PREPARED),
        uint32(CompanionQuestShareState::PARTICIPATING),
        uint32(CompanionQuestShareState::PLAYER_REWARDED),
        uint32(CompanionQuestShareState::BOT_REWARDED),
        uint32(CompanionQuestShareState::CLOSED_UNPARTICIPATED),
        bot->GetGUIDLow(), event.c_str());
    if (!result)
        return true;

    Field* fields = result->Fetch();
    uint32 const count = fields[0].GetUInt32();
    if (!count)
        return false;
    return fields[1].GetUInt32() != 0 || fields[2].GetUInt32() != 0;
}

bool CompanionQuestShareMgr::HasLifecycle(PlayerbotAI* ai, uint32 questId) const
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !questId)
        return false;

    // Admission paths are permanently single-lineage. A lookup failure is
    // therefore a denial, and either terminal state still counts as owned.
    return LookupAnyOwner(bot->GetGUIDLow(), questId) !=
        CompanionQuestShareLookup::NotFound;
}

void CompanionQuestShareMgr::ScheduleRetry(Player* bot, uint32 questId)
{
    if (bot)
        ScheduleRetry(bot->GetGUIDLow(), questId);
}

void CompanionQuestShareMgr::ScheduleRetry(uint32 botGuid, uint32 questId)
{
    if (!botGuid)
        return;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    retryDelays[std::make_pair(botGuid, questId)] = kRetryDelayMs;
}

void CompanionQuestShareMgr::ScheduleAcceptRetry(Player* owner, Player* bot, uint32 questId)
{
    if (!owner || !bot || !questId)
        return;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    std::pair<uint32, uint32> const key(bot->GetGUIDLow(), questId);
    liveAcceptRetryOwners[key] = owner->GetGUIDLow();
    retryDelays[key] = kRetryDelayMs;
}

void CompanionQuestShareMgr::CancelRetry(Player* bot, uint32 questId)
{
    if (bot)
    {
        std::lock_guard<std::mutex> guard(retryDelaysMutex);
        std::pair<uint32, uint32> const key(bot->GetGUIDLow(), questId);
        retryDelays.erase(key);
        liveAcceptRetryOwners.erase(key);
    }
}

bool CompanionQuestShareMgr::IsAcceptRetryPending(Player* bot, uint32 questId) const
{
    if (!bot || !questId)
        return false;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    return liveAcceptRetryOwners.find(std::make_pair(bot->GetGUIDLow(), questId)) !=
        liveAcceptRetryOwners.end();
}

bool CompanionQuestShareMgr::HasUncertainAcceptSave(uint32 botGuid, uint32 questId) const
{
    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    return uncertainAcceptSaves.count(std::make_pair(botGuid, questId)) != 0;
}

bool CompanionQuestShareMgr::HasUncertainRewardSave(uint32 botGuid, uint32 questId) const
{
    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    return uncertainRewardSaves.count(std::make_pair(botGuid, questId)) != 0;
}

void CompanionQuestShareMgr::MarkUncertainAcceptSave(Player* bot, uint32 questId)
{
    if (!bot || !questId)
        return;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    std::pair<uint32, uint32> const key(bot->GetGUIDLow(), questId);
    uncertainAcceptSaves.insert(key);
    retryDelays.erase(key);
    liveAcceptRetryOwners.erase(key);
}

void CompanionQuestShareMgr::MarkUncertainRewardSave(Player* bot, uint32 questId)
{
    if (!bot || !questId)
        return;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    std::pair<uint32, uint32> const key(bot->GetGUIDLow(), questId);
    uncertainRewardSaves.insert(key);
    retryDelays.erase(key);
    liveAcceptRetryOwners.erase(key);
}

void CompanionQuestShareMgr::ScheduleObservationRetry(
    uint32 ownerGuid, uint32 questId, ObjectGuid questEnder)
{
    if (!ownerGuid || !questId || !questEnder)
        return;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    std::pair<uint32, uint32> const key(ownerGuid, questId);
    ObservationRetry& retry = observationRetries[key];
    if (!retry.questEnder)
        retry.questEnder = questEnder;
    retry.delay = kRetryDelayMs;
}

void CompanionQuestShareMgr::CancelObservationRetry(uint32 ownerGuid, uint32 questId)
{
    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    observationRetries.erase(std::make_pair(ownerGuid, questId));
}

bool CompanionQuestShareMgr::CanAccept(PlayerbotAI* ai, Player* owner, Quest const* quest) const
{
    return CanAcceptInternal(ai, owner, quest, false);
}

bool CompanionQuestShareMgr::CanAcceptInternal(
    PlayerbotAI* ai, Player* owner, Quest const* quest, bool allowPersistedRecovery) const
{
    if (!ai || !owner)
        return false;

    Player* bot = ai->GetBot();
    if (!bot || ai->IsRealPlayer() || !IsFoundationQuest(quest) ||
        ai->GetMaster() != owner ||
        !IsRealPlayer(owner))
        return false;

    // Every owner-dependent admission read happens only while both objects
    // belong to this map update. PREPARED recovery waits instead of touching
    // an object owned by another map thread.
    if (!bot->IsInMap(owner) || !owner->IsWithinDistInMap(bot, 10.0f))
        return false;

    if (bot->GetDividerGuid() && bot->GetDividerGuid() != owner->GetObjectGuid())
        return false;

    uint32 const questId = quest->GetQuestId();
    if (IsNativeRewarded(bot, questId))
        return false;

    QuestStatus const status = bot->GetQuestStatus(questId);
    bool const alreadyCurrent = status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_COMPLETE;
    if (status != QUEST_STATUS_NONE && (!allowPersistedRecovery || !alreadyCurrent))
        return false;

    bool const canAdd = alreadyCurrent || bot->CanAddQuest(quest, false);
    companion_quest_share::AcceptanceFacts facts;
    facts.questExists = true;
    facts.directPlayerShare = true;
    facts.managedCompanion = true;
    facts.inPlayerParty = owner->GetGroup() && owner->GetGroup() == bot->GetGroup();
    facts.sharerQuestActive = owner->IsCurrentQuest(questId);
    facts.questShareable = owner->CanShareQuest(questId);
    facts.repeatableQuest = quest->IsRepeatable();
    facts.autoCompleteQuest = quest->IsAutoComplete();
    facts.autoRewardedQuest = quest->HasQuestFlag(QUEST_FLAGS_AUTO_REWARDED);
    facts.statusSatisfied = alreadyCurrent || bot->SatisfyQuestStatus(quest, false);
    facts.exclusiveGroupSatisfied = alreadyCurrent || bot->SatisfyQuestExclusiveGroup(quest, false);
    facts.classSatisfied = alreadyCurrent || bot->SatisfyQuestClass(quest, false);
    facts.raceAndFactionSatisfied = alreadyCurrent || bot->SatisfyQuestRace(quest, false);
    facts.levelRangeSatisfied = alreadyCurrent ||
        ((!quest->GetMaxLevel() || quest->GetMaxLevel() >= bot->GetLevel()) &&
         bot->SatisfyQuestLevel(quest, false));
    facts.skillSatisfied = alreadyCurrent || bot->SatisfyQuestSkill(quest, false);
    facts.conditionSatisfied = alreadyCurrent || bot->SatisfyQuestCondition(quest, false);
    facts.reputationSatisfied = alreadyCurrent || bot->SatisfyQuestReputation(quest, false);
    facts.previousQuestSatisfied = alreadyCurrent || bot->SatisfyQuestPreviousQuest(quest, false);
    facts.nonBypassedPreviousQuestSatisfied = alreadyCurrent ||
        SatisfiesNonBypassedPreviousQuest(bot, quest);
    facts.timedQuestSatisfied = alreadyCurrent || bot->SatisfyQuestTimed(quest, false);
    facts.nextChainSatisfied = alreadyCurrent || bot->SatisfyQuestNextChain(quest, false);
    facts.previousChainSatisfied = alreadyCurrent || bot->SatisfyQuestPrevChain(quest, false);
    facts.activeContent = quest->IsActive();
    facts.challengeModeSatisfied = alreadyCurrent || bot->SatisfyQuestChallenges(quest, false);
    facts.questLogHasSpace = alreadyCurrent || bot->SatisfyQuestLog(false);
    // CanAddQuest is the public source-item-capacity contract; the separate
    // log fact above preserves the more precise denial in the pure policy.
    facts.sourceItemCapacitySatisfied = canAdd;

    return companion_quest_share::EvaluateAcceptance(facts).Allowed() &&
           canAdd;
}

bool CompanionQuestShareMgr::RestoreAcceptedQuest(PlayerbotAI* ai, Player* owner, Quest const* quest) const
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !owner || !quest)
        return false;

    uint32 const questId = quest->GetQuestId();
    bool const newlyAdded = bot->GetQuestStatus(questId) == QUEST_STATUS_NONE;

    if (newlyAdded)
    {
        if (!bot->CanAddQuest(quest, false))
            return false;

        // The durable PREPARED row is proof that this direct player share was
        // authorized. Passing the owner preserves the native shared-timed-
        // quest contract by copying the owner's remaining timer. AddQuest
        // does not call creature/gameobject accept hooks for a player giver
        // (DB start scripts retain their native shared-quest behavior).
        bot->AddQuest(quest, owner);
    }

    if (bot->GetQuestStatus(questId) == QUEST_STATUS_NONE)
        return false;

    // These are the native post-AddQuest steps from AcceptQuestShareAction.
    // They must precede the bot save and the durable PARTICIPATING state so a
    // PREPARED recovery cannot strand a partially accepted quest.
    if (bot->CanCompleteQuest(questId))
        bot->CompleteQuest(questId);

    if (newlyAdded && quest->GetSrcSpell() > 0)
    {
        bot->CastSpell(bot, quest->GetSrcSpell(),
#ifdef MANGOS
            true
#endif
#ifdef CMANGOS
            (uint32)0
#endif
        );
    }

    return true;
}

bool CompanionQuestShareMgr::Accept(PlayerbotAI* ai, Player* owner, Quest const* quest,
    bool* newlyParticipating)
{
    return AcceptInternal(ai, owner, quest, false, newlyParticipating);
}

bool CompanionQuestShareMgr::AcceptInternal(PlayerbotAI* ai, Player* owner, Quest const* quest,
    bool allowLiveRetry, bool* newlyParticipating)
{
    if (newlyParticipating)
        *newlyParticipating = false;

    if (!ai || !owner || !IsFoundationQuest(quest))
        return false;

    Player* bot = ai->GetBot();
    if (!bot)
        return false;

    uint32 const ownerGuid = owner->GetGUIDLow();
    uint32 const botGuid = bot->GetGUIDLow();
    uint32 const questId = quest->GetQuestId();
    if (HasUncertainAcceptSave(botGuid, questId))
    {
        // SaveToDB already consumed this Player incarnation's dirty flags and
        // reported a failed commit. Only a database reload can safely tell us
        // whether to restore or advance this PREPARED record.
        CancelRetry(bot, questId);
        return false;
    }

    CompanionQuestShareRecord record;
    CompanionQuestShareLookup const lookup = Lookup(ownerGuid, botGuid, questId, record);
    if (lookup == CompanionQuestShareLookup::Error)
    {
        if (allowLiveRetry ||
            (bot->GetDividerGuid() == owner->GetObjectGuid() &&
             bot->GetDividerQuestId() == questId &&
             CanAcceptInternal(ai, owner, quest, false)))
            ScheduleAcceptRetry(owner, bot, questId);
        // A failed lookup cannot distinguish "no PREPARED row" from an
        // earlier successful write whose response was lost. Always arm a
        // ledger reconciliation as the durable recovery path as well.
        ScheduleRetry(bot, 0);
        return false;
    }
    if (lookup == CompanionQuestShareLookup::NotFound)
    {
        CompanionQuestShareLookup const anyOwnerLookup = LookupAnyOwner(botGuid, questId);
        if (anyOwnerLookup == CompanionQuestShareLookup::Error)
        {
            if (allowLiveRetry ||
                (bot->GetDividerGuid() == owner->GetObjectGuid() &&
                 bot->GetDividerQuestId() == questId &&
                 CanAcceptInternal(ai, owner, quest, false)))
                ScheduleAcceptRetry(owner, bot, questId);
            ScheduleRetry(bot, 0);
            return false;
        }
        if (anyOwnerLookup == CompanionQuestShareLookup::Found)
        {
            // A former owner already established the only permitted lineage
            // for this bot/quest pair, even if that row is terminal.
            CancelRetry(bot, questId);
            return false;
        }
    }
    if (record.state == CompanionQuestShareState::BOT_REWARDED)
    {
        CancelRetry(bot, questId);
        return false;
    }
    if (record.state == CompanionQuestShareState::CLOSED_UNPARTICIPATED)
    {
        CancelRetry(bot, questId);
        return false;
    }
    if (record.state == CompanionQuestShareState::PARTICIPATING)
    {
        CancelRetry(bot, questId);
        bool const accepted = CanAcceptInternal(ai, owner, quest, true);
        if (accepted)
            ClearExactShareDivider(bot, ownerGuid, questId);
        return accepted;
    }
    if (record.state == CompanionQuestShareState::PLAYER_REWARDED)
    {
        CancelRetry(bot, questId);
        return false;
    }

    bool const persistedRecovery = record.state == CompanionQuestShareState::PREPARED;
    bool preparedDurable = persistedRecovery;
    if (preparedDurable)
        CancelRetry(bot, questId);

    if (!persistedRecovery &&
        (bot->GetQuestStatus(questId) != QUEST_STATUS_NONE ||
         (!allowLiveRetry &&
          (bot->GetDividerGuid() != owner->GetObjectGuid() ||
           bot->GetDividerQuestId() != questId))))
    {
        if (allowLiveRetry)
            CancelRetry(bot, questId);
        return false;
    }
    if (!CanAcceptInternal(ai, owner, quest, persistedRecovery))
    {
        if (allowLiveRetry)
            CancelRetry(bot, questId);
        if (preparedDurable)
            ScheduleRetry(bot, 0);
        return false;
    }

    auto retryAccept = [&]()
    {
        // Once a StorePrepared attempt has happened, its outcome can be
        // uncertain even when preparedDurable has not yet been verified.
        // A general scan is safe when no row exists and recovers it when it
        // does; the live token merely preserves the still-valid offer path.
        ScheduleRetry(bot, 0);
        if (preparedDurable)
            return false;
        else
            ScheduleAcceptRetry(owner, bot, questId);
        return false;
    };

    record.ownerGuid = ownerGuid;
    record.botGuid = botGuid;
    record.questId = questId;
    record.questEnder = ObjectGuid();

    companion_quest_share::LifecycleDecision transition =
        companion_quest_share::OnSharePrepared(record.state);
    if (transition.persistState)
    {
        record.state = transition.nextState;
        if (!StorePrepared(record))
            return retryAccept();

        CompanionQuestShareRecord persisted;
        if (Lookup(ownerGuid, botGuid, questId, persisted) != CompanionQuestShareLookup::Found ||
            persisted.state != CompanionQuestShareState::PREPARED)
            return retryAccept();

        // PREPARED is now the durable authorization. The ephemeral offer
        // token has served its only purpose and must not outlive this point;
        // all later repair is reconstructed by the general ledger reconcile.
        preparedDurable = true;
        CancelRetry(bot, questId);
        ClearExactShareDivider(bot, ownerGuid, questId);
    }

    if (!RestoreAcceptedQuest(ai, owner, quest))
        return retryAccept();
    if (!bot->SaveToDB(true, true, true))
    {
        sLog.outError("[CompanionQuestShare] Bot %u quest %u acceptance save is uncertain; quarantining this Player instance until reload.",
            botGuid, questId);
        MarkUncertainAcceptSave(bot, questId);
        return false;
    }

    transition = companion_quest_share::OnParticipationPersisted(record.state);
    if (!transition.persistState)
    {
        CancelRetry(bot, questId);
        return record.state == CompanionQuestShareState::PARTICIPATING;
    }

    record.state = transition.nextState;
    if (!TransitionRecord(record, CompanionQuestShareState::PREPARED,
            CompanionQuestShareState::PARTICIPATING, ObjectGuid(), true))
        return retryAccept();

    CompanionQuestShareRecord persisted;
    CompanionQuestShareLookup const persistedLookup =
        Lookup(ownerGuid, botGuid, questId, persisted);
    if (persistedLookup != CompanionQuestShareLookup::Found ||
        persisted.state != CompanionQuestShareState::PARTICIPATING)
        return retryAccept();

    CancelRetry(bot, questId);
    ClearExactShareDivider(bot, ownerGuid, questId);
    if (newlyParticipating)
        *newlyParticipating = true;
    return true;
}

bool CompanionQuestShareMgr::PersistPlayerRewardObservation(
    uint32 ownerGuid, uint32 questId, ObjectGuid questEnder) const
{
    companion_quest_share::LifecycleDecision const transition =
        companion_quest_share::OnPlayerRewardObserved(
            CompanionQuestShareState::PARTICIPATING, true);
    if (!transition.persistState || transition.nextState != CompanionQuestShareState::PLAYER_REWARDED)
        return false;

    if (CharacterDatabase.InTransaction())
        return false;

    std::string const event = EventName(questId);
    std::string const markerEvent = TurnInEventName(questId);
    std::string const data = EncodeData(questEnder);
    uint32 const now = uint32(std::time(nullptr));
    uint32 const validIn = uint32(std::numeric_limits<int32>::max());

    std::string const& table = PlayerbotDatabaseContract::EventStoreTable();
    std::ostringstream markerSql;
    markerSql << "INSERT INTO " << table
        << " (`owner`,`bot`,`time`,`validIn`,`event`,`value`,`data`) SELECT '"
        << ownerGuid << "','" << ownerGuid << "','" << now << "','" << validIn
        << "','" << markerEvent << "','"
        << uint32(CompanionQuestShareState::PLAYER_REWARDED) << "','" << data
        << "' WHERE EXISTS (SELECT 1 FROM " << table
        << " AS candidate WHERE candidate.`owner`='" << ownerGuid
        << "' AND candidate.`event`='" << event
        << "' AND candidate.`value` IN ('"
        << uint32(CompanionQuestShareState::PREPARED) << "','"
        << uint32(CompanionQuestShareState::PARTICIPATING) << "','"
        << uint32(CompanionQuestShareState::PLAYER_REWARDED)
        // Ordinary player turn-ins have no candidate and therefore create no
        // marker. Replays retain the first verified ender as canonical proof.
        << "')) ON DUPLICATE KEY UPDATE `id`=`id`";

    std::ostringstream participantSql;
    participantSql << "UPDATE " << table << " AS participant JOIN " << table
        << " AS turnin ON turnin.`owner`=participant.`owner`"
        << " AND turnin.`bot`=participant.`owner` AND turnin.`event`='"
        << markerEvent << "' SET participant.`time`='" << now
        << "',participant.`validIn`='" << validIn
        << "',participant.`value`=CASE WHEN participant.`value`='"
        << uint32(CompanionQuestShareState::PREPARED) << "' THEN '"
        << uint32(CompanionQuestShareState::CLOSED_UNPARTICIPATED) << "' ELSE '"
        << uint32(transition.nextState)
        << "' END,participant.`data`=turnin.`data` WHERE participant.`owner`='"
        << ownerGuid << "' AND participant.`event`='" << event
        << "' AND participant.`value` IN ('"
        << uint32(CompanionQuestShareState::PREPARED) << "','"
        << uint32(CompanionQuestShareState::PARTICIPATING) << "')";

    bool rollbackSucceeded = true;
    bool const committed = CharacterDatabase.DirectTransaction(
        [&](SqlConnection& connection) -> bool
        {
            return connection.Execute(markerSql.str().c_str()) &&
                   connection.Execute(participantSql.str().c_str());
        }, &rollbackSucceeded);
    if (!committed && !rollbackSucceeded)
        sLog.outError("[CompanionQuestShare] Rollback failed for owner %u quest %u reward observation.",
            ownerGuid, questId);

    // DirectTransaction checks BEGIN and holds one connection lock across
    // both statements and COMMIT. A committed marker therefore crosses the
    // durability boundary with every participant snapshot.
    return committed;
}

bool CompanionQuestShareMgr::WakeRewardRetries(uint32 ownerGuid, uint32 questId)
{
    std::string const event = EventName(questId);
    std::string const sql = PlayerbotDatabaseContract::EventStoreSql(
        "SELECT `bot` FROM ",
        " WHERE `owner`='%u' AND `event`='%s' AND `value` IN ('%u','%u')"
        " UNION ALL SELECT 0");
    auto result = CharacterDatabase.PQuery(sql.c_str(), ownerGuid, event.c_str(),
        uint32(CompanionQuestShareState::PREPARED),
        uint32(CompanionQuestShareState::PLAYER_REWARDED));
    if (!result)
        return false;

    do
    {
        uint32 const botGuid = result->Fetch()[0].GetUInt32();
        if (botGuid)
            ScheduleRetry(botGuid, questId);
    }
    while (result->NextRow());
    return true;
}

bool CompanionQuestShareMgr::ObservePlayerReward(Player* owner, uint32 questId, ObjectGuid questEnder)
{
    Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
    if (!owner || !IsRealPlayer(owner) || !questEnder || !IsFoundationQuest(quest) ||
        !owner->GetQuestRewardStatus(questId))
        return false;

    uint32 const ownerGuid = owner->GetGUIDLow();
    // Try synchronously first so the common path crosses the marker barrier
    // before leaving the verified post-handler observation. A delayed retry
    // remains safe: after the player reward, normal admission no longer sees
    // an active/shareable owner quest, and PREPARED->PARTICIPATING also
    // rejects an already-persisted marker.
    for (uint32 attempt = 0; attempt < kObservationWriteAttempts; ++attempt)
        if (PersistPlayerRewardObservation(ownerGuid, questId, questEnder))
        {
            if (WakeRewardRetries(ownerGuid, questId))
                CancelObservationRetry(ownerGuid, questId);
            else
                ScheduleObservationRetry(ownerGuid, questId, questEnder);
            return true;
        }

    sLog.outError("[CompanionQuestShare] Failed to persist player reward observation for owner %u quest %u.",
        ownerGuid, questId);
    ScheduleObservationRetry(ownerGuid, questId, questEnder);
    return false;
}

void CompanionQuestShareMgr::UpdateOwner(Player* owner, uint32 elapsed)
{
    if (!owner || !IsRealPlayer(owner))
        return;

    uint32 const ownerGuid = owner->GetGUIDLow();
    std::vector<std::pair<uint32, ObjectGuid>> due;
    {
        std::lock_guard<std::mutex> guard(retryDelaysMutex);
        auto it = observationRetries.lower_bound(std::make_pair(ownerGuid, uint32(0)));
        while (it != observationRetries.end() && it->first.first == ownerGuid)
        {
            if (it->second.delay > elapsed)
                it->second.delay -= elapsed;
            else
            {
                it->second.delay = kRetryDelayMs;
                due.push_back(std::make_pair(it->first.second, it->second.questEnder));
            }
            ++it;
        }
    }

    for (auto const& entry : due)
    {
        uint32 const questId = entry.first;
        Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
        if (!IsFoundationQuest(quest) || !owner->GetQuestRewardStatus(questId))
        {
            CancelObservationRetry(ownerGuid, questId);
            continue;
        }

        if (PersistPlayerRewardObservation(ownerGuid, questId, entry.second))
        {
            if (WakeRewardRetries(ownerGuid, questId))
                CancelObservationRetry(ownerGuid, questId);
        }
    }
}

bool CompanionQuestShareMgr::Reward(PlayerbotAI* ai, Player* owner, uint32 questId)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !owner || ai->GetMaster() != owner || !IsRealPlayer(owner))
        return false;

    return RewardInternal(ai, owner->GetGUIDLow(), questId);
}

bool CompanionQuestShareMgr::RewardInternal(PlayerbotAI* ai, uint32 ownerGuid, uint32 questId)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
    if (!bot || !ownerGuid || !IsFoundationQuest(quest))
        return false;

    uint32 const botGuid = bot->GetGUIDLow();

    if (HasUncertainRewardSave(botGuid, questId))
    {
        CancelRetry(bot, questId);
        return false;
    }

    auto retry = [&]()
    {
        ScheduleRetry(bot, questId);
        return false;
    };

    CompanionQuestShareRecord record;
    CompanionQuestShareLookup const lookup = Lookup(ownerGuid, botGuid, questId, record);
    if (lookup == CompanionQuestShareLookup::Error)
        return retry();
    if (lookup == CompanionQuestShareLookup::NotFound)
    {
        CancelRetry(bot, questId);
        return false;
    }
    // Retries and bot-owned NPC interactions may deliver only a transition
    // already persisted by ObservePlayerReward. They can never manufacture
    // the player's turn-in or replace its quest ender.
    if (record.state != CompanionQuestShareState::PLAYER_REWARDED)
    {
        if (record.state == CompanionQuestShareState::PARTICIPATING)
            return retry();
        CancelRetry(bot, questId);
        return false;
    }

    bool const botNativeRewarded = IsNativeRewarded(bot, questId);
    companion_quest_share::LifecycleDecision transition =
        companion_quest_share::EvaluateRewardDelivery(record.state, botNativeRewarded, true);

    if (!botNativeRewarded && !transition.attemptReward)
        return retry();

    if (botNativeRewarded)
    {
        if (bot->GetQuestStatus(questId) != QUEST_STATUS_NONE)
            bot->SetQuestStatus(questId, QUEST_STATUS_NONE);
    }
    else
    {
        WorldObject* rewardSource = nullptr;
        if (record.questEnder)
            rewardSource = (WorldObject*)bot->GetObjectByTypeMask(record.questEnder, TYPEMASK_CREATURE_OR_GAMEOBJECT);
        // RewardQuest derives scripts, spell caster, mail sender and audit
        // provenance from this object. Never substitute the owner: wait until
        // the persisted real quest ender is live on the companion's map.
        if (!rewardSource || !bot->IsInMap(rewardSource))
            return retry();

        TalkToQuestGiverAction rewardAction(ai);
        if (!rewardAction.RewardCompanionQuest(quest, rewardSource))
            return retry();
    }

    if (!bot->SaveToDB(true, true, true))
    {
        sLog.outError("[CompanionQuestShare] Bot %u quest %u reward save is uncertain; quarantining this Player instance until reload.",
            botGuid, questId);
        MarkUncertainRewardSave(bot, questId);
        return false;
    }

    transition = companion_quest_share::OnRewardAttempted(
        CompanionQuestShareState::PLAYER_REWARDED, true);
    record.state = transition.nextState;
    if (!transition.persistState ||
        !TransitionRecord(record, CompanionQuestShareState::PLAYER_REWARDED,
            CompanionQuestShareState::BOT_REWARDED, record.questEnder, false))
        return retry();

    CompanionQuestShareRecord persisted;
    if (Lookup(ownerGuid, botGuid, questId, persisted) != CompanionQuestShareLookup::Found ||
        persisted.state != CompanionQuestShareState::BOT_REWARDED)
        return retry();

    CancelRetry(bot, questId);
    return true;
}

bool CompanionQuestShareMgr::Reconcile(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    Player* currentOwner = ai ? ai->GetMaster() : nullptr;
    if (!bot || !currentOwner || ai->GetMaster() != currentOwner ||
        !IsRealPlayer(currentOwner))
        return false;

    uint32 const botGuid = bot->GetGUIDLow();
    uint32 const currentOwnerGuid = currentOwner->GetGUIDLow();
    std::vector<CompanionQuestShareRecord> records;
    if (!LoadPending(botGuid, records))
        return false;

    bool reconciled = true;

    for (CompanionQuestShareRecord record : records)
    {
        uint32 const questId = record.questId;

        Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
        if (!IsFoundationQuest(quest))
        {
            sLog.outError("[CompanionQuestShare] Pending owner %u bot %u quest %u is no longer supported.",
                record.ownerGuid, botGuid, questId);
            continue;
        }

        bool const belongsToCurrentOwner = record.ownerGuid == currentOwnerGuid;

        if (record.state == CompanionQuestShareState::PREPARED)
        {
            ObjectGuid markerEnder;
            CompanionQuestShareLookup const markerLookup =
                LookupTurnIn(record.ownerGuid, questId, markerEnder);
            if (markerLookup == CompanionQuestShareLookup::Error)
            {
                reconciled = false;
                continue;
            }

            if (markerLookup == CompanionQuestShareLookup::Found)
            {
                // PREPARED is intentionally not participation. Once the
                // player's durable turn-in barrier exists, never add or
                // silently reward this quest. Retain a terminal blocking row
                // so the bot cannot independently turn it in later.
                if (!TransitionRecord(record, CompanionQuestShareState::PREPARED,
                        CompanionQuestShareState::CLOSED_UNPARTICIPATED,
                        markerEnder, false))
                {
                    reconciled = false;
                    continue;
                }

                CompanionQuestShareRecord closed;
                if (Lookup(record.ownerGuid, botGuid, questId, closed) !=
                        CompanionQuestShareLookup::Found ||
                    closed.state != CompanionQuestShareState::CLOSED_UNPARTICIPATED)
                {
                    reconciled = false;
                    continue;
                }

                sLog.outError("[CompanionQuestShare] Closed unparticipated owner %u bot %u quest %u after player turn-in.",
                    record.ownerGuid, botGuid, questId);
                CancelRetry(bot, questId);
                continue;
            }

            // A PREPARED row is owner-scoped authorization. A new master may
            // deliver an old owner's already-qualified reward below, but may
            // never turn that old authorization into participation.
            if (!belongsToCurrentOwner)
                continue;

            if (HasUncertainAcceptSave(botGuid, questId))
                continue;

            if (!CanAcceptInternal(ai, currentOwner, quest, true))
            {
                reconciled = false;
                continue;
            }

            if (!RestoreAcceptedQuest(ai, currentOwner, quest))
            {
                reconciled = false;
                continue;
            }
            if (!bot->SaveToDB(true, true, true))
            {
                sLog.outError("[CompanionQuestShare] Bot %u quest %u recovery save is uncertain; quarantining this Player instance until reload.",
                    botGuid, questId);
                MarkUncertainAcceptSave(bot, questId);
                continue;
            }
            companion_quest_share::LifecycleDecision transition =
                companion_quest_share::OnParticipationPersisted(record.state);
            record.state = transition.nextState;
            if (!transition.persistState ||
                !TransitionRecord(record, CompanionQuestShareState::PREPARED,
                    CompanionQuestShareState::PARTICIPATING, ObjectGuid(), true))
            {
                reconciled = false;
                continue;
            }

            CompanionQuestShareRecord persisted;
            CompanionQuestShareLookup const persistedLookup =
                Lookup(record.ownerGuid, botGuid, questId, persisted);
            if (persistedLookup != CompanionQuestShareLookup::Found)
            {
                reconciled = false;
                continue;
            }
            if (persisted.state == CompanionQuestShareState::PREPARED)
            {
                // The marker may have won between the bot save and this
                // conditional transition. The next pass closes PREPARED.
                reconciled = false;
                continue;
            }
            record = persisted;
            CancelRetry(bot, questId);
        }

        if (record.state == CompanionQuestShareState::PARTICIPATING)
        {
            ObjectGuid markerEnder;
            CompanionQuestShareLookup const markerLookup =
                LookupTurnIn(record.ownerGuid, questId, markerEnder);
            if (markerLookup == CompanionQuestShareLookup::Error)
            {
                reconciled = false;
                continue;
            }

            if (markerLookup == CompanionQuestShareLookup::Found)
            {
                if (!TransitionRecord(record, CompanionQuestShareState::PARTICIPATING,
                        CompanionQuestShareState::PLAYER_REWARDED,
                        markerEnder, false))
                {
                    reconciled = false;
                    continue;
                }

                CompanionQuestShareRecord persisted;
                if (Lookup(record.ownerGuid, botGuid, questId, persisted) !=
                        CompanionQuestShareLookup::Found)
                {
                    reconciled = false;
                    continue;
                }
                record = persisted;
            }
            else if (belongsToCurrentOwner && bot->IsInMap(currentOwner) &&
                     currentOwner->GetQuestRewardStatus(questId))
            {
                // This can occur only if the process stopped after the native
                // player reward became durable but before the marker
                // transaction began. The actual ender is unknowable after a
                // restart, so fail closed and make the divergence explicit.
                sLog.outError("[CompanionQuestShare] Owner %u is rewarded for quest %u but bot %u has PARTICIPATING without a turn-in marker; manual recovery is required.",
                    record.ownerGuid, questId, botGuid);
            }
        }

        if (record.state == CompanionQuestShareState::PLAYER_REWARDED)
            RewardInternal(ai, record.ownerGuid, questId);
    }

    return reconciled;
}

void CompanionQuestShareMgr::Update(PlayerbotAI* ai, uint32 elapsed)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    Player* owner = ai ? ai->GetMaster() : nullptr;
    if (!bot || !owner || !IsRealPlayer(owner))
        return;

    uint32 const botGuid = bot->GetGUIDLow();
    uint32 const ownerGuid = owner->GetGUIDLow();
    std::vector<uint32> dueQuestIds;
    std::map<uint32, uint32> dueAcceptOwners;
    bool runReconcile = false;
    {
        std::lock_guard<std::mutex> guard(retryDelaysMutex);
        auto initialized = initializedBotOwners.find(botGuid);
        if (initialized == initializedBotOwners.end() || initialized->second != ownerGuid)
        {
            initializedBotOwners[botGuid] = ownerGuid;
            runReconcile = true;
        }

        auto entry = retryDelays.lower_bound(std::make_pair(botGuid, uint32(0)));
        while (entry != retryDelays.end() && entry->first.first == botGuid)
        {
            if (entry->second > elapsed)
                entry->second -= elapsed;
            else
            {
                entry->second = kRetryDelayMs;
                dueQuestIds.push_back(entry->first.second);
                auto liveAccept = liveAcceptRetryOwners.find(entry->first);
                if (liveAccept != liveAcceptRetryOwners.end())
                    dueAcceptOwners[entry->first.second] = liveAccept->second;
                else if (entry->first.second == 0)
                    runReconcile = true;
            }
            ++entry;
        }
    }

    for (uint32 questId : dueQuestIds)
    {
        if (!questId)
            continue;

        auto liveAccept = dueAcceptOwners.find(questId);
        if (liveAccept == dueAcceptOwners.end())
        {
            // A durable wake-up may belong to a former owner. Scan the
            // bot-wide ledger and dispatch with each record's persisted
            // owner instead of guessing from the current master.
            runReconcile = true;
            continue;
        }

        if (liveAccept->second != ownerGuid ||
            bot->GetDividerGuid() != owner->GetObjectGuid() ||
            bot->GetDividerQuestId() != questId)
        {
            ClearExactShareDivider(bot, liveAccept->second, questId);
            CancelRetry(bot, questId);
            continue;
        }

        Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
        if (!IsFoundationQuest(quest))
        {
            ClearExactShareDivider(bot, liveAccept->second, questId);
            CancelRetry(bot, questId);
            continue;
        }

        bool newlyParticipating = false;
        if (AcceptInternal(ai, owner, quest, true, &newlyParticipating))
        {
            if (newlyParticipating)
            {
                owner->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_ACCEPT_QUEST);
                sPlayerbotAIConfig.logEvent(ai, "AcceptQuestShareAction",
                    quest->GetTitle(), std::to_string(questId));
            }
        }
        else if (!IsAcceptRetryPending(bot, questId))
        {
            // The retry reached a terminal denial. Release only the offer it
            // was carrying; a transient DB failure keeps the retry entry and
            // therefore keeps the exact divider proof alive.
            ClearExactShareDivider(bot, liveAccept->second, questId);
            if (!IsPending(ai, questId))
                owner->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_CANT_TAKE_QUEST);
        }
    }

    if (runReconcile)
    {
        if (Reconcile(ai))
            CancelRetry(bot, 0);
        else
        {
            ScheduleRetry(bot, 0);
        }
    }
}

void CompanionQuestShareMgr::ClearBotTransientState(uint32 botGuid)
{
    if (!botGuid)
        return;

    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    initializedBotOwners.erase(botGuid);

    for (auto itr = retryDelays.lower_bound(std::make_pair(botGuid, uint32(0)));
         itr != retryDelays.end() && itr->first.first == botGuid;)
        itr = retryDelays.erase(itr);

    for (auto itr = liveAcceptRetryOwners.lower_bound(std::make_pair(botGuid, uint32(0)));
         itr != liveAcceptRetryOwners.end() && itr->first.first == botGuid;)
        itr = liveAcceptRetryOwners.erase(itr);
}

void CompanionQuestShareMgr::OnBotLoaded(Player* bot)
{
    if (!bot)
        return;

    uint32 const botGuid = bot->GetGUIDLow();
    ClearBotTransientState(botGuid);
    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    for (auto itr = uncertainAcceptSaves.lower_bound(std::make_pair(botGuid, uint32(0)));
         itr != uncertainAcceptSaves.end() && itr->first == botGuid;)
        itr = uncertainAcceptSaves.erase(itr);
    for (auto itr = uncertainRewardSaves.lower_bound(std::make_pair(botGuid, uint32(0)));
         itr != uncertainRewardSaves.end() && itr->first == botGuid;)
        itr = uncertainRewardSaves.erase(itr);
}

void CompanionQuestShareMgr::OnBotRelease(Player* bot)
{
    if (!bot)
        return;

    uint32 const botGuid = bot->GetGUIDLow();
    uint32 const dividerQuestId = bot->GetDividerQuestId();
    ObjectGuid const dividerGuid = bot->GetDividerGuid();
    bool clearLiveAcceptDivider = false;
    if (dividerQuestId && dividerGuid.IsPlayer())
    {
        std::lock_guard<std::mutex> guard(retryDelaysMutex);
        auto const retry = liveAcceptRetryOwners.find(
            std::make_pair(botGuid, dividerQuestId));
        clearLiveAcceptDivider = retry != liveAcceptRetryOwners.end() &&
            retry->second == dividerGuid.GetCounter();
    }

    // A transient DB failure deliberately retains its exact share token while
    // the AI can retry it. Releasing that AI discards the retry map, so retire
    // only the token owned by that same live retry; otherwise future shares
    // would remain permanently BUSY until a full logout.
    if (clearLiveAcceptDivider)
        bot->ClearDividerGuid();

    ClearBotTransientState(botGuid);
}

void CompanionQuestShareMgr::OnBotLogout(Player* bot)
{
    if (!bot)
        return;

    // Durable rows remain authoritative across logout. Unlike an AI release,
    // a real logout/reload also ends any save uncertainty tied to this
    // in-memory Player incarnation.
    uint32 const botGuid = bot->GetGUIDLow();
    ClearBotTransientState(botGuid);
    std::lock_guard<std::mutex> guard(retryDelaysMutex);
    for (auto itr = uncertainAcceptSaves.lower_bound(std::make_pair(botGuid, uint32(0)));
         itr != uncertainAcceptSaves.end() && itr->first == botGuid;)
        itr = uncertainAcceptSaves.erase(itr);
    for (auto itr = uncertainRewardSaves.lower_bound(std::make_pair(botGuid, uint32(0)));
         itr != uncertainRewardSaves.end() && itr->first == botGuid;)
        itr = uncertainRewardSaves.erase(itr);
}
