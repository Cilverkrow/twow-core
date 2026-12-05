// Module-side hook implementations for the vendored playerbots tree.
//
// Everything the host used to reach through a free function or a Player::
// method now arrives here through Penqle module system hooks. The one call the
// core still makes unconditionally is World::InitPlayerbotsAtStartup(), which
// registers the objects below: a bootstrap has to come from somewhere, and a
// file-scope instance would race the ScriptRegistry containers during static
// initialisation.
//
// The hooks carry names that mean something to the core, not to this module -
// IsAIControlled, HasAIFollowers, GetAllowedRoles. A second module answering
// the same questions plugs into the same names.
//
// Bodies below are the former HostHooks.cpp implementations moved verbatim,
// instrumentation and all. Nothing is reworded here; behaviour changes belong
// in their own commit.

#include "playerbot/playerbot.h"
#include "Objects/Player.h"
#include "World.h"
#include "ScriptObjects.h"
#include "ScriptMgr.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "playerbot/RandomPlayerbotFactory.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/BotUpdateTrace.h"
#include "playerbot/strategy/Engine.h"
#include <chrono>
#include "playerbot/AiFactory.h"
#include "playerbot/strategy/actions/ChangeTalentsAction.h"
#include "playerbot/strategy/actions/ShareQuestAction.h"
#include "playerbot/strategy/actions/GuildAcceptAction.h"
#include "ahbot/AhBot.h"
#include "BotDiagnostics.h"
#include "playerbot/BotSlots.h"
#include "playerbot/GroupOps.h"
#include "playerbot/GroupHookLog.h"
#include "playerbot/PacketTracePolicy.h"
#include "playerbot/LockoutGuard.h"   // L1 (owner 07.11.2026): the [Lockout] minute line
#include "playerbot/LockoutCarry.h"   // leader_bind_carry (OB-00 07.11.2026): count only
#include "playerbot/SupervisorShadow.h"   // A3 step 3 arbiter shadow: the world hook's thread tag
#include <array>
#include <mutex>

namespace
{
    // twow-repo#541 (AiPlayerbot.PacketTrace): opcode -> class, decided once from the core's opcode names.
    ai::packet_trace::Class PacketClassOf(uint16 opcode)
    {
        static std::array<uint8, NUM_MSG_TYPES> table{};
        static std::once_flag once;
        std::call_once(once, []()
        {
            for (uint32 op = 0; op < NUM_MSG_TYPES; ++op)
                table[op] = uint8(ai::packet_trace::ClassifyName(LookupOpcodeName(uint16(op))));
        });
        return opcode < NUM_MSG_TYPES ? ai::packet_trace::Class(table[opcode]) : ai::packet_trace::Other;
    }

    // twow-repo#541 (AiPlayerbot.PacketTrace, measurement only): counts one packet per receiver, map and class.
    // Every TimeSampleEvery-th bot packet is queued here with its inbox copy timed - then it returns true and the
    // caller must not queue it again.
    bool TracePacket(Player* player, PlayerbotAI* ai, WorldPacket const& packet)
    {
        namespace pt = ai::packet_trace;
        pt::Local& local = pt::ThreadLocal();
        uint16 const opcode = packet.GetOpcode();
        pt::Receiver const receiver = !ai ? pt::Real : (ai->WantsBotOutgoingPacket(opcode) ? pt::BotRead : pt::BotIgnored);
        local.Add(receiver, pt::BucketOf(player->GetMapId()), PacketClassOf(opcode), packet.size(), pt::Global(), opcode);
        if (!ai || !local.SampleThisBotPacket())
            return false;

        auto const start = std::chrono::steady_clock::now();
        ai->QueueBotOutgoingPacket(packet);
        pt::Global().inboxSampledNs.fetch_add(uint64(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count()), std::memory_order_relaxed);
        pt::Global().inboxSamples.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
}

class PlayerbotWorldScript : public WorldScript
{
    public:
        PlayerbotWorldScript() : WorldScript("PlayerbotWorldScript") {}

        // Was World::FinalizePlayerbotsPostPlayerInfo(). Fires at the end of
        // SetInitialWorldSettings(), where the old call sat - AhBot::Init()
        // scans sItemStorage and needs the world data already loaded.
        void OnStartup() override
        {
            if (!sPlayerbotAIConfig.enabled)
                return;
            if (sPlayerbotAIConfig.persistentActiveRosterEnabled)
                sRandomPlayerbotMgr.InitializePersistentRoster();
            else
                RandomPlayerbotFactory::CreateRandomBots();
            auctionbot.Init();
        }

