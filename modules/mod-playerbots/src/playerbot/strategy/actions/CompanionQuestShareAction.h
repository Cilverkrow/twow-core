#pragma once

#include "playerbot/strategy/Action.h"

namespace ai
{
    class RewardCompanionQuestAction : public Action
    {
    public:
        RewardCompanionQuestAction(PlayerbotAI* ai) : Action(ai, "reward companion quest") {}
        bool Execute(Event& event) override;
    };
}
