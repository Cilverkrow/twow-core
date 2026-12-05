
#include "playerbot/playerbot.h"
#include "TaxiAction.h"
#include "Database/DBCStructure.h"
#include "playerbot/strategy/values/LastMovementValue.h"
#include "playerbot/PathFailPolicy.h"

using namespace ai;

bool TaxiAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    ai->RemoveShapeshift();

    LastMovement& movement = context->GetValue<LastMovement&>("last taxi")->Get();

    WorldPacket& p = event.getPacket();
    std::string param = event.getParam();
    if ((!p.empty() && (p.GetOpcode() == CMSG_TAXICLEARALLNODES || p.GetOpcode() == CMSG_TAXICLEARNODE)) || param == "clear")
    {
        movement.taxiNodes.clear();
        movement.Set(NULL);
        ai->TellPlayer(requester, "I am ready for the next flight");
        return true;
    }

    // twow-repo#779 (AiPlayerbot.FollowTaxi.Enable): the real master just took a flight ("remember taxi" stored the route and the
    // master's flight master). A bot within the core's start reach of the start node (TaxiStartReach, not the 5 yd interaction
    // distance) takes the same route at normal taxi gold; nocheck = the bot need not know the nodes (owner wish 26.11.: bots know
    // all flight paths). Farther away the bot keeps the #303 behaviour (follow, hold, summon whisper).
    if (sPlayerbotAIConfig.followTaxiEnable && param.empty() && movement.taxiNodes.size() >= 2 && movement.taxiMaster &&
        ai->HasRealPlayerMaster() && requester && requester == ai->GetMaster())
    {
        Creature* const npc = bot->GetMap()->GetAnyTypeCreature(movement.taxiMaster);
        TaxiNodesEntry const* const node = sObjectMgr.GetTaxiNodeEntry(movement.taxiNodes[0]);
        float dist = -1.0f;
        char const* result = "noNpc";
        if (npc && node && npc->HasFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_FLIGHTMASTER) && node->map_id == bot->GetMapId())
        {
            dist = bot->GetDistance(node->x, node->y, node->z, SizeFactor::None);   // raw 3D, as the core's own reach check
            if (dist > path_fail::TaxiStartReach)
                result = "tooFar";
            else if (bot->IsInCombat())
                result = "combat";
            else
            {
                if (bot->IsMounted())
                    bot->RemoveSpellsCausingAura(SPELL_AURA_MOUNTED);
                bot->GetMotionMaster()->Clear();
                result = bot->ActivateTaxiPathTo(movement.taxiNodes, npc, 0, true) ? "ok" : "failed";
            }
        }
        sLog.outBasic("[FollowTaxi] bot=%u master=%u from=%u to=%u result=%s dist=%.1f money=%u", bot->GetGUIDLow(),
            requester->GetGUIDLow(), movement.taxiNodes.front(), movement.taxiNodes.back(), result, dist, bot->GetMoney());
        std::string const outcome(result);
        if (outcome == "ok")
            return true;
        if (outcome == "failed")
        {
            movement.taxiNodes.clear();
            movement.Set(NULL);
            if (sServerFacade.GetDistance2d(bot, requester) < sPlayerbotAIConfig.reactDistance)
                ai->TellPlayerNoFacing(requester, "I can't fly with you");
            return false;
        }
        // noNpc / tooFar / combat: the stock 5 yd path below runs unchanged (it finds no flight master and keeps its old reply).
    }

    std::list<ObjectGuid> units = *context->GetValue<std::list<ObjectGuid> >("nearest npcs");
    for (std::list<ObjectGuid>::iterator i = units.begin(); i != units.end(); i++)
    {
        Creature *npc = bot->GetNPCIfCanInteractWith(*i, UNIT_NPC_FLAG_FLIGHTMASTER);
        if (!npc)
            continue;

        uint32 curloc = sObjectMgr.GetNearestTaxiNode(npc->GetPositionX(), npc->GetPositionY(), npc->GetPositionZ(), npc->GetMapId(), bot->GetTeam());

        std::vector<uint32> nodes;
        for (uint32 i = 0; i < sTaxiPathStore.GetNumRows(); ++i)
        {
            TaxiPathEntry const* entry = sTaxiPathStore.LookupEntry(i);
            if (entry && entry->from == curloc)
            {
                uint8  field = uint8((i - 1) / 32);
                if (field < TaxiMaskSize) nodes.push_back(i);
            }
        }

        if (param == "?")
        {
            ai->TellPlayerNoFacing(requester, "=== Taxi ===");
            int index = 1;
            for (std::vector<uint32>::iterator i = nodes.begin(); i != nodes.end(); ++i)
            {
                TaxiPathEntry const* entry = sTaxiPathStore.LookupEntry(*i);
                if (!entry) continue;

                TaxiNodesEntry const* dest = sTaxiNodesStore.LookupEntry(entry->to);
                if (!dest) continue;

                std::ostringstream out;
                out << index++ << ": " << dest->name[0];
                ai->TellPlayerNoFacing(requester, out.str());
            }
            return true;
        }

        int selected = atoi(param.c_str());
        if (selected)
        {
            uint32 path = nodes[selected - 1];
            TaxiPathEntry const* entry = sTaxiPathStore.LookupEntry(path);
            if (!entry) return false;
#ifdef MANGOSBOT_TWO                
            bot->OnTaxiFlightEject(true);
#endif
            bool didTaxi =  bot->ActivateTaxiPathTo({ entry->from, entry->to }, npc, 0);
#ifdef MANGOSBOT_TWO
            bot->ResolvePendingMount();
#endif
            return didTaxi;
        }
#ifdef MANGOSBOT_TWO                
        bot->OnTaxiFlightEject(true);
#endif
        if (!movement.taxiNodes.empty() && !bot->ActivateTaxiPathTo(movement.taxiNodes, npc))
        {
            movement.taxiNodes.clear();
            movement.Set(NULL);
            if (!ai->GetMaster() || sServerFacade.GetDistance2d(bot, ai->GetMaster()) < sPlayerbotAIConfig.reactDistance || ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
                ai->TellPlayerNoFacing(requester, "I can't fly with you");
            return false;
        }

#ifdef MANGOSBOT_TWO
        bot->ResolvePendingMount();
#endif

        return true;
    }

    if(!ai->GetMaster() || sServerFacade.GetDistance2d(bot, ai->GetMaster()) < sPlayerbotAIConfig.reactDistance || ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
        ai->TellPlayerNoFacing(requester, "Cannot find any flightmaster to talk");

    return false;
}