        // Was World::UpdatePlayerbotsTick(diff).
        void OnUpdate(uint32 diff) override
        {
            // A3 step 3 arbiter shadow (AiPlayerbot.Supervisor.Arbiter): writes here run with all maps idle.
            ai::supervisor::ThreadTag const threadTag(ai::supervisor::ThreadKind::World, nullptr);
            // twow-repo#676 (BOT-HOLDER-FARACK-01): the far-teleport acks the master holders queued during sMapMgr.Update run
            // here, with all maps idle (WORLDHOOK_ON_UPDATE comes after sMapMgr.Update; see GroupOps.cpp for the chain). Before
            // the enabled check, so a queued bot is never left mid-teleport; an empty queue is one atomic load.
            PlayerbotHolder::DrainFarTeleportAcks();

            if (!sPlayerbotAIConfig.enabled)
                return;

            ai::lockout_guard::MinuteTick(diff);   // L1 (owner 07.11.2026): [Lockout] minute line, world thread
            ai::group_hook::SnapshotOnce();        // T30 v1.1 V2: [GroupHook] ev=snapshot once, world thread, maps idle

            // Remote admin commands, handed over by PlayerbotCommandServer
            // connection threads. This is the world thread, which is the whole
            // point: the handler resolves a bot guid to a Player* and its
            // PlayerbotAI, and only here does the world own those objects.
            //
            // It has to be HERE and not in RandomPlayerbotMgr::UpdateAIInternal.
            // PlayerbotAIBase::UpdateAI returns early on !CanUpdateAIInternal(),
            // so a drain placed there would inherit the AI update throttle and
            // answer a waiter only once per bot update interval - long enough to
            // trip the waiter timeout on an otherwise healthy server. AhBot
            // documents the same trap above its own nextAICheckTime early-out.
            //
            // BOT-12 (twow-repo#677, AiPlayerbot.BotGroups.OpQueue): the world-thread group queue drains here for the same
            // reason - every world tick, not in UpdateAIInternal - right after sRandomPlayerbotMgr.UpdateAI (the managers of
            // this tick first) and after sMapMgr.Update returned: all maps idle.
            if (!sPlayerbotAIConfig.worldBotsHookTrace || !sPlayerbotAIConfig.worldBotsTrace)
            {
                sRandomPlayerbotMgr.RunQueuedRemoteCommands();

                sRandomPlayerbotMgr.UpdateAI(diff);
                ai::group_ops::Drain();   // BOT-12: the world-thread group queue
                auctionbot.Update();
                return;
            }

            // twow-repo#597 (TICK-01, AiPlayerbot.WorldBotsHookTrace): the same three calls, timed into the
            // [WorldBots] minute line (hook_ms= remote_ms= ahbot_ms=). Off: the plain calls above.
            uint64 const hookStartUs = ai::bot_update::NowUs();
            sRandomPlayerbotMgr.RunQueuedRemoteCommands();
            uint64 const remoteEndUs = ai::bot_update::NowUs();
            sRandomPlayerbotMgr.UpdateAI(diff);
            ai::group_ops::Drain();   // BOT-12: inside hook_ms, outside remote_ms and ahbot_ms
            uint64 const ahbotStartUs = ai::bot_update::NowUs();
            auctionbot.Update();
            uint64 const hookEndUs = ai::bot_update::NowUs();
            sRandomPlayerbotMgr.AddWorldBotsHook(hookEndUs - hookStartUs, remoteEndUs - hookStartUs, hookEndUs - ahbotStartUs);
        }
};

class PlayerbotServerScript : public ServerScript
{
    public:
        PlayerbotServerScript() : ServerScript("PlayerbotServerScript") {}

        // Was Player_DispatchBotOutgoingPacket(). Note the inverted sense: the old
        // free function returned true to suppress, CanPacketSend returns false to
        // suppress. A bot Player never reaches the network - the AI reacts to the
        // packet instead (group invites -> auto-accept, BG status, vendor errors).
        //
        // One observable change from the move: the hook fires above the packet-stats
        // counters rather than below them, so bot packets no longer show up in
        // m_packetsCount. They never went out on a socket, so counting them as sent
        // was misleading anyway.
        bool CanPacketSend(WorldSession* session, WorldPacket const& packet) override
        {
            if (!session)
                return true;

            Player* player = session->GetPlayer();
            if (!player)
                return true;

            PlayerbotAI* ai = GetBotAI(player);

            // twow-repo#541 (AiPlayerbot.PacketTrace): counted; true = the timed sample already queued it.
            if (sPlayerbotAIConfig.packetTrace && TracePacket(player, ai, packet))
                return false;

            if (!ai)
                return true;

            // twow-repo#563 (X1): this runs on the sender's thread; the bot handles it in its own UpdateAI.
            ai->QueueBotOutgoingPacket(packet);
            return false;
        }

