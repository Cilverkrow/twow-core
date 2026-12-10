
#include "playerbot/playerbot.h"
#include "AcceptQuestAction.h"
#include "playerbot/CompanionQuestShareMgr.h"

using namespace ai;

bool AcceptAllQuestsAction::ProcessQuest(Player* requester, Quest const* quest, WorldObject* questGiver)
{
    // Breadcrumb quests that lead bots out of the starting zone into dangerous territory.
    // Block until level 5 when the bot is actually ready to move on.
    static const std::unordered_set<uint32> startingZoneBreadcrumbs = {
        2158, // Rest and Relaxation    (Human      -> Goldshire inn)
        1656, // A Task Unfinished      (Tauren     -> Mulgore)
        2159, // Dolanaar Delivery      (NElf       -> Dolanaar inn)
        8,    // A Rogue's Deal         (Undead     -> Deathknell)
        2160, // Supplies to Tannok     (Dwarf/Gnome -> Dun Morogh)
        2161, // A Peon's Burden        (Orc        -> Durotar)
    };
    if (startingZoneBreadcrumbs.count(quest->GetQuestId()) && bot->GetLevel() < 5)
        return false;

    // CLUCK! — a novelty quest bots can't meaningfully complete; block entirely.
    if (quest->GetQuestId() == 3861)
        return false;

    // Tortoise-wow rogue-only quests with excessive walking and poor reward.
    static const std::unordered_set<uint32> turtleOnlyBlacklist = {
        50000, // Professor Malkovich
        50003, // Professor Papucho
    };
    if (turtleOnlyBlacklist.count(quest->GetQuestId()))
        return false;

    if (AcceptQuest(requester, quest, questGiver->GetObjectGuid()))
    {
        if (sPlayerbotAIConfig.globalSoundEffects)
            bot->PlayDistanceSound(620);
        return true;
    }

    return false;
}

bool AcceptQuestAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    if (!requester)
        return false;

    Player *bot = ai->GetBot();
    uint64 guid = 0;
    uint32 quest = 0;

    std::string text = event.getParam();
    PlayerbotChatHandler ch(requester);
    quest = ch.extractQuestId(text);

    bool hasAccept = false;

    if (event.getPacket().empty())
    {
        std::list<ObjectGuid> npcs = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
        for (std::list<ObjectGuid>::iterator i = npcs.begin(); i != npcs.end(); i++)
        {
            Unit* unit = ai->GetUnit(*i);
            if (unit && quest && unit->HasQuest(quest))
            {
                guid = unit->GetObjectGuid().GetRawValue();
                break;
            }
            if (unit && text == "*" && bot->GetDistance(unit) <= INTERACTION_DISTANCE)
                hasAccept |= QuestAction::ProcessQuests(unit);
        }
        std::list<ObjectGuid> gos = AI_VALUE(std::list<ObjectGuid>, "nearest game objects no los");
        for (std::list<ObjectGuid>::iterator i = gos.begin(); i != gos.end(); i++)
        {
            GameObject* go = ai->GetGameObject(*i);
            if (go && quest && go->HasQuest(quest))
            {
                guid = go->GetObjectGuid().GetRawValue();
                break;
            }
            if (go && text == "*" && bot->GetDistance(go) <= INTERACTION_DISTANCE)
                hasAccept |= QuestAction::ProcessQuests(go);
        }
    }
    else
    {
        WorldPacket& p = event.getPacket();
        p.rpos(0);
        p >> guid >> quest;
    }

    if (!quest || !guid)
        return false;

    Quest const* qInfo = sObjectMgr.GetQuestTemplate(quest);
    if (!qInfo)
        return false;

    hasAccept |= AcceptQuest(requester, qInfo, guid);

    if (hasAccept)
        sPlayerbotAIConfig.logEvent(ai, "AcceptQuestAction", qInfo->GetTitle(), std::to_string(qInfo->GetQuestId()));

    return hasAccept;
}

bool AcceptQuestShareAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    Player* bot = ai->GetBot();

    if (!ai->IsSafe(requester))
        requester = bot;

    WorldPacket& p = event.getPacket();
    p.rpos(0);
    uint32 quest;
    p >> quest;
    Quest const* qInfo = sObjectMgr.GetQuestTemplate(quest);

    if (!qInfo)
        return false;

    return Accept(requester, qInfo);
}

