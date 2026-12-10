#pragma once

#include "playerbot/strategy/Action.h"
#include "QuestAction.h"

namespace ai
{
    class TalkToQuestGiverAction : public QuestAction 
    {
    public:
        TalkToQuestGiverAction(PlayerbotAI* ai) : QuestAction(ai, "talk to quest giver") {}
        virtual bool Execute(Event& event) override;

        // Reward a persistently participating companion without making it
        // perform its own NPC turn-in. Selection stays shared with the normal
        // TalkToQuestGiver path.
        bool RewardCompanionQuest(Quest const* quest, WorldObject* rewardSource);
        std::set<uint32> BestRewards(Quest const* quest);

    protected:
        virtual bool ProcessQuest(Player* requester, Quest const* quest, WorldObject* questGiver) override;

    private:
        bool TurnInQuest(Player* requester, Quest const* quest, WorldObject* questGiver, std::string& out);
        void RewardNoItem(Quest const* quest, WorldObject* questGiver, std::string& out);
        void RewardSingleItem(Quest const* quest, WorldObject* questGiver, std::string& out);
        void RewardMultipleItem(Player* requester, Quest const* quest, WorldObject* questGiver, std::string& out);
        void AskToSelectReward(Player* requester, Quest const* quest, std::string& out, bool forEquip);
    };
}