        // Was Player_DispatchMasterIncomingPacket(). Runs after the handler for this
        // opcode, so the puppets mirror an action their master has already taken.
        void OnPacketHandled(WorldSession* session, WorldPacket const& packet) override
        {
            if (!session)
                return;

            Player* player = session->GetPlayer();
            if (!player)
                return;

            if (PlayerbotMgr* mgr = GetBotMgr(player))
                mgr->HandleMasterIncomingPacket(packet);
        }
};

class PlayerbotPlayerScript : public PlayerScript
{
    public:
        PlayerbotPlayerScript() : PlayerScript("PlayerbotPlayerScript") {}

        bool IsAIControlled(Player const* player) override
        {
            return player && GetBotAI(player) != nullptr;
        }

        bool HasAIFollowers(Player const* player) override
        {
            return player && GetBotMgr(player) != nullptr;
        }

        // BotRoles and LFT_ROLE_* share their bit values - tank 1, healer 2,
        // dps 4 - so the mask carries over unchanged.
        bool GetAllowedRoles(Player const* player, uint8& roles) override
        {
            Player* bot = const_cast<Player*>(player);
            if (!bot || !GetBotAI(bot))
                return false;

            roles = uint8(AiFactory::GetPlayerRoles(bot));
            return true;
        }

        void SetForcedRole(Player* bot, uint8 role) override
        {
            if (!bot)
                return;

            PlayerbotAI* ai = GetBotAI(bot);
            if (!ai)
                return;

            if (ai->GetForcedRole() == role)
                return;

            // twow-repo#602 R06a (AiPlayerbot.Rotation.SpecFromPath, OB-00 18.10.2026): a persistent roster member keeps its
            // planned spec - roster role before the dungeon finder slot. When that spec cannot fill the role, refuse
            // here and change nothing (no forced role, no strategy reset), so the finder's respec probe moves on and the
            // bot does not carry the role into the open world; asking it again costs nothing.
            bool const specFromPath = ChangeTalentsAction::SpecFromPath(bot);
            if (role != BotRoles::BOT_ROLE_NONE && specFromPath &&
                sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) &&
                !(AiFactory::GetPlayerRoles(bot) & role))
                return;

            ai->SetForcedRole(role);

            // Strategies alone are not enough. A balance druid handed the tank slot
            // keeps balance talents and tanks in caster form; AutoSelectTalents does
            // know about roles, but only when picking a spec for the first time - with
            // one already stored it continues that one and the role never comes up.
            //
            // So when the tree cannot fill the role at all, drop the stored choice and
            // let it choose again with the role in hand. Only for random bots: someone
            // else's bot keeps the spec its owner gave it. And only on a real
            // contradiction - a feral druid does not respec just because it alternates
            // between tanking and dps.
            if (role != BotRoles::BOT_ROLE_NONE &&
                bot->GetLevel() >= 10 &&
                sRandomPlayerbotMgr.IsRandomBot(bot))
            {
                BotRoles const current = AiFactory::GetPlayerRoles(bot);

                // And only when the class can actually reach the role. AutoSelectTalents
                // does not give up if no premade spec matches: it falls back to every
                // spec of the class and picks one. So a shaman told to tank had its
                // talents wiped and came back as restoration - worse off than before,
                // and still not a tank. Ask first, and leave the bot alone if the answer
                // is no.
                bool const reachable =
                    !ChangeTalentsAction::getPremadePaths(bot->getClass(), "", (BotRoles)role, specFromPath).empty();

                if (!(current & role) && reachable)
                {
                    sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specNo", 0);
                    sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specLink", 0, "");

                    bot->ResetTalents(true);

                    std::ostringstream out;
                    ChangeTalentsAction::AutoSelectTalents(bot, &out, (BotRoles)role);

                    sLog.outBasic("LFT: %s respecced for role %u: %s",
                        bot->GetName(), uint32(role), out.str().c_str());
                }
            }