bool AcceptQuestShareAction::Accept(Player* requester, Quest const* qInfo)
{
    Player* bot = ai->GetBot();
    if (!requester || !qInfo)
        return false;

    // Unsupported quest categories retain the complete pre-foundation
    // packet/details path and its native CanTakeQuest behavior, including
    // clearing the divider established by HandlePushQuestToParty.
    if (!sCompanionQuestShareMgr.SupportsQuest(qInfo))
    {
        if (bot->GetDividerGuid() != requester->GetObjectGuid() ||
            bot->GetDividerQuestId() != qInfo->GetQuestId())
            return false;

        uint32 const quest = qInfo->GetQuestId();
        if (!bot->CanTakeQuest(qInfo, false))
        {
            bot->ClearDividerGuid();
            ai->TellError(requester, BOT_TEXT("quest_cant_take"));
            return false;
        }

        requester->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_ACCEPT_QUEST);
        bot->ClearDividerGuid();

        if (!bot->CanAddQuest(qInfo, false))
            return false;

        bot->AddQuest(qInfo, requester);
        sPlayerbotAIConfig.logEvent(ai, "AcceptQuestShareAction", qInfo->GetTitle(), std::to_string(quest));

        if (bot->CanCompleteQuest(quest))
            bot->CompleteQuest(quest);

        if (qInfo->GetSrcSpell() > 0)
        {
            bot->CastSpell(bot, qInfo->GetSrcSpell(),
#ifdef MANGOS
                true
#endif
#ifdef CMANGOS
                (uint32)0
#endif
            );
        }

        ai->TellPlayer(requester, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return true;
    }

    uint32 const quest = qInfo->GetQuestId();
    bool newlyParticipating = false;
    if (!sCompanionQuestShareMgr.Accept(ai, requester, qInfo, &newlyParticipating))
    {
        // A later master share can be queued ahead of the offer that actually
        // passed the core. Never let that unrelated packet clear the earlier
        // quest-bound divider proof.
        bool const retryPending =
            sCompanionQuestShareMgr.IsAcceptRetryPending(bot, quest);
        bool const ledgerPending = sCompanionQuestShareMgr.IsPending(ai, quest);
        if (!retryPending &&
            bot->GetDividerGuid() == requester->GetObjectGuid() &&
            bot->GetDividerQuestId() == quest)
            bot->ClearDividerGuid();
        if (!retryPending && !ledgerPending)
            ai->TellError(requester, BOT_TEXT("quest_cant_take"));
        return false;
    }

    if (!newlyParticipating)
    {
        if (bot->GetDividerGuid() == requester->GetObjectGuid() &&
            bot->GetDividerQuestId() == quest)
            bot->ClearDividerGuid();
        return true;
    }

    requester->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_ACCEPT_QUEST);
    if (bot->GetDividerGuid() == requester->GetObjectGuid() &&
        bot->GetDividerQuestId() == quest)
        bot->ClearDividerGuid();

    sPlayerbotAIConfig.logEvent(ai, "AcceptQuestShareAction", qInfo->GetTitle(), std::to_string(quest));

    ai->TellPlayer(requester, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}

