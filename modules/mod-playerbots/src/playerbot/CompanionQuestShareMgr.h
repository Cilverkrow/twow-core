#ifndef _COMPANION_QUEST_SHARE_MGR_H
#define _COMPANION_QUEST_SHARE_MGR_H

#include "Common.h"
#include "ObjectGuid.h"
#include "playerbot/CompanionQuestSharePolicy.h"

#include <map>
#include <mutex>
#include <set>
#include <vector>

class Player;
class Quest;
class PlayerbotAI;

namespace ai
{
using CompanionQuestShareState = companion_quest_share::ParticipationState;

struct CompanionQuestShareRecord
{
    CompanionQuestShareState state = CompanionQuestShareState::NONE;
    uint32 ownerGuid = 0;
    uint32 botGuid = 0;
    uint32 questId = 0;
    ObjectGuid questEnder;

    bool IsPending() const
    {
        return companion_quest_share::IsPending(state);
    }
};

enum class CompanionQuestShareLookup
{
    Error,
    NotFound,
    Found
};

class CompanionQuestShareMgr
{
public:
    static CompanionQuestShareMgr& instance();

    bool SupportsQuest(Quest const* quest) const;

    bool CanAccept(PlayerbotAI* ai, Player* owner, Quest const* quest) const;
    bool Accept(PlayerbotAI* ai, Player* owner, Quest const* quest, bool* newlyParticipating = nullptr);

    bool ObservePlayerReward(Player* owner, uint32 questId, ObjectGuid questEnder);
    bool Reward(PlayerbotAI* ai, Player* owner, uint32 questId);
    bool Reconcile(PlayerbotAI* ai);
    void Update(PlayerbotAI* ai, uint32 elapsed);
    void UpdateOwner(Player* owner, uint32 elapsed);
    void OnBotLoaded(Player* bot);
    void OnBotRelease(Player* bot);
    void OnBotLogout(Player* bot);

    bool IsPending(PlayerbotAI* ai, uint32 questId) const;
    bool HasLifecycle(PlayerbotAI* ai, uint32 questId) const;
    bool IsAcceptRetryPending(Player* bot, uint32 questId) const;

private:
    std::string EventName(uint32 questId) const;
    std::string TurnInEventName(uint32 questId) const;
    bool DecodeEventName(std::string const& event, uint32& questId) const;
    std::string EncodeData(ObjectGuid questEnder) const;
    ObjectGuid DecodeQuestEnder(std::string const& data) const;
    CompanionQuestShareLookup Lookup(
        uint32 ownerGuid, uint32 botGuid, uint32 questId, CompanionQuestShareRecord& record) const;
    CompanionQuestShareLookup LookupAnyOwner(uint32 botGuid, uint32 questId) const;
    CompanionQuestShareLookup LookupTurnIn(
        uint32 ownerGuid, uint32 questId, ObjectGuid& questEnder) const;
    bool LoadPending(uint32 botGuid, std::vector<CompanionQuestShareRecord>& records) const;
    bool StorePrepared(CompanionQuestShareRecord const& record) const;
    bool TransitionRecord(CompanionQuestShareRecord const& record,
        CompanionQuestShareState expected, CompanionQuestShareState next,
        ObjectGuid questEnder, bool requireNoTurnIn) const;
    bool PersistPlayerRewardObservation(uint32 ownerGuid, uint32 questId, ObjectGuid questEnder) const;
    bool WakeRewardRetries(uint32 ownerGuid, uint32 questId);
    bool CanAcceptInternal(
        PlayerbotAI* ai, Player* owner, Quest const* quest, bool allowPersistedRecovery) const;
    bool AcceptInternal(PlayerbotAI* ai, Player* owner, Quest const* quest,
        bool allowLiveRetry, bool* newlyParticipating);
    bool RewardInternal(PlayerbotAI* ai, uint32 ownerGuid, uint32 questId);
    bool RestoreAcceptedQuest(PlayerbotAI* ai, Player* owner, Quest const* quest) const;
    void ScheduleRetry(Player* bot, uint32 questId);
    void ScheduleRetry(uint32 botGuid, uint32 questId);
    void ScheduleAcceptRetry(Player* owner, Player* bot, uint32 questId);
    void ScheduleObservationRetry(uint32 ownerGuid, uint32 questId, ObjectGuid questEnder);
    void CancelRetry(Player* bot, uint32 questId);
    void CancelObservationRetry(uint32 ownerGuid, uint32 questId);
    bool HasUncertainAcceptSave(uint32 botGuid, uint32 questId) const;
    bool HasUncertainRewardSave(uint32 botGuid, uint32 questId) const;
    void MarkUncertainAcceptSave(Player* bot, uint32 questId);
    void MarkUncertainRewardSave(Player* bot, uint32 questId);
    void ClearBotTransientState(uint32 botGuid);

    struct ObservationRetry
    {
        ObjectGuid questEnder;
        uint32 delay = 0;
    };

    std::map<std::pair<uint32, uint32>, uint32> retryDelays;
    std::map<std::pair<uint32, uint32>, uint32> liveAcceptRetryOwners;
    std::map<uint32, uint32> initializedBotOwners;
    std::map<std::pair<uint32, uint32>, ObservationRetry> observationRetries;
    // Player::SaveToDB clears several dirty flags before its final commit.
    // If that commit fails, retrying on the same in-memory Player can no
    // longer prove what reached the database. Quarantine that incarnation
    // until a real logout/reload restores authoritative state from storage.
    std::set<std::pair<uint32, uint32>> uncertainAcceptSaves;
    std::set<std::pair<uint32, uint32>> uncertainRewardSaves;
    mutable std::mutex retryDelaysMutex;
};
}

#define sCompanionQuestShareMgr ai::CompanionQuestShareMgr::instance()

#endif