            ai->ResetStrategies();
        }

        // Was Player_DispatchBotChatCommand().
        void OnChatCommand(Player* master, uint32 type, std::string const& msg,
                           uint32 lang, std::string const& to) override
        {
            if (!master || !sPlayerbotAIConfig.enabled)
                return;

            if (PlayerbotMgr* mgr = GetBotMgr(master))
                mgr->HandleCommand(type, msg, lang, to);
        }

        // twow-repo#290/#340: the share button. Core refused a roster bot of
        // the sharer (missing prerequisite, below minimum level); the bounded
        // catch-up of core#102 admits it instead, and the sharer sees
        // "accepted" rather than "not eligible" followed by "accepted".
        bool OnQuestShareRefused(Player* sharer, Player* member, Quest const* quest) override
        {
            if (!sharer || !member || !quest || !sPlayerbotAIConfig.enabled)
                return false;

            PlayerbotAI* ai = GetBotAI(member);
            if (!ai || ai->GetMaster() != sharer || !sRandomPlayerbotMgr.IsPersistentRosterMember(member->GetGUIDLow()))
                return false;

            ai::CatchupResult const result = ai::CatchupQuestAction::Admit(member, sharer, sharer, quest->GetQuestId());
            sLog.outBasic("[QuestShare] path=gui bot=%u master=%u quest=%u result=%s reason=%s",
                member->GetGUIDLow(), sharer->GetGUIDLow(), quest->GetQuestId(),
                result == ai::CatchupResult::ADMITTED ? "admitted" : "rejected",
                ai::CatchupQuestAction::ResultCode(result));

            if (result != ai::CatchupResult::ADMITTED)
                return false;

            sharer->SendPushToPartyResponse(member, QUEST_PARTY_MSG_ACCEPT_QUEST);
            ai->TellPlayer(sharer, BOT_TEXT("quest_accept"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return true;
        }

        // twow-repo#485 (owner decision 5, poaching): a real player invites a roster bot of a bot
        // guild (guildId: his guild) or offers it his charter (guildId 0). True lets the invitation
        // reach the bot instead of "already in a guild"; the bot decides again in GuildAcceptAction
        // / PetitionSignAction, and GuildMgr switches on the world thread. AllowPoaching = 0 (the rollback)
        // keeps the core's answer. The charter offer runs on the inviter's map thread: the rule reads
        // the invitee only by guid, through copies.
        bool CanSwitchGuild(Player* inviter, ObjectGuid const& invitee, uint32 guildId) override
        {
            if (!inviter || !sPlayerbotAIConfig.enabled || !sPlayerbotAIConfig.rosterGuildAllowPoaching)
                return false;

            return !ai::RosterGuildPoach::Refusal(inviter, invitee, guildId, true, guildId ? "core_invite" : "core_charter");
        }

        // twow-repo#517 stage c (owner decision C0): HonorMgr::Add on the player's map thread, after Rate.Honor, never
        // for a dishonorable kill. AiPlayerbot.BG.BotOnlyHonorRate scales a bot's honor in a battleground without a real
        // player; with BG.Enable off or the rate 1 (default) this returns at once.
        void OnHonorGain(Player* player, float& cp, uint8 type) override
        {
            if (!player || !sPlayerbotAIConfig.enabled)
                return;

            RandomPlayerbotMgr::ScaleBotOnlyHonor(player, cp, type);
        }

        // Was the CreatePlayerbotMgr() call in HandlePlayerLogin. Only a person
        // at a client gets a controller for their alts.
        //
        // The AI is not attached yet at this point - OnBotLogin runs after
        // HandlePlayerLogin returns - so asking whether the character has one
        // tells us nothing, and the old call site handed a controller to every
        // bot as well. The session address does tell us: a bot session carries
        // "disconnected/bot" or "<BOT>". Same marker the core already uses to
        // keep bots out of challenge setup.
        void OnLogin(Player* player) override
        {
            if (!player || !player->GetSession())
                return;

            std::string const& addr = player->GetSession()->GetRemoteAddress();
            if (addr == "disconnected/bot" || addr == "<BOT>")
                return;

            CreateBotMgr(player);
        }

        // Was the RemovePlayerbotAI/Mgr pair at the head of LogoutPlayer.
        void OnBeforeLogout(Player* player) override
        {
            RemoveBotAI(player);
            RemoveBotMgr(player);
        }

        // A real client is taking the character over. Stop driving it: an AI
        // still ticking on the new owner fights the login handshake and the
        // client hangs on the loading screen.
        void OnReleaseToClient(Player* player) override
        {
            RemoveBotAI(player);
        }

        bool IsMachineDriven(Player const* player) override
        {
            return !IsRealPlayer(player);
        }

        // Was Player::UpdatePlayerbotHooks(diff).
        void OnUpdate(Player* player, uint32 diff) override
        {
            if (!player || !sPlayerbotAIConfig.enabled)
                return;

            if (PlayerbotAI* ai = GetBotAI(player))
            {
                SC_PHASE("Player::UpdatePlayerbotHooks/ai.UpdateAI", player->GetName());
                if (!sPlayerbotAIConfig.botUpdateTrace)
                    ai->UpdateAI(diff);
                else
                {
                    // twow-repo#541: [BotUpdate] - wall time of this bot's update, the slowest by name.
                    auto const start = std::chrono::steady_clock::now();
                    ai->UpdateAI(diff);
                    uint64 const us = uint64(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - start).count());
                    ai::bot_update::Global().Add(us, [player, ai]()
                    {
                        ai::Engine* engine = ai->GetCurrentEngine();
                        std::string who = std::string(player->GetName()) + " map=" + std::to_string(player->GetMapId()) +
                            " combat=" + std::to_string(player->IsInCombat() ? 1 : 0) +
                            " action=" + (engine ? engine->GetLastAction() : std::string("-"));
                        // twow-repo#597 (TICK-01, AiPlayerbot.BotUpdateTraceTick): world tick and map region at the
                        // END of the [BotUpdateSlow] line. Off: the description unchanged.
                        if (sPlayerbotAIConfig.botUpdateTraceTick)
                            who += ai::bot_update::TickRegionSuffix(World::m_worldLoopCounter, player->GetMapId(), player->GetInstanceId());
                        return who;
                    });
                    // A3 step 0 (e), AiPlayerbot.BotUpdateTraceCohort: the same measured time, counted per cohort (no second clock).
                    if (sPlayerbotAIConfig.botUpdateTraceCohort)
                        ai::bot_update::Cohort().Add(player->GetGUIDLow(), us);
                    // BOT-COST-01 (twow-repo#808, AiPlayerbot.BotCostTrace): the same measured time into this bot's own record
                    // (map thread, no lock, no clock); the world-thread minute report reads and resets it with the maps idle.
                    // The AI is looked up again: an update that logged the bot out may have deleted the one cached above.
                    if (sPlayerbotAIConfig.botCostTrace)
                        if (PlayerbotAI* const costAI = GetBotAI(player))
                            costAI->CostRecord().AddUpdate(us);
                }
            }
            if (PlayerbotMgr* mgr = GetBotMgr(player))
            {
                SC_PHASE("Player::UpdatePlayerbotHooks/mgr.UpdateAI", player->GetName());
                mgr->UpdateAI(diff);
            }
        }

        // leader_bind_carry (OB-00 07.11.2026, count only, both switch values): LockoutCarry.h. The note of a far teleport into
        // a dungeon map, its use at the end of the worldport ack, its drop at logout. They read and count; they change nothing.
        void OnBeforeTeleport(Player* player, uint32 mapId, float /*x*/, float /*y*/, float /*z*/, float /*orientation*/) override
        {
            if (!player || !sPlayerbotAIConfig.enabled)
                return;

            ai::lockout_carry::NoteTeleport(player, mapId);
        }

        void OnMapChanged(Player* player) override
        {
            if (!player || !sPlayerbotAIConfig.enabled)
                return;

            ai::lockout_carry::OnEntry(player);
        }

        void OnLogout(Player* player) override
        {
            if (!player)
                return;

            ai::lockout_carry::Forget(player);
        }
};

void AddSC_playerbot_hooks()
{
    new PlayerbotWorldScript();
    new PlayerbotServerScript();
    new PlayerbotPlayerScript();
    // T30 v1.1 V2 (OB-00 19.11.2026): one [GroupHook] line per group membership change (GroupHookLog.cpp). Placed before the
    // BOT-12 observer: its contract pins AddGroupOpsObserver as the last statement.
    ai::group_hook::AddGroupHookObserver();
    // BOT-12 (twow-repo#677): counts group creates/disbands off the world thread for the [GroupOps] minute line.
    ai::group_ops::AddGroupOpsObserver();
}