bool ConfirmQuestAction::Execute(Event& event)
{
    Player *bot = ai->GetBot();
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();

    WorldPacket& p = event.getPacket();
    p.rpos(0);
    uint32 quest;
    p >> quest;
    Quest const* qInfo = sObjectMgr.GetQuestTemplate(quest);

    if (!qInfo ||
        !qInfo->HasQuestFlag(QUEST_FLAGS_PARTY_ACCEPT) ||
        bot->GetDividerQuestId() != quest ||
        !bot->GetDividerGuid().IsPlayer())
        return false;

    ObjectGuid const sharerGuid = bot->GetDividerGuid();
    auto clearDivider = [&]()
    {
        if (bot->GetDividerGuid() == sharerGuid &&
            bot->GetDividerQuestId() == quest)
            bot->ClearDividerGuid();
    };

    // The server packet names the player who originally accepted the
    // PARTY_ACCEPT quest. The mirrored client acknowledgement contains only
    // the quest id, so in that direction the quest-bound divider is the
    // authoritative source identity.
    if (p.GetOpcode() == SMSG_QUEST_CONFIRM_ACCEPT)
    {
        std::string title;
        ObjectGuid packetSharer;
        p >> title >> packetSharer;
        if (packetSharer != sharerGuid)
            return false;
    }
    else if (p.GetOpcode() != CMSG_QUEST_CONFIRM_ACCEPT)
        return false;

    // Never let the legacy PARTY_ACCEPT route recreate a quest that belongs
    // to any durable companion-share lifecycle, including a closed one.
    if (sCompanionQuestShareMgr.HasLifecycle(ai, quest))
    {
        clearDivider();
        return false;
    }

    Player* sharer = ObjectAccessor::FindPlayer(sharerGuid);
    bool const sameParty = sharer &&
        (qInfo->IsAllowedInRaid() ? bot->IsInSameRaidWith(sharer) :
                                    bot->IsInSameGroupWith(sharer));
    if (!sameParty ||
        (qInfo->HasQuestFlag(QUEST_FLAGS_SHARABLE) &&
         !sharer->IsCurrentQuest(quest)))
    {
        clearDivider();
        return false;
    }

    if (!bot->CanTakeQuest(qInfo, false))
    {
        clearDivider();
        if (Player* notify = requester ? requester : sharer)
            ai->TellError(notify, BOT_TEXT("quest_cant_take"));
        return false;
    }

    if (bot->CanAddQuest(qInfo, false))
    {
        // Match WorldSession::HandleQuestConfirmAccept: the real sharer is
        // authorization proof, but nullptr avoids replaying the quest-start
        // DB script for a PARTY_ACCEPT confirmation.
        bot->AddQuest(qInfo, nullptr);

        if (bot->CanCompleteQuest(quest))
            bot->CompleteQuest(quest);

        if (qInfo->GetSrcSpell() > 0)
        {
            bot->CastSpell(bot, qInfo->GetSrcSpell(),
#ifdef MANGOS
                    true
#endif
#ifdef CMANGOS
                    (uint32)0
#endif
            );
        }

        clearDivider();
        if (Player* notify = requester ? requester : sharer)
            ai->TellPlayer(notify, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return true;
    }

    clearDivider();
    return false;
}

bool QuestDetailsAction::Execute(Event& event)
{
    Player* bot = ai->GetBot();
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();

    WorldPacket& p = event.getPacket();
    p.rpos(0);
    ObjectGuid guid;
    uint32 quest;
    p >> guid;
    p >> quest;
    Quest const* qInfo = sObjectMgr.GetQuestTemplate(quest);

    if (!qInfo)
        return false;

    if (guid.IsPlayer())
    {
        Player* master = GetMaster();
        bool const exactDivider = bot->GetDividerGuid() == guid &&
            bot->GetDividerQuestId() == quest;

        // Every player-giver foundation share from the real owner is accepted
        // exclusively from the quest-bound CMSG_PUSHQUESTTOPARTY proof. A
        // details packet can race the manager packet and therefore must not
        // consume that token. Shares from anybody else are rejected and only
        // their own exact token is released.
        if (sCompanionQuestShareMgr.IsPending(ai, quest) ||
            sCompanionQuestShareMgr.SupportsQuest(qInfo))
        {
            if (!master || guid != master->GetObjectGuid())
            {
                if (exactDivider)
                    bot->ClearDividerGuid();
                if (Player* sharer = ObjectAccessor::FindPlayer(guid))
                    sharer->SendPushToPartyResponse(bot, QUEST_PARTY_MSG_CANT_TAKE_QUEST);
            }
            return false;
        }
    }

    quest = qInfo->GetQuestId();
    if (!bot->CanTakeQuest(qInfo, false))
    {
        // can't take quest
        ai->TellError(requester, BOT_TEXT("quest_cant_take"));
        return false;
    }

    if (bot->CanAddQuest(qInfo, false))
    {
        bot->AddQuest(qInfo, requester);

        if (bot->CanCompleteQuest(quest))
            bot->CompleteQuest(quest);

        if (qInfo->GetSrcSpell() > 0)
        {
            bot->CastSpell(bot, qInfo->GetSrcSpell(),
#ifdef MANGOS
                true
#endif
#ifdef CMANGOS
                (uint32)0
#endif
            );
        }

        ai->TellPlayer(requester, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return true;
    }

    return false;
}
