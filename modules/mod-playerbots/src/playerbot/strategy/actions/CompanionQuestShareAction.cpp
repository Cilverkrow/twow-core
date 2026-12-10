#include "playerbot/playerbot.h"

#include "CompanionQuestShareAction.h"
#include "playerbot/CompanionQuestShareMgr.h"

using namespace ai;

bool RewardCompanionQuestAction::Execute(Event& event)
{
    Player* owner = event.getOwner() ? event.getOwner() : GetMaster();
    if (!owner || event.getPacket().empty())
        return false;

    WorldPacket copy(event.getPacket());
    copy.rpos(0);

    ObjectGuid questEnder;
    uint32 questId = 0;
    uint32 playerRewardIndex = 0;
    copy >> questEnder >> questId >> playerRewardIndex;
    (void)playerRewardIndex;

    // The player's selected item is intentionally not copied: companions use
    // their existing gear-aware reward ranking in TalkToQuestGiverAction.
    return sCompanionQuestShareMgr.Reward(ai, owner, questId);
}
