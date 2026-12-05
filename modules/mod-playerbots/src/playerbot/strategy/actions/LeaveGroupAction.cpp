
#include "playerbot/playerbot.h"
#include "LeaveGroupAction.h"
#include "playerbot/SingletonGroupPolicy.h"
#include "playerbot/BotGroupDiagnostics.h"
#include "playerbot/AdhocGroupPolicy.h"
#include "playerbot/QuestGroupWorld.h"
#include "playerbot/GroupOps.h"   // A3 lever 2: BotGroups.WritePath
#include "playerbot/TravelMgr.h"   // twow-repo#601 R1 package G3: ai::zone_keep::GroupLeaveDue
#include "playerbot/GroupManagerView.h"   // A3 step 6 T30-1: the manager gate (G6, G11)

namespace ai
{
    bool LeaveGroupAction::Execute(Event& event)
    {
        Player* master = event.getOwner();

        // G11 (T30-1): a bot the group manager holds leaves only by the manager's op (RunLeave), by itself or by a real
        // player's word; another bot's "leave" is refused.
        if (master && master != bot && group_mgr::IsManaged(bot->GetGUIDLow()))
        {
            PlayerbotAI* const masterAi = GetBotAI(master);
            if (masterAi && !masterAi->IsRealPlayer())
                return false;
        }

        // #292: a persistent roster bot is sent away only by itself, its master,
        // the group leader or a GM - and saying it twice is not an error.
        if (master && master != bot && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
        {
            Group* group = bot->GetGroup();
            if (!group)
            {
                ai->TellPlayerNoFacing(master, "I am not in a group.");
                return false;
            }

            bool const gmBypass = master->GetSession() &&
                roster_control::IsGmBypass(master->GetSession()->GetSecurity(), sPlayerbotAIConfig.rosterControlGmMinSecurity);
            // #301: a self-led one-member group strands the bot with nobody;
            // any player may ask it to leave so it can be invited again.
            bool const strandedSingleton = singleton_group::IsSelfLedSingleton(
                group->GetMembersCount(), group->IsLeader(bot->GetObjectGuid()), group->isBGGroup());
            if (!strandedSingleton && !roster_control::MayDismiss(false, ai->GetMaster() == master,
                group->IsLeader(master->GetObjectGuid()), gmBypass))
            {
                sLog.outBasic("[BotCtl] cmd=leave issuer=%u bot=%u result=deny reason=not_master_or_leader",
                    master->GetGUIDLow(), bot->GetGUIDLow());
                ai->TellError(master, "Only my master or the group leader can send me away.");
                return false;
            }
        }

        return Leave(master);
    }

	bool LeaveGroupAction::Leave(Player* player)
    {
        if (!player)
            return false;

        // A3 lever 2 (AiPlayerbot.BotGroups.WritePath): an in-scope bot's leave is a world-thread op.
        bool const writePath = group_ops::WritePathRoutes(ai);

        Group* group = bot->GetGroup();

        if (ai->HasActivePlayerMaster() && player != bot && player != ai->GetMaster() && player->GetSession() && player->GetSession()->GetSecurity() < SEC_MODERATOR)
            return false;

        bool aiMaster = (ai->GetMaster() && GetBotAI(ai->GetMaster()));

        // twow-repo#561 follow-up (owner 05.12.2026, auto-leave): the self-issued leave of a player park really leaves; a free bot
        // otherwise stays in a group it asks itself to leave (SingletonGroupPolicy.h ShouldStayInGroup).
        bool const selfRequested = player == bot && !ai->IsParkLeavePending();
        if (player == bot && ai->IsParkLeavePending())
            sLog.outBasic("[Park] state=park_leave bot=%u group=%u", bot->GetGUIDLow(), group ? group->GetId() : 0);

        // A3 lever 2: the leave branch below as an op (GroupOps.cpp RunLeave: the event and membership lines, the core leave, a
        // free bot's master cleared, then the reset posted back here - Reset only with a bot master, as below). The goodbye and
        // the [RosterGroup] line only for a queued leave; refused (queue full, a leave or leader op pending), or an op of the bot
        // still waiting: nothing said, nothing changed, decided again later. A bot that stays keeps the code below.
        if (writePath && group)
        {
            bool const wpSelfLed = singleton_group::IsSelfLedSingleton(
                group->GetMembersCount(), group->IsLeader(bot->GetObjectGuid()), group->isBGGroup());
            if (!singleton_group::ShouldStayInGroup(sRandomPlayerbotMgr.IsFreeBot(bot), true, selfRequested, wpSelfLed))
            {
                if (group_ops::StillPending(ai, bot->GetGUIDLow()))
                    return false;
                std::string const outer = group_ops::t_outerAction ? group_ops::t_outerAction->getName() : getName();
                if (!group_ops::QueueLeave(ai, group_ops::LeaveSourceOf(outer), aiMaster ? group_ops::kLeaveBotMaster : 0))
                    return false;
                ai->TellPlayer(player, BOT_TEXT("goodbye"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_TALK, false);
                if (wpSelfLed && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
                    sLog.outBasic("[RosterGroup] state=singleton_disband bot=%u issuer=%u group=%u",
                        bot->GetGUIDLow(), player->GetGUIDLow(), group->GetId());
                return true;
            }
        }

        ai->TellPlayer(player, BOT_TEXT("goodbye"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_TALK, false);

        bool freeBot = sRandomPlayerbotMgr.IsFreeBot(bot);

        // #301: a self-led one-member group is no group to stay in. Leaving goes
        // through the normal Core path (RemoveMember -> Disband), which also
        // drops pending invites and the persisted group rows.
        bool const selfLedSingleton = group && singleton_group::IsSelfLedSingleton(
            group->GetMembersCount(), group->IsLeader(bot->GetObjectGuid()), group->isBGGroup());
        if (selfLedSingleton && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
            sLog.outBasic("[RosterGroup] state=singleton_disband bot=%u issuer=%u group=%u",
                bot->GetGUIDLow(), player->GetGUIDLow(), group->GetId());

        bool shouldStay = singleton_group::ShouldStayInGroup(freeBot, bot->GetGroup() != nullptr, selfRequested, selfLedSingleton);

        if (!shouldStay)
        {
            if (group)
                sPlayerbotAIConfig.logEvent(ai, "LeaveGroupAction", group->GetLeaderName(), std::to_string(group->GetMembersCount()-1));

            bot_group::LogMembership(bot, group, "leave");

            WorldPacket p;
            std::string member = bot->GetName();
            p << uint32(PARTY_OP_LEAVE) << member << uint32(0);
            bot->GetSession()->HandleGroupDisbandOpcode(p);
            if (ai->HasRealPlayerMaster() && ai->GetMaster()->GetObjectGuid() != player->GetObjectGuid())
                bot->Whisper("I left my group", LANG_UNIVERSAL, player->GetObjectGuid());
        }

        if (freeBot)
        {
            GetBotAI(bot)->SetMaster(nullptr);
        }        

        if(!aiMaster)
            ai->ResetStrategies();
        ai->Reset();

        return true;
	}

    bool LeaveFarAwayAction::isUseful()
    {
        // twow-repo#627 S7: a help group is left by its own rules in the world-thread manager (QuestGroupWorld.cpp).
        if (quest_groups::IsMember(ai))
            return false;

        // G6 (T30-1, F14 (a)): a manager group is left by the manager's end rules; LeaveFarAway stays off for its bots.
        if (group_mgr::Blocks(bot->GetGUIDLow()))
            return false;

        if (bot->InBattleGround())
            return false;

        if (bot->InBattleGroundQueue())
            return false;

        if (!bot->GetGroup())
            return false;

        // twow-repo#628: an ad-hoc quest group (#365) is left by its own rules in the world-thread manager. With
        // RandomBotGroupNearby = 0 this action dropped every non-leader member at the next "seldom".
        adhoc_group::Registry::Entry adhocEntry;
        if (sPlayerbotAIConfig.botGroupsAdhocWorldThread && adhoc_group::Groups().Find(bot->GetGroup()->GetId(), adhocEntry))
            return false;

        Player* groupMaster = ai->GetGroupMaster();

        if (!groupMaster)
            return false;

        if (ai->HasActivePlayerMaster())
            return false;

        for (GroupReference* gref = bot->GetGroup()->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->getSource();
            if (!ai->IsSafe(member))
                return false;
        }

        // twow-repo#601 owner rule R1, package "start-zone rule complete" G3 (StartZoneMinLevel.Complete, OB-00 08.11.2026,
        // ZoneKeepPolicy.h): a held bot whose follow of its bot leader was refused (G1, FollowActions.cpp) for FollowLeaveSeconds in a
        // row leaves the group here (Execute: Leave(group master), the normal leave). Ad-hoc and quest help groups returned above -
        // their managers have their own leave rules. Switch 0: nothing read.
        if (sPlayerbotAIConfig.questFirstProgressionStartZoneComplete && ai::zone_keep::GroupLeaveDue(bot, ai, groupMaster))
            return true;

        if (!sPlayerbotAIConfig.randomBotGroupNearby)
            return true;

        if (ai->GetGrouperType() == GrouperType::SOLO)
            return true;

        uint32 dCount = AI_VALUE(uint32, "death count");

        if (ai->HasRealPlayerMaster() && !sRandomPlayerbotMgr.IsRandomBot(bot))
            return false;

        if (dCount > 9)
            return true;

        if (dCount > 4 && !ai->HasRealPlayerMaster())
            return true;

        if (bot->GetGuildId() == groupMaster->GetGuildId())
        {
            if (bot->GetLevel() > groupMaster->GetLevel() + 5)
            {
                if(AI_VALUE(bool, "should get money"))
                    return false;
            }
        }

        if (abs(int32(groupMaster->GetLevel() - bot->GetLevel())) > 4)
            return true;

        if (MEM_AI_VALUE(uint32, "experience")->LastChangeDelay() > 15 * MINUTE && MEM_AI_VALUE(uint32, "honor")->LastChangeDelay() > 15 * MINUTE)
            return true;

        return false;
    }
}