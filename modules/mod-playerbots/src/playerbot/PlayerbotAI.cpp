#include "PlayerbotMgr.h"
#include "playerbot/playerbot.h"
#include "playerbot/AiContextAugment.h"
#include "playerbot/ParkPolicy.h"
#include "playerbot/RosterSnapshotPolicy.h"
#include "playerbot/OwnerContainerCommandPolicy.h"
#include "playerbot/StartZonePolicy.h"
#include "playerbot/QuestFailureClassPolicy.h"
#include "playerbot/QuestGrindModePolicy.h"
#include "playerbot/LowLevelWindowPolicy.h"   // OB-10 22.11.: Grind.LowLevelWindow
#include "playerbot/QuestFirstOrderPolicy.h"   // twow-repo#601 decision order (Grind.QuestFirstOrder)
#include "playerbot/ResurrectDelayPolicy.h"   // twow-repo#575 H3 (Revive.DelayResurrectRequest mode)
#include "playerbot/AiJitterPolicy.h"
#include "playerbot/CombatIdlePolicy.h"
#include "playerbot/OomBackoffPolicy.h"   // twow-repo#602 ROT-01 3c-B (Rotation.OomBackoff)
#include "playerbot/BotActionLog.h"           // twow-repo#602: CAST_WAIT lines (AiPlayerbot.CastWait.Preparing)
#include "playerbot/BotDialogueProvider.h"
#include "playerbot/PerformanceMonitor.h"
#include "playerbot/MemStoresPolicy.h"
#include "playerbot/SpellListPolicy.h"
#include "playerbot/BotUpdateTrace.h"   // twow-repo#541 (L0): NowUs/SinceUs for "S:engine init"
#include "playerbot/CohortPolicy.h"
#include "playerbot/ReachDropPolicy.h"   // twow-repo#630 follow-up (Rotation.ReachDropEngagement)
#include "playerbot/RotCastPolicy.h"
#include "playerbot/RotCastTrace.h"     // twow-repo#602 ROT-01 D0 (AiPlayerbot.Rotation.CastTrace)
#include "playerbot/CastFunnelPolicy.h"   // twow-repo#602 ROT-01 U2 retest (AiPlayerbot.Rotation.CastFunnel)
#include "playerbot/CastWhileMovingPolicy.h"   // twow-repo#333 P1-w: a loot cast after StopMoving; #602 Rotation.CastStopFirst
#include "playerbot/ProfessionUsePolicy.h"   // twow-repo#333 M2-T: the [ProfCount] created line
#include "playerbot/TeleportAckThreadPolicy.h"   // twow-repo#563 X5 (ThreadSafeTeleportAck)
#include "playerbot/Supervisor.h"   // A3 step 3 (AiPlayerbot.Supervisor): the per-bot supervisor scaffold
#include "playerbot/PlannerWrite.h"   // A3 step 3 planner P-3a: the plan attempt's feasibility buffer (class P)
#include "playerbot/DungeonGroupLink.h"   // twow-repo#751 part A (T34): the DUNGEON gate and the role fact (PostManagerStatus)
#include "playerbot/BandTablePolicy.h"   // P2 review (ActivityTrace.DeathContext): the band row fields of the [DeathContext] line
#include "playerbot/DeathContextPolicy.h"   // P2 review (ActivityTrace.DeathContext): the killer rule and the line format
#include "playerbot/CombatRule.h"   // A3 step 5 (AiPlayerbot.CombatRule.ProgressGuard): limits, counters, CombatLoop event
#include "playerbot/QuestBook.h"    // A3 step 2 (AiPlayerbot.QuestBook): the per-bot quest book core
#include "playerbot/QuestNeedPolicy.h"    // A3 step 2 H5 (QuestBook.NeedPerObjective): the per-bot cap and hour lines
#include "playerbot/GroupManagerPolicy.h"   // A3-GERUEST-L60 7.2.11: the manager's cohort rule for the status post
#include "playerbot/ManagerInbox.h"         // A3-GERUEST-L60 7.2.11: the manager inbox (Status post)
#include "playerbot/ManagerFacts.h"         // A3 step 6 T30-0: the bot's own facts for the status, edge and wish posts
#include "playerbot/DungeonRunBridge.h"     // twow-repo#751 v1.1 A3: member reports for the dungeon run driver
#include "playerbot/LockoutGuard.h"         // twow-repo#751: SplitToward in the member report (own binds)
#include "playerbot/GroupManagerView.h"     // A3 step 6 T30-1: IsManaged (status gate), QuestRoleOf (PosStuck mark)
#include "Maps/PathFinder.h"
#include <stdarg.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "playerbot/AiFactory.h"

#include "Movement/MovementGenerator.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"
#include "strategy/values/LastMovementValue.h"
#include "strategy/values/CurrentTargetValue.h"   // twow-repo#602 W24: [StuckDetail] cur_target_* (GetSelection)
#include "strategy/actions/MovementActions.h"   // twow-repo#342 (S1): TraceTransportEdgeFellOff
#include "playerbot/FarMovePolicy.h"
#include "strategy/actions/LogLevelAction.h"
#include "strategy/actions/SayAction.h"
#include "strategy/actions/EmoteAction.h"
#include "strategy/values/LastSpellCastValue.h"
#include "strategy/values/RestGateValue.h"   // twow-repo#602 ROT-01 X1
#include "LootObjectStack.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "PlayerbotAI.h"
#include "BotDiagnostics.h"
#include "playerbot/PlayerbotFactory.h"
#include "PlayerbotSecurity.h"
#include "Group/Group.h"
#include "Objects/Pet.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "PlayerbotDbStore.h"
#include "strategy/values/PositionValue.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/TravelMgr.h"
#include "Formulas.h"   // twow-repo#601 (ActivityTrace.GrindIdleDetail): the grey level on the [GrindIdleDetail] line
#include "playerbot/strategy/values/TravelValues.h"   // twow-repo#333 P1-aa: ProfessionTripTick
#include "playerbot/TravelNode.h"   // twow-repo#575 (PATH-01 F4): WalkToMachineByGraph
#include "playerbot/DangerMapConfig.h"
#include "playerbot/GrindCapPolicy.h"
#include "playerbot/SpellPowerGatePolicy.h"
#include "playerbot/TankKitPolicy.h"
#include "playerbot/LosCachePolicy.h"   // twow-repo#602 (Rotation.LosCacheMs): the line-of-sight verdict cache
#include "Movement/spline/MoveSplineInitArgs.h"
#include "Maps/InstanceData.h"
#include "ChatHelper.h"
#include "strategy/values/BudgetValues.h"
#include "SocialMgr.h"
#include "PlayerbotTextMgr.h"
#include "RandomItemMgr.h"
#include "strategy/ItemVisitors.h"
#include "strategy/values/LootValues.h"
#include "strategy/values/AttackersValue.h"
#include "Transports/Transport.h"
#include "Guild/GuildMgr.h"
#include "Chat/ChannelMgr.h"
#include "PlayerbotLLMInterface.h"

#include <boost/algorithm/string.hpp>
#include <optional>
#include <chrono>

#ifdef MANGOSBOT_TWO
#include "Entities/Vehicle.h"
#endif

#ifdef BUILD_ELUNA
#include "LuaEngine/LuaEngine.h"
#endif
#include "AI/ScriptDevAI/ScriptDevAIMgr.h"
#include "strategy/values/GuildValues.h"
#include "playerbot/GroupAiRefresh.h"   // twow-repo#628 / #627: the AI part of the world-thread group changes
#include "playerbot/DeferredLog.h"      // s7r: log lines a world-thread manager handed to the bot
#include "playerbot/QuestGroupWorld.h"
#include "playerbot/SupervisorEnforce.h"   // WS30-ELITE-QUEST-01: GroupGoalSnapshot (E2 mirrors the E1 focus bypass)

using namespace ai;

std::vector<std::string>& split(const std::string &s, char delim, std::vector<std::string> &elems);
std::vector<std::string> split(const std::string &s, char delim);
char * strstri (std::string str1, std::string str2);
uint64 extractGuid(WorldPacket& packet);
std::string &trim(std::string &s);


namespace
{
// #307: pools a bot death to a mob into the shared danger map. Deaths without
// a creature target (falling, drowning, players) stay with the per-bot rules.
// #307: a creature entry that killed this roster bot GrindAvoid.MaxDeaths times within
// GrindAvoid.WindowSeconds is skipped as a grind target for GrindAvoid.AvoidSeconds.
void RecordGrindDeath(PlayerbotAI* ai, Player* bot, Unit* killer)
{
    (void)ai;
    if (!killer || killer->GetTypeId() != TYPEID_UNIT)
        return;

    // Lever 2 (AiPlayerbot.GrindAvoid.Lever, CLI-ROT 22.11.2026): the second threshold in its own store, for every bot the lever
    // computes for (applied or shadow); the base store below is only touched with the base rule on, as before.
    if (grind_cap::LeverComputes(sPlayerbotAIConfig.grindAvoidLever, sPlayerbotAIConfig.grindAvoidLeverMaxDeaths))
    {
        grind_cap::Record leverRecord;
        grind_cap::LeverCounters& lc = grind_cap::leverCounters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0];
        lc.records.fetch_add(1, std::memory_order_relaxed);
        if (grind_cap::LeverAvoids().RecordDeath(bot->GetGUIDLow(), killer->GetEntry(), uint32(time(nullptr)),
                sPlayerbotAIConfig.grindAvoidLeverMaxDeaths, sPlayerbotAIConfig.grindAvoidWindowSeconds,
                sPlayerbotAIConfig.grindAvoidSeconds, leverRecord))
        {
            lc.avoidStarts.fetch_add(1, std::memory_order_relaxed);
            sLog.outBasic("[GrindCap] state=lever_avoid bot=%u level=%u entry=%u killer_level=%u avoid_seconds=%u applied=%u",
                bot->GetGUIDLow(), bot->GetLevel(), killer->GetEntry(), killer->GetLevel(), sPlayerbotAIConfig.grindAvoidSeconds,
                grind_cap::LeverApplies(sPlayerbotAIConfig.grindAvoidLever, bot->GetGUIDLow()) ? 1u : 0u);
        }
    }

    if (!sPlayerbotAIConfig.grindAvoidMaxDeaths)
        return;

    // Bounded shared store, not per-bot AI context values (train 6 tick regression).
    grind_cap::Record record;
    if (!grind_cap::Avoids().RecordDeath(bot->GetGUIDLow(), killer->GetEntry(), uint32(time(nullptr)),
            sPlayerbotAIConfig.grindAvoidMaxDeaths, sPlayerbotAIConfig.grindAvoidWindowSeconds,
            sPlayerbotAIConfig.grindAvoidSeconds, record))
        return;

    sLog.outBasic("[GrindCap] state=avoid bot=%u level=%u entry=%u killer_level=%u avoid_seconds=%u",
        bot->GetGUIDLow(), bot->GetLevel(), killer->GetEntry(), killer->GetLevel(), sPlayerbotAIConfig.grindAvoidSeconds);
}

void RecordDangerMapDeath(Player* bot, Unit* killer, uint32 attackers, uint32 realKillerLevel)
{
    // Hotfix 8.35 (twow-repo#544): a death without a target and without attackers (fall, drowning,
    // lava, fatigue) counts as a killer above every bot when CountEnvironmentDeaths is on.
    bool const environment = !killer && bot->getAttackers().empty() && sPlayerbotAIConfig.dangerMapCountEnvironmentDeaths;
    if (!environment && (!killer || killer->GetTypeId() != TYPEID_UNIT))
        return;

    danger_map::Params const params = danger_map::ConfigParams();
    uint32 const now = uint32(time(nullptr));

    danger_map::Death death;
    death.time = now;
    death.victim = bot->GetGUIDLow();
    death.killerLevel = environment ? danger_map::EnvironmentKillerLevel : uint8(std::min<uint32>(255, killer->GetLevel()));
    if (environment)
        sLog.outBasic("[DangerMap] state=environment bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f z=%.0f",
            bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(),
            bot->GetPositionZ());
    death.victimLevel = uint8(std::min<uint32>(255, bot->GetLevel()));
    death.attackers = uint8(std::min<uint32>(255, attackers));   // read only by bots with DangerMap.CountAddDeaths
    // twow-repo#575 A3 step 4 S4-4 (Danger.Memory, key not 0): the highest living attacker; read only by DangerAt (QueryAt).
    if (sPlayerbotAIConfig.dangerMemory)
    {
        death.realKillerLevel = environment ? danger_map::EnvironmentKillerLevel : uint8(std::min<uint32>(255, realKillerLevel));
        if (death.realKillerLevel)
            ai::danger_memory::SharedCounters().realKillerRecorded.fetch_add(1, std::memory_order_relaxed);
    }
    danger_map::Instance().Record(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), death, params);

    // Always visible (BASIC), at most every ten minutes: size of the map.
    static std::atomic<uint32> lastSummary{ 0 };
    uint32 last = lastSummary.load();
    if (now >= last + 600 && lastSummary.compare_exchange_strong(last, now))
    {
        auto const [cells, deaths] = danger_map::Instance().Prune(now, params);
        sLog.outBasic("[DangerMap] cells=%u deaths=%u window=%u", uint32(cells), uint32(deaths), params.windowSeconds);
    }
}
}

uint32 PlayerbotChatHandler::extractQuestId(std::string str)
{
    char* source = (char*)str.c_str();
    char* cId = ExtractKeyFromLink(&source,"Hquest");
    return cId ? atol(cId) : 0;
}

void PacketHandlingHelper::AddHandler(uint16 opcode, std::string handler, bool shouldDelay)
{
    handlers[opcode] = handler;
    delay[opcode] = shouldDelay;
}

void PacketHandlingHelper::Handle(ExternalEventHelper &helper)
{
    if (!m_botPacketMutex.try_lock()) //Packets do not have to be handled now. Handle them later.
        return;

    // queue holds unique_ptr<WorldPacket> due to Penqle's move-only WorldPacket.
    std::stack<std::unique_ptr<WorldPacket>> delayed;

    while (!queue.empty())
    {
        if (!helper.HandlePacket(handlers, *queue.top()))
            if (delay[queue.top()->GetOpcode()])
                delayed.push(std::move(queue.top()));
        queue.pop();
    }

    queue = std::move(delayed);

    m_botPacketMutex.unlock();
}

void PacketHandlingHelper::AddPacket(const WorldPacket& packet)
{
    if (packet.empty() && packet.GetOpcode() != MSG_RAID_READY_CHECK)
        return;

    m_botPacketMutex.lock(); //We are going to add packets. Stop any new handling and add them.

	if (handlers.find(packet.GetOpcode()) != handlers.end())
        queue.push(std::make_unique<WorldPacket>(packet));

    m_botPacketMutex.unlock();
}

PlayerbotAI::PlayerbotAI() : PlayerbotAIBase(), bot(NULL), aiObjectContext(NULL),
    currentEngine(NULL), chatHelper(this), chatFilter(this), accountId(0), security(NULL), master(NULL), currentState(BotState::BOT_STATE_NON_COMBAT), faceTargetUpdateDelay(0), jumpTime(0), fallAfterJump(false)
{
    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
        engines[i] = NULL;

    for (int i = 0; i < MAX_ACTIVITY_TYPE; i++)
    {
        allowActiveCheckTimer[i] = time(nullptr);
        allowActive[i] = false;
    }
}

PlayerbotAI::PlayerbotAI(Player* bot) :
    PlayerbotAIBase(), chatHelper(this), chatFilter(this), security(bot), master(NULL), faceTargetUpdateDelay(0), jumpTime(0), fallAfterJump(false)
{
    this->bot = bot;
    if (!bot->isTaxiCheater() && HasCheat(BotCheatMask::taxi))
        bot->SetTaxiCheater(true);

    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        engines[i] = NULL;

    for (int i = 0; i < MAX_ACTIVITY_TYPE; i++)
    {
        allowActiveCheckTimer[i] = time(nullptr);
        allowActive[i] = false;
    }

	accountId = sObjectMgr.GetPlayerAccountIdByGUID(bot->GetObjectGuid());

    aiObjectContext = AiFactory::createAiObjectContext(bot, this);
    // Hand the fresh context to module augmenters - see AiContextAugment.h.
    RunAiContextAugmenters(this, aiObjectContext);

    UpdateTalentSpec();

    engines[(uint8)BotState::BOT_STATE_COMBAT] = AiFactory::createCombatEngine(bot, this, aiObjectContext);
    engines[(uint8)BotState::BOT_STATE_NON_COMBAT] = AiFactory::createNonCombatEngine(bot, this, aiObjectContext);
    engines[(uint8)BotState::BOT_STATE_DEAD] = AiFactory::createDeadEngine(bot, this, aiObjectContext);
    engines[(uint8)BotState::BOT_STATE_REACTION] = reactionEngine = AiFactory::createReactionEngine(bot, this, aiObjectContext);

    for (uint8 e = 0; e < (uint8)BotState::BOT_STATE_ALL; e++)
    {
        engines[e]->initMode = false;
        engines[e]->Init();
    }

    currentEngine = engines[(uint8)BotState::BOT_STATE_NON_COMBAT];
    currentState = BotState::BOT_STATE_NON_COMBAT;

    masterIncomingPacketHandlers.AddHandler(CMSG_GAMEOBJ_USE, "use game object");
    masterIncomingPacketHandlers.AddHandler(CMSG_AREATRIGGER, "area trigger");
    masterIncomingPacketHandlers.AddHandler(CMSG_LOOT_ROLL, "loot roll", true);
    masterIncomingPacketHandlers.AddHandler(CMSG_GOSSIP_HELLO, "gossip hello");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUESTGIVER_HELLO, "gossip hello");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUESTGIVER_COMPLETE_QUEST, "complete quest");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUESTGIVER_ACCEPT_QUEST, "accept quest");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUEST_CONFIRM_ACCEPT, "confirm quest");
    masterIncomingPacketHandlers.AddHandler(CMSG_ACTIVATETAXI, "activate taxi");
    masterIncomingPacketHandlers.AddHandler(CMSG_ACTIVATETAXIEXPRESS, "activate taxi");
    masterIncomingPacketHandlers.AddHandler(CMSG_TAXICLEARALLNODES, "taxi done");
    masterIncomingPacketHandlers.AddHandler(CMSG_TAXICLEARNODE, "taxi done");
    masterIncomingPacketHandlers.AddHandler(CMSG_GROUP_UNINVITE, "uninvite");
    masterIncomingPacketHandlers.AddHandler(CMSG_GROUP_UNINVITE_GUID, "uninvite guid");
    masterIncomingPacketHandlers.AddHandler(CMSG_PUSHQUESTTOPARTY, "quest share");
    masterIncomingPacketHandlers.AddHandler(CMSG_CAST_SPELL, "see spell");
    masterIncomingPacketHandlers.AddHandler(CMSG_REPOP_REQUEST, "release spirit");
    masterIncomingPacketHandlers.AddHandler(CMSG_RECLAIM_CORPSE, "revive from corpse");

#ifdef MANGOSBOT_TWO
    masterIncomingPacketHandlers.AddHandler(CMSG_LFG_TELEPORT, "lfg teleport");
#endif

    botOutgoingPacketHandlers.AddHandler(SMSG_PETITION_SHOW_SIGNATURES, "petition offer");
    botOutgoingPacketHandlers.AddHandler(SMSG_BATTLEFIELD_STATUS, "bg status");
    botOutgoingPacketHandlers.AddHandler(SMSG_GROUP_INVITE, "group invite");
    botOutgoingPacketHandlers.AddHandler(SMSG_GUILD_INVITE, "guild accept");
    botOutgoingPacketHandlers.AddHandler(BUY_ERR_NOT_ENOUGHT_MONEY, "not enough money");
    botOutgoingPacketHandlers.AddHandler(BUY_ERR_REPUTATION_REQUIRE, "not enough reputation");
    botOutgoingPacketHandlers.AddHandler(SMSG_GROUP_SET_LEADER, "group set leader");
    botOutgoingPacketHandlers.AddHandler(SMSG_FORCE_RUN_SPEED_CHANGE, "check mount state");
    // twow-repo#575 H3 (AiPlayerbot.Revive.DelayResurrectRequest): a resurrect request that arrives while the
    // trigger still holds an earlier one waits for the next pass (as loot response below) instead of being dropped. 0 = dropped.
    // The key is a mode (ResurrectDelayPolicy.h): 1 every bot, 2 / 3 the bots with guid bit 1 set / clear (T30-1 2x2, OB-00 09.11.).
    botOutgoingPacketHandlers.AddHandler(SMSG_RESURRECT_REQUEST, "resurrect request",
        ai::resurrect_delay::Applies(sPlayerbotAIConfig.reviveDelayResurrectRequest, bot->GetGUIDLow()));
    botOutgoingPacketHandlers.AddHandler(SMSG_INVENTORY_CHANGE_FAILURE, "cannot equip");
    botOutgoingPacketHandlers.AddHandler(SMSG_TRADE_STATUS, "trade status");
    botOutgoingPacketHandlers.AddHandler(SMSG_LOOT_RESPONSE, "loot response", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_ADD_KILL, "quest update add kill", true);
#ifndef MANGOSBOT_TWO
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_ADD_ITEM, "quest update add item", true);
#else
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_ADD_ITEM_OBSOLETE, "quest update add item", true);
#endif
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_FAILED, "quest update failed", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_FAILEDTIMER, "quest update failed timer", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_COMPLETE, "quest update complete", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_ITEM_PUSH_RESULT, "item push result", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_PARTY_COMMAND_RESULT, "party command");
    botOutgoingPacketHandlers.AddHandler(SMSG_LEVELUP_INFO, "levelup", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_LOG_XPGAIN, "xpgain", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_PVP_CREDIT, "honorgain", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_TEXT_EMOTE, "receive text emote");
    botOutgoingPacketHandlers.AddHandler(SMSG_EMOTE, "receive emote");
    botOutgoingPacketHandlers.AddHandler(SMSG_LOOT_START_ROLL, "loot start roll", true);
    // twow-repo#341 (Equip.AfterRollWon): a won roll stores the item without SMSG_ITEM_PUSH_RESULT (EquipAfterRollPolicy.h).
    // Only with the switch, so 0 leaves every roll as before (no queued packet, no failed action); read when the bot logs in.
    if (sPlayerbotAIConfig.equipAfterRollWon)
        botOutgoingPacketHandlers.AddHandler(SMSG_LOOT_ROLL_WON, "loot roll won", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_SUMMON_REQUEST, "summon request");
    botOutgoingPacketHandlers.AddHandler(MSG_RAID_READY_CHECK, "ready check");
    botOutgoingPacketHandlers.AddHandler(SMSG_QUEST_CONFIRM_ACCEPT, "confirm quest");
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTGIVER_QUEST_DETAILS, "quest details");   

#ifndef MANGOSBOT_ZERO
    botOutgoingPacketHandlers.AddHandler(SMSG_ARENA_TEAM_INVITE, "arena team invite");
#endif
#ifdef MANGOSBOT_TWO
    botOutgoingPacketHandlers.AddHandler(SMSG_LFG_ROLE_CHECK_UPDATE, "lfg role check");
    botOutgoingPacketHandlers.AddHandler(SMSG_LFG_PROPOSAL_UPDATE, "lfg proposal");
#endif

    botOutgoingPacketHandlers.AddHandler(SMSG_CAST_RESULT, "cast failed");
    botOutgoingPacketHandlers.AddHandler(SMSG_DUEL_REQUESTED, "duel requested");
    botOutgoingPacketHandlers.AddHandler(SMSG_INVENTORY_CHANGE_FAILURE, "inventory change failure");

    masterOutgoingPacketHandlers.AddHandler(SMSG_PARTY_COMMAND_RESULT, "party command");
#ifndef MANGOSBOT_ZERO
    masterOutgoingPacketHandlers.AddHandler(MSG_RAID_READY_CHECK_FINISHED, "ready check finished");
#endif

    if (!HasRealPlayerMaster() && bot->GetFreeTalentPoints() > 0)
    {
        DoSpecificAction("auto talents");
    }

    // twow-repo#541 (jitter): a login wave would otherwise start every bot's AI in the same tick.
    if (sPlayerbotAIConfig.aiDelayJitterPct)
        aiInternalUpdateDelay += ai::jitter::StartOffset(sPlayerbotAIConfig.globalCoolDown * 2, urand(0, ai::jitter::RollRange));
}

void PlayerbotAI::SetParked(bool value)
{
    parked = value;
    lastParkedUpdateMs = 0;
    // twow-repo#541 (jitter): without a spread every bot parked by one command thinks in the same tick,
    // every ai::park::AiIntervalMs.
    if (value && sPlayerbotAIConfig.aiDelayJitterPct)
        lastParkedUpdateMs = ai::jitter::SpreadLastUpdate(WorldTimer::getMSTime(), ai::park::AiIntervalMs, urand(0, ai::jitter::RollRange));
    // twow-repo#551 (AiPlayerbot.Park.Quiet): a quiet parked bot emotes rarely, spread by guid.
    nextParkIdleEmote = value && sPlayerbotAIConfig.parkQuiet
        ? ai::park::FirstIdleEmote(bot->GetGUIDLow(), uint32(time(nullptr)), sPlayerbotAIConfig.parkQuietIdleEmoteSeconds) : 0;
    // twow-repo#601 S5a (BandLadder): a park ends the band episode (no pre-park expiry turns into a rescue) and drops a pending
    // band rescue. The trip itself ends through the park's null target (TravelTarget::SetTarget, skip reason=park).
    if (value && sPlayerbotAIConfig.questFirstProgressionBandLadder)
    {
        bandEpisodeResetPending.store(true, std::memory_order_relaxed);
        bandRescue.store(0, std::memory_order_relaxed);
    }
}

bool PlayerbotAI::AllowDelayJitter() const
{
    // Out of combat only: in combat the delays follow cast times and the global cooldown.
    return bot && !bot->IsInCombat();
}

// twow-repo#541 (audit A17, AiPlayerbot.Perf.CombatIdleYield, default 0, behaviour-changing): the combat pass just
// executed no action. While the bot auto-attacks its current target (melee swing with the victim in melee reach,
// auto shot or wand) and is not casting, the next pass waits ai::combat_idle::StretchedDelay instead of ReactDelay.
// Bots with a heal strategy keep ReactDelay. Own bot and own context only. UpdateAI ends the wait early when the
// auto attack changes.
void PlayerbotAI::StretchCombatIdle()
{
    // The DoNextAction tail can switch engines (ResetStrategies) after the engine call: no stretch then.
    if (currentEngine != engines[(uint8)BotState::BOT_STATE_COMBAT])
        return;

    Unit* const victim = bot->GetVictim();
    if (!victim || bot->IsNonMeleeSpellCasted(true, false, true))
        return;

    // A melee state kept from an earlier approach (casters, hunter dead zone) only counts while the victim is in reach.
    bool const meleeSwing = bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING) && bot->CanReachWithMeleeAutoAttack(victim);
    bool const autoRepeat = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;
    if (!meleeSwing && !autoRepeat)
        return;

    if (ContainsStrategy(STRATEGY_TYPE_HEAL))
        return;

    bool const victimIsTarget = victim == aiObjectContext->GetValue<Unit*>("current target")->Get();
    if (!ai::combat_idle::IsAutoAttacking(victimIsTarget, meleeSwing, autoRepeat))
        return;

    aiInternalUpdateDelay = ai::combat_idle::StretchedDelay(sPlayerbotAIConfig.reactDelay);
    combatIdleVictim = victim->GetObjectGuid();
    ai::combat_idle::stretched.fetch_add(1, std::memory_order_relaxed);
}

// twow-repo#602 ROT-01 3c-B (AiPlayerbot.Rotation.OomBackoff, OomBackoffPolicy.h): the combat pass just executed nothing
// while the bot is below the "no mana" mark (every spell and "shoot" impossible). The next pass waits DelayMs instead of
// ReactDelay - not while casting, not below LowHealth, never shorter than a delay someone else set. UpdateAI ends the wait
// early when the mana is back or the health drops. Own bot and own context only.
void PlayerbotAI::BackoffOutOfMana(bool yieldSetDelay, bool minimal)
{
    if (!ai::oom_backoff::Applies(sPlayerbotAIConfig.rotationOomBackoff, bot->GetGUIDLow()))
        return;

    // The DoNextAction tail can switch engines (ResetStrategies) after the engine call: no backoff then.
    if (currentEngine != engines[(uint8)BotState::BOT_STATE_COMBAT])
        return;

    bool const hasMana = aiObjectContext->GetValue<bool>("has mana", "self target")->Get();
    uint8 const mana = aiObjectContext->GetValue<uint8>("mana", "self target")->Get();
    if (!ai::oom_backoff::MayBackoff(true, combatIdleTick, yieldSetDelay, minimal, bot->IsNonMeleeSpellCasted(true, false, true),
            hasMana, mana, uint32(bot->GetHealthPercent()), sPlayerbotAIConfig.lowHealth))
        return;

    if (aiInternalUpdateDelay >= sPlayerbotAIConfig.rotationOomBackoffDelayMs)
        return;

    aiInternalUpdateDelay = sPlayerbotAIConfig.rotationOomBackoffDelayMs;
    oomBackoffPending = true;
    ai::oom_backoff::backoffs.fetch_add(1, std::memory_order_relaxed);
}

// twow-repo#751 v1.1 A3 (AiPlayerbot.DungeonRun.Enable): the bot's own map thread writes its report for the run driver, only
// while the driver tracks the bot's group (own group header only) and at most every ReportEverySeconds.
static void PostDungeonRunReport(Player* bot)
{
    if (!bot || !bot->IsInWorld())
        return;
    Group* const group = bot->GetGroup();
    uint32 const groupId = group ? group->GetId() : 0;
    ai::dungeon_run::ReportStore& store = ai::dungeon_run::Reports();
    uint32 const dungeonMap = store.Tracked(groupId);
    if (!dungeonMap)
        return;
    uint32 const now = uint32(time(nullptr));
    if (!store.Due(bot->GetGUIDLow(), now))
        return;
    ai::dungeon_run::MemberReport report;
    report.reportedAt = now;
    report.groupId = groupId;
    report.mapId = bot->GetMapId();
    report.instanceId = bot->GetInstanceId();
    report.level = bot->GetLevel();
    report.alive = bot->IsAlive();
    report.teleporting = bot->IsBeingTeleported();
    report.inBattleground = bot->InBattleGround();
    report.lockoutSplit = report.mapId == dungeonMap &&
        ai::lockout_guard::SplitToward(bot, dungeonMap, report.instanceId);   // own binds, own thread
    store.Write(bot->GetGUIDLow(), report);
}

// A3-GERUEST-L60 7.2.11 (AiPlayerbot.BotGroups.Manager.StatusSeconds, default 0; measurement only): the bot reads its own
// values on its own map thread and posts them by value; the manager (world thread) never reads the bot directly. Only a
// roster bot without a real player master (the manager's bots; one rule with the quest book, InQuestBookScope). A full inbox
// drops the snapshot (counted); the next one follows after StatusSeconds, no retry.
// T30-0 (design T30 v1.1 3.1, same gate, measurement only): the status carries the bot's flags and objective key; the group
// edge (own group header only) goes out on a change, compared every engine pass, and with every status; the interim group
// wish (S7 predicates, F3 (a)) goes out right after the status. All reads: ManagerFacts.cpp, the bot itself only.
void PlayerbotAI::PostManagerStatus()
{
    if (!bot->IsInWorld())
        return;
    uint32 const nowMs = WorldTimer::getMSTime();
    bool const due = ai::manager_inbox::StatusDue(managerStatusLastMs, nowMs, sPlayerbotAIConfig.botGroupsManagerStatusSeconds * 1000);
    ai::manager_inbox::EdgeFacts edge = ai::manager_facts::ReadEdge(bot);
    // T30-1 (3.6): the PosStuck mark of a manager QUEST leader rides in the edge while the bot leads that group, then it drops.
    if (managerPosStuck && ai::group_mgr::QuestRoleOf(bot->GetGUIDLow()) != 2)
        managerPosStuck = false;
    edge.posStuck = managerPosStuck;
    bool const edgeChanged = !managerEdgeKnown || edge != managerEdgeLast;
    managerEdgeLast = edge;
    managerEdgeKnown = true;
    // T33-0 (design T33 v1.1 3.2, AiPlayerbot.BotGroups.Manager.Gather, default 0; measurement only): a bot of the Manager's
    // cohort in a group (its own edge, no registry read) also posts its own place, with every status and at once on a map or
    // instance change (compared every engine pass, like the edge). Gather 0: nothing is read, compared or posted.
    // twow-repo#751 part A (T34, OB-10 1a 06.12.2026): a member of a held DUNGEON group (the held type from the bot's own supervisor
    // state) posts its place the same way also with Gather 0, only while the T34 gate is live (dungeon_link PostPlaceForDungeon):
    // the manager's dungeon_inside instance. Gate off (key 0): false, so the post count and bytes stay as they are.
    bool const heldDungeon = supervisor_ && supervisor_->HoldsDungeonGroup();
    bool const gather = (sPlayerbotAIConfig.botGroupsManagerGather || ai::dungeon_link::PostPlaceForDungeon(heldDungeon)) &&
        edge.groupId && ai::group_mgr::Applies(sPlayerbotAIConfig.botGroupsManager, bot->GetGUIDLow());
    ai::group_mgr::PlaceFacts place;
    bool placeChanged = false;
    if (gather)
    {
        place = ai::manager_facts::ReadPlace(bot);
        placeChanged = !managerPlaceKnown || place.mapId != managerPlaceMap || place.instanceId != managerPlaceInstance;
        managerPlaceMap = place.mapId;
        managerPlaceInstance = place.instanceId;
        managerPlaceKnown = true;
    }
    else
        managerPlaceKnown = false;
    if (!due && !edgeChanged && !placeChanged)
        return;
    if (!InQuestBookScope())
        return;
    float const x = bot->GetPositionX();
    float const y = bot->GetPositionY();
    // V2 G3 GuildFill (AiPlayerbot.DungeonRun.GuildFill, default 0): the bot's own guild facts ride in every edge it posts (read
    // only then, after the change test above: they never make a change on their own), only while the DUNGEON gate is live (the
    // T34 rule of the role below; gate off: the manager forms no DUNGEON group). Key 0: nothing is read, the edge as before.
    if (sPlayerbotAIConfig.dungeonRunGuildFill && ai::dungeon_link::LiveFromConfig() && (due || edgeChanged))
        ai::manager_facts::ReadGuildFill(bot, edge);

    if (due)
    {
        managerStatusLastMs = ai::manager_inbox::PostStamp(nowMs);
        ai::manager_inbox::Event event{};
        event.botLow = bot->GetGUIDLow();
        event.kind = ai::manager_inbox::Kind::Status;
        // twow-repo#751 part A (T34, plan 2.7, OB-10 05.12.2026): the bot's own role from its own roster snapshot (IsTankFor /
        // IsHealFor of itself, PublishRosterSnapshot), only while the DUNGEON gate is live; else 0 (unknown) as before. The plan
        // role and the kit rule of group_mgr::ResolveRole (E2, owner open) stay out of v0.
        event.role = ai::dungeon_link::LiveFromConfig() ? ai::dungeon_link::RoleFact(rosterSnapshot.load(std::memory_order_relaxed)) : 0;
        event.level = uint8(std::min<uint32>(255, bot->GetLevel()));
        event.mapOrDungeon = bot->GetMapId();
        event.seq = ++managerStatusSeq;
        event.hpPct10 = ai::manager_inbox::PerMille(bot->GetHealth(), bot->GetMaxHealth());
        event.manaPct10 = ai::manager_inbox::PerMille(bot->GetPower(POWER_MANA), bot->GetMaxPower(POWER_MANA));
        event.x = x;
        event.y = y;
        event.reason = ai::manager_inbox::PackFlags(ai::manager_facts::ReadFlags(bot, this));
        uint32 key = 0;
        if (!ai::manager_inbox::PackKey(ai::manager_facts::ReadKey(bot), key))
            ai::manager_inbox::CountKeyOverflow();   // a quest id >= 2^23: the key went out empty
        event.reserved = key;
        ai::manager_inbox::Post(event);
    }

    // T33-0: the place right after its status (the manager judges it with that status' alive and busy flags).
    if (gather && (due || placeChanged))
        ai::manager_inbox::Post(ai::group_mgr::MakeGatherPlace(bot->GetGUIDLow(), place));

    // The edge on a change and with every status (after it: the manager stores both from one drain, FIFO). Without Gather
    // every pass that gets here is due or changed its edge.
    if (due || edgeChanged)
        ai::manager_inbox::Post(ai::manager_inbox::MakeEdge(bot->GetGUIDLow(), edge, x, y));
    if (!due)
        return;

    // The wish right after its status: the manager drops a bot's wish on each status, so no wish here = no wish there.
    ai::manager_inbox::WishFacts wish;
    if (ai::manager_facts::ReadWish(bot, this, wish))
        ai::manager_inbox::Post(ai::manager_inbox::MakeWish(bot->GetGUIDLow(), managerStatusSeq, wish));
}

// A3 step 5 (AiPlayerbot.CombatRule.ProgressGuard, default 0; A3 §4.3 R8, CombatRulePolicy.h): one reading of the combat progress
// clock per engine pass, before the pass, for both cohorts while the switch is on. Progress is only damage to the current target or
// a shrinking distance to it; the clock runs per combat episode and keeps running over a target switch. Own bot and own context only.
void PlayerbotAI::ObserveCombatProgress()
{
    ai::combat_rule::ProgressReading reading;
    reading.inCombat = currentEngine == engines[(uint8)BotState::BOT_STATE_COMBAT];
    reading.nowMs = WorldTimer::getMSTime();
    if (reading.inCombat)
    {
        if (Unit* const target = aiObjectContext->GetValue<Unit*>("current target")->Get())
        {
            reading.target = target->GetObjectGuid().GetRawValue();
            reading.targetAlive = target->IsAlive();
            reading.targetHealth = target->GetHealth();
            reading.distance = bot->GetDistance(target, false, DIST_CALC_COMBAT_REACH);
        }
    }
    // The old target died when the reading changed target or the combat ended: a kill.
    if (progressClock.target && progressClock.target != reading.target)
    {
        Unit* const previous = ProgressUnitOnMap(ObjectGuid(progressClock.target));
        reading.previousTargetDied = previous && !previous->IsAlive();
    }
    ai::combat_rule::ProgressStep const step = ai::combat_rule::ObserveProgress(progressClock, reading,
        ai::combat_rule::ProgressLimitsFromConfig());
    progressVerdict = step.verdict;
    ai::combat_rule::CountProgress(bot, step);
    ai::combat_rule::CountProgressBot(bot, progressBotTotals, step);   // P6: the bot's own line (log only)
}

// A3 step 5 (AiPlayerbot.CombatRule.ProgressGuard): after the pass. Counts the combat pass (without OK, and of those while the bot
// auto-attacks) for both cohorts; for the switch's cohort, without progress past the deadline the next pass waits ProgressBackoffMs
// (not while casting, not below LowHealth, never shorter than a delay someone else set) and past the break time the loop is broken.
// A bot with a heal strategy is only counted (its progress is not damage to its own target).
void PlayerbotAI::ActOnCombatProgress()
{
    // The DoNextAction tail can switch engines (ResetStrategies) after the engine call: count and act only on a combat pass.
    if (currentEngine != engines[(uint8)BotState::BOT_STATE_COMBAT])
        return;

    bool swing = false;
    if (combatIdleTick)
    {
        Unit* const victim = bot->GetVictim();
        swing = victim && ((bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING) && bot->CanReachWithMeleeAutoAttack(victim)) ||
            bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr);
    }
    ai::combat_rule::CountCombatPass(bot, combatIdleTick, swing);
    ai::combat_rule::CountCombatPassBot(bot, progressBotTotals, combatIdleTick, swing);   // P6 (log only)

    if (progressVerdict != ai::combat_rule::ProgressVerdict::Backoff && progressVerdict != ai::combat_rule::ProgressVerdict::Break)
        return;
    // A3 step 5 P5 (OB-10 08.11. note (1)): no backoff or break on a pass without a current target (the retarget's own backoff is
    // part TargetRule); the reading still counts that time.
    if (!ai::combat_rule::ProgressMayAct(progressClock))
        return;
    if (!ai::cohort::Applies(sPlayerbotAIConfig.combatRuleProgressGuard, bot->GetGUIDLow()) || ContainsStrategy(STRATEGY_TYPE_HEAL))
        return;

    if (progressVerdict == ai::combat_rule::ProgressVerdict::Break)
        BreakCombatLoop();

    uint32 const backoffMs = sPlayerbotAIConfig.combatRuleProgressBackoffMs;
    if (!backoffMs || bot->IsNonMeleeSpellCasted(true, false, true) || uint32(bot->GetHealthPercent()) < sPlayerbotAIConfig.lowHealth ||
        aiInternalUpdateDelay >= backoffMs)
        return;
    aiInternalUpdateDelay = backoffMs;
    progressBackoffPending = true;
    ai::combat_rule::CountProgressAct(bot, ai::combat_rule::ProgressAct::Backoff);
}

// A3 step 5 (AiPlayerbot.CombatRule.ProgressGuard): the break of a loop without progress. The target goes on the ignore list of
// hotfix 8.2 for ProgressIgnoreSeconds and is dropped as current target; the guard moves nothing. With the supervisor on for the bot,
// one CombatLoop event waits for its CombatGuard frame (switch the target or give up the fight is the owner's decision, A3 R8).
void PlayerbotAI::BreakCombatLoop()
{
    uint32 const nowMs = WorldTimer::getMSTime();
    Unit* const target = progressClock.target ? ProgressUnitOnMap(ObjectGuid(progressClock.target)) : nullptr;
    if (target && target->IsAlive())
    {
        unreachableTargets.Add(progressClock.target, uint32(time(nullptr)), sPlayerbotAIConfig.combatRuleProgressIgnoreSeconds);
        if (aiObjectContext->GetValue<Unit*>("current target")->Get() == target)
            aiObjectContext->GetValue<Unit*>("current target")->Set(nullptr);
    }
    ai::combat_rule::CountProgressAct(bot, ai::combat_rule::ProgressAct::Break);

    // A3 step 5 P5 (CLI-Projekt / OB-00 08.11. point (1), log only): the event below replaces one the frame has not taken yet.
    bool const supervised = sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, bot->GetGUIDLow());
    if (supervised && combatLoopPending)
        ai::combat_rule::CountProgressAct(bot, ai::combat_rule::ProgressAct::LoopOverwrite);

    if (sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, bot->GetGUIDLow()))
    {
        combatLoopEvent = ai::combat_rule::MakeCombatLoopEvent(bot, target ? target->GetEntry() : 0, nowMs,
            nowMs - progressClock.lastProgressMs);
        combatLoopPending = true;
        ai::combat_rule::CountProgressAct(bot, ai::combat_rule::ProgressAct::LoopEvent);
    }
}

// A3 step 5 P5 (OB-10 08.11. note (2)): the guard's target lookup stays on the bot's own map. GetUnit finds a player through the
// global player map and then reads its state from another map's thread; here a player counts only from this map's own player list.
Unit* PlayerbotAI::ProgressUnitOnMap(ObjectGuid guid)
{
    Map* const map = guid ? bot->FindMap() : nullptr;
    if (!map)
        return nullptr;
    if (!guid.IsPlayer())
        return map->GetAnyTypeCreature(guid);
    for (auto itr = map->GetPlayers().getFirst(); itr != nullptr; itr = itr->next())
        if (Player* const player = itr->getSource())
            if (player->GetObjectGuid() == guid)
                return player;
    return nullptr;
}

ai::supervisor::Supervisor* PlayerbotAI::EnsureSupervisor()
{
    if (!supervisor_)
        supervisor_ = std::make_unique<ai::supervisor::Supervisor>(this);
    return supervisor_.get();
}

ai::questbook::QuestBook* PlayerbotAI::EnsureQuestBook(bool shadow)
{
    if (!questBook_)
        questBook_ = std::make_unique<ai::questbook::QuestBook>(this, shadow);
    else
        questBook_->SetShadow(shadow);
    return questBook_.get();
}

ai::questbook::QuestBook* PlayerbotAI::ActiveQuestBook() const
{
    return questBook_ && !questBook_->Shadow() ? questBook_.get() : nullptr;
}

void PlayerbotAI::NoteQuestRewarded(uint32 questId)
{
    if (questBook_)
        questBook_->OnRewarded(questId);
    // A3 step 3 planner P-2b (AiPlayerbot.Planner, default 0; OB-10 B2, OB-60 K1): the planner's own note, outside the book's if
    // (no book, no note there). Off: one config read.
    if (sPlayerbotAIConfig.planner)
        plannerRewardNotes_.Note(questId);
}

void PlayerbotAI::TeleNoteTurnIn(uint32 questId)
{
    if (!sPlayerbotAIConfig.telemetryEnable)
        return;
    ++teleHour_.turnins;
    // OB-40 28.11.2026: repeatables apart (the DB rewarded row grows only on the first completion)
    Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
    if (quest && quest->IsRepeatable())
        ++teleHour_.turninsRep;
}

// twow-repo#601 (AiPlayerbot.ActivityTrace.TurnIn, log only, default 0; TurnInTracePolicy.h). Bot thread only: the bot's own
// Player, its own supervisor and plan state.
namespace
{
uint64 TurnInXpTotal(Player* bot)
{
    uint64 total = 0;
    for (uint32 l = 1; l < bot->GetLevel(); ++l)
        total += sObjectMgr.GetXPForLevel(l);
    return total + bot->GetUInt32Value(PLAYER_XP);
}
}

void PlayerbotAI::TurnInTraceMark(uint32 questId)
{
    if (!sPlayerbotAIConfig.activityTraceTurnIn || !bot)
        return;
    turnInMark_.questId = questId;
    turnInMark_.xpTotal = TurnInXpTotal(bot);
    turnInMark_.money = bot->GetMoney();
}

void PlayerbotAI::TurnInTraceDirect(uint32 questId)
{
    if (!sPlayerbotAIConfig.activityTraceTurnIn || !bot)
        return;
    namespace tt = ai::turnin_trace;
    std::int64_t const xp = tt::XpGained(turnInMark_, questId, TurnInXpTotal(bot));
    std::int64_t const money = tt::MoneyChange(turnInMark_, questId, bot->GetMoney());
    tt::Source const src = turnInMark_.questId == questId ? tt::Source::Direct : tt::Source::Unmarked;
    turnInMark_ = tt::XpMark();
    WriteTurnInTrace(questId, src, xp, money);
}

void PlayerbotAI::TurnInTracePacket(uint32 questId, uint32 xp, int32 money)
{
    if (!sPlayerbotAIConfig.activityTraceTurnIn || !bot)
        return;
    WriteTurnInTrace(questId, ai::turnin_trace::Source::Packet, xp, money);
}

void PlayerbotAI::WriteTurnInTrace(uint32 questId, ai::turnin_trace::Source src, std::int64_t xp, std::int64_t money)
{
    ai::turnin_trace::Facts f;
    f.guid = bot->GetGUIDLow();
    f.level = bot->GetLevel();
    f.questId = questId;
    if (Quest const* quest = sObjectMgr.GetQuestTemplate(questId))
    {
        f.questLevel = int32(quest->GetQuestLevel()) > 0 ? quest->GetQuestLevel() : 0;   // -1 (the player's level) shows 0
        f.choices = quest->GetRewChoiceItemsCount();
        f.repeatable = quest->IsRepeatable();
    }
    f.xp = xp;
    f.money = money;
    f.source = src;
    if (sPlayerbotAIConfig.planner && supervisor_)
    {
        ai::planner::PlanState& plan = supervisor_->Plan();
        f.planTier = plan.lastTier;
        if (plan.pick.has)
        {
            f.planKind = ai::planner::KindName(plan.pick.kind);
            f.planQuest = plan.pick.questId;
        }
    }
    sLog.outBasic("%s", ai::turnin_trace::FormatLine(f).c_str());
}

// twow-repo#640 TELE-01 Stage B: the bot's own Player only, on its own thread. Gear: slots 0-18 with the item template and the
// bot's stat weight (the rule EquipUpgradesAction equips by); a fishing pole in a slot keeps the slot's last item (fishing is not
// a gear change) and the last gear score. Skills: pure values (no lure bonus). XP: the level's cumulative XP plus PLAYER_XP.
void PlayerbotAI::TeleSnapshot(TeleHourSnap& snap, TeleHourSnap const* last)
{
    namespace th = ai::tele_hour;
    bool pole = false;
    uint32 ilvlSum = 0;
    uint32 filled = 0;
    snap.emptySlots = 0;
    Item* mainHand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    bool const twoHand = mainHand && mainHand->GetProto() && mainHand->GetProto()->InventoryType == INVTYPE_2HWEAPON;
    for (uint8 s = 0; s < th::GearSlots; ++s)
    {
        snap.gear[s] = th::Slot();
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, s);
        ItemPrototype const* proto = item ? item->GetProto() : nullptr;
        if (proto && proto->Class == ITEM_CLASS_WEAPON && proto->SubClass == ITEM_SUBCLASS_WEAPON_FISHING_POLE)
        {
            pole = true;
            if (last)
                snap.gear[s] = last->gear[s];
            continue;
        }
        if (!th::CountsSlot(s))
            continue;
        if (!proto)
        {
            if (!(s == EQUIPMENT_SLOT_OFFHAND && twoHand))
                ++snap.emptySlots;
            continue;
        }
        snap.gear[s].entry = proto->ItemId;
        snap.gear[s].weight = sRandomItemMgr.ItemStatWeight(bot, item);
        ilvlSum += proto->ItemLevel;
        ++filled;
    }
    snap.ilvlAvg = filled ? float(ilvlSum) / float(filled) : 0.0f;
    snap.gs = pole && last ? last->gs : GetEquipGearScore(bot, false, false);
    for (uint8 i = 0; i < th::SkillCount; ++i)
        snap.skills[i] = bot->HasSkill(th::Skills[i]) ? bot->GetSkillValuePure(th::Skills[i]) : 0;
    uint64 total = 0;
    for (uint32 l = 1; l < bot->GetLevel(); ++l)
        total += sObjectMgr.GetXPForLevel(l);
    snap.xpTotal = total + bot->GetUInt32Value(PLAYER_XP);
}

// twow-repo#640 TELE-01 Stage B (AiPlayerbot.Telemetry.Enable): every pass ticks the bot's own hour clock and counts the deaths;
// the first pass takes the baseline; the first pass of a later hour takes a snapshot and writes the finished hour's [BotHour]
// line against the last snapshot. Snapshot work runs once an hour.
void PlayerbotAI::TeleHourTick(uint32 now)
{
    namespace th = ai::tele_hour;
    bool const dead = !bot->IsAlive();
    if (!teleHour_.baseline)
    {
        // a bot that starts dead has not died in this hour
        teleHour_.wasDead = dead;
        teleHour_.clock.Tick(now);
        TeleSnapshot(teleHour_.prev, nullptr);
        teleHour_.baseline = true;
        return;
    }
    if (dead && !teleHour_.wasDead)
        ++teleHour_.deaths;
    teleHour_.wasDead = dead;
    if (!teleHour_.clock.Tick(now))
        return;
    TeleHourSnap cur;
    TeleSnapshot(cur, &teleHour_.prev);
    th::Line line;
    line.bot = bot->GetGUIDLow();
    line.level = bot->GetLevel();
    line.hour = teleHour_.clock.hour;
    line.online = teleHour_.clock.online;
    line.xp = th::XpGained(teleHour_.prev.xpTotal, cur.xpTotal);
    line.turnins = teleHour_.turnins;
    line.turninsRep = teleHour_.turninsRep;
    line.deaths = teleHour_.deaths;
    line.gear = th::DiffGear(teleHour_.prev.gear, teleHour_.prev2.gear, teleHour_.havePrev2, cur.gear);
    line.skillUps = th::SkillUps(teleHour_.prev.skills, cur.skills);
    line.gsDelta = int64(cur.gs) - int64(teleHour_.prev.gs);
    line.ilvlAvg = cur.ilvlAvg;
    line.emptySlots = cur.emptySlots;
    line.gs = cur.gs;
    line.skills = th::FormatSkills(cur.skills);
    line.partial = teleHour_.clock.partial;
    sLog.outBasic("%s", th::FormatLine(line).c_str());
    teleHour_.prev2 = teleHour_.prev;
    teleHour_.havePrev2 = true;
    teleHour_.prev = cur;
    teleHour_.turnins = 0;
    teleHour_.turninsRep = 0;
    teleHour_.deaths = 0;
    teleHour_.clock.StartHour(now);
}

// A3 R9 / R2 wiring pair R9-2 (twow-repo#575; AiPlayerbot.Replan / Replan.Shadow, default 0; DESIGN-R9-2 D3/D6/D7/D12): the
// relocation latch. Writers merge with a CAS loop (ReplanWirePolicy.h rules), because the ack can run on the world thread or on
// a master holder's map thread. With both keys 0 every writer returns at once, so nothing changes against P-2b.
template <typename Merge>
static void MergeRelocLatch(std::atomic<std::uint64_t>& latch, Merge merge)
{
    std::uint64_t cur = latch.load(std::memory_order_relaxed);
    while (!latch.compare_exchange_weak(cur, merge(cur), std::memory_order_acq_rel, std::memory_order_relaxed))
    {
    }
}

bool PlayerbotAI::ReplanWired() const
{
    return sPlayerbotAIConfig.replan || sPlayerbotAIConfig.replanShadow;
}

void PlayerbotAI::SetLastRelocSource(ai::replan::RelocSource source)
{
    if (!ReplanWired())
        return;
    std::uint32_t const now = WorldTimer::getMSTime();
    MergeRelocLatch(lastRelocSource_, [source, now](std::uint64_t l) { return ai::replan_wire::MergeSite(l, source, now); });
}

void PlayerbotAI::MarkRelocHop()
{
    if (!ReplanWired())
        return;
    std::uint32_t const now = WorldTimer::getMSTime();
    MergeRelocLatch(lastRelocSource_, [now](std::uint64_t l) { return ai::replan_wire::MergeHop(l, now); });
}

void PlayerbotAI::NoteTeleportAck()
{
    if (!ReplanWired())
        return;
    std::uint32_t const now = WorldTimer::getMSTime();
    MergeRelocLatch(lastRelocSource_, [now](std::uint64_t l) { return ai::replan_wire::MergeAck(l, now); });
}

ai::replan_wire::Taken PlayerbotAI::TakeLastRelocSource(std::uint32_t nowMs)
{
    return ai::replan_wire::Take(lastRelocSource_.exchange(0, std::memory_order_acq_rel), nowMs);
}

// A planner tick without a jump: a resync ack (zero-distance NearTeleportTo) leaves an acked entry, dropped once stale so it never
// labels a later jump; an acked hop mark is dropped at once (OB-10 R-3: one-shot, a short hop is no jump and must not hide one).
void PlayerbotAI::ExpireLastRelocSource(std::uint32_t nowMs)
{
    std::uint64_t cur = lastRelocSource_.load(std::memory_order_relaxed);
    if (ai::replan_wire::DropAtTickEnd(cur, nowMs))
        lastRelocSource_.compare_exchange_strong(cur, 0, std::memory_order_acq_rel, std::memory_order_relaxed);
}

bool PlayerbotAI::InQuestBookScope()
{
    return bot && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster();
}

// A3 step 2 H5 (QuestNeedPolicy.h, AiPlayerbot.QuestBook.NeedPerObjective, default 0). Switch first: off = one config read.
bool PlayerbotAI::QuestNeedApplies()
{
    return sPlayerbotAIConfig.questBookNeedPerObjective && bot &&
        ai::quest_need::H5Applies(sPlayerbotAIConfig.questBookNeedPerObjective, bot->GetGUIDLow(), bot->GetLevel()) && InQuestBookScope();
}

bool PlayerbotAI::QuestNeedItemUseApplies()
{
    return sPlayerbotAIConfig.questBookNeedPerObjectiveItemUse && QuestNeedApplies();
}

ai::quest_need::BotState* PlayerbotAI::QuestNeedState()
{
    if (!questNeed_)
    {
        if (!(sPlayerbotAIConfig.questBookNeedPerObjectiveLog && InQuestBookScope()) && !QuestNeedItemUseApplies())
            return nullptr;
        questNeed_ = std::make_unique<ai::quest_need::BotState>();
    }
    return questNeed_.get();
}

void PlayerbotAI::QuestNeedOnCredit(uint32 questId)
{
    if (!QuestNeedApplies())
        return;
    // the objective values are cached for up to 1 s, the set and the per-entry "need for quest" answers (the grind pick's reads)
    // for up to 2 s: a credit that completes an objective takes its entries out on the next read. The per-entry answers reset are
    // those of the entries in the set before this credit (only answers already made; nothing new is created).
    for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; ++objective)
        if (Value<bool>* const need = aiObjectContext->GetValue<bool>("need quest objective", std::to_string(questId) + "," + std::to_string(objective)))
            need->Reset();
    if (Value<std::vector<int32>>* const needed = aiObjectContext->GetValue<std::vector<int32>>("needed quest entries"))
    {
        for (int32 const entry : needed->LazyGet())
            if (aiObjectContext->HasValue("need for quest", std::to_string(entry)))
                if (Value<bool>* const answer = aiObjectContext->GetValue<bool>("need for quest", std::to_string(entry)))
                    answer->Reset();
        needed->Reset();
    }
}

void PlayerbotAI::QuestNeedOnKillCredit(uint32 creditEntry)
{
    if (!questNeed_)
        return;
    questNeed_->stats.credited += questNeed_->cap.NoteCredit(creditEntry, WorldTimer::getMSTime());
}

void PlayerbotAI::QuestNeedOnItemUse(uint32 itemId, uint64 targetRaw, uint32 creditKey)
{
    ai::quest_need::BotState* const state = QuestNeedState();
    if (!state)
        return;
    state->stats.uses++;
    // The open quests this use can serve (OB-60 16.11. item 3): the item is the quest's source item, or an open objective names the
    // target's entry. Any progress of one of them within the window credits the use, not only a kill credit of the target's entry.
    bool const gameObject = (creditKey & 0x80000000u) != 0;
    uint32 const entry = creditKey & 0x7FFFFFFFu;
    ai::quest_need::UseQuests quests{};
    std::size_t n = 0;
    for (auto const& questStatus : bot->getQuestStatusMap())
    {
        if (n >= quests.size())
            break;
        if (questStatus.second.m_status != QUEST_STATUS_INCOMPLETE)
            continue;
        Quest const* quest = sObjectMgr.GetQuestTemplate(questStatus.first);
        if (!quest || !quest->IsActive())
            continue;
        bool serves = quest->GetSrcItemId() == itemId;
        for (uint32 i = 0; i < QUEST_SOURCE_ITEM_IDS_COUNT && !serves; ++i)
            serves = quest->ReqSourceId[i] == itemId;
        for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT && !serves; ++objective)
        {
            int32 const req = quest->ReqCreatureOrGOId[objective];
            bool const target = (req > 0 && !gameObject && uint32(req) == entry) || (req < 0 && gameObject && uint32(-req) == entry);
            serves = target && questStatus.second.m_creatureOrGOcount[objective] < quest->ReqCreatureOrGOCount[objective];
        }
        if (serves)
            quests[n++] = questStatus.first;
    }
    state->cap.NoteUse(itemId, targetRaw, creditKey, WorldTimer::getMSTime(), quests);
}

void PlayerbotAI::QuestNeedOnQuestProgress(uint32 questId)
{
    if (!questNeed_)
        return;
    questNeed_->stats.credited += questNeed_->cap.NoteQuestCredit(questId, WorldTimer::getMSTime());
}

void PlayerbotAI::QuestNeedWriteHour(uint32 hourStart)
{
    // reads only the state of the last hour tick (also called from the destructor)
    if (!questNeed_ || !hourStart || !sPlayerbotAIConfig.questBookNeedPerObjectiveLog)
        return;
    ai::quest_need::BotState const& s = *questNeed_;
    sLog.outBasic("%s", ai::quest_need::FormatNeedLine(s.guidLow, s.level, s.applies, hourStart, s.stats).c_str());
    sLog.outBasic("%s", ai::quest_need::FormatItemUseLine(s.guidLow, s.level, s.itemUseApplies, hourStart, s.stats).c_str());
}

void PlayerbotAI::QuestNeedHourTick(uint32 nowSec)
{
    ai::quest_need::BotState* const state = QuestNeedState();
    if (!state)
        return;
    state->cap.Expire(WorldTimer::getMSTime());
    // the line of the past hour carries the snapshot of its last tick; the snapshot is refreshed after it
    if (state->clock.Due(nowSec))
    {
        QuestNeedWriteHour(state->clock.hourStart);
        state->stats = ai::quest_need::HourStats();
        state->clock.hourStart = ai::quest_need::HourClock::StartOf(nowSec);
    }
    state->guidLow = bot->GetGUIDLow();
    state->level = bot->GetLevel();
    state->applies = QuestNeedApplies();
    state->itemUseApplies = state->applies && sPlayerbotAIConfig.questBookNeedPerObjectiveItemUse;
}

PlayerbotAI::~PlayerbotAI()
{
    // s7r (BotGroups.WorldThreadDefer): lines a manager handed to this bot are written at logout, not lost (world thread).
    DrainDeferredLogs();

    // twow-repo#726 W4 (QuestTurnIn.DeferCount): a logout ends the open deferral episodes; at server stop they stay open
    // (censored at run end).
    if (sPlayerbotAIConfig.questTurnInDeferCount && bot && aiObjectContext && !World::IsStopped())
        aiObjectContext->GetValue<TravelTarget*>("travel target")->Get()->CloseTurnInDeferrals();

    // A3 step 2 H5 (QuestBook.NeedPerObjective.Log): the partial hour of a bot that logs out.
    if (questNeed_)
        QuestNeedWriteHour(questNeed_->clock.hourStart);

    // A3 step 3 mailbox pair (SupervisorMail.cpp): undelivered mail goes with the AI (logout, release to a client); every removal
    // site still holds the Player (HostHooks RemoveBotAI). No ring open anywhere = one atomic load, no lock.
    if (bot)
        ai::supervisor::Forget(bot->GetGUIDLow());

    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        if (engines[i])
            delete engines[i];
    }

    if (aiObjectContext)
        delete aiObjectContext;
}

void PlayerbotAI::RevalidateMasterPointer()
{
    // The masterGuid shadow (set in SetMaster) is the safe lookup key - the
    // cached `master` pointer is never dereferenced here. If the Player it named
    // is gone, or a DIFFERENT live Player now holds that guid, drop both.
    if (!master)
        return;
    Player* live = masterGuid ? sObjectAccessor.FindPlayer(masterGuid) : nullptr;
    if (live != master)
    {
        master = nullptr;
        masterGuid = ObjectGuid();
    }
}

namespace
{
// #416: times one UpdateAI call and reports it when it ran long.
struct SlowUpdateProbe
{
    PlayerbotAI* ai;
    uint32 start;
    ~SlowUpdateProbe()
    {
        uint32 const elapsedMs = WorldTimer::getMSTimeDiffToNow(start);
        if (elapsedMs > ai::stall_guard::SlowUpdateMs)
            ai->ReportSlowUpdate(elapsedMs);
    }
};
}

void PlayerbotAI::ReportSlowUpdate(uint32 elapsedMs)
{
    uint32 const now = uint32(time(nullptr));
    if (!ai::stall_guard::ShouldLog(lastSlowUpdateLog, now, ai::stall_guard::SlowUpdateLogSeconds))
        return;
    lastSlowUpdateLog = now;

    std::string travel = "none";
    uint32 travelStatus = 0;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
    {
        travelStatus = uint32(target->GetStatus());
        if (target->GetDestination())
            travel = target->GetDestination()->GetTitle();
    }

    // #416: the phase - alive/dead/ghost, time since login and revive, the last
    // action of the running engine and the travel candidates checked.
    char const* phase = bot->IsAlive() ? "alive" : (bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) ? "ghost" : "dead");
    uint32 const sinceLogin = firstUpdateTime ? now - firstUpdateTime : 0;
    int32 const sinceRevive = lastReviveTime ? int32(now - lastReviveTime) : -1;
    std::string const lastAction = currentEngine ? currentEngine->GetLastAction() : "";

    sLog.outBasic("[BotSlowUpdate] bot=%u name=%s ms=%u map=%u zone=%u level=%u combat=%u dead=%u travel=\"%s\" travel_status=%u"
        " phase=%s since_login_s=%u since_revive_s=%d state=%u last_action=\"%s\" candidates=%u"
        " slowest_action=\"%s\" action_ms=%u top_actions=\"%s\" path_builds=%u path_ms=%u",
        bot->GetGUIDLow(), bot->GetName(), elapsedMs, bot->GetMapId(), bot->GetZoneId(), bot->GetLevel(),
        bot->IsInCombat() ? 1u : 0u, bot->IsAlive() ? 0u : 1u, travel.c_str(), travelStatus,
        phase, sinceLogin, sinceRevive, uint32(currentState), lastAction.c_str(), travelChooseChecked,
        updateActions.top[0].name.c_str(), updateActions.top[0].ms, updateActions.Format().c_str(),
        PathFinderStats::builds, PathFinderStats::buildMs);
}

bool PlayerbotAI::CheckReachProgress(Unit* target, float distance)
{
    if (!target)
        return false;

    // twow-repo#630 (AiPlayerbot.Rotation.ReachPlayerMaster): with a real player as master the check never ran (mode 0 keeps
    // that); with the mode on the bot drops only its own target (the caller), the player's group and target stay as they are.
    bool const playerMaster = HasRealPlayerMaster();
    if (!ai::unreachable::Checks(playerMaster, ai::cohort::Applies(sPlayerbotAIConfig.rotationReachPlayerMaster, bot->GetGUIDLow())))
        return false;

    uint32 const now = uint32(time(nullptr));
    if (!reachApproach.Update(target->GetObjectGuid().GetRawValue(), distance, now))
        return false;

    uint32 const ignoreSeconds = ai::unreachable::IgnoreFor(playerMaster);
    unreachableTargets.Add(target->GetObjectGuid().GetRawValue(), now, ignoreSeconds);
    if (ReplanWired())
        ++replanUnreachable_;   // R9-2 (twow-repo#575): Sample.unreachable, a diagnosis field of the [Replan] line
    reachApproach.Reset();
    if (!lastUnreachableLog || now - lastUnreachableLog >= ai::unreachable::LogSeconds)
    {
        lastUnreachableLog = now;
        // twow-repo#575 (live pin 3s, 04.12.2026, AiPlayerbot.Path.RouteFailDetail): with the trace on, the target's guid and its
        // height above the bot at the end, so a loop on one mob can be told from several mobs of one entry, and a ledge or water
        // target shows. Off: empty, the line as before.
        char reachDiag[48] = "";
        if (sPlayerbotAIConfig.pathRouteFailDetail)
            snprintf(reachDiag, sizeof(reachDiag), " guid=%u dz=%.1f", target->GetGUIDLow(), target->GetPositionZ() - bot->GetPositionZ());
        sLog.outBasic("[Unreachable] bot=%u level=%u target_entry=%u distance=%.1f seconds=%u map=%u zone=%u master=%s ignore_s=%u"
            " cohort=%c%s",
            bot->GetGUIDLow(), bot->GetLevel(), target->GetEntry(), distance, ai::unreachable::WindowSeconds,
            bot->GetMapId(), bot->GetZoneId(), playerMaster ? "player" : "bot", ignoreSeconds, ai::cohort::Letter(bot->GetGUIDLow()),
            reachDiag);
    }
    // twow-repo#703 item 4 (AiPlayerbot.Rotation.UnreachableGiveUp): every [Unreachable] result counts per guid; the key first, so
    // mode 0 keeps no state. The 300 s ignore above stays until K.
    if (sPlayerbotAIConfig.rotationUnreachableGiveUp)
        UnreachableGiveUp(target, now);
    return true;
}

// twow-repo#703 item 4 (AiPlayerbot.Rotation.UnreachableGiveUp, design v2 85574eca, OB-10 OK 11.11.2026): a roster bot on its own
// (no group or not its leader) that hit [Unreachable] K times on one guid within the window gives that target up - the whole
// engagement goes (ClearEngagement), the ignore lasts LongIgnoreSeconds, and the camp of the current quest objective of that entry
// is marked empty for MarkSeconds (at most once per MarkGuardSeconds per (quest, entry)), so the router picks another target.
void PlayerbotAI::UnreachableGiveUp(Unit* target, uint32 now)
{
    namespace ug = ai::unreachable_giveup;
    Group* const group = bot->GetGroup();
    if (!ug::Active(sPlayerbotAIConfig.rotationUnreachableGiveUp, ai::cohort::Applies(sPlayerbotAIConfig.rotationUnreachableGiveUp, bot->GetGUIDLow()),
            ug::Counts(sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()), HasRealPlayerMaster(), group != nullptr,
                group && group->GetLeaderGuid() == bot->GetObjectGuid())))
        return;

    uint64 const guid = target->GetObjectGuid().GetRawValue();
    uint32 const count = unreachableGiveUp.Note(guid, now);
    if (count < ug::K)
        return;

    // 1. The engagement drop, also for this roster bot; the long ignore replaces the 300 s one.
    unreachableTargets.Add(guid, now, ug::LongIgnoreSeconds);
    if (aiObjectContext->GetValue<Unit*>("current target")->Get() == target)
        aiObjectContext->GetValue<Unit*>("current target")->Set(nullptr);
    ClearEngagement(target);

    // 2. The quest camp: only the current quest objective of this entry, a fixed duration, the 1 h guard.
    int32 const entry = int32(target->GetEntry());
    uint32 quest = 0;
    uint32 markSeconds = 0;
    bool evicted = false;
    char const* mark = "none";
    TravelTarget* travel = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get();
    if (uint32 const objectiveQuest = travel ? travel->UnreachableCampQuest(entry) : 0)
    {
        quest = objectiveQuest;
        if (unreachableMarkGuard.Allows(objectiveQuest, entry, now))
        {
            evicted = travel->MarkUnreachableCamp(objectiveQuest, entry, ug::MarkSeconds * 1000u);
            unreachableMarkGuard.Note(objectiveQuest, entry, now);
            markSeconds = ug::MarkSeconds;
            mark = "set";
        }
        else
            mark = "skip_1h";
    }

    // 3. One line per give-up (rare: K results of 20 s windows with 300 s ignores between them).
    sLog.outBasic("[UnreachableGiveUp] bot=%u guid=%u entry=%u quest=%u count=%u ignore_s=%u mark_s=%u mark=%s evicted=%u"
        " reason=unreachable_k cohort=%c",
        bot->GetGUIDLow(), target->GetObjectGuid().GetCounter(), target->GetEntry(), quest, count, ug::LongIgnoreSeconds, markSeconds,
        mark, evicted ? 1u : 0u, ai::cohort::Letter(bot->GetGUIDLow()));

    // 4. twow-repo#703 item 4b (Rotation.UnreachableLock): lock this guid and its entry near the spot, solo only; the key first.
    if (sPlayerbotAIConfig.rotationUnreachableLock &&
        ug::LockActive(sPlayerbotAIConfig.rotationUnreachableLock, ai::cohort::Applies(sPlayerbotAIConfig.rotationUnreachableLock, bot->GetGUIDLow()),
            group != nullptr))
        ArmUnreachableLock(target, entry, now);
}

// twow-repo#703 item 4b (AiPlayerbot.Rotation.UnreachableLock, design 20.11.2026 L1-L8): the only writer of the locks, called
// from UnreachableGiveUp after its line. (1) The lock. (2) A swing on a same-entry unit near the spot that is not hitting the bot
// or its pet stops (an earlier [Unreachable] on a sibling left it). (3) The pet stops the same way, and on the given-up unit.
// (4) One line. No threat change, no combat stop (L1, L4). Creatures only, as in the read (a player or pet target arms nothing).
void PlayerbotAI::ArmUnreachableLock(Unit* target, int32 entry, uint32 now)
{
    if (!target->GetObjectGuid().IsCreature())
        return;

    namespace ug = ai::unreachable_giveup;
    bool const evicted = unreachableLocks.Arm(target->GetObjectGuid().GetRawValue(), entry, target->GetMapId(),
        target->GetPositionX(), target->GetPositionY(), now);

    Pet* const pet = bot->GetPet();
    auto attacksUs = [this, pet](Unit* unit)
    {
        Unit* const its = unit->GetVictim();
        return its && (its == bot || (pet && its == pet));
    };
    auto lockMatch = [this, now](Unit* unit)
    {
        if (!unit->GetObjectGuid().IsCreature())
            return ug::Match::None;
        return unreachableLocks.Find(unit->GetObjectGuid().GetRawValue(), int32(unit->GetEntry()), unit->GetMapId(),
            unit->GetPositionX(), unit->GetPositionY(), now);
    };

    bool victimStop = false;
    if (Unit* const victim = bot->GetVictim())
        if (lockMatch(victim) == ug::Match::Entry && !ug::MayDefend(ug::Match::Entry, attacksUs(victim), false))
        {
            bot->AttackStop();
            victimStop = true;
        }

    bool petStop = false;
    if (Unit* const petVictim = pet ? pet->GetVictim() : nullptr)
        if (petVictim == target ||
            (lockMatch(petVictim) == ug::Match::Entry && !ug::MayDefend(ug::Match::Entry, attacksUs(petVictim), false)))
        {
            pet->AttackStop();
            petStop = true;
        }

    sLog.outBasic("[UnreachableLock] state=arm bot=%u guid=%u entry=%u map=%u x=%.0f y=%.0f lock_s=%u radius=%.0f victim_stop=%u pet_stop=%u"
        " evicted=%u cohort=%c",
        bot->GetGUIDLow(), target->GetObjectGuid().GetCounter(), uint32(entry), target->GetMapId(), target->GetPositionX(),
        target->GetPositionY(), ug::LockSeconds, ug::EntryRadiusYards, victimStop ? 1u : 0u, petStop ? 1u : 0u, evicted ? 1u : 0u,
        ai::cohort::Letter(bot->GetGUIDLow()));
}

// twow-repo#703 item 4b (Rotation.UnreachableLock): the read of the locks at the pick sites; true = skip the unit. Mode 0
// returns in the first statement. Bot thread, no game-state writes. Not gated on purpose (self-defence and "has attackers"
// stay): the attackers list and the closest attacker targeting the bot. UnreachableLockWouldBlock below is its log-free twin.
bool PlayerbotAI::UnreachableLockBlocks(Unit* unit, ai::unreachable_giveup::Path path)
{
    if (!sPlayerbotAIConfig.rotationUnreachableLock || !unit)
        return false;

    namespace ug = ai::unreachable_giveup;
    uint32 const now = uint32(time(nullptr));
    if (!unreachableLocks.Any(now) || !unit->GetObjectGuid().IsCreature() || bot->GetGroup())
        return false;

    uint64 const guid = unit->GetObjectGuid().GetRawValue();
    int32 const entry = int32(unit->GetEntry());
    uint32 const map = unit->GetMapId();
    float const x = unit->GetPositionX();
    float const y = unit->GetPositionY();
    ug::Match const match = unreachableLocks.Find(guid, entry, map, x, y, now);
    if (match == ug::Match::None)
        return false;

    Pet* const pet = bot->GetPet();
    Unit* const victim = unit->GetVictim();
    bool const attacksBotOrPet = victim && (victim == bot || (pet && victim == pet));
    // Hittable now only for the given-up unit when it attacks the bot or its pet (L2): no line-of-sight test per candidate.
    bool const hittableNow = match == ug::Match::Guid && attacksBotOrPet &&
        (bot->CanReachWithMeleeAttack(unit) || (IsRanged(bot) && bot->IsWithinLOSInMap(unit) && bot->GetDistance(unit) <= GetRange("spell")));
    bool const defend = ug::MayDefend(match, attacksBotOrPet, hittableNow);
    if (unreachableLockLog.Note(path, defend, now))
    {
        sLog.outBasic("[UnreachableLock] state=block bot=%u guid=%u entry=%u match=%s path=%s attacks_bot=%u left_s=%u"
            " n_grind_att=%u n_grind_cand=%u n_assist=%u n_attack=%u n_pull=%u defended=%u cohort=%c",
            bot->GetGUIDLow(), unit->GetObjectGuid().GetCounter(), unit->GetEntry(), ug::MatchName(match), ug::PathName(path),
            attacksBotOrPet ? 1u : 0u, unreachableLocks.LeftFor(match, guid, entry, map, x, y, now),
            unreachableLockLog.Blocked(ug::Path::GrindAttacker), unreachableLockLog.Blocked(ug::Path::GrindCandidate),
            unreachableLockLog.Blocked(ug::Path::Assist), unreachableLockLog.Blocked(ug::Path::Attack),
            unreachableLockLog.Blocked(ug::Path::Pull), unreachableLockLog.defended, ai::cohort::Letter(bot->GetGUIDLow()));
        unreachableLockLog.Reset(now);
    }
    return !defend;
}

// twow-repo#703 item 4b: the verdict of UnreachableLockBlocks without its block line and counts, for the CastLosGate pre-scan in
// TargetValue::FindTarget (a locked unit is no reachable alternative there). Same gates, same rule; reads only.
bool PlayerbotAI::UnreachableLockWouldBlock(Unit* unit)
{
    if (!sPlayerbotAIConfig.rotationUnreachableLock || !unit)
        return false;

    namespace ug = ai::unreachable_giveup;
    uint32 const now = uint32(time(nullptr));
    if (!unreachableLocks.Any(now) || !unit->GetObjectGuid().IsCreature() || bot->GetGroup())
        return false;

    ug::Match const match = unreachableLocks.Find(unit->GetObjectGuid().GetRawValue(), int32(unit->GetEntry()), unit->GetMapId(),
        unit->GetPositionX(), unit->GetPositionY(), now);
    if (match == ug::Match::None)
        return false;

    Pet* const pet = bot->GetPet();
    Unit* const victim = unit->GetVictim();
    bool const attacksBotOrPet = victim && (victim == bot || (pet && victim == pet));
    bool const hittableNow = match == ug::Match::Guid && attacksBotOrPet &&
        (bot->CanReachWithMeleeAttack(unit) || (IsRanged(bot) && bot->IsWithinLOSInMap(unit) && bot->GetDistance(unit) <= GetRange("spell")));
    return !ug::MayDefend(match, attacksBotOrPet, hittableNow);
}

// twow-repo#630 follow-up (AiPlayerbot.Rotation.ReachDropEngagement): the caller dropped only "current target"; every other
// value that still names the target kept a stealthed rogue in combat (its own "attack target" counts as an attacker), so the
// combat engine - without follow - never ended. Only for a real player's bot: a random bot's targets are its own business.
void PlayerbotAI::DropUnreachableEngagement(Unit* target)
{
    if (!target || !HasRealPlayerMaster() || !ai::cohort::Applies(sPlayerbotAIConfig.rotationReachDropEngagement, bot->GetGUIDLow()))
        return;

    ai::reach_drop::Held const held = ClearEngagement(target);
    if (!held.Any())
        return;

    // Every such drop (player groups only, rare): a watch can count them (the [Unreachable] line has a 5 min budget per bot).
    sLog.outBasic("[ReachDrop] bot=%u target_entry=%u attack=%u pull=%u old=%u selection=%u victim=%u cohort=%c",
        bot->GetGUIDLow(), target->GetEntry(), held.attackTarget ? 1u : 0u, held.pullTarget ? 1u : 0u, held.oldTarget ? 1u : 0u,
        held.selection ? 1u : 0u, held.victim ? 1u : 0u, ai::cohort::Letter(bot->GetGUIDLow()));
}

// The drop steps of DropUnreachableEngagement (twow-repo#630 follow-up), without its gate; twow-repo#703 item 4
// (Rotation.UnreachableGiveUp) uses them for a roster bot on its own. Returns what still named the target.
ai::reach_drop::Held PlayerbotAI::ClearEngagement(Unit* target)
{
    ObjectGuid const guid = target->GetObjectGuid();
    ai::reach_drop::Held held;
    Value<ObjectGuid>* attackTarget = aiObjectContext->GetValue<ObjectGuid>("attack target");
    held.attackTarget = attackTarget->Get() == guid;
    if (held.attackTarget)
        attackTarget->Set(ObjectGuid());
    Value<Unit*>* pullTarget = aiObjectContext->GetValue<Unit*>("pull target");
    held.pullTarget = pullTarget->Get() == target;
    if (held.pullTarget)
    {
        if (PullStrategy* pull = PullStrategy::Get(this))
            pull->OnPullEnded();
        pullTarget->Set(nullptr);
    }
    Value<Unit*>* oldTarget = aiObjectContext->GetValue<Unit*>("old target");
    held.oldTarget = oldTarget->Get() == target;
    if (held.oldTarget)
        oldTarget->Set(nullptr);
    held.selection = bot->GetSelectionGuid() == guid;
    if (held.selection)
        bot->SetSelectionGuid(ObjectGuid());
    held.victim = bot->GetVictim() == target;
    if (held.victim)
        bot->AttackStop();
    if (!held.Any())
        return held;

    // The cached attacker values see the change at once (as OnCombatStarted does for a new target).
    if (sPlayerbotAIConfig.perfAttackersSingleList)
        aiObjectContext->GetValue<std::list<ObjectGuid>>("attackers")->Reset();
    else
        aiObjectContext->GetValue<std::list<ObjectGuid>>("attackers", 1)->Reset();
    aiObjectContext->GetValue<bool>("has attackers")->Reset();
    return held;
}

void PlayerbotAI::ReportIdle(uint32 idleSeconds)
{
    std::string travel = "none";
    uint32 travelStatus = 0;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
    {
        travelStatus = uint32(target->GetStatus());
        if (target->GetDestination())
            travel = target->GetDestination()->GetTitle();
    }

    std::string strategies;
    for (std::string_view name : GetStrategies(BotState::BOT_STATE_NON_COMBAT))
    {
        if (!strategies.empty())
            strategies += ',';
        strategies += name;
        if (strategies.size() > 240)
            break;
    }

    char const* phase = bot->IsAlive() ? "alive" : (bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) ? "ghost" : "dead");
    std::string const lastAction = currentEngine ? currentEngine->GetLastAction() : "";
    sLog.outBasic("[Idle] bot=%u name=%s level=%u idle_min=%u map=%u zone=%u x=%.0f y=%.0f phase=%s combat=%u state=%u"
        " group=%u last_action=\"%s\" travel=\"%s\" travel_status=%u quest_stage=%d quests=%u strategies=\"%s\"",
        bot->GetGUIDLow(), bot->GetName(), bot->GetLevel(), idleSeconds / 60, bot->GetMapId(), bot->GetZoneId(),
        bot->GetPositionX(), bot->GetPositionY(), phase, bot->IsInCombat() ? 1u : 0u, uint32(currentState),
        bot->GetGroup() ? 1u : 0u, lastAction.c_str(), travel.c_str(), travelStatus,
        aiObjectContext->GetValue<int>("manual int", "quest search stage")->Get(),
        uint32(bot->getQuestStatusMap().size()), strategies.c_str());
}

// twow-repo#601 R01 L1 (AiPlayerbot.ActivityTrace): sort the bot's state into one kind (BotActivityPolicy.h) and credit
// the seconds since the last sample; the minute totals per band go to ai::bot_activity::Global() ([BotActivityMin]), the
// bot's own clock hour to one [BotActivity] line once a sample falls into the next hour.
void PlayerbotAI::SampleActivity(uint32 now)
{
    // OB-10 review: combat at any update of the interval (grind_idle = a grind target without a single fight)
    activityClock.NoteCombat(bot->IsInCombat());
    if (!activityClock.Due(now))
        return;

    ai::bot_activity::State state;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
    {
        state.status = uint8(target->GetStatus());
        TravelDestination* const destination = target->GetDestination();
        state.dest = !destination || dynamic_cast<NullTravelDestination*>(destination) ? ai::bot_activity::Dest::None :
            dynamic_cast<QuestTravelDestination*>(destination) ? ai::bot_activity::Dest::Quest :
            dynamic_cast<GrindTravelDestination*>(destination) ? ai::bot_activity::Dest::Grind : ai::bot_activity::Dest::Other;
    }
    state.alive = bot->IsAlive();
    state.parked = IsParked();
    state.inCombat = bot->IsInCombat();
    state.combatSinceSample = activityClock.TakeCombat();
    state.taxiFlying = bot->IsTaxiFlying();
    state.helpFollower = questGroupRole.load() == 1;   // twow-repo#627 S7 follower: no own target
    state.moved = activityClock.Move(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY());
    // twow-repo#601 (OB-00 28.10.2026): a RosterFarMove wait is travel, not a stall (BotActivityPolicy.h StuckSample)
    ai::far_move::WaitState const farMove = FarMoveWaitState();
    state.farMoveWaiting = farMove == ai::far_move::WaitState::Waiting;
    ai::bot_activity::Kind const kind = ai::bot_activity::Classify(state);
    // twow-repo#601 (AiPlayerbot.ActivityTrace.StuckDetail): the second stuck sample in a row names the episode, within the
    // per-minute limit. Off: nothing is read or written.
    if (sPlayerbotAIConfig.activityTraceStuckDetail && stuckEpisode.Note(kind == ai::bot_activity::Kind::Stuck) &&
        ai::bot_activity::StuckDetailGlobal().Take(now))
        ReportStuckDetail(state);
    // twow-repo#601 (AiPlayerbot.ActivityTrace.IdleDetail): the second idle sample in a row names the episode within its own
    // per-minute limit; the first sample of another kind (or a gap) ends it - written only after its start line, outside the limit
    // (at most one end per start). Off: nothing is read or written.
    if (sPlayerbotAIConfig.activityTraceIdleDetail)
    {
        ai::bot_activity::IdleNote const note = idleEpisode.Note(kind == ai::bot_activity::Kind::Idle, now,
            ai::bot_activity::IdleWhyOf(state.dest, state.status));
        if (note == ai::bot_activity::IdleNote::End && idleEpisode.startLogged)
        {
            idleEpisode.startLogged = false;
            ReportIdleDetail(state, kind, note, now);
        }
        else if (note == ai::bot_activity::IdleNote::Start)
        {
            idleEpisode.startLogged = ai::bot_activity::IdleDetailGlobal().Take(now);
            if (idleEpisode.startLogged)
                ReportIdleDetail(state, kind, note, now);
        }
    }
    // twow-repo#601 (AiPlayerbot.ActivityTrace.GrindIdleDetail, OB-00 20.11.2026): the same episode rule for grind_idle (a grind
    // destination in WORK without a fight), its own per-minute limit; the start line names the cause from the bot's newest grind
    // target pass. Off: nothing is read or written.
    if (sPlayerbotAIConfig.activityTraceGrindIdleDetail)
    {
        ai::bot_activity::IdleNote const note = grindIdleEpisode.Note(kind == ai::bot_activity::Kind::GrindIdle, now,
            ai::bot_activity::IdleWhy::Other);
        if (note == ai::bot_activity::IdleNote::End && grindIdleEpisode.startLogged)
        {
            grindIdleEpisode.startLogged = false;
            ReportGrindIdleDetail(kind, note, now);
        }
        else if (note == ai::bot_activity::IdleNote::Start)
        {
            grindIdleEpisode.startLogged = ai::bot_activity::GrindIdleDetailGlobal().Take(now);
            if (grindIdleEpisode.startLogged)
                ReportGrindIdleDetail(kind, note, now);
        }
    }

    // the seconds since the last sample still belong to its hour; the line for that hour follows
    if (uint32 const credited = activityClock.Add(kind, now))
    {
        ai::bot_activity::Global().Add(ai::bot_activity::BandOf(bot->GetLevel()), kind, credited);
        if (ai::bot_activity::FarWaitSample(state))
            activityClock.AddFarWait(credited);
    }
    if (activityClock.HourDone(now))
    {
        // twow-repo#601 quest acceptance (OB-00 27.10.2026): how full the quest log is, once an hour (20 slots, no lookup).
        int32 questLog = 0, questDone = 0;
        for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
            if (uint32 const questId = bot->GetQuestSlotQuestId(slot))
            {
                ++questLog;
                if (bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE)
                    ++questDone;
            }
        sLog.outBasic("%s", ai::bot_activity::FormatLine(bot->GetGUIDLow(), bot->GetLevel(), bot->GetZoneId(), activityClock,
            questLog, questDone).c_str());
        activityClock.StartHour(now);
    }
}

// A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; ActivityTrace.StuckReason, log only, default 0): a value's cached result, if one
// exists - never creates, calculates, resets or writes. fresh: checked within FreshSeconds.
template<class T>
static bool StuckReasonPeek(AiObjectContext* context, std::string const& name, T& out, bool& fresh)
{
    if (!context->HasValue(name))
        return false;
    UntypedValue* const untyped = context->GetUntypedValue(name);
    if (!untyped || untyped->Expired(uint32(time(nullptr))))
        return false;
    Value<T>* const value = dynamic_cast<Value<T>*>(untyped);
    if (!value)
        return false;
    out = value->LazyGet();
    fresh = !untyped->Expired(ai::stuck_reason::FreshSeconds);
    return true;
}

// twow-repo#601 (AiPlayerbot.ActivityTrace.StuckDetail, OB-00 26.10.2026): what a stuck bot is doing - its target (kind, quest,
// entry, yards to the target point), the travel status and how long it has held it, the move retries, the movement generator,
// and the engine's newest executed action with the trigger that pushed it (BotActivityPolicy.h PickFromTrail).
void PlayerbotAI::ReportStuckDetail(ai::bot_activity::State const& state)
{
    uint32 questId = 0, retries = 0;
    int32 entry = 0, statusSeconds = -1, leftSeconds = -1;
    float distance = -1.0f;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
    {
        if (QuestTravelDestination const* quest = dynamic_cast<QuestTravelDestination const*>(target->GetDestination()))
            questId = quest->GetQuestId();
        entry = target->GetEntry();
        retries = target->GetRetryCount(true);
        statusSeconds = target->GetExpiredTime() / int32(IN_MILLISECONDS);
        leftSeconds = target->GetTimeLeft() / int32(IN_MILLISECONDS);
        if (WorldPosition const* point = target->GetPosition())
            if (point->getMapId() == bot->GetMapId())
                distance = point->distance(bot);
    }
    char const* const dest = state.dest == ai::bot_activity::Dest::Quest ? "quest" :
        state.dest == ai::bot_activity::Dest::Grind ? "grind" : state.dest == ai::bot_activity::Dest::Other ? "other" : "none";
    ai::bot_activity::TrailPick const pick = ai::bot_activity::PickFromTrail(currentEngine ? currentEngine->GetLastAction() : "");
    // twow-repo#601 (OB-00 28.10.2026): far_wait= the bot's far move - a waiting one is no stall any more (none / overdue left: a far
    // move that was never ended)
    // twow-repo#602 W24 (OB-00 06.11.2026, log only): the bot's stored current target - its entry (0 = none or a player) and whether the
    // bot sees it (1 = on its map and IsVisibleForOrDetect as CurrentTargetValue::Get; 0 = gone or unseen; -1 = no target). The raw
    // selection, because "current target" itself returns null for an unseen one. Appended last, so older parsers stay valid.
    CurrentTargetValue* const curTargetValue = dynamic_cast<CurrentTargetValue*>(aiObjectContext->GetValue<Unit*>("current target"));
    ObjectGuid const curTargetGuid = curTargetValue ? curTargetValue->GetSelection() : ObjectGuid();
    Unit* const curTarget = curTargetGuid ? sObjectAccessor.GetUnit(*bot, curTargetGuid) : nullptr;
    int32 const curTargetVisible = !curTargetGuid ? -1 : (curTarget && curTarget->IsInWorld() && curTarget->GetMapId() == bot->GetMapId() &&
        curTarget->IsVisibleForOrDetect(bot, bot->GetCamera().GetBody(), true)) ? 1 : 0;
    sLog.outBasic("[StuckDetail] bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f dest=%s quest=%u entry=%d status=%u status_s=%d left_s=%d"
        " dist=%.0f moved=%.1f move_retries=%u motion=%u moving=%u state=%u action=\"%s\" trigger=\"%s\" dropped=%u far_wait=%s"
        " cur_target_entry=%u cur_target_visible=%d",
        bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(), dest,
        questId, entry, uint32(state.status), statusSeconds, leftSeconds, distance, state.moved, retries,
        uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()), bot->IsMoving() ? 1u : 0u, uint32(currentState),
        pick.action.c_str(), pick.trigger.c_str(), ai::bot_activity::StuckDetailGlobal().TakeDropped(),
        ai::far_move::WaitStateName(FarMoveWaitState()), curTargetGuid.GetEntry(), curTargetVisible);
    // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; AiPlayerbot.ActivityTrace.StuckReason, log only, default 0): the companion
    // line - where "attack anything" last ended, the newest non-combat pass, the strategies whose multiplier can zero it, the old
    // no-target rule and the leader. Reads cached values only (never creates or calculates one), the bot's own data and class,
    // its group (leader guid, member count), and the leader's position only when the leader shares the bot's Map object
    // (SameMapObject).
    // Off: nothing is read or written.
    if (sPlayerbotAIConfig.activityTraceStuckReason)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        ai::stuck_reason::Line line;
        line.bot = bot->GetGUIDLow();
        line.cls = bot->getClass();
        line.aa = stuckReasonAa;
        line.aaAgeMs = ai::stuck_reason::AgeMs(nowMs, stuckReasonAa.ms, stuckReasonAa.stage != 0);
        line.passAgeMs = ai::stuck_reason::AgeMs(nowMs, stuckReasonPass.ms, stuckReasonPass.seen != 0);
        line.passMinimal = stuckReasonPass.seen ? int32(stuckReasonPass.minimal) : -1;
        line.grind = HasStrategy("grind", BotState::BOT_STATE_NON_COMBAT) ? 1 : 0;
        line.ncMult = ai::stuck_reason::NcMultOf(HasStrategy("passive", BotState::BOT_STATE_NON_COMBAT),
            HasStrategy("wbuff travel", BotState::BOT_STATE_NON_COMBAT), HasStrategy("dungeon clear", BotState::BOT_STATE_NON_COMBAT),
            HasStrategy("pull", BotState::BOT_STATE_NON_COMBAT), HasStrategy("stealthed", BotState::BOT_STATE_NON_COMBAT));
        bool invalid = false, invalidFresh = false;
        bool const invalidCached = StuckReasonPeek<bool>(aiObjectContext, "invalid target::current target", invalid, invalidFresh);
        line.oldRule = ai::stuck_reason::OldRuleOf(!curTargetGuid.IsEmpty(), curTargetValue && curTargetValue->Get() != nullptr,
            invalidCached, invalid, invalidFresh);
        bool cfmMax = false, cfmFresh = false;
        if (StuckReasonPeek<bool>(aiObjectContext, "can free move::wandermax", cfmMax, cfmFresh))
        {
            line.cfmMax = cfmMax ? 1 : 0;
            line.cfmFresh = cfmFresh ? 1 : 0;
        }
        Group* const group = bot->GetGroup();
        ObjectGuid const leaderGuid = group ? group->GetLeaderGuid() : ObjectGuid();
        Player* const leaderPlayer = leaderGuid && leaderGuid != bot->GetObjectGuid() ? sObjectMgr.GetPlayer(leaderGuid) : nullptr;
        bool const leaderSameMap = leaderPlayer && SameMapObject(bot, leaderPlayer);
        line.leaderGuid = leaderGuid.GetCounter();
        line.groupSize = group ? group->GetMembersCount() : 0;
        line.leader = ai::stuck_reason::LeaderOf(group != nullptr, leaderGuid == bot->GetObjectGuid(), leaderPlayer != nullptr, leaderSameMap);
        line.leaderDist = leaderSameMap ? bot->GetDistance2dToCenter(leaderPlayer) : -1.0f;
        sLog.outBasic("%s", ai::stuck_reason::FormatLine(line).c_str());
    }
}

ai::far_move::WaitState PlayerbotAI::FarMoveWaitState() const
{
    LastMovement const& lastMove = aiObjectContext->GetValue<LastMovement&>("last movement")->Get();
    if (!lastMove.farMoveAt)
        return ai::far_move::WaitState::None;
    // the far move of the bot's travel target only (MoveToTravelTargetAction moves to its point; FarMovePolicy.h)
    bool sameTarget = false;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
        if (WorldPosition const* point = target->GetPosition())
            sameTarget = point->getMapId() == lastMove.farMoveTarget.getMapId() &&
                lastMove.farMoveTarget.distance(*point) <= ai::far_move::SameTargetYards;
    return ai::far_move::WaitStateOf(uint64(time(nullptr)), uint64(lastMove.farMoveAt), sameTarget);
}

// twow-repo#601 (AiPlayerbot.ActivityTrace.IdleDetail, OB-00 28.10.2026): why an idle bot has no active target - at the start of
// the episode the reason (BotActivityPolicy.h IdleWhyOf), the inactive target (kind, quest, entry, status with the seconds held
// and left), the empty-camp reselect flag, the last travel purpose and its destination search, the quest route backoff, the quest
// search stage, the free quest log slots and the engine's newest executed action; at its end the seconds idle, the kind that
// ended it and the new target. Only values the bot holds (20 quest slots, no search).
void PlayerbotAI::ReportIdleDetail(ai::bot_activity::State const& state, ai::bot_activity::Kind kind, ai::bot_activity::IdleNote note,
    uint32 now)
{
    uint32 questId = 0;
    int32 entry = 0, statusSeconds = -1, leftSeconds = -1;
    bool reselect = false;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
    {
        if (QuestTravelDestination const* quest = dynamic_cast<QuestTravelDestination const*>(target->GetDestination()))
            questId = quest->GetQuestId();
        entry = target->GetEntry();
        statusSeconds = target->GetExpiredTime() / int32(IN_MILLISECONDS);
        leftSeconds = target->GetTimeLeft() / int32(IN_MILLISECONDS);
        reselect = target->IsInactiveReselectPending();
    }
    char const* const dest = state.dest == ai::bot_activity::Dest::Quest ? "quest" :
        state.dest == ai::bot_activity::Dest::Grind ? "grind" : state.dest == ai::bot_activity::Dest::Other ? "other" : "none";
    if (note == ai::bot_activity::IdleNote::End)
    {
        sLog.outBasic("[IdleDetail] state=end bot=%u level=%u idle_s=%u why=%s next=%s dest=%s quest=%u status=%u gap=%u dropped=%u",
            bot->GetGUIDLow(), bot->GetLevel(), idleEpisode.seconds, ai::bot_activity::IdleWhyName(idleEpisode.why),
            ai::bot_activity::KindName(kind), dest, questId, uint32(state.status), idleEpisode.endedByGap ? 1u : 0u,
            ai::bot_activity::IdleDetailGlobal().TakeDropped());
        return;
    }

    FutureDestinations* const fetch = aiObjectContext->GetValue<FutureDestinations*>("future travel destinations")->Get();
    bool const fetchValid = fetch && fetch->valid();
    bool const fetchReady = fetchValid && fetch->wait_for(std::chrono::seconds(0)) != std::future_status::timeout;
    std::string const purpose = aiObjectContext->GetValue<std::string>("manual string", "future travel purpose")->Get();
    int32 const backoffUntil = aiObjectContext->GetValue<int>("manual int", "quest route backoff until")->Get();
    uint32 freeSlots = 0;
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        if (!bot->GetQuestSlotQuestId(slot))
            ++freeSlots;
    ai::bot_activity::TrailPick const pick = ai::bot_activity::PickFromTrail(currentEngine ? currentEngine->GetLastAction() : "");
    sLog.outBasic("[IdleDetail] state=start bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f why=%s dest=%s quest=%u entry=%d status=%u"
        " status_s=%d left_s=%d reselect=%u purpose=\"%s\" fetch=%s backoff_s=%d stage=%d free_slots=%u state=%u action=\"%s\""
        " trigger=\"%s\" dropped=%u",
        bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(),
        ai::bot_activity::IdleWhyName(idleEpisode.why), dest, questId, entry, uint32(state.status), statusSeconds, leftSeconds,
        reselect ? 1u : 0u, purpose.c_str(), ai::bot_activity::FetchStateName(fetchValid, fetchReady),
        backoffUntil > int32(now) ? backoffUntil - int32(now) : 0,
        aiObjectContext->GetValue<int>("manual int", "quest search stage")->Get(), freeSlots, uint32(currentState),
        pick.action.c_str(), pick.trigger.c_str(), ai::bot_activity::IdleDetailGlobal().TakeDropped());
}

// twow-repo#601 (AiPlayerbot.ActivityTrace.GrindIdleDetail, OB-00 20.11.2026, deep research 1 NOTE-R1 section 4 no. 3): why a bot at
// its grind destination does not fight. At the start of the episode: the destination's creature entry with its template levels
// against the bot's grey level (grey_spot=1: the spot itself is grey, GrindTravelDestination::IsPossible), the bot's newest grind
// target pass (its age, candidates, a pick, candidates already targeted by other bots, and the refusals by reason, GrindIdlePolicy.h
// Skip), the friendly players in sight ("nearest friendly players", the bot's own cached value) and the cause (CauseOf). At its end
// the seconds and the kind that ended it. Only values the bot holds and static creature templates; log only.
void PlayerbotAI::ReportGrindIdleDetail(ai::bot_activity::Kind kind, ai::bot_activity::IdleNote note, uint32 now)
{
    if (note == ai::bot_activity::IdleNote::End)
    {
        sLog.outBasic("[GrindIdleDetail] state=end bot=%u level=%u grind_idle_s=%u cause=%s next=%s gap=%u dropped=%u",
            bot->GetGUIDLow(), bot->GetLevel(), grindIdleEpisode.seconds, ai::grind_idle::CauseName(grindIdleCause),
            ai::bot_activity::KindName(kind), grindIdleEpisode.endedByGap ? 1u : 0u,
            ai::bot_activity::GrindIdleDetailGlobal().TakeDropped());
        return;
    }

    int32 entry = 0;
    if (TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get())
        entry = target->GetEntry();
    CreatureInfo const* const info = entry > 0 ? sObjectMgr.GetCreatureTemplate(uint32(entry)) : nullptr;
    uint32 const minLevel = info ? info->MinLevel : 0, maxLevel = info ? info->MaxLevel : 0;
    uint32 const greyLevel = MaNGOS::XP::GetGrayLevel(bot->GetLevel());
    uint32 const others = uint32(aiObjectContext->GetValue<std::list<ObjectGuid>>("nearest friendly players")->Get().size());
    ai::grind_idle::PassTally const& t = grindPass;
    grindIdleCause = ai::grind_idle::CauseOf(t, now, others);
    using ai::grind_idle::Skip;
    auto const n = [&t](Skip s) { return uint32(t.skips[uint8(s)]); };
    sLog.outBasic("[GrindIdleDetail] state=start bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f entry=%d tmpl_min=%u tmpl_max=%u"
        " grey_level=%u grey_spot=%u pass_age_s=%d cand=%u picked=%u crowded=%u others=%u cause=%s"
        " skip_unreach=%u skip_height=%u skip_range=%u skip_above=%u skip_avoided=%u skip_elite=%u skip_invalid=%u skip_tapped=%u"
        " skip_critter=%u skip_rule=%u skip_notneeded=%u skip_grey=%u dropped=%u",
        bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(), entry,
        minLevel, maxLevel, greyLevel, ai::grind_idle::GreySpot(maxLevel, greyLevel) ? 1u : 0u,
        t.at ? int32(now) - int32(t.at) : -1, uint32(t.candidates), t.picked ? 1u : 0u, uint32(t.crowded), others,
        ai::grind_idle::CauseName(grindIdleCause), n(Skip::Unreachable), n(Skip::Height), n(Skip::FreeRange), n(Skip::LevelAbove),
        n(Skip::Avoided), n(Skip::Elite), n(Skip::Invalid), n(Skip::Tapped), n(Skip::Critter), n(Skip::Rule), n(Skip::NotNeeded),
        n(Skip::Grey), ai::bot_activity::GrindIdleDetailGlobal().TakeDropped());
}

bool PlayerbotAI::IsInGroupWithRealPlayer()
{
    if (HasRealPlayerMaster())
        return true;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* member = gref->getSource();

        // Same map only: a bot on another map is updated by another thread.
        if (!member || member == bot || !member->IsInWorld() || member->FindMap() != bot->FindMap())
            continue;

        if (!GetBotAI(member) || GetBotAI(member)->HasRealPlayerMaster())
            return true;
    }

    return false;
}

void PlayerbotAI::RecordGroupBuff(SpellEntry const* spellInfo, Unit* target)
{
    if (!spellInfo || !target || target == bot || !spellInfo->IsPositiveSpell() || sServerFacade.IsInCombat(bot))
        return;

    bool appliesAura = false;
    for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        if (spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AURA)
            appliesAura = true;

    if (!appliesAura || !IsInGroupWithRealPlayer())
        return;

    Player* targetPlayer = target->GetCharmerOrOwnerPlayerOrPlayerItself();
    bool const outOfGroup = !targetPlayer || !targetPlayer->IsInGroup(bot);
    groupBuffWindow.Record(uint32(time(nullptr)), target->GetObjectGuid().GetRawValue(), outOfGroup);
}

void PlayerbotAI::ReportGroupBuff(uint32 now)
{
    if (!groupBuffWindow.Due(now))
        return;

    sLog.outBasic("[GroupBuff] bot=%u name=%s window_s=%u casts=%u out_of_group=%u same_target_60s=%u map=%u zone=%u level=%u",
        bot->GetGUIDLow(), bot->GetName(), now - groupBuffWindow.start, groupBuffWindow.casts, groupBuffWindow.outOfGroup,
        groupBuffWindow.sameTarget, bot->GetMapId(), bot->GetZoneId(), bot->GetLevel());
    groupBuffWindow.Reset(now);
}

// twow-repo#563 (X1): WorldSession::SendPacket into this bot runs on the sender's thread - a world
// channel message reaches every listening bot from the talking bot's region thread. Handling it
// there changed this bot's value map, chat queue and movement while the bot updated on its own
// thread (SIGSEGV 08.10.2026 09:56Z). So the packet is only copied into the inbox here.
void PlayerbotAI::QueueBotOutgoingPacket(const WorldPacket& packet)
{
    // Only what the packet handler below reacts to. Everything else (object updates, movement of
    // others, ...) did nothing before and is not copied: HERE:1600 queued ~1 M of them per run.
    if (!WantsBotOutgoingPacket(packet.GetOpcode()))
        return;

    std::unique_ptr<WorldPacket> const dropped = botPacketInbox.Push(std::make_unique<WorldPacket>(packet));
    if (dropped)
    {
        ai::InboxDropClass dropClass = ai::InboxDropHandler;
        switch (dropped->GetOpcode())
        {
        case SMSG_MESSAGECHAT:
        case SMSG_EMOTE:
            dropClass = ai::InboxDropChat;
            break;
        case SMSG_SPELL_FAILURE:
        case SMSG_SPELL_DELAYED:
            dropClass = ai::InboxDropSpell;
            break;
        case SMSG_MOVE_KNOCK_BACK:
            dropClass = ai::InboxDropKnockback;
            break;
        default:
            break;
        }
        ai::InboxDroppedByClass(dropClass).fetch_add(1, std::memory_order_relaxed);
    }
}

// The opcodes HandleBotOutgoingPacket handles: its own cases, and the default path that hands
// registered opcodes to botOutgoingPacketHandlers (AddPacket drops unregistered ones).
bool PlayerbotAI::WantsBotOutgoingPacket(uint16 opcode) const
{
    switch (opcode)
    {
    case SMSG_SPELL_FAILURE:
    case SMSG_SPELL_DELAYED:
    case SMSG_EMOTE:
    case SMSG_MESSAGECHAT:
    case SMSG_MOVE_KNOCK_BACK:
    case SMSG_QUESTGIVER_QUEST_COMPLETE:   // twow-repo#724: the quest book's turn-in label (HandleBotOutgoingPacket)
        return true;
    default:
        return botOutgoingPacketHandlers.HasHandler(opcode);
    }
}

// On the bot's own thread, first thing in UpdateAI: handle what arrived since the last update.
void PlayerbotAI::HandleQueuedBotPackets()
{
    std::vector<std::unique_ptr<WorldPacket>> packets;
    botPacketInbox.Drain(packets);
    for (std::unique_ptr<WorldPacket> const& packet : packets)
        HandleBotOutgoingPacket(*packet);

    // twow-repo#563 (X3c): value writes other bots queued for this bot, applied here on its own thread.
    std::vector<std::function<void(ai::AiObjectContext*)>> writes;
    contextWriteInbox.Drain(writes);
    for (std::function<void(ai::AiObjectContext*)> const& write : writes)
        if (write)
            write(aiObjectContext);

    // twow-repo#563 (X3b site 2): answer the conditions other bots asked about, on this bot's own context.
    if (sPlayerbotAIConfig.x3bPublishedConditions && conditionBoard.HasRequests())
        conditionBoard.Refresh(WorldTimer::getMSTime(), [this](std::string const& condition)
        {
            return aiObjectContext->GetValue<bool>("and", condition)->Get();
        });
    // X3b site 3: this bot's follow/wander state for GroupReadyValue of the others (no cross-bot strategy read).
    if (sPlayerbotAIConfig.x3bPublishedConditions)
        publishedFollowing.store(HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) ||
            HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT), std::memory_order_relaxed);
}

// twow-repo#563 (X3c): instead of setting a value in another bot's context from this thread, queue it.
void PlayerbotAI::QueueContextWrite(std::function<void(ai::AiObjectContext*)> write)
{
    if (contextWriteInbox.Push(std::move(write)))
        ai::InboxDroppedByClass(ai::InboxDropWrite).fetch_add(1, std::memory_order_relaxed);
}

void PlayerbotAI::QueueContextWriteTo(Player* target, std::function<void(ai::AiObjectContext*)> write)
{
    PlayerbotAI* targetAi = target ? GetBotAI(target) : nullptr;
    if (!targetAi)
    {
        ai::ContextWriteTargetGone().fetch_add(1, std::memory_order_relaxed);
        return;
    }
    targetAi->QueueContextWrite(std::move(write));
}

void PlayerbotAI::PublishTargets(std::shared_ptr<PublishedTargets const> snapshot)
{
    std::shared_ptr<PublishedTargets const> previous;
    {
        std::scoped_lock lock(publishedTargetsMutex);
        previous.swap(publishedTargets);
        publishedTargets = std::move(snapshot);
    }
    // previous is released here, outside the lock (a reader may still hold its own copy).
}

std::shared_ptr<PlayerbotAI::PublishedTargets const> PlayerbotAI::GetPublishedTargets() const
{
    std::scoped_lock lock(publishedTargetsMutex);
    return publishedTargets;
}

// twow-repo#541 A47 (AiPlayerbot.BotSave.IntervalSeconds): called from UpdateAI, i.e. on this bot's map thread - the
// same thread the core's autosave runs on in Player::Update, so SaveToDB sees the same state it always did.
void PlayerbotAI::UpdateBotSave()
{
    uint32 const interval = sPlayerbotAIConfig.botSaveIntervalSeconds;
    bot->SetSaveTimer(ai::bot_save::HoldCoreTimerMs(interval));   // the core's autosave never comes first

    uint32 const now = uint32(time(nullptr));
    if (!botSaveScheduled)
    {
        // First own save at a guid-dependent second of the interval, so bots logged in together do not save together.
        lastBotSave = now - interval + ai::bot_save::FirstSaveOffset(bot->GetGUIDLow(), interval);
        botSaveScheduled = true;
    }
    if (!ai::bot_save::Due(now, lastBotSave, interval))
        return;
    if (!bot->IsInWorld() || bot->IsBeingTeleported() ||
        !ai::bot_save::TryTake(ai::bot_save::BudgetWindow(WorldTimer::getMSTime()), sPlayerbotAIConfig.botSaveMaxPerTick, ai::bot_save::ThreadLocal()))
    {
        ai::bot_save::Counter(ai::bot_save::Deferred).fetch_add(1, std::memory_order_relaxed);
        return;
    }

    auto const start = std::chrono::steady_clock::now();
    bot->SaveToDB();
    ai::bot_save::Counter(ai::bot_save::SaveMicros).fetch_add(uint64(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count()), std::memory_order_relaxed);
    ai::bot_save::Counter(ai::bot_save::Saves).fetch_add(1, std::memory_order_relaxed);
    lastBotSave = now;
}

// twow-repo#601 S1 (AiPlayerbot.QuestFirstProgression.ResetOnProgressEvents, OB-10 answer 2): a rescue teleport, a
// level-up, a login and the return from a battleground start the quest route search afresh - the grind-fallback
// counter, the route backoff and the search stage go to 0, one [QuestReset] line. A quest-state change (plan 4.1) resets
// the stage only, with a line only when there was a stage to reset. Bot's own update only; quest-first roster bots on
// their own only (not while a real player leads the bot). Soak 17.10.: 145 of 278 rescue teleports arrived with the
// counter at 2 or more and grinding won at the target on the first tick.
void PlayerbotAI::ApplyQuestRouteReset(uint32 events)
{
    // twow-repo#601 S5a (BandLadder): the band step bit is no S1 event - it resets whatever ResetOnProgressEvents and the
    // S1 cohort say (only the band path sets it; BandLadder holds its own cohort). Other events of the same request still
    // need the S1 gate below.
    uint32 const bandStep = events & ai::quest_failure_class::ResetBandStep;
    events &= ~ai::quest_failure_class::ResetBandStep;
    // twow-repo#601 R01 v4: S1Cohort - the S1 group acts for this bot's cohort only (R01CohortPolicy.h)
    if (!events || !sPlayerbotAIConfig.questFirstProgressionResetOnProgressEvents || !sPlayerbotAIConfig.questFirstProgressionEnabled ||
        !sPlayerbotAIConfig.S1For(bot->GetGUIDLow()) ||
        !sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || HasRealPlayerMaster())
        events = 0;
    events |= bandStep;
    if (!events || !sPlayerbotAIConfig.questFirstProgressionEnabled ||
        !sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || HasRealPlayerMaster())
        return;

    int32 const failures = aiObjectContext->GetValue<int>("manual int", "quest route failures")->Get();
    int32 const stage = aiObjectContext->GetValue<int>("manual int", "quest search stage")->Get();
    int32 const backoffUntil = aiObjectContext->GetValue<int>("manual int", "quest route backoff until")->Get();
    bool const stageOnly = ai::quest_failure_class::StageOnlyReset(events);
    if (stageOnly && stage <= 0)
        return;
    if (!stageOnly)
    {
        aiObjectContext->GetValue<int>("manual int", "quest route failures")->Set(0);
        aiObjectContext->GetValue<int>("manual int", "quest route backoff until")->Set(0);
        aiObjectContext->GetValue<int>("manual int", ai::quest_failure_class::TransientStreakValue)->Set(0);
    }
    aiObjectContext->GetValue<int>("manual int", "quest search stage")->Set(0);

    uint32 const now = uint32(time(nullptr));
    sLog.outBasic("[QuestReset] events=%s bot=%u level=%u failures=%d stage=%d backoff_s=%u",
        ai::quest_failure_class::ResetEventNames(events).c_str(), bot->GetGUIDLow(), bot->GetLevel(), failures, stage,
        backoffUntil > 0 && uint32(backoffUntil) > now ? uint32(backoffUntil) - now : 0u);
}

// twow-repo#601 GrindMode (AiPlayerbot.QuestFirstProgression.GrindMode, owner 17.10.2026): blocked grind decisions per
// reason since the last minute line; counted on the map threads, taken by the world thread (atomics, no lock).
namespace
{
std::atomic<uint32> questIdleCounts[ai::quest_grind_mode::ReasonCount] = {};
}

// GrindMode 2 only: the same population as QuestFirstProgression (Enabled + persistent roster member), on its own, below
// the max player level. The config is read first, so GrindMode 0 / 1 return before any other test.
bool PlayerbotAI::IsQuestNoGrind()
{
    if (!ai::quest_grind_mode::NoGrind(sPlayerbotAIConfig.questFirstProgressionGrindMode) || !bot)
        return false;

    return ai::quest_grind_mode::Applies(sPlayerbotAIConfig.questFirstProgressionGrindMode,
        sPlayerbotAIConfig.questFirstProgressionEnabled && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()),
        HasRealPlayerMaster(), bot->GetLevel(), sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL));
}

// twow-repo#601 S2 / S4 (GrindMode 1, OB-10 rev. 2): the same population as IsQuestNoGrind. The config is read first, so
// GrindMode 0 / 2 return before any other test.
bool PlayerbotAI::IsQuestGapGrind()
{
    if (!ai::quest_grind_mode::GapFiller(sPlayerbotAIConfig.questFirstProgressionGrindMode) || !bot)
        return false;

    return ai::quest_grind_mode::GapFillerApplies(sPlayerbotAIConfig.questFirstProgressionGrindMode,
        sPlayerbotAIConfig.questFirstProgressionEnabled && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()),
        HasRealPlayerMaster(), bot->GetLevel(), sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL));
}

// AiPlayerbot.Grind.LowLevelWindow (OB-10 22.11.2026, LowLevelWindowPolicy.h): the GrindMode 1 window for L1-10 quest-first bots.
// The config is read first, so with 0 nothing else is tested; a bot GrindMode 1 already covers (IsQuestGapGrind) is no change.
bool PlayerbotAI::IsLowLevelWindow()
{
    if (!sPlayerbotAIConfig.grindLowLevelWindow || !bot)
        return false;

    return ai::low_level_window::Applies(sPlayerbotAIConfig.grindLowLevelWindow, bot->GetGUIDLow(),
        sPlayerbotAIConfig.questFirstProgressionEnabled && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) &&
            !HasRealPlayerMaster(), bot->GetLevel(), IsQuestGapGrind());
}

// twow-repo#601 decision order (AiPlayerbot.Grind.QuestFirstOrder, owner 20.10.2026 via OB-00): the same population as
// QuestFirstProgression (Enabled + persistent roster member), on its own, below the max player level. The config is read
// first, so with 0 nothing else is tested. Mode 2 (OB-00 20.10.: in-realm A/B): only cohort B (odd low guid, CohortPolicy.h).
bool PlayerbotAI::IsQuestFirstOrder()
{
    if (!sPlayerbotAIConfig.grindQuestFirstOrder || !bot)
        return false;

    // GrindMode 1 (gap filler) and 2 (no grind) keep their own rules for the same population (CLI-Deep review).
    if (IsQuestNoGrind() || IsQuestGapGrind())
        return false;

    return ai::quest_first_order::Applies(ai::cohort::Applies(sPlayerbotAIConfig.grindQuestFirstOrder, bot->GetGUIDLow()),
        sPlayerbotAIConfig.questFirstProgressionEnabled && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()),
        HasRealPlayerMaster(), bot->GetLevel(), sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL));
}

// twow-repo#601 (CLI-Deep review of QuestFirstOrder): no grind as a substitute trip - GrindMode 2 or QuestFirstOrder. The kill
// trips the grind target filter of both would refuse (pure grind destination, boss, skinning, forced guild kill trip) are not
// taken, so the bot never travels to a spot where it may not fight.
bool PlayerbotAI::IsQuestNoGrindTrip()
{
    return IsQuestNoGrind() || IsQuestFirstOrder();
}

// QuestFirstOrder: skipped candidates, picks (objective / blocker) and passes left empty (quest work / no quest) since the
// last minute line; counted on the map threads, taken by the world thread (relaxed atomics, no lock).
namespace
{
std::atomic<uint32> questOrderCounts[ai::quest_first_order::EventCount] = {};
}

void PlayerbotAI::NoteQuestOrder(uint8 event)
{
    if (event < ai::quest_first_order::EventCount)
        questOrderCounts[event].fetch_add(1, std::memory_order_relaxed);
}

std::string PlayerbotAI::TakeQuestOrderMinuteLine()
{
    std::array<std::uint32_t, ai::quest_first_order::EventCount> counts = {};
    for (std::size_t event = 0; event < ai::quest_first_order::EventCount; ++event)
        counts[event] = questOrderCounts[event].exchange(0, std::memory_order_relaxed);
    return ai::quest_first_order::FormatMinuteLine(counts);
}

// QuestFirstOrder, the bot's own thread: the per-bot episode lines (OB-00 20.10.: how often "no quest found" happens).
void PlayerbotAI::NoteQuestOrderEpisode(uint8 event)
{
    std::uint8_t const bit = ai::quest_first_order::EpisodeBit(ai::quest_first_order::Event(event));
    if (!bot || !bit || (questOrderLogged & bit))
        return;

    if (!questOrderLogged)
        questOrderSince = uint32(time(nullptr));
    questOrderLogged = uint8(questOrderLogged | bit);
    sLog.outBasic("%s", ai::quest_first_order::FormatEpisodeLine(ai::quest_first_order::Event(event), bot->GetGUIDLow(),
        bot->GetLevel(), bot->GetZoneId(), bot->GetMapId()).c_str());
}

void PlayerbotAI::EndQuestOrderEpisode()
{
    if (!questOrderLogged || !bot)
        return;

    uint32 const now = uint32(time(nullptr));
    sLog.outBasic("%s", ai::quest_first_order::FormatEpisodeEndLine(bot->GetGUIDLow(), bot->GetLevel(), bot->GetZoneId(),
        now > questOrderSince ? now - questOrderSince : 0u, questOrderLogged).c_str());
    questOrderLogged = 0;
    questOrderSince = 0;
}

// twow-repo#601 S2 / S4 [GrindWindow] (GrindMode 1, OB-10 rev. 2): window starts, window ends, plain grind engagements (grey
// ones), empty windows, R4 skips and passes left empty by R4 since the last minute line; counted on the map threads,
// taken by the world thread (relaxed atomics, no lock).
namespace
{
std::atomic<uint32> grindWindowCounts[ai::quest_grind_mode::WindowEventCount] = {};
}

void PlayerbotAI::NoteGrindWindow(uint8 event, uint32 n)
{
    if (event < ai::quest_grind_mode::WindowEventCount && n)
        grindWindowCounts[event].fetch_add(n, std::memory_order_relaxed);
}

std::string PlayerbotAI::TakeGrindWindowMinuteLine()
{
    std::array<std::uint32_t, ai::quest_grind_mode::WindowEventCount> counts = {};
    for (std::size_t event = 0; event < ai::quest_grind_mode::WindowEventCount; ++event)
        counts[event] = grindWindowCounts[event].exchange(0, std::memory_order_relaxed);
    return ai::quest_grind_mode::FormatWindowMinuteLine(counts);
}

// Grind.LowLevelWindow [LowLevelWindow] (OB-10 22.11.2026): window grind fetches, their destination points, the choices without
// a target and the window grind trips, per cohort, since the last minute line; counted on the map threads, taken by the world
// thread (relaxed atomics, no lock).
namespace
{
std::atomic<uint32> lowLevelWindowCounts[ai::low_level_window::SlotCount] = {};
}

void PlayerbotAI::NoteLowLevelWindow(uint8 event, uint32 guidLow, uint32 n)
{
    if (event < ai::low_level_window::EventCount && n)
        lowLevelWindowCounts[ai::low_level_window::Slot(ai::low_level_window::Event(event), guidLow)].fetch_add(n,
            std::memory_order_relaxed);
}

std::string PlayerbotAI::TakeLowLevelWindowMinuteLine()
{
    std::array<std::uint32_t, ai::low_level_window::SlotCount> counts = {};
    for (std::size_t slot = 0; slot < ai::low_level_window::SlotCount; ++slot)
        counts[slot] = lowLevelWindowCounts[slot].exchange(0, std::memory_order_relaxed);
    return ai::low_level_window::FormatMinuteLine(counts);
}

// GrindMode 2, the bot's own thread: one count per blocked grind decision, one [QuestIdle] line per reason and idle
// episode (at most 4 per episode however the reasons alternate).
void PlayerbotAI::NoteQuestIdle(uint8 reason, std::string const& target)
{
    if (!ai::quest_grind_mode::NoGrind(sPlayerbotAIConfig.questFirstProgressionGrindMode) || !bot ||
        reason >= ai::quest_grind_mode::ReasonCount)
        return;

    questIdleCounts[reason].fetch_add(1, std::memory_order_relaxed);
    ai::quest_grind_mode::Reason const why = ai::quest_grind_mode::Reason(reason);
    if (!ai::quest_grind_mode::LogDue(questIdleLogged, why))
        return;

    questIdleLogged = ai::quest_grind_mode::MarkLogged(questIdleLogged, why);
    sLog.outBasic("%s", ai::quest_grind_mode::FormatIdleLine(why, bot->GetGUIDLow(), bot->GetLevel(), bot->GetZoneId(),
        target, ai::quest_failure_class::ClassName(ai::quest_failure_class::FailureClass(questIdleClass))).c_str());
}

std::string PlayerbotAI::TakeQuestIdleMinuteLine()
{
    std::array<std::uint32_t, ai::quest_grind_mode::ReasonCount> counts = {};
    for (std::size_t reason = 0; reason < ai::quest_grind_mode::ReasonCount; ++reason)
        counts[reason] = questIdleCounts[reason].exchange(0, std::memory_order_relaxed);
    return ai::quest_grind_mode::FormatMinuteLine(counts);
}

// twow-repo#601 S3a (AiPlayerbot.QuestFeasibility.*, OB-10 / OB-00 18.10.2026): accept / item skips, infeasible drops and
// giver relations found inactive since the last minute line; counted on the map threads, taken by the world thread
// (atomics, no lock).
namespace
{
std::atomic<uint32> questFeasibilitySkips{0};
std::atomic<uint32> questFeasibilityDrops{0};
std::atomic<uint32> questFeasibilityGiverInactive{0};
// A3 step 3 planner P-3a (Nachtrag 3, class P; AiPlayerbot.Planner = 2, default 0): the plan attempt's buffer of the skip and
// giver counters on its own thread; nullptr (always below Planner = 2) = the shared counters above.
thread_local ai::planner_write::FeasibilityCounts* t_feasibilitySink = nullptr;
}

namespace ai::planner_write
{
void SetFeasibilitySink(FeasibilityCounts* sink)
{
    t_feasibilitySink = sink;
}

void CommitFeasibility(FeasibilityCounts const& buffer)
{
    CommitBuffered(questFeasibilitySkips, buffer.skips);
    CommitBuffered(questFeasibilityGiverInactive, buffer.giverInactive);
}
}

// S3a: Enable first - with the switch off nothing else is read. Scope, lists and the class exemption (solo group rule
// only) in the policy.
ai::quest_feasibility::Reason PlayerbotAI::QuestFeasibilityReason(Quest const* quest)
{
    // twow-repo#601 R01 v4: S3Cohort - the one choke point of the feasibility rule (accept, item, giver trip, log drop)
    if (!sPlayerbotAIConfig.questFeasibilityEnable || !bot || !quest || !sPlayerbotAIConfig.S3For(bot->GetGUIDLow()))
        return ai::quest_feasibility::Reason::None;
    // QFEAS-C (OB-10 Nachtrag 2): QuestFeasibility.Cohort, ANDed with S3For - the Enable group only, CraftOnlySkip has its own gate
    if (!sPlayerbotAIConfig.FeasibilityFor(bot->GetGUIDLow()))
        return ai::quest_feasibility::Reason::None;

    uint32 const questId = quest->GetQuestId();
    ai::quest_feasibility::Facts facts;
    facts.enabled = true;
    facts.rosterOnItsOwn = sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster();
    facts.classQuest = quest->GetRequiredClasses() != 0;
    facts.inGroup = bot->GetGroup() != nullptr;
    facts.listed = sPlayerbotAIConfig.questFeasibilityBlocklist.count(questId) != 0;
    facts.listedNoCustomStarts = sPlayerbotAIConfig.questFeasibilityBlocklistWhileNoCustomStarts.count(questId) != 0;
    facts.customRaceStartZones = sPlayerbotAIConfig.customRaceStartZones;
    facts.soloSkipGroupQuests = sPlayerbotAIConfig.questFeasibilitySoloSkipGroupQuests;
    facts.type = quest->GetType();
    facts.suggestedPlayers = quest->GetSuggestedPlayers();
    // DEEP7 item 5 (OB-10 21.11. criterion (A), a lever): listed escort quests and short timed quests, a bot not in a group
    // OB-10 21.11. Q1 (a): a cohort mode, the shared cohort rule (CohortPolicy.h)
    facts.soloSkipEscortTimed = ai::quest_feasibility::EscortTimedApplies(sPlayerbotAIConfig.questFeasibilitySoloSkipEscortTimed,
        bot->GetGUIDLow());
    facts.escortListed = sPlayerbotAIConfig.questFeasibilitySoloSkipEscortIds.count(questId) != 0;
    facts.limitTime = quest->GetLimitTime();
    facts.timedMaxSeconds = sPlayerbotAIConfig.questFeasibilitySoloSkipTimedMaxSeconds;
    return ai::quest_feasibility::SkipReason(facts);
}

// S3a, bot's own thread: one count per check that skips (minute line: checks, not distinct quests), one
// [QuestFeasibility] state=skip line per bot, quest and path an hour (at most ai::quest_feasibility::LinesPerMinute per bot
// and minute).
bool PlayerbotAI::SkipInfeasibleQuest(Quest const* quest, ai::quest_feasibility::Path path)
{
    ai::quest_feasibility::Reason const reason = QuestFeasibilityReason(quest);
    if (reason == ai::quest_feasibility::Reason::None)
        return false;
    if (path == ai::quest_feasibility::Path::Giver && !ai::quest_feasibility::GiverInactive(reason))
        return false;

    // A3 step 3 planner P-3a (Nachtrag 3, class P): inside a plan attempt the counts go to its buffer (t_feasibilitySink).
    if (path == ai::quest_feasibility::Path::Giver)
        (t_feasibilitySink ? t_feasibilitySink->giverInactive : questFeasibilityGiverInactive).fetch_add(1, std::memory_order_relaxed);
    else
        (t_feasibilitySink ? t_feasibilitySink->skips : questFeasibilitySkips).fetch_add(1, std::memory_order_relaxed);

    if (ai::quest_feasibility::LogDue(questFeasibilityLog, quest->GetQuestId(), path, uint32(time(nullptr))))
        sLog.outBasic("%s", ai::quest_feasibility::FormatSkipLine(bot->GetGUIDLow(), bot->GetLevel(), quest->GetQuestId(),
            reason, path).c_str());
    return true;
}

void PlayerbotAI::NoteQuestFeasibilityDrop()
{
    questFeasibilityDrops.fetch_add(1, std::memory_order_relaxed);
}

std::string PlayerbotAI::TakeQuestFeasibilityMinuteLine()
{
    return ai::quest_feasibility::FormatMinuteLine(questFeasibilitySkips.exchange(0, std::memory_order_relaxed),
        questFeasibilityDrops.exchange(0, std::memory_order_relaxed),
        questFeasibilityGiverInactive.exchange(0, std::memory_order_relaxed));
}

// twow-repo#750 (AiPlayerbot.QuestFeasibility.CraftOnlySkip, QuestCraftOnlyPolicy.h; OB-10 840bcbdf / be58c794): the craft-only
// quest items. OB-60 pre-review F1: built into a local map and published once (release store); readers on the map threads only
// load the pointer (acquire) and never see a map being built. A later Initialize (.playerbot reload / console reload) does not
// rebuild - the published map stays as it is (one allocation, process lifetime). The counters are taken by the world thread
// once a minute (atomics, no lock).
namespace
{
typedef std::unordered_map<uint32, std::vector<ai::quest_craft_only::Need>> CraftOnlyQuestMap;
std::atomic<CraftOnlyQuestMap const*> craftOnlyQuests{nullptr};
std::mutex craftOnlyBuildLock;
std::atomic<uint32> craftOnlySkips{0};
std::atomic<uint32> craftOnlyGiverInactive{0};
std::atomic<uint32> craftOnlyHeld{0};

// The quest's craft-only objectives, nullptr = not built or the quest has none (cheap: one pointer load and one find).
std::vector<ai::quest_craft_only::Need> const* CraftOnlyObjectives(uint32 questId)
{
    CraftOnlyQuestMap const* const quests = craftOnlyQuests.load(std::memory_order_acquire);
    if (!quests)
        return nullptr;
    auto const it = quests->find(questId);
    return it == quests->end() ? nullptr : &it->second;
}

// The quest's craft-only objectives with what this bot holds; false = the quest has none. Bags only, as
// Player::CanCompleteQuest counts them (OB-60 F4: the bank does not complete a quest).
bool CraftOnlyNeeds(Player* bot, uint32 questId, std::vector<ai::quest_craft_only::Need>& needs)
{
    std::vector<ai::quest_craft_only::Need> const* const objectives = CraftOnlyObjectives(questId);
    if (!objectives)
        return false;
    needs = *objectives;
    for (ai::quest_craft_only::Need& need : needs)
        need.held = bot->GetItemCount(need.itemId);
    return true;
}
}

void PlayerbotAI::BuildCraftOnlyQuests()
{
    std::lock_guard<std::mutex> const guard(craftOnlyBuildLock);
    if (craftOnlyQuests.load(std::memory_order_acquire))
    {
        sLog.outBasic("[QuestCraftOnly] init skipped: already built (no rebuild on reload)");
        return;
    }
    std::unordered_map<uint32, ai::quest_craft_only::Sources> sources;

    // Profession recipes: the spells on a profession / secondary skill line (SkillLineAbility.dbc).
    std::unordered_set<uint32> professionSpells;
    for (uint32 j = 0; j < sSkillLineAbilityStore.GetNumRows(); ++j)
    {
        SkillLineAbilityEntry const* ability = sSkillLineAbilityStore.LookupEntry(j);
        if (!ability)
            continue;
        SkillLineEntry const* line = sSkillLineStore.LookupEntry(ability->skillId);
        if (line && ai::quest_craft_only::IsProfessionCategory(line->categoryId))
            professionSpells.insert(ability->spellId);
    }

    // Every create-item spell: a profession recipe or another source (quest / event spells, item use).
    for (uint32 spellId = 1; spellId < sSpellTemplate.GetMaxEntry(); ++spellId)
    {
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
        if (!spell)
            continue;
        bool const profession = professionSpells.count(spellId) != 0;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (spell->Effect[i] == SPELL_EFFECT_CREATE_ITEM && spell->EffectItemType[i])
                (profession ? sources[spell->EffectItemType[i]].professionRecipe : sources[spell->EffectItemType[i]].otherSpell) = true;
    }

    // Loot of any kind and vendors; a reference row's id counts as a source too (errs towards "has another source").
    std::unique_ptr<QueryResult> loot(WorldDatabase.Query("SELECT item FROM creature_loot_template UNION SELECT item FROM gameobject_loot_template "
            "UNION SELECT item FROM item_loot_template UNION SELECT item FROM reference_loot_template "
            "UNION SELECT item FROM pickpocketing_loot_template UNION SELECT item FROM fishing_loot_template "
            "UNION SELECT item FROM skinning_loot_template UNION SELECT item FROM disenchant_loot_template "
            "UNION SELECT item FROM mail_loot_template"));
    std::unique_ptr<QueryResult> vendors(WorldDatabase.Query("SELECT item FROM npc_vendor UNION SELECT item FROM npc_vendor_template"));
    // OB-60 F2: no loot or vendor rows would make nearly every recipe item craft-only - nothing is published, the gate stays inert.
    if (!loot || !vendors)
    {
        sLog.outError("[QuestCraftOnly] init failed: %s query returned no rows - nothing built, the gate stays inert",
            !loot ? "loot" : "vendor");
        return;
    }
    do
    {
        auto const it = sources.find(loot->Fetch()[0].GetUInt32());
        if (it != sources.end())
            it->second.loot = true;
    } while (loot->NextRow());
    do
    {
        auto const it = sources.find(vendors->Fetch()[0].GetUInt32());
        if (it != sources.end())
            it->second.vendor = true;
    } while (vendors->NextRow());

    // Quest rewards, choice rewards and source items.
    for (auto const& [questId, quest] : sObjectMgr.GetQuestTemplates())
    {
        auto const mark = [&sources](uint32 itemId)
        {
            auto const it = itemId ? sources.find(itemId) : sources.end();
            if (it != sources.end())
                it->second.questGiven = true;
        };
        for (uint32 i = 0; i < QUEST_REWARDS_COUNT; ++i)
            mark(quest->RewItemId[i]);
        for (uint32 i = 0; i < QUEST_REWARD_CHOICES_COUNT; ++i)
            mark(quest->RewChoiceItemId[i]);
        mark(quest->GetSrcItemId());
    }

    // The quests that ask for a craft-only item.
    uint32 items = 0;
    for (auto const& [itemId, source] : sources)
        if (ai::quest_craft_only::CraftOnly(source))
            ++items;
    std::unique_ptr<CraftOnlyQuestMap> built(new CraftOnlyQuestMap());
    CraftOnlyQuestMap& quests = *built;
    for (auto const& [questId, quest] : sObjectMgr.GetQuestTemplates())
        for (uint32 i = 0; i < QUEST_ITEM_OBJECTIVES_COUNT; ++i)
        {
            uint32 const itemId = quest->ReqItemId[i];
            auto const it = itemId ? sources.find(itemId) : sources.end();
            if (it == sources.end() || !ai::quest_craft_only::CraftOnly(it->second))
                continue;
            ai::quest_craft_only::Need need;
            need.itemId = itemId;
            need.required = std::max<uint32>(1, quest->ReqItemCount[i]);
            quests[questId].push_back(need);
        }

    // OB-10 Q1(b): the built set by id, sorted, once per build - the acceptance checks every census quest by id.
    std::vector<uint32> questIds;
    questIds.reserve(quests.size());
    for (auto const& entry : quests)
        questIds.push_back(entry.first);
    std::sort(questIds.begin(), questIds.end());
    for (uint32 const questId : questIds)
        for (ai::quest_craft_only::Need const& need : quests[questId])
            sLog.outBasic("%s", ai::quest_craft_only::FormatQuestLine(questId, need.itemId, need.required).c_str());

    uint32 const questCount = uint32(quests.size());
    craftOnlyQuests.store(built.release(), std::memory_order_release);
    sLog.outBasic("%s", ai::quest_craft_only::FormatInitLine(items, questCount, sPlayerbotAIConfig.questFeasibilityCraftOnlySkip).c_str());
}

// WS30-ELITE-QUEST-01 (AiPlayerbot.QuestElite.Defer, EliteQuestPolicy.h; OB-10 review 8b4ddc3c A5): the scope table, the
// CraftOnlySkip pattern - built into a local vector, sealed and published once (release store); readers on the map threads
// only load the pointer (acquire). A later Initialize (reload) does not rebuild. The minute counters are taken by the world
// thread (atomics, no lock).
namespace
{
std::atomic<std::vector<ai::elite_quest::ScopeEntry> const*> eliteQuestScope{nullptr};
std::mutex eliteQuestBuildLock;
std::atomic<uint32> eliteQuestCounts[ai::elite_quest::SlotCount] = {};
}

void PlayerbotAI::BuildEliteQuestScope()
{
    std::lock_guard<std::mutex> const guard(eliteQuestBuildLock);
    if (eliteQuestScope.load(std::memory_order_acquire))
    {
        sLog.outBasic("[QuestElite] init skipped: already built (no rebuild on reload)");
        return;
    }
    std::unique_ptr<std::vector<ai::elite_quest::ScopeEntry>> built(new std::vector<ai::elite_quest::ScopeEntry>());
    uint32 typeElite = 0, eliteTargets = 0;
    for (auto const& [questId, quest] : sObjectMgr.GetQuestTemplates())
    {
        // Scope test: EliteRank 1 / 2 / 3 (OB-20 f6ab4497). Not the old "rank above normal" test of
        // QuestObjectiveTravelDestination::IsPossible, which also takes rank 4 and stays as it is (OB-10 28.11.).
        uint32 highest = 0;
        bool eliteKill = false;
        for (uint32 i = 0; i < QUEST_OBJECTIVES_COUNT; ++i)
        {
            int32 const entry = quest->ReqCreatureOrGOId[i];
            CreatureInfo const* const target = entry > 0 ? sObjectMgr.GetCreatureTemplate(uint32(entry)) : nullptr;
            if (!target || !ai::elite_quest::EliteRank(target->Rank))
                continue;
            eliteKill = true;
            highest = std::max<uint32>(highest, target->MaxLevel);
        }
        if (!ai::elite_quest::InScope(quest->GetType(), eliteKill))
            continue;
        ai::elite_quest::ScopeEntry e;
        e.questId = questId;
        e.level = ai::elite_quest::EffectiveLevel(quest->GetQuestLevel(), highest);
        built->push_back(e);
        typeElite += quest->GetType() == ai::elite_quest::QuestTypeElite ? 1 : 0;
        eliteTargets += eliteKill ? 1 : 0;
    }
    ai::elite_quest::Seal(*built);
    uint32 const size = uint32(built->size());
    eliteQuestScope.store(built.release(), std::memory_order_release);
    sLog.outBasic("[QuestElite] init quests=%u type_elite=%u elite_targets=%u defer=%u min_group=%u solo_levels_above=%u", size,
        typeElite, eliteTargets, sPlayerbotAIConfig.questEliteDefer, sPlayerbotAIConfig.questEliteMinGroup,
        sPlayerbotAIConfig.questEliteSoloLevelsAbove);
}

ai::elite_quest::ScopeEntry const* PlayerbotAI::EliteQuestScope(uint32 questId)
{
    std::vector<ai::elite_quest::ScopeEntry> const* const scope = eliteQuestScope.load(std::memory_order_acquire);
    return scope ? ai::elite_quest::Find(*scope, questId) : nullptr;
}

bool PlayerbotAI::IsEliteQuestDefer()
{
    if (!sPlayerbotAIConfig.questEliteDefer || !bot)
        return false;
    return ai::elite_quest::Applies(sPlayerbotAIConfig.questEliteDefer, bot->GetGUIDLow(),
        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster());
}

bool PlayerbotAI::EliteFormedGroup()
{
    return ai::supervisor::GroupGoalSnapshot(this) != 0 || GetQuestGroupRole() != 0;   // T02-GROUP goal / S7 member or leader
}

bool PlayerbotAI::EliteRuleJudges()
{
    return IsEliteQuestDefer() && !EliteFormedGroup();
}

void PlayerbotAI::EliteGroupFacts(uint32& members, uint32& minLevel) const
{
    members = 1;
    minLevel = bot->GetLevel();
    Group* const group = bot->GetGroup();
    if (!group)
        return;
    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* const member = gref->getSource();
        // HARM-RACE guard pair: in the world AND on this bot's own Map object, not only the map id.
        if (!member || member == bot || !member->IsInWorld() || !SameMapObject(bot, member) || !member->IsAlive() ||
            member->GetZoneId() != bot->GetZoneId())
            continue;
        ++members;
        minLevel = std::min<uint32>(minLevel, member->GetLevel());
    }
}

bool PlayerbotAI::EliteQuestDeferred(uint32 questId)
{
    // FindMap, not GetMap: GetMap() asserts a map before it returns (twow-repo#722, contract map_null_check).
    Map const* const map = bot->FindMap();
    if (!EliteRuleJudges() || !map || map->Instanceable())
        return false;
    ai::elite_quest::ScopeEntry const* const scope = EliteQuestScope(questId);
    if (!scope)
        return false;
    AiObjectContext* context = aiObjectContext;
    // The E1 focus bypass, mirrored (TravelMgr.cpp: forceThisQuest = a focus list and no group goal; then only focus quests
    // travel, and they skip the rule): a focus quest is never deferred here, so E1 and E2 agree on it. A group goal never gets
    // here (EliteRuleJudges is false for a formed group).
    focusQuestTravelList const focus = AI_VALUE(focusQuestTravelList, "focus travel target");
    if (focus.find(questId) != focus.end())
        return false;
    uint32 members = 1, minLevel = 0;
    EliteGroupFacts(members, minLevel);
    uint32 const level = scope->level ? scope->level : bot->GetLevel();
    bool const ready = members > 1 ? AI_VALUE(bool, "can fight elite") : AI_VALUE(bool, "can fight equal");
    return !ready || !ai::elite_quest::Pursue(members, minLevel, bot->GetLevel(), level, sPlayerbotAIConfig.questEliteMinGroup,
        sPlayerbotAIConfig.questEliteSoloLevelsAbove);
}

bool PlayerbotAI::EliteWishSkipped(uint32 questId)
{
    if (!EliteRuleJudges())
        return false;
    ai::elite_quest::ScopeEntry const* const scope = EliteQuestScope(questId);
    if (!scope || ai::elite_quest::MayWish(bot->GetLevel(), scope->level ? scope->level : bot->GetLevel()))
        return false;
    NoteEliteQuest(uint8(ai::elite_quest::Event::WishSkipped), bot->GetGUIDLow());
    return true;
}

bool PlayerbotAI::EliteMayForm(uint32 questId, uint32 leaderLow, uint32 size, uint32 minLevel)
{
    if (!sPlayerbotAIConfig.questEliteDefer)
        return true;
    ai::elite_quest::ScopeEntry const* const scope = EliteQuestScope(questId);
    if (!scope || !ai::elite_quest::Applies(sPlayerbotAIConfig.questEliteDefer, leaderLow,
            sRandomPlayerbotMgr.IsPersistentRosterMember(leaderLow)))
        return true;
    return ai::elite_quest::MayForm(size, minLevel, scope->level ? scope->level : minLevel, sPlayerbotAIConfig.questEliteMinGroup,
        sPlayerbotAIConfig.questEliteSoloLevelsAbove);
}

void PlayerbotAI::NoteEliteQuestReward(uint32 questId)
{
    if (!sPlayerbotAIConfig.questEliteDefer || !bot || !sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) ||
        HasRealPlayerMaster())
        return;
    ai::elite_quest::ScopeEntry const* const scope = EliteQuestScope(questId);
    if (!scope)
        return;
    ai::elite_quest::RewardFacts facts;
    facts.guid = bot->GetGUIDLow();
    facts.questId = questId;
    facts.botLevel = bot->GetLevel();
    facts.questLevel = scope->level ? scope->level : facts.botLevel;
    EliteGroupFacts(facts.members, facts.minLevel);
    facts.judged = EliteRuleJudges();
    facts.formed = EliteFormedGroup();
    sLog.outBasic("%s", ai::elite_quest::FormatRewardLine(facts, sPlayerbotAIConfig.questEliteMinGroup,
        sPlayerbotAIConfig.questEliteSoloLevelsAbove).c_str());
}

void PlayerbotAI::NoteEliteQuest(uint8 event, uint32 guidLow, uint32 n)
{
    if (event < ai::elite_quest::EventCount && n)
        eliteQuestCounts[ai::elite_quest::Slot(ai::elite_quest::Event(event), guidLow)].fetch_add(n, std::memory_order_relaxed);
}

std::string PlayerbotAI::TakeEliteQuestMinuteLine()
{
    std::array<std::uint32_t, ai::elite_quest::SlotCount> counts = {};
    for (std::size_t slot = 0; slot < ai::elite_quest::SlotCount; ++slot)
        counts[slot] = eliteQuestCounts[slot].exchange(0, std::memory_order_relaxed);
    return ai::elite_quest::FormatMinuteLine(counts);
}

bool PlayerbotAI::SkipCraftOnlyQuest(Quest const* quest, ai::quest_craft_only::Path path)
{
    // twow-repo#750: key first - off or another cohort, nothing else is read.
    if (!bot || !quest || !ai::cohort::Applies(sPlayerbotAIConfig.questFeasibilityCraftOnlySkip, bot->GetGUIDLow()))
        return false;
    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || HasRealPlayerMaster())
        return false;

    std::vector<ai::quest_craft_only::Need> needs;
    if (!CraftOnlyNeeds(bot, quest->GetQuestId(), needs))
        return false;
    int const unmet = ai::quest_craft_only::FirstUnmet(needs.data(), needs.size());
    if (unmet < 0)
        return false;

    (path == ai::quest_craft_only::Path::Giver ? craftOnlyGiverInactive : craftOnlySkips).fetch_add(1, std::memory_order_relaxed);
    ai::quest_feasibility::Path const ring = path == ai::quest_craft_only::Path::Giver ? ai::quest_feasibility::Path::Giver :
        ai::quest_feasibility::Path::Accept;
    if (ai::quest_feasibility::LogDue(craftOnlyLog, quest->GetQuestId(), ring, uint32(time(nullptr))))
        sLog.outBasic("%s", ai::quest_craft_only::FormatSkipLine(bot->GetGUIDLow(), bot->GetLevel(), quest->GetQuestId(), path,
            needs[std::size_t(unmet)]).c_str());
    return true;
}

void PlayerbotAI::NoteCraftOnlyHeld(uint32 questId)
{
    // twow-repo#750 F2 (a): diagnosis only - the held quest and its other objectives stay as they are.
    if (!bot || !ai::cohort::Applies(sPlayerbotAIConfig.questFeasibilityCraftOnlySkip, bot->GetGUIDLow()))
        return;
    // OB-60 F3: per travel candidate - the cheap map lookup first, the roster scope only for the few craft-only quests.
    if (!CraftOnlyObjectives(questId))
        return;
    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || HasRealPlayerMaster())
        return;

    std::vector<ai::quest_craft_only::Need> needs;
    if (!CraftOnlyNeeds(bot, questId, needs))
        return;
    int const unmet = ai::quest_craft_only::FirstUnmet(needs.data(), needs.size());
    if (unmet < 0 || !ai::quest_feasibility::LogDue(craftOnlyLog, questId, ai::quest_feasibility::Path::Item, uint32(time(nullptr))))
        return;
    craftOnlyHeld.fetch_add(1, std::memory_order_relaxed);
    sLog.outBasic("%s", ai::quest_craft_only::FormatSkipLine(bot->GetGUIDLow(), bot->GetLevel(), questId,
        ai::quest_craft_only::Path::Held, needs[std::size_t(unmet)]).c_str());
}

std::string PlayerbotAI::TakeCraftOnlyMinuteLine()
{
    return ai::quest_craft_only::FormatMinuteLine(craftOnlySkips.exchange(0, std::memory_order_relaxed),
        craftOnlyGiverInactive.exchange(0, std::memory_order_relaxed), craftOnlyHeld.exchange(0, std::memory_order_relaxed));
}

// twow-repo#517 stage a: called by RandomPlayerbotMgr (world thread, the bot's map idle) once a fill bot is out of its
// battleground. The quest-idle watch kept counting during the match; without this a long battleground would hand the
// bot straight to the rescue teleport.
void PlayerbotAI::OnReturnFromBattleground(uint32 now)
{
    aiObjectContext->GetValue<int>("manual int", "quest search stage")->Set(0);
    questProgress.lastChange = now;
    // twow-repo#601 S1 (ResetOnProgressEvents): the grind-fallback counter and the route backoff too - in the bot's own update
    if (sPlayerbotAIConfig.questFirstProgressionResetOnProgressEvents)
        RequestQuestRouteReset(ai::quest_failure_class::ResetBgReturn);
}

void PlayerbotAI::UpdateAI(uint32 elapsed, bool minimal)
{
    // A3 step 3 arbiter shadow (AiPlayerbot.Supervisor.Arbiter, default 0): writes on this thread belong to this bot.
    ai::supervisor::ThreadTag const threadTag(ai::supervisor::ThreadKind::Bot, this);
    // twow-repo#563 (X1): before the park check, so a parked bot's inbox does not fill up.
    HandleQueuedBotPackets();

    // twow-repo#563 X5 (AiPlayerbot.ThreadSafeTeleportAck): the near teleport a master's holder handed over (it runs on the
    // master's map thread) is acked here, on the bot's own map thread. Before the park check: a parked bot arrives too.
    if (teleportAckRequested.exchange(false, std::memory_order_acq_rel) &&
        ai::teleport_ack::BotThreadAcks(true, bot->IsInWorld(), bot->IsBeingTeleportedNear()))
    {
        HandleTeleportAck();
        ai::teleport_ack::Global().botAcks.fetch_add(1, std::memory_order_relaxed);
    }

    // twow-repo#602 ROT-01 D0 (AiPlayerbot.Rotation.CastTrace): this thread's cast counters reach the minute book once
    // the World thread closed a window.
    if (sPlayerbotAIConfig.rotationCastTrace)
        ai::rot_cast_rt::FlushIfDue();

    // twow-repo#541 A47 (AiPlayerbot.BotSave.IntervalSeconds): the bot saves itself on its own schedule (BotSavePolicy.h),
    // also while parked; the core autosave timer is held back meanwhile. Off: the core saves as before.
    if (sPlayerbotAIConfig.botSaveIntervalSeconds)
        UpdateBotSave();

    // U1 (AiPlayerbot.Food.EatAtCritical): count critical-health episodes in both cohorts. Off: one config read.
    if (sPlayerbotAIConfig.foodEatAtCritical)
        UpdateEatCriticalTrace();

    // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): every mage samples its own Arcane Power aura, with the
    // guard on or off (OB-10 05.12. (a)), so both arms count the deaths. Others: one class compare.
    if (bot->getClass() == CLASS_MAGE)
        UpdateArcanePowerSample();

    // twow-repo#541/#551 (rndbot park): a parked bot out of combat thinks every ai::park::AiIntervalMs.
    if (parked)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        if (!ai::park::AiUpdateDue(bot->IsInCombat(), nowMs, lastParkedUpdateMs))
            return;
        lastParkedUpdateMs = nowMs;
        // twow-repo#551 (AiPlayerbot.Park.Quiet): the only social sign of a quiet parked bot - one idle emote per interval.
        if (sPlayerbotAIConfig.parkQuiet && !bot->IsInCombat())
        {
            uint32 const now = uint32(time(nullptr));
            if (ai::park::IdleEmoteDue(now, nextParkIdleEmote, sPlayerbotAIConfig.parkQuietIdleEmoteSeconds))
            {
                static uint32 const idleEmotes[] = { EMOTE_ONESHOT_TALK, EMOTE_ONESHOT_LAUGH, EMOTE_ONESHOT_EAT, EMOTE_ONESHOT_CHEER };
                bot->HandleEmoteCommand(idleEmotes[urand(0, 3)]);
                nextParkIdleEmote = now + sPlayerbotAIConfig.parkQuietIdleEmoteSeconds;
            }
        }
    }

    SlowUpdateProbe const slowUpdateProbe{ this, WorldTimer::getMSTime() };

    // Hotfix 8.1: [MemStores] stale_bots - UpdateAI ran for this bot.
    lastUpdateTime = uint32(time(nullptr));

    // twow-repo#628 / #627: what the world-thread group managers posted (strategy rebuild, reset, S7 role set), before this
    // update's AI runs.
    // s7r (BotGroups.WorldThreadDefer): the log lines a world-thread manager handed to this bot - first: they are older than
    // anything the requests below log (a deferred leave before the tail of a later join).
    DrainDeferredLogs();
    ApplyGroupAiRequests();

    // #420: close a finished [GroupBuff] window.
    if (groupBuffWindow.casts)
        ReportGroupBuff(uint32(time(nullptr)));

    // #416: collect finished parked destination jobs.
    FutureDestinations::Collect();

    // #416 (7.5) F1: every ten minutes (staggered by guid) drop the cached
    // values of this bot's own contexts that were not calculated for ten
    // minutes. Runs here, before any value of this update is in use.
    {
        uint32 const now = uint32(time(nullptr));
        if (valueEvictClock.Due(now, bot->GetGUIDLow()))
            evictedValues += uint32(aiObjectContext->ClearIdleOwnValues(ai::value_evict::EvictIdleSeconds));
    }

    // #416 (7.3): value-cache size for [MemStores] - a count once per minute,
    // the most frequent value names once per hour.
    {
        uint32 const now = uint32(time(nullptr));
        if (now - lastValueCountTime >= 60)
        {
            lastValueCountTime = now;
            std::pair<size_t, size_t> const counts = aiObjectContext->GetCreatedValueCounts();
            ownValueCount = uint32(counts.first);
            sharedValueCount = uint32(counts.second);
            // Hotfix 8.1: the other per-bot stores.
            whisperCount = uint32(whispers.size());
            size_t queuedCommands = 0;
            size_t queuedReplies = 0;
            {
                std::scoped_lock lock(chatCommandsMutex);   // audit A29; one lock at a time, never nested
                queuedCommands = chatCommands.size();
            }
            {
                std::scoped_lock lock(chatRepliesMutex);
                queuedReplies = chatReplies.size();
            }
            chatQueueCount = uint32(queuedCommands + queuedReplies);
            packetQueueCount = uint32(botOutgoingPacketHandlers.QueueSize() + masterIncomingPacketHandlers.QueueSize() +
                masterOutgoingPacketHandlers.QueueSize());
            recordedCount = uint32(m_recordedMessages.size());
            createdObjectCount = uint32(aiObjectContext->GetCreatedActionTriggerCount());
        }
        if (now - lastValueNamesTime >= ai::mem_stores::IntervalSeconds)
        {
            lastValueNamesTime = now;
            std::map<std::string, uint32> names;
            aiObjectContext->AddOwnValueNameCounts(names);
            std::string const top = ai::mem_stores::TopCounts(names, 3);
            std::lock_guard<std::mutex> lock(valueNamesMutex);
            topValueNames = top;
        }
    }

    // Hotfix 8.1: [TankPath] diagnostic (tank rogue / tank shaman only).
    UpdateTankPathDiag(uint32(time(nullptr)));
    // twow-repo#602 T3 (CombatRule.TankTargetTrace, log only): the group-fight episode; off = one bool check.
    UpdateTankTargetTrace(uint32(time(nullptr)));

    // twow-repo#601 R01 L1 (AiPlayerbot.ActivityTrace, owner decision D1 19.10.2026): what a roster bot does with its
    // time, one sample a minute. Off: nothing is read or written.
    if (sPlayerbotAIConfig.activityTrace && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster())
        SampleActivity(uint32(time(nullptr)));

    // twow-repo#640 TELE-01 Stage B (AiPlayerbot.Telemetry.Enable, default 0; TeleHourPolicy.h): the bot's own hour clock and,
    // once a new clock hour begins, one [BotHour] line of the past hour from snapshots of the bot's own Player. Independent of
    // ActivityTrace. Off: one config read.
    if (sPlayerbotAIConfig.telemetryEnable && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster())
        TeleHourTick(uint32(time(nullptr)));

    // A3 step 2 H5 (AiPlayerbot.QuestBook.NeedPerObjective.Log / .ItemUse, default 0): the item cap judges its expired uses, and
    // once a new clock hour begins the [QuestNeed] / [QuestItemUse] lines of the past hour are written. Off: two config reads.
    if (sPlayerbotAIConfig.questBookNeedPerObjectiveLog || sPlayerbotAIConfig.questBookNeedPerObjectiveItemUse)
        QuestNeedHourTick(uint32(time(nullptr)));

    // #421 C: progress watch. Progress (level, XP, quest state) resets the
    // quest search; a roster bot on its own that made none for 20 minutes
    // while the search reached the region asks for the rescue teleport.
    {
        uint32 const now = uint32(time(nullptr));
        if (questRescueDone.exchange(false))
        {
            aiObjectContext->GetValue<int>("manual int", "quest search stage")->Set(0);
            questProgress.lastChange = now;
        }
        // twow-repo#601 S1 (ResetOnProgressEvents): resets the world thread asked for (rescue teleport, battleground return).
        if (uint32 const resetEvents = questRouteResetEvents.exchange(0))
            ApplyQuestRouteReset(resetEvents);

        if (now - lastQuestProgressCheck >= ai::quest_search::ProgressCheckSeconds)
        {
            lastQuestProgressCheck = now;

            // Hotfix 8.9 (twow-repo#474): items used and opened through the handler.
            if (itemUseTrace.Due(now))
            {
                sLog.outBasic("[ItemUse] bot=%u level=%u uses=%u cast_started=%u bandages=%u opens=%u window_s=%u",
                    bot->GetGUIDLow(), bot->GetLevel(), itemUseTrace.uses, itemUseTrace.started, itemUseTrace.bandages,
                    itemUseTrace.opens, now - itemUseTrace.start);
                itemUseTrace.Reset();
            }

            uint64 snapshot = (uint64(bot->GetLevel()) << 40) ^ uint64(bot->GetUInt32Value(PLAYER_XP));
            uint64 const snapshotLevelXp = snapshot;   // twow-repo#575 R2 (b): level + XP part, the gathering term is the rest
            // Hotfix 8.5 (owner decision, replaces 8.2): profession skill-ups are progress
            // only under a declared purpose ([Purpose]); without one the rescue may act.
            if (gatherPurpose.Active())
            {
                uint32 const skill = gatherPurpose.skill;
                uint32 const value = bot->GetSkillValue(uint16(skill));
                snapshot += uint64(value) * (uint64(skill) * 2654435761ULL + 1ULL);

                uint32 const startValue = gatherPurpose.startValue;
                uint32 const start = gatherPurpose.start;
                // Hotfix 8.8 (#472): a fishing purpose that reached no water ends after 5 minutes
                // without a single cast (8 of 14 purposes on v23 never cast in 15 minutes).
                bool const noSpot = skill == SKILL_FISHING && !fishingTrace.casts &&
                    now - start >= ai::gather_purpose::NoSpotSeconds;
                ai::gather_purpose::End const end = noSpot ? gatherPurpose.EndNoSpot(now) : gatherPurpose.Observe(value, now);
                if (end != ai::gather_purpose::End::None)
                {
                    // Hotfix 8.7 (twow-repo#472): one [Fishing] line per fishing purpose.
                    if (skill == SKILL_FISHING)
                    {
                        sLog.outBasic("[Fishing] bot=%u level=%u zone=%u reason=%s casts=%u cast_failed=%u no_pole=%u use_sent=%u use_ok=%u channel_breaks=%u skill=%u gained=%u last_break=\"%s\"",
                            bot->GetGUIDLow(), bot->GetLevel(), bot->GetZoneId(), ai::gather_purpose::EndName(end), fishingTrace.casts, fishingTrace.castFailed,
                            fishingTrace.noPole, fishingTrace.useSent, fishingTrace.useOk, fishingTrace.channelBreaks, value,
                            value > startValue ? value - startValue : 0, fishingLastBreak.c_str());
                        fishingTrace.Reset();
                        fishingLastBreak.clear();
                    }

                    sLog.outBasic("[Purpose] state=end bot=%u level=%u profession=%s reason=%s skill=%u gained=%u minutes=%u blocked_min=%u",
                        bot->GetGUIDLow(), bot->GetLevel(), ai::gather_purpose::ProfessionName(skill), ai::gather_purpose::EndName(end),
                        value, value > startValue ? value - startValue : 0, (now - start) / 60,
                        end == ai::gather_purpose::End::TargetReached ? 0 : ai::gather_purpose::BlockSeconds / 60);

                    // Back to quests and travel: leave a gathering target of this profession.
                    uint32 const gatherFlag = skill == SKILL_SKINNING ? uint32(TravelDestinationPurpose::GatherSkinning) :
                        skill == SKILL_MINING ? uint32(TravelDestinationPurpose::GatherMining) :
                        skill == SKILL_HERBALISM ? uint32(TravelDestinationPurpose::GatherHerbalism) :
                        uint32(TravelDestinationPurpose::GatherFishing);
                    // A3 step 3 arbiter shadow (AiPlayerbot.Supervisor.Arbiter): the end of a gathering purpose is a lifecycle write.
                    ai::supervisor::WriterScope writerScope(ai::supervisor::WriterId::Lifecycle);
                    TravelTarget* travelTarget = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get();
                    if (travelTarget && travelTarget->GetDestination() &&
                        (uint32(travelTarget->GetDestination()->GetPurpose()) & gatherFlag))
                        travelTarget->SetStatus(TravelStatus::TRAVEL_STATUS_EXPIRED);
                }
            }
            // twow-repo#333 P1-aa (AiPlayerbot.ProfessionTraining.TripNoGrind, M1r run 8: a 600 s near trip ended 19 min late): an open
            // profession trip ends at its hold end within a minute, in and out of combat, also when no travel action runs.
            if (sPlayerbotAIConfig.professionTrainingTripNoGrind)
                ai::ProfessionTripTick(this);
            for (auto const& [questId, status] : bot->getQuestStatusMap())
            {
                uint64 entry = uint64(questId) * 1000003ULL + uint64(status.m_status) * 131ULL + (status.m_rewarded ? 7ULL : 0ULL);
                for (uint32 i = 0; i < QUEST_OBJECTIVES_COUNT; ++i)
                    entry += uint64(status.m_itemcount[i]) * 17ULL + uint64(status.m_creatureOrGOcount[i]) * 29ULL;
                snapshot += entry * 2654435761ULL;
            }

            // Hotfix 8.12 (bot 27 Nilenata, >24 h in combat without progress): a roster bot on its
            // own that stays in combat without progress is stopped after 10 minutes; after 20
            // the rescue below may act although it is in combat.
            // Hotfix 8.29 (twow-repo#532): Blackstone Island has no travel edge, only the flying machine.
            // Hotfix 8.29a: only a goblin in the island's box or a bot with a real master enters.
            namespace gi = ai::quest_search::goblin_island;
            namespace sz = ai::start_zone;
            bool const islandCandidate = gi::MayBeOnIsland(bot->getRace(), bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY());
            bool const startZones = sPlayerbotAIConfig.customRaceStartZones;
            bool const freeToTravel = bot->IsAlive() && !bot->IsInCombat() && !bot->IsTaxiFlying() && !bot->GetTransport() &&
                !bot->IsBeingTeleported();

            // twow-repo#575 (PATH-01 F2, AiPlayerbot.CustomRaceStartZones, option B): the hearthstone leaves the island with
            // the goblin - from level 10, once it stands outside the island (flown to Sparkwater), it binds at Razor Hill, as
            // the rescue teleport did before (the 8.26 rule: a roster bot on its own). Off: nothing.
            if (startZones && bot->getRace() == sz::GoblinRace && freeToTravel && !HasRealPlayerMaster() &&
                sz::RebindOffIsland(true, bot->getRace(), bot->GetLevel(),
                    sz::TeamOfPoint(bot->GetHomebindMapId(), bot->GetHomebindX(), bot->GetHomebindY()) == sz::StartTeam::Horde,
                    sz::TeamOfPoint(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY()) == sz::StartTeam::Horde,
                    bot->IsCurrentQuest(sz::QuestSolutions, 0)) &&
                sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
            {
                WorldLocation const inn(1, gi::RazorHillX, gi::RazorHillY, gi::RazorHillZ, 0.0f);
                AreaTableEntry const* area = WorldPosition(inn).GetArea();
                bot->SetHomebindToLocation(inn, area ? area->ID : 0);
                sLog.outBasic("[Travel] state=island_rebind bot=%u level=%u to_x=%.0f to_y=%.0f area=%u", bot->GetGUIDLow(),
                    bot->GetLevel(), inn.coord_x, inn.coord_y, area ? area->ID : 0);
            }

            // twow-repo#575 (PATH-01 Q1, AiPlayerbot.CustomRaceStartZones): the goblin chain is a round trip - 41169 is
            // handed in at Nert Blastentom in Sparkwater Port, 41170 back at Taxxlo Rustgate on the island. With one of
            // them in the log the goblin takes the machine of that direction (311 out, 322 back), whatever its level.
            uint32 questFlight = 0;
            if (startZones && freeToTravel && !HasRealPlayerMaster() && bot->getRace() == sz::GoblinRace && bot->GetMapId() == 1)
                questFlight = sz::QuestFlightPath(true, bot->getRace(), bot->GetLevel(), islandCandidate,
                    bot->GetDistance(sz::PortMachineX, sz::PortMachineY, sz::PortMachineZ),
                    bot->IsCurrentQuest(sz::QuestBadNews, 0), bot->IsCurrentQuest(sz::QuestSolutions, 0));
            if (questFlight)
            {
                sz::Point const machine = sz::MachineOf(questFlight);
                if (bot->GetDistance(machine.x, machine.y, machine.z) <= sz::MachineBoardDistance)
                {
                    sLog.outBasic("[Travel] state=quest_flight bot=%u level=%u path=%u quest=%u", bot->GetGUIDLow(), bot->GetLevel(),
                        questFlight, questFlight == sz::IslandPath ? sz::QuestBadNews : sz::QuestSolutions);
                    bot->GetMotionMaster()->Clear();
                    bot->ActivateTaxiPathTo(questFlight, 0, true);
                }
                // twow-repo#575 (wave-0 A/B 16.10.): the walk to the machine leads through the island scorpid field (L4-8) and
                // the spirit healer stands inside it - goblins carrying 41169 died up to 20 times in a row. A bot in a death
                // series or a death loop waits; the 8.1 rescue or a later check brings it there.
                // F4: on the island the walk follows the travel graph round the field (WalkToMachineByGraph).
                else if (!IsCautious() && !IsInDeathLoop() &&
                    (questFlight != sz::IslandPath || !WalkToMachineByGraph(machine.x, machine.y, machine.z, now)))
                    bot->GetMotionMaster()->MovePoint(0, machine.x, machine.y, machine.z, MOVE_PATHFINDING);
            }
            else if ((islandCandidate || HasRealPlayerMaster()) && freeToTravel)
            {
                // PATH-01 Q1: with CustomRaceStartZones every goblin on its own leaves this way, not only roster members.
                if (islandCandidate && sz::IslandLeaveAllowed(sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()), startZones) &&
                    !HasRealPlayerMaster() && gi::ShouldLeaveIsland(bot->GetZoneId(), bot->GetLevel(),
                        sz::IslandLeaveIdle(startZones, questProgress.IdleSeconds(now))) &&
                    !sz::IslandLeaveBlocked(startZones, bot->GetLevel(), bot->IsCurrentQuest(sz::QuestSolutions, 0)))
                {
                    float const dist = bot->GetDistance(gi::IslandMachineX, gi::IslandMachineY, gi::IslandMachineZ);
                    if (dist <= gi::BoardDistance)
                    {
                        sLog.outBasic("[Travel] state=island_flight bot=%u level=%u from=%u path=%u", bot->GetGUIDLow(),
                            bot->GetLevel(), gi::IslandZone, gi::IslandPath);
                        bot->GetMotionMaster()->Clear();
                        bot->ActivateTaxiPathTo(gi::IslandPath, 0, true);
                    }
                    // Same field: with CustomRaceStartZones the dying bot waits here too; off, 8.29 is unchanged.
                    else if (!startZones || (!IsCautious() && !IsInDeathLoop()))
                    {
                        // F4: on, along the travel graph round the field; off, 8.29's straight walk.
                        if (!startZones || !WalkToMachineByGraph(gi::IslandMachineX, gi::IslandMachineY, gi::IslandMachineZ, now))
                            bot->GetMotionMaster()->MovePoint(0, gi::IslandMachineX, gi::IslandMachineY, gi::IslandMachineZ, MOVE_PATHFINDING);
                    }
                }
                else if (Player* const realMaster = HasRealPlayerMaster() ? GetMaster() : nullptr)
                {
                    // A follower whose real master flew off from a machine takes the same flight.
                    if (realMaster->IsTaxiFlying())
                    {
                        uint32 const path = gi::FollowPath(bot->GetDistance(gi::IslandMachineX, gi::IslandMachineY, gi::IslandMachineZ),
                            bot->GetDistance(gi::PortMachineX, gi::PortMachineY, gi::PortMachineZ));
                        if (path)
                        {
                            sLog.outBasic("[Travel] state=follow_script_taxi bot=%u level=%u master=%u path=%u", bot->GetGUIDLow(),
                                bot->GetLevel(), realMaster->GetGUIDLow(), path);
                            bot->GetMotionMaster()->Clear();
                            bot->ActivateTaxiPathTo(path, 0, true);
                        }
                    }
                }
            }

            // twow-repo#575 (PATH-01 S1, AiPlayerbot.CustomRaceStartZones): the ship Alah'Thalas - Auberdine (176250) has no
            // link in the travel graph yet. A high elf on its own that has to leave (41259 in the log, level 12, or level
            // 10 and 15 minutes without progress) walks to Windrunner Pier and is moved to the Auberdine pier.
            if (freeToTravel && !HasRealPlayerMaster() &&
                sz::ShipCandidate(startZones, bot->getRace(), bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY()) &&
                sz::ShouldTakeShip(bot->GetLevel(), questProgress.IdleSeconds(now), bot->IsCurrentQuest(sz::QuestJourneyToAuberdine, 0)))
            {
                if (bot->GetDistance(sz::AlahDockX, sz::AlahDockY, sz::AlahDockZ) <= sz::DockBoardDistance)
                {
                    sLog.outBasic("[Travel] state=ship_scripted bot=%u level=%u idle_s=%u quest=%u", bot->GetGUIDLow(), bot->GetLevel(),
                        questProgress.IdleSeconds(now), bot->IsCurrentQuest(sz::QuestJourneyToAuberdine, 0) ? sz::QuestJourneyToAuberdine : 0u);
                    bot->GetMotionMaster()->Clear();
                    bot->TeleportTo(sz::AuberdineMap, sz::AuberdineDockX, sz::AuberdineDockY, sz::AuberdineDockZ, bot->GetOrientation());
                }
                else
                    bot->GetMotionMaster()->MovePoint(0, sz::AlahDockX, sz::AlahDockY, sz::AlahDockZ, MOVE_PATHFINDING);
            }

            bool rescueInCombat = false;
            if (sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster() && bot->IsAlive())
            {
                ai::stuck_combat::Step const step = stuckCombat.Observe(bot->IsInCombat(), questProgress.IdleSeconds(now), now);
                // Hotfix 8.14 (v27 Eloreni, victim_evade=1): an evading attacker or victim never
                // ends the fight - release it at every stuck step.
                uint32 released = 0;
                if (step != ai::stuck_combat::Step::None)
                {
                    Unit* const evadingVictim = bot->GetVictim();
                    if (evadingVictim && evadingVictim->ToCreature() && evadingVictim->ToCreature()->IsInEvadeMode())
                    {
                        bot->AttackStop();
                        ++released;
                    }
                    std::vector<Unit*> const attackers(bot->GetAttackers().begin(), bot->GetAttackers().end());
                    for (Unit* attacker : attackers)
                    {
                        Creature* const creature = attacker ? attacker->ToCreature() : nullptr;
                        if (creature && creature->IsInEvadeMode() && creature->GetVictim() == bot)
                        {
                            creature->AttackStop();
                            ++released;
                        }
                    }
                    if (released)
                        bot->getHostileRefManager().deleteReferences();
                }
                if (step == ai::stuck_combat::Step::Stop || (step == ai::stuck_combat::Step::Rescue && !stuckCombat.rescueLogged))
                {
                    Unit* const victim = bot->GetVictim();
                    Creature* const victimCreature = victim ? victim->ToCreature() : nullptr;
                    sLog.outBasic("[StuckCombat] state=%s bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f minutes=%u victim_entry=%u victim_evade=%u attackers=%u released=%u",
                        step == ai::stuck_combat::Step::Stop ? "stop" : "rescue", bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(),
                        bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(), stuckCombat.Minutes(now),
                        victimCreature ? victimCreature->GetEntry() : 0, victimCreature && victimCreature->IsInEvadeMode() ? 1u : 0u,
                        uint32(bot->GetAttackers().size()), released);
                    if (step == ai::stuck_combat::Step::Rescue)
                        stuckCombat.rescueLogged = true;
                }
                if (step == ai::stuck_combat::Step::Stop)
                {
                    bot->CombatStop(true);
                    bot->getHostileRefManager().deleteReferences();
                    stuckCombat.RememberStop(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY());
                }
                // Hotfix 8.14: still on the same spot at the rescue step - go home like a hearthstone
                // (which cannot be cast in combat). The quest rescue teleports the same way.
                if (step == ai::stuck_combat::Step::Rescue && bot->FindMap() && bot->FindMap()->IsContinent() &&
                    !bot->IsTaxiFlying() && !bot->GetTransport() && !bot->IsBeingTeleported() &&
                    stuckCombat.HomeDue(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), now))
                {
                    sLog.outBasic("[StuckCombat] state=home bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f minutes=%u attackers=%u home_map=%u home_x=%.0f home_y=%.0f",
                        bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(),
                        stuckCombat.Minutes(now), uint32(bot->GetAttackers().size()), bot->GetHomebindMapId(), bot->GetHomebindX(),
                        bot->GetHomebindY());
                    bot->CombatStop(true);
                    bot->getHostileRefManager().deleteReferences();
                    bot->GetMotionMaster()->Clear();
                    bool const homed = bot->TeleportToHomebind(0, true);
                    if (homed)
                        SetLastRelocSource(ai::replan::RelocSource::HomeTeleport);   // R9-2 (twow-repo#575, D12): the home step's label
                }
                rescueInCombat = step == ai::stuck_combat::Step::Rescue;
            }

            // twow-repo#601 S1 (ResetOnProgressEvents, OB-10 answer 2): a level-up and a login (the first check of this
            // PlayerbotAI - a new login is a new PlayerbotAI) reset the grind-fallback counter, the backoff and the stage;
            // a quest-state change (plan 4.1: a quest taken, finished, handed in or dropped) resets the stage. Off: nothing
            // is tracked here (no member write, no quest log walk).
            bool levelUp = false;
            if (sPlayerbotAIConfig.questFirstProgressionResetOnProgressEvents)
            {
                uint32 const progressLevel = bot->GetLevel();
                levelUp = ai::quest_failure_class::LevelUp(questProgressLevel, progressLevel);
                bool const firstProgressCheck = !questProgressLevel;
                questProgressLevel = progressLevel;
                uint32 questState = ai::quest_failure_class::QuestStateSeed;
                for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
                    if (uint32 const questId = bot->GetQuestSlotQuestId(slot))
                        questState = ai::quest_failure_class::MixQuestState(questState, questId,
                            bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE);
                bool const questStateChanged = ai::quest_failure_class::QuestStateChanged(questProgressState, questState);
                questProgressState = questState;
                if (levelUp || firstProgressCheck || questStateChanged)
                    ApplyQuestRouteReset((levelUp ? ai::quest_failure_class::ResetLevelUp : 0u) |
                        (firstProgressCheck ? ai::quest_failure_class::ResetLogin : 0u) |
                        (questStateChanged ? ai::quest_failure_class::ResetQuestState : 0u));
            }

            // Any progress (level, XP, a gathering skill under a purpose) restarts the idle clock (questProgress.lastChange)
            // as before. With ResetOnProgressEvents only a level-up still resets the quest search stage - XP alone does not.
            if (questProgress.snapshot != snapshot)
                islandHubRescuePending = false;   // twow-repo#575 (PATH-01 F2): progress after an island hub rescue
            // twow-repo#575 R2 (b) (QuestRescue.StartValleyFix): progress since a rescue lifts its last-target exclusion - level, XP,
            // gathering skill (the snapshot's parts) or the quest log state, each against the baseline the bot thread takes on its first
            // check after the rescue (RescueValleyPolicy.h Memory, bot thread only). Only while a rescue is recorded (key 0: never set).
            if (valleyRescuePending.load())
            {
                ai::rescue_valley::Progress valleyNow;
                valleyNow.level = uint32(snapshotLevelXp >> 40);
                valleyNow.xp = uint32(snapshotLevelXp & 0xFFFFFFFFFFULL);
                valleyNow.gather = snapshot - snapshotLevelXp;
                valleyNow.questState = ai::quest_failure_class::QuestStateSeed;
                for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
                    if (uint32 const questId = bot->GetQuestSlotQuestId(slot))
                        valleyNow.questState = ai::quest_failure_class::MixQuestState(valleyNow.questState, questId,
                            bot->GetQuestStatus(questId) == QUEST_STATUS_COMPLETE);
                if (valleyBaselineDue.exchange(false))
                    valleyMemory.Restart();
                ai::rescue_valley::Moved const moved = valleyMemory.Observe(valleyNow);
                if (moved != ai::rescue_valley::Moved::None)
                {
                    valleyRescuePending = false;
                    sLog.outBasic("[QuestRescue] state=valley_last_cleared bot=%u level=%u moved=%s", bot->GetGUIDLow(),
                        valleyNow.level, ai::rescue_valley::MovedName(moved));
                }
            }
            if (questProgress.Update(snapshot, now))
            {
                if (ai::quest_failure_class::ProgressResetsStage(sPlayerbotAIConfig.questFirstProgressionResetOnProgressEvents &&
                        sPlayerbotAIConfig.S1For(bot->GetGUIDLow()), levelUp))
                    aiObjectContext->GetValue<int>("manual int", "quest search stage")->Set(0);
            }
            else if (sPlayerbotAIConfig.questFirstProgressionEnabled && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) &&
                !bot->GetGroup() && !HasRealPlayerMaster() && bot->IsAlive() && (!bot->IsInCombat() || rescueInCombat) &&
                bot->FindMap() && bot->FindMap()->IsContinent() && !bot->IsTaxiFlying() && !bot->GetTransport() && !bot->IsBeingTeleported() &&
                !BandTripRunning())   // twow-repo#601 S5a: a running band trip is not cut by the idle rescue (switch first)
            {
                uint32 const stage = uint32(std::max(0, aiObjectContext->GetValue<int>("manual int", "quest search stage")->Get()));
                // Hotfix 8.1: a bot that stopped asking for routes never reaches the last
                // search stage - twice the idle limit rescues it regardless of the stage.
                if (sPlayerbotAIConfig.questRescueIdleMinutes &&
                    (ai::quest_search::RescueDue(questProgress.IdleSeconds(now), stage, lastQuestRescue.load(), now,
                        sPlayerbotAIConfig.questRescueIdleMinutes * 60) ||
                     ai::quest_search::HardIdleRescueDue(questProgress.IdleSeconds(now), lastQuestRescue.load(), now,
                        sPlayerbotAIConfig.questRescueIdleMinutes * 60)))
                    questRescueRequested = true;
            }

            // Hotfix 8.1: what a roster bot without progress is doing.
            if (sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster() &&
                ai::quest_search::IdleLogDue(questProgress.IdleSeconds(now), lastIdleLog, now))
            {
                lastIdleLog = now;
                ReportIdle(questProgress.IdleSeconds(now));
            }
        }
    }

    // Hotfix 8.7 (twow-repo#472): a fishing channel that ends without a bobber use, and what
    // the bot did last - only while a fishing purpose runs.
    if (gatherPurpose.Active() && gatherPurpose.skill == SKILL_FISHING)
    {
        Spell* channel = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        bool const fishing = channel && std::string(channel->m_spellInfo->SpellName[0]).find("Fishing") == 0;
        if (fishingTrace.ObserveChannel(fishing) && currentEngine)
            fishingLastBreak = currentEngine->GetLastAction().substr(0, 160);
    }

    // #416: phase for [BotSlowUpdate].
    travelChooseChecked = 0;
    updateActions.Reset();
    PathFinderStats::builds = 0;
    PathFinderStats::buildMs = 0;
    {
        uint32 const now = uint32(time(nullptr));
        if (!firstUpdateTime)
            firstUpdateTime = now;
        bool const alive = bot->IsAlive();
        if (alive && !wasAlive)
            lastReviveTime = now;
        wasAlive = alive;
    }

    AiObjectContext* context = aiObjectContext;
    std::string mapString = WorldPosition(bot).isInstance() ? "I" : std::to_string(bot->GetMapId());
    auto pmo = sPerformanceMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::UpdateAI " + mapString, nullptr, bot->GetMapId(), bot->GetInstanceId());

    SC_PHASE("UpdateAI.entry", bot ? bot->GetName() : "(null)");

    // revalidate the
    // cached master pointer against ObjectAccessor BEFORE any code
    // path can deref it. If the master Player was destroyed since
    // SetMaster() was called (typical when master logs out /
    // disconnects), FindPlayer returns nullptr or a different live
    // pointer. We null `master` defensively. The masterGuid shadow
    // (set in SetMaster, see PlayerbotAI.h) is the safe lookup key —
    // we never deref the cached `master` pointer in this check.
    RevalidateMasterPointer();

    if(aiInternalUpdateDelay > elapsed)
    {
        aiInternalUpdateDelay -= elapsed;
    }
    else
    {
        aiInternalUpdateDelay = 0;
        isWaiting = false;
    }

    // twow-repo#541 (audit A17): a stretched combat-idle wait ends as soon as the auto attack it waited on changed
    // (victim changed or gone, victim out of melee reach, swing and autorepeat stopped).
    if (!combatIdleVictim.IsEmpty())
    {
        Unit* const victim = bot->GetVictim();
        bool const meleeSwing = victim && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING) && bot->CanReachWithMeleeAutoAttack(victim);
        if (ai::combat_idle::ShouldWake(combatIdleVictim.GetRawValue(), victim ? victim->GetObjectGuid().GetRawValue() : 0,
            meleeSwing, bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr))
        {
            combatIdleVictim.Clear();
            if (ai::combat_idle::WakeResets(aiInternalUpdateDelay, ai::combat_idle::StretchedDelay(sPlayerbotAIConfig.reactDelay)))
            {
                ResetAIInternalUpdateDelay();
                ai::combat_idle::woken.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    // twow-repo#602 ROT-01 3c-B (AiPlayerbot.Rotation.OomBackoff): an out-of-mana backoff ends as soon as the mana is back at
    // the "no mana" mark or the health dropped below LowHealth.
    if (oomBackoffPending)
    {
        bool const hasMana = aiObjectContext->GetValue<bool>("has mana", "self target")->Get();
        uint8 const mana = aiObjectContext->GetValue<uint8>("mana", "self target")->Get();
        if (ai::oom_backoff::ShouldWake(true, hasMana, mana, uint32(bot->GetHealthPercent()), sPlayerbotAIConfig.lowHealth))
        {
            oomBackoffPending = false;
            if (ai::oom_backoff::WakeResets(aiInternalUpdateDelay, sPlayerbotAIConfig.rotationOomBackoffDelayMs))
            {
                ResetAIInternalUpdateDelay();
                ai::oom_backoff::woken.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    // A3 step 5 (AiPlayerbot.CombatRule.ProgressGuard): a progress backoff ends as soon as the target changed, it took damage or the
    // bot's health dropped below LowHealth.
    if (progressBackoffPending)
    {
        Unit* const target = aiObjectContext->GetValue<Unit*>("current target")->Get();
        if (ai::combat_rule::ProgressShouldWake(progressClock, target ? target->GetObjectGuid().GetRawValue() : 0,
            target ? target->GetHealth() : 0, uint32(bot->GetHealthPercent()), sPlayerbotAIConfig.lowHealth))
        {
            progressBackoffPending = false;
            if (aiInternalUpdateDelay && aiInternalUpdateDelay <= sPlayerbotAIConfig.combatRuleProgressBackoffMs)
            {
                ResetAIInternalUpdateDelay();
                ai::combat_rule::CountProgressAct(bot, ai::combat_rule::ProgressAct::Woken);
            }
        }
    }

    // cancel logout in combat
    if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
    {
        if (sServerFacade.IsInCombat(bot) || (master && sServerFacade.IsInCombat(master) && sServerFacade.GetDistance2d(bot, master) < 30.0f))
        {
            WorldPacket p;
            bot->GetSession()->HandleLogoutCancelOpcode(p);
            TellPlayer(GetMaster(), BOT_TEXT("logout_cancel"));
        }
    }

    // Leontiesh - fix movement desync
    bool botMoving = false;
    if (!bot->IsStopped() || bot->GetMotionMaster()->GetCurrentMovementGeneratorType() != IDLE_MOTION_TYPE) 
        botMoving = true;
    if (!bot->GetMotionMaster()->empty())
        if (MovementGenerator* movgen = bot->GetMotionMaster()->top())
            botMoving = true;


    if (botMoving && !bot->IsBeingTeleported() && bot->IsInWorld())
    {
        isMoving = true;

        GuidPosition lootObject(bot->GetLootGuid(), bot);

        bool shouldRelease = true;

        if (lootObject)
        {
            if (lootObject.IsGameObject() && lootObject.GetGameObjectInfo()->type == GAMEOBJECT_TYPE_FISHINGNODE)
                shouldRelease = false;
            else if (lootObject.GetWorldObject(bot->GetInstanceId()) && bot->GetDistance(lootObject.GetWorldObject(bot->GetInstanceId())) < INTERACTION_DISTANCE)
                shouldRelease = false;

            
            if (Loot* loot = sLootMgr.GetLoot(bot, bot->GetLootGuid()))
            {
                if (lootObject.IsUnit())
                {
                    Unit* unitTarget = (Unit*)loot->GetLootTarget();
                    // Unit doesn't have m_loot; only Creature does.
                    Loot* utLoot = (unitTarget && unitTarget->GetTypeId() == TYPEID_UNIT) ? ((Creature*)unitTarget)->m_loot : nullptr;
                    // LootAccess wraps Loot* now (no more reinterpret_cast layout-cheat).
                    LootAccess lootAccess(utLoot);
                    if (utLoot && lootAccess.playersLooting().count(bot->GetObjectGuid()) == 0)
                    {
                        // You shouldn't release if you aren't looting already
                        shouldRelease = false;
                    }
                }
                else if (lootObject.IsGameObject())
                {
                    GameObject* gameobjectTarget = (GameObject*)loot->GetLootTarget();
                    // LootAccess wraps Loot* now.
                    LootAccess lootAccess(gameobjectTarget ? gameobjectTarget->m_loot : nullptr);
                    if (!lootAccess.playersLooting().count(bot->GetObjectGuid()))
                    {
                        // You shouldn't release if you aren't looting already
                        shouldRelease = false;
                    }
                }
                else
                {
                    // If it's not a unit or GO, what looting would this be?
                    // safe to assume you probably shouldn't release
                    shouldRelease = false;
                }
                // release loot if moving and far from object.
                if (shouldRelease)
                {
                    loot->Release(bot);
                }
            }
        }
    }
    else if (isMoving)
    {
        if (!bot->IsTaxiFlying())
            StopMoving();

        isMoving = false;
    }

#ifdef MANGOSBOT_TWO
    if (bot->IsPendingDismount())
        bot->ResolvePendingUnmount();
    else
        bot->ResolvePendingMount();
#endif

    // wake up if in combat
    bool isCasting = bot->IsNonMeleeSpellCasted(true);
    if (sServerFacade.IsInCombat(bot))
    {
        if (!inCombat && !isCasting && !isWaiting)
        {
            ResetAIInternalUpdateDelay();
            // REACT_ACTIVITY has its own cache slot (separate from ALL_ACTIVITY above) that
            // can still be holding a stale "inactive" verdict from just before combat started -
            // force a fresh check now instead of waiting up to 5s for it to expire on its own.
            AllowActivity(REACT_ACTIVITY, true);
        }
        else if (!AllowActivity())
        {
            if (AllowActivity(ALL_ACTIVITY, true))
                ResetAIInternalUpdateDelay();
        }

        inCombat = true;
    }
    else
    {
        if (inCombat && !isCasting && !isWaiting)
            ResetAIInternalUpdateDelay();

        inCombat = false;
    }

    // force stop if moving but should not
#ifndef MANGOSBOT_TWO
    if (!bot->IsStopped() && !IsJumping() && !CanMove() && !bot->IsTaxiFlying() && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_FLEEING) && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CONFUSED))
#else
    if (!bot->IsStopped() && !IsJumping() && !CanMove() && !bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FALLING) && !bot->IsTaxiFlying() && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_FLEEING) && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CONFUSED))
#endif
    {
        StopMoving();
    }

    // land after knockback/jump
    uint32 curTime = sWorld.GetCurrentMSTime();
    if (jumpTime && (jumpTime < curTime || (jumpTime + 10000 < curTime)))
    {
        // might be not needed
        if (GetJumpDestination())
        {
            bot->Relocate(jumpDestination.getX(), jumpDestination.getY(), jumpDestination.getZ());
        }

        // normal landing
        if (!fallAfterJump)
        {
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FALLINGFAR);

            WorldPacket stop(MSG_MOVE_STOP);
#ifdef MANGOSBOT_TWO
            stop << bot->GetObjectGuid().WriteAsPacked();
#endif
            stop << bot->m_movementInfo;
            QueuePacket(stop);

            bot->m_movementInfo.SetMovementFlags(MOVEFLAG_NONE);
            bot->m_movementInfo.jump = MovementInfo::JumpInfo();

            WorldPacket land(MSG_MOVE_FALL_LAND);
#ifdef MANGOSBOT_TWO
            land << bot->GetObjectGuid().WriteAsPacked();
#endif
            land << bot->m_movementInfo;
            QueuePacket(land);
            sLog.outDetail("%s: Jump: Landed, landTime: %u", bot->GetName(), curTime);

            // Player::IsFalling() (m_fallStartZ != 0, set by SetFallInformation() above
            // this block and in the knockback handler) is what actually gates CanMove().
            // It's meant to clear via Player::UpdateFallInformationIfNeed() when the
            // MSG_MOVE_FALL_LAND packet just queued above is processed by
            // WorldSession::HandleMovementOpcodes - but that processing is unreliable for
            // an AI-synthesized packet (dropped if the bot's movespline isn't finalized,
            // rejected by anti-cheat, etc.), and when it's dropped m_fallStartZ is never
            // reset, permanently blocking the bot from moving again. Clear it here
            // directly so landing doesn't depend on that fragile round-trip.
            bot->SetFallInformation(0, 0.0f);

            jumpTime = 0;
            fallAfterJump = false;
            ResetJumpDestination();

            bot->InterruptMoving();
        }
        // falling after hitting something
        else
        {
            //bot->SetFallInformation(0, bot->m_movementInfo.pos.z);
#ifdef MANGOSBOT_ZERO
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_JUMPING);
#else
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FALLING);
#endif
            // use motion master (disabled for now, makes bot move to ceiling it just hit)
            static bool useMoveFall = false;
            if (useMoveFall && bot->GetMotionMaster()->MoveFall())
            {
                jumpTime = 0;
                fallAfterJump = false;
                ResetJumpDestination();
                sLog.outDetail("%s: Jump: MoveFall activated", bot->GetName());
            }
            // simulate falling
            else
            {
                float landingHeight = bot->m_movementInfo.pos.z;
                bot->UpdateAllowedPositionZ(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, landingHeight);

                // calculate fall time
                float gravity = 19.2911f;
                float terminalVelocity = 60.148f;
                float time;

                const float terminal_length = float(terminalVelocity* terminalVelocity) / (2.f* gravity);
                const float terminalFallTime = float(terminalVelocity / gravity);

                float path_length = fabs(bot->m_movementInfo.pos.z - landingHeight);
                if (path_length >= terminal_length)
                    time = (path_length - terminal_length) / terminalVelocity + terminalFallTime;
                else
                    time = sqrtf(2.f * path_length / gravity);

                SetJumpTime(curTime + uint32(time * static_cast<uint32>(IN_MILLISECONDS)) + 1000);
                fallAfterJump = false;
                jumpDestination = WorldPosition(bot->GetMapId(), bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, landingHeight);
                sLog.outDetail("%s: Jump: Falling simulated, height: %f, timeToLand %u", bot->GetName(), landingHeight, jumpTime);
            }
        }
    }

    // cheat options
    if (bot->IsAlive() && ((uint32)GetCheat() > 0 || (uint32)sPlayerbotAIConfig.botCheatMask > 0))
    {
        if (HasCheat(BotCheatMask::health))
            bot->SetHealthPercent(100);
        if (HasCheat(BotCheatMask::mana) && bot->GetPowerType() == POWER_MANA)
            bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));
        if (HasCheat(BotCheatMask::power) && bot->GetPowerType() != POWER_MANA)
            bot->SetPower(bot->GetPowerType(), bot->GetMaxPower(bot->GetPowerType()));
        if (HasCheat(BotCheatMask::cooldown))
            bot->RemoveAllCooldowns();
        if (HasCheat(BotCheatMask::repair))
        {
            // The "repair" cheat is meant to mean gear never actually breaks, but nothing
            // ever called PlayerbotAI::DurabilityLoss() (the only place that checked this
            // cheat before applying durability loss) - normal combat/death durability loss
            // goes through the core engine directly and bypasses it entirely. Left
            // unrepaired, a broken (0-durability) weapon makes every spell that needs it
            // fail CanCastSpell with SPELL_FAILED_EQUIPPED_ITEM_CLASS forever, regardless of
            // range, since that failure has nothing to do with distance - this is what was
            // permanently soft-locking hunters on their current target. Only pay for the
            // repair scan when something is actually below full durability.
            bool needsRepair = false;
            for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            {
                Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
                if (item && item->GetUInt32Value(ITEM_FIELD_MAXDURABILITY) &&
                    item->GetUInt32Value(ITEM_FIELD_DURABILITY) < item->GetUInt32Value(ITEM_FIELD_MAXDURABILITY))
                {
                    needsRepair = true;
                    break;
                }
            }
            if (needsRepair)
                bot->DurabilityRepairAll(false, 0.0f);
        }
        if (HasCheat(BotCheatMask::movespeed))
        {
            bot->UpdateSpeed(MOVE_WALK, true, 10);
            bot->UpdateSpeed(MOVE_RUN, true, 10);
            bot->UpdateSpeed(MOVE_SWIM, true, 10);
        }
        if (HasCheat(BotCheatMask::breath))
        {
            bot->SetWaterBreathingIntervalMultiplier(0);
        }
        if (HasCheat(BotCheatMask::item) && (bot->getClass() == CLASS_HUNTER || bot->getClass() == CLASS_ROGUE || bot->getClass() == CLASS_WARRIOR))
        {
            uint32 itemId = bot->GetUInt32Value(PLAYER_AMMO_ID);
            if (itemId && bot->GetItemCount(itemId))
            {                
                std::list<Item*> items = AI_VALUE2(std::list<Item*>, "inventory items", this->chatHelper.formatQItem(itemId));

                for (auto item : items)
                {
                    if (bot->getClass() == CLASS_HUNTER && item->GetProto()->SubClass == ITEM_SUBCLASS_WEAPON_THROWN) //Do not replenish thrown weapons for hunters.
                        break;

                    uint32 const ammoBefore = item->GetCount();   // twow-repo#333 M2 shadow counter
                    item->SetCount(item->GetProto()->GetMaxStackSize());
                    NoteCheatItem(ai::cheat_item::Site::AmmoRefill, ai::cheat_item::RefillAmount(ammoBefore, item->GetCount()));
                    break;
                }
            }
            else
            {
#ifndef MANGOSBOT_ZERO
                if (!bot->HasAura(46699)) // Thori'dal
                {
                    PlayerbotFactory(bot, bot->GetLevel(), 0).InitAmmo();
                }
#else
                PlayerbotFactory(bot, bot->GetLevel(), 0).InitAmmo();
#endif
                // twow-repo#333 M2 shadow counter: the ammo in the bags after InitAmmo from an empty slot (an upper bound:
                // ammo the bags already held counts too). Nothing while the slot stays empty, so at most once per refill.
                if (sPlayerbotAIConfig.cheatItemTrace)
                {
                    if (uint32 const ammoAfter = bot->GetUInt32Value(PLAYER_AMMO_ID))
                        NoteCheatItem(ai::cheat_item::Site::AmmoInit, bot->GetItemCount(ammoAfter));
                }
            }
        }
    }

    // twow-repo#333 M2 shadow counter: one [CheatItem] line per bot and window (AiPlayerbot.CheatItem.Trace).
    FlushCheatItem();

    // Alt level sync - level up non-random bots to match master level
    if (sPlayerbotAIConfig.syncAltLevelToMaster && bot->IsAlive() && master && !sRandomPlayerbotMgr.IsRandomBot(bot)
        && bot->GetGroup() && master->GetGroup() && IsSafe(master) && bot->GetGroup()->GetLeaderGuid() == master->GetObjectGuid())
    {
        uint32 botLevel = bot->GetLevel();
        uint32 masterLevel = master->GetLevel();
        uint32 maxLevel = sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL);

        if (botLevel < masterLevel && botLevel < maxLevel)
        {
            bot->GiveLevel(botLevel + 1);
         
            if (sPlayerbotAIConfig.hasLog("bot_events.csv"))
            {
                sPlayerbotAIConfig.logEvent(this, "AltLevelSync", ObjectGuid(),
                    "Leveled from " + std::to_string(botLevel) + " to " + std::to_string(bot->GetLevel()) +
                    " (master: " + std::to_string(masterLevel) + ")");
            }
        }
    }

    // twow-repo#790 (rework diagnosis, AiPlayerbot.Path.TransportDeckDiag, default 0, log only): the fell-off test below, logged
    // with both ray answers for every check in the first 5 s after a vessel far ack. The window is open only with the key on.
    if (transportDeckDiagAckMs)
        TraceTransportDeckDiag();
    if (master && IsSafe(master) && bot->GetDistance(master) < INTERACTION_DISTANCE * 2.5 && master->GetTransport() != bot->GetTransport() && bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE)
    {
        bot->StopMoving();
        if (master->GetTransport() && WorldPosition(bot).isOnTransport(master->GetTransport()))
            master->GetTransport()->AddPassenger(bot);
        else if (bot->GetTransport())
        {
            if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1): fail reason=fell_off (master not on the vessel)
                MovementAction::TraceTransportEdgeFellOff(this);
            WorldPosition botPos(bot);
            bot->GetTransport()->RemovePassenger(bot);
            bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
            MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
        }
    }
    // twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix): a bot with a ride record (boarded by the fix) stands on the
    // vessel's deck model; the fell-off check accepts that hit for it only. Off (or no ride record): the static test as before.
    else if (!HasRealPlayerMaster() && !bot->IsBeingTeleported() && bot->GetTransport() && bot->GetMapId() == bot->GetTransport()->GetMapId() && !WorldPosition(bot).isOnTransport(bot->GetTransport(), sPlayerbotAIConfig.pathTransportBoardFix && MovementAction::HasFixedRide(this)) && !isMovingToTransport)
    {
        if (HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            TellPlayer(GetMaster(), "Jumping off " + std::string(bot->GetTransport()->GetName()));
        }

        if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1): fail reason=fell_off for a boarded episode
            MovementAction::TraceTransportEdgeFellOff(this);
        if (sPlayerbotAIConfig.pathTransportTeleportTrace)   // twow-repo#790 (S3b-2 step 3): why the fell-off test failed, log only
            TraceTransportTeleportFellOff();

        WorldPosition botPos(bot);
        bot->GetTransport()->RemovePassenger(bot);
        bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
        MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
        bot->StopMoving();
    }

    // Update facing
    SC_PHASE("UpdateAI.UpdateFaceTarget", bot ? bot->GetName() : "(null)");
    UpdateFaceTarget(elapsed, minimal);

    bool doMinimalReaction = minimal || !AllowActivity(REACT_ACTIVITY);

#ifdef PLAYERBOT_ELUNA
    // used by eluna
    if (Eluna* e = bot->GetEluna())
        e->OnUpdateAI(this, bot->GetName());
#endif

    // twow-repo#602 (AiPlayerbot.CastWait.Preparing, OB-10 guard 3): a cast wait ends as soon as its spell is no longer
    // PREPARING (cast, interrupted, cancelled); the delay goes back to what was pending before the wait.
    if (sPlayerbotAIConfig.castWaitPreparing && ai::cast_wait::Active(castWait))
    {
        Spell* const castSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (ai::cast_wait::ShouldRelease(castWait, uint64(uintptr_t(castSpell)), castSpell ? castSpell->GetCastTime() : 0,
            castSpell && castSpell->getState() == SPELL_STATE_PREPARING))
        {
            aiInternalUpdateDelay = ai::cast_wait::ReleasedDelay(castWait, WorldTimer::getMSTime(), aiInternalUpdateDelay);
            ai::cast_wait::Clear(castWait);
            ai::cast_wait::released.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // twow-repo#333 finding 4 (TeleportCastPolicy.h, OB-10 review 28.10.): a travel / unstuck / zone-escape hold for a hearthstone
    // or teleport ends as soon as that spell is no longer PREPARING - cast, interrupted, cancelled by fear or stun, failed - so a
    // bot in combat fights again at once; once the hold is over the watch only stops.
    if (ai::teleport_cast::Watching(teleportHold))
    {
        Spell* const holdSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        ai::teleport_cast::WatchStep const holdStep = ai::teleport_cast::Check(teleportHold, uint64(uintptr_t(holdSpell)),
            holdSpell ? holdSpell->m_spellInfo->Id : 0u, holdSpell && holdSpell->getState() == SPELL_STATE_PREPARING,
            WorldTimer::getMSTime());
        if (holdStep == ai::teleport_cast::WatchStep::Release)
            ResetAIInternalUpdateDelay();
        if (holdStep != ai::teleport_cast::WatchStep::Keep)
            ai::teleport_cast::Clear(teleportHold);
    }

    // Only update the internal ai when no reaction is running and the internal ai can be updated
    SC_PHASE("UpdateAI.UpdateAIReaction", bot ? bot->GetName() : "(null)");
    if(!UpdateAIReaction(elapsed, doMinimalReaction, bot->IsTaxiFlying()) && CanUpdateAIInternal())
    {
        // twow-repo#541 (audit A17): this pass ends any stretched combat-idle wait.
        combatIdleVictim.Clear();

        // Update the delay with the spell cast time
        Spell* currentSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (currentSpell && (currentSpell->getState() == SPELL_STATE_CASTING) && (currentSpell->GetCastedTime() > 0U))
        {
            SetAIInternalUpdateDelay(currentSpell->GetCastedTime() + sPlayerbotAIConfig.reactDelay + sWorld.GetAverageDiff());

            // Cancel the update if the new delay increased
            if (!CanUpdateAIInternal())
            {
                return;
            }
        }
        // twow-repo#602 (AiPlayerbot.CastWait.Preparing, default 1, 0 = rollback): a spell with a cast time is PREPARING until it is
        // cast, so the branch above never held the AI for it and the engine re-ran every ReactDelay against its own
        // cast (SPELL_IN_PROGRESS). Hold it until the real end (m_timer, pushback included), capped per spell. Bots of a
        // real player keep answering their master's commands at once (as with AiPlayerbot.Perf.CombatIdleYield).
        else if (sPlayerbotAIConfig.castWaitPreparing && currentSpell && currentSpell->getState() == SPELL_STATE_PREPARING &&
            currentSpell->GetCastedTime() > 0U && ai::cohort::Applies(sPlayerbotAIConfig.castWaitPreparing, bot->GetGUIDLow()) &&
            !HasRealPlayerMaster())
        {
            ai::cast_wait::Grant const grant = ai::cast_wait::Extend(castWait, uint64(uintptr_t(currentSpell)), WorldTimer::getMSTime(),
                currentSpell->GetCastedTime(), currentSpell->GetCastTime(), sPlayerbotAIConfig.reactDelay, sWorld.GetAverageDiff(),
                aiInternalUpdateDelay);
            if (grant.firstSighting)
                ai::cast_wait::waits.fetch_add(1, std::memory_order_relaxed);
            if (grant.cappedNow)
                ai::cast_wait::capped.fetch_add(1, std::memory_order_relaxed);
            if (grant.delay)
            {
                aiInternalUpdateDelay = grant.delay;
                ai::cast_wait::waitMs.fetch_add(grant.delay, std::memory_order_relaxed);
                ai::cast_wait::savedTicks.fetch_add(ai::cast_wait::SavedTicks(grant.delay, sPlayerbotAIConfig.reactDelay), std::memory_order_relaxed);
                ai::botdiag::BotActionLog::Write(this, "CAST_WAIT", "spell=%u ms=%u first=%u capped=%u", currentSpell->m_spellInfo->Id, grant.delay,
                    grant.firstSighting ? 1u : 0u, castWait.capped ? 1u : 0u);
                if (!CanUpdateAIInternal())
                    return;
            }
        }

        // twow-repo#751 (AiPlayerbot.DungeonRun.Enable, default 0): a member of a DUNGEON group the run driver tracks writes its
        // own report (alive, map, instance, teleport, level, BG) on its own map thread; the driver never reads the Player.
        if (sPlayerbotAIConfig.dungeonRunEnable)
            PostDungeonRunReport(bot);

        // A3-GERUEST-L60 7.2.11 (AiPlayerbot.BotGroups.Manager.StatusSeconds, default 0; measurement only): once per engine pass
        // the bot checks whether its status snapshot for the group manager's inbox is due; only while the manager applies to
        // this bot (T30-1: or the manager still holds it). Before the progress reading and the quest book block, which stay
        // adjacent (their contracts pin it).
        if (sPlayerbotAIConfig.botGroupsManagerStatusSeconds &&
            (ai::group_mgr::Applies(sPlayerbotAIConfig.botGroupsManager, bot->GetGUIDLow()) || ai::group_mgr::IsManaged(bot->GetGUIDLow())))
            PostManagerStatus();

        // A3 step 5 (ADR-0041, AiPlayerbot.CombatRule.ProgressGuard, default 0): one reading of the combat progress clock per engine
        // pass (A3 R8), for both cohorts while the switch is on; the pass tail acts on it. Off: nothing is read.
        progressBackoffPending = false;
        if (sPlayerbotAIConfig.combatRuleProgressGuard && !HasRealPlayerMaster())
            ObserveCombatProgress();
        else
        {
            progressVerdict = ai::combat_rule::ProgressVerdict::Off;
            progressClock = ai::combat_rule::ProgressClock();
        }

        // A3 step 2 (ADR-0041, AiPlayerbot.QuestBook, default 0): the quest book watches the log once per engine pass (a snapshot
        // at most every 5 s). Active for a roster bot on its own in the switch's cohort; with QuestBook.Shadow the other roster
        // bots keep a shadow book (KPI lines only, no caller asks it). Otherwise the instance is released and dropped.
        {
            bool const active = sPlayerbotAIConfig.questBook && ai::questbook::Applies(sPlayerbotAIConfig.questBook, bot->GetGUIDLow());
            if ((active || sPlayerbotAIConfig.questBookShadow) && InQuestBookScope())
                EnsureQuestBook(!active)->Observe(WorldTimer::getMSTime());
            else if (questBook_)
            {
                questBook_->Release();
                questBook_.reset();
            }
        }

        // A3 step 3 (ADR-0041, AiPlayerbot.Supervisor, default 0): the supervisor ticks once per engine pass (after the
        // countdown, the reaction gate and the cast-delay returns, so it counts decision passes, not world ticks). Tick counts and,
        // with AiPlayerbot.Supervisor.Arbiter = 1 (behaviour pair 1, default 0; only under the parent switch), runs the arbiter
        // shadow, which only watches the travel target; with 2 (A3 step 3 T02-a, default 0) the shadow plus enforcement on the
        // travel target (SupervisorEnforce.h). When the switch stops applying (reload to 0, other cohort) the instance is
        // released and dropped. The console "rndbot arbiter on|off|enforce" (OB-00 09.11.2026) overrides the arbiter key at run
        // time (ArbiterValue: 0 off, 1 shadow, 2 enforce; SupervisorShadow.h); the key stays the start value.
        if (sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, bot->GetGUIDLow()))
            EnsureSupervisor()->Tick(WorldTimer::getMSTime(), ai::supervisor::ArbiterValue(sPlayerbotAIConfig.supervisorArbiter));
        else if (supervisor_)
        {
            supervisor_->Release();
            supervisor_.reset();
        }

        SC_PHASE("UpdateAI.UpdateAIInternal", bot ? bot->GetName() : "(null)");
        oomBackoffPending = false;   // twow-repo#602 ROT-01 3c-B: a pass runs, so no backoff wait is pending any more
        // twow-repo#541 (audit A17): set by DoNextAction when the combat engine executed nothing.
        combatIdleTick = false;
        UpdateAIInternal(elapsed, minimal);

        bool min = minimal;
        // test fix lags because of BG
        if (!inCombat)
            min = true;

        if (bot && HasRealPlayerMaster())
            min = false;

        SC_PHASE("UpdateAI.YieldAIInternalThread", bot ? bot->GetName() : "(null)");
        bool const yieldSetDelay = aiInternalUpdateDelay < sPlayerbotAIConfig.reactDelay;
        YieldAIInternalThread(min);

        // twow-repo#541 (audit A17, AiPlayerbot.Perf.CombatIdleYield, default 0, behaviour-changing): a combat pass
        // without an action while the bot auto-attacks waits 3x ReactDelay instead of ReactDelay.
        if (ai::combat_idle::MayStretch(sPlayerbotAIConfig.perfCombatIdleYield, combatIdleTick, yieldSetDelay, min) && !HasRealPlayerMaster())
            StretchCombatIdle();

        // twow-repo#602 ROT-01 3c-B (AiPlayerbot.Rotation.OomBackoff, default 0, behaviour-changing): a combat pass without
        // an action while the bot is out of mana waits DelayMs instead of ReactDelay.
        if (sPlayerbotAIConfig.rotationOomBackoff && !HasRealPlayerMaster())
            BackoffOutOfMana(yieldSetDelay, min);

        // A3 step 5 (AiPlayerbot.CombatRule.ProgressGuard, default 0): counts the combat pass and, for the switch's cohort, acts on
        // this pass's progress reading (backoff wait, break).
        if (sPlayerbotAIConfig.combatRuleProgressGuard && !HasRealPlayerMaster())
            ActOnCombatProgress();
    }
    SC_PHASE("UpdateAI.exit", bot ? bot->GetName() : "(null)");
}

bool PlayerbotAI::UpdateAIReaction(uint32 elapsed, bool minimal, bool isStunned)
{
    bool reactionFound;
    std::string mapString = WorldPosition(bot).isInstance() ? "I" : std::to_string(bot->GetMapId());
    auto pmo = sPerformanceMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::UpdateAIReaction " + mapString, nullptr, bot->GetMapId(), bot->GetInstanceId());
    const bool reactionInProgress = reactionEngine->Update(elapsed, minimal, isStunned, reactionFound);
    pmo.reset();

    if(reactionFound)
    {
        // If new reaction found force stop current actions (if required)
        const Reaction* reaction = reactionEngine->GetReaction();
        if(reaction)
        {
            if(reaction->ShouldInterruptCast())
            {
                InterruptSpell();
            }

            if (reaction->ShouldInterruptMovement())
            {
                StopMoving();
            }
        }
    }

    return reactionInProgress;
}

void PlayerbotAI::UpdateFaceTarget(uint32 elapsed, bool minimal)
{
    faceTargetUpdateDelay = faceTargetUpdateDelay > elapsed ? faceTargetUpdateDelay - elapsed : 0U;
    if (faceTargetUpdateDelay <= 0U)
    {
        // Only update the target facing when in combat
        if (IsStateActive(BotState::BOT_STATE_COMBAT))
        {
            // Don't update facing if bot is moving
            if (!sServerFacade.isMoving(bot) && !bot->isMovingOrTurning())
            {
                AiObjectContext* context = GetAiObjectContext();
                Unit* target = AI_VALUE(Unit*, "current target");
                if(target)
                {
                    // Do not update the facing while pulling
                    Unit* pullTarget = AI_VALUE(Unit*, "pull target");
                    if (pullTarget == nullptr)
                    {
                        if (!AI_VALUE2(bool, "facing", "current target"))
                        {
                            if (!sServerFacade.UnitIsDead(bot) &&
                                !sServerFacade.IsFrozen(bot) &&
                                !sServerFacade.IsCharmed(bot) &&
                                !bot->IsPolymorphed() &&
                                !bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) &&
                                !bot->IsBeingTeleported() &&
                                !bot->HasAuraType(SPELL_AURA_MOD_CONFUSE) &&
                                !bot->HasAuraType(SPELL_AURA_MOD_STUN) &&
                                !bot->IsTaxiFlying() &&
                                !bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
                            {
                                sServerFacade.SetFacingTo(bot, target);
                                bot->SetInFront(target);
                                WorldPacket data(MSG_MOVE_SET_FACING);
                                data << bot->GetPackGUID();
                                data << bot->m_movementInfo;
                                bot->GetMover()->SendMessageToSetExcept(data, bot);
                            }
                        }
                    }
                }
            }
        }

        faceTargetUpdateDelay = minimal ? sPlayerbotAIConfig.reactDelay * 10 : sPlayerbotAIConfig.reactDelay * 5;
    }
}

void PlayerbotAI::SetActionDuration(const Action* action)
{
    if (action)
    {
        if(action->IsReaction())
        {
            reactionEngine->SetReactionDuration(action);
        }
        else
        {
            SetAIInternalUpdateDelay(action->GetDuration());
        }
    }
}

void PlayerbotAI::SetActionDuration(uint32 duration)
{
    SetAIInternalUpdateDelay(duration);
}

const Action* PlayerbotAI::GetLastExecutedAction(BotState state) const
{
    const Engine* engine = engines[(uint8)state];
    if(engine)
    {
        return engine->GetLastExecutedAction();
    }

    return nullptr;
}

bool PlayerbotAI::IsImmuneToSpell(uint32 spellId) const
{
    for (std::list<uint32>::iterator i = sPlayerbotAIConfig.immuneSpellIds.begin(); i != sPlayerbotAIConfig.immuneSpellIds.end(); ++i)
    {
        if (spellId == (*i))
        {
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::IsInPve()
{
    return !IsInPvp() && !IsInRaid();
}

bool PlayerbotAI::IsInPvp()
{
    if (IsSafe(bot))
    {
        const bool inDuel = bot->m_duel && bot->m_duel->opponent;
        if (!inDuel)
        {
            const bool inBattleground = bot->InBattleGround();
            bool inArena = false;
#ifndef MANGOSBOT_ZERO
            inArena = bot->InArena();
#endif
            if (!inBattleground && !inArena)
            {
                AiObjectContext* context = aiObjectContext;
                const bool isPlayerNear = AI_VALUE(bool, "has enemy player targets");
                if (!isPlayerNear)
                {
                    return false;
                }
            }
        }

        return true;
    }

    return false;
}

bool PlayerbotAI::IsInRaid()
{
    bool inRaidFight = false;
    if (IsSafe(bot))
    {
        const Map* map = bot->FindMap();
        if (map && (map->IsDungeon() || map->IsRaid()))
        {
            inRaidFight = true;
        }
        else if (!IsInPvp() && GetState() == BotState::BOT_STATE_COMBAT)
        {
            AiObjectContext* context = GetAiObjectContext();
            const std::list<ObjectGuid>& attackers = AI_VALUE(std::list<ObjectGuid>, "attackers");
            for (const ObjectGuid& attackerGuid : attackers)
            {
                Creature* creature = GetCreature(attackerGuid);
                if (creature)
                {
                    const CreatureInfo* creatureInfo = creature->GetCreatureInfo();
                    if (creatureInfo)
                    {
                        if (creatureInfo->Rank == CREATURE_ELITE_WORLDBOSS)
                        {
                            inRaidFight = true;
                            break;
                        }
                    }
                }
            }
        }
    }

    return inRaidFight;
}

PlayerTalentSpec PlayerbotAI::GetTalentSpec()
{
    return aiObjectContext->GetValue<PlayerTalentSpec>("talent spec")->Get();
}

void PlayerbotAI::UpdateTalentSpec(PlayerTalentSpec spec)
{
    if(spec == PlayerTalentSpec::TALENT_SPEC_INVALID)
    {
        int talentsTab = 0;
        if(bot->GetLevel() < 10)
        {
            switch (bot->getClass())
            {
                case CLASS_MAGE:
                {
                    talentsTab = 1;
                    break;
                }

                case CLASS_PALADIN:
                {
                    talentsTab = 0;
                    break;
                }

                case CLASS_PRIEST:
                {
                    talentsTab = 1;
                    break;
                }
            }
        }
        else
        {
            talentsTab = AiFactory::GetPlayerSpecTab(bot);
        }

        spec = PlayerTalentSpec(((bot->getClass() * 3) - 2) + talentsTab);
    }

    aiObjectContext->GetValue<PlayerTalentSpec>("talent spec")->Set(spec);
}

bool PlayerbotAI::CanEnterArea(const AreaTrigger* area)
{
    if (sRandomPlayerbotMgr.IsRandomBot(GetBot()))
    {
        DungeonPersistentState* state = bot->GetBoundInstanceSaveForSelfOrGroup(area->target_mapId);
        Map* map = sMapMgr.FindMap(area->target_mapId, state ? state->GetInstanceId() : 0);
        const MapEntry* mapEntry = sMapStore.LookupEntry(area->target_mapId);

        // check if this account try to abuse reseting instance
#ifdef MANGOSBOT_ZERO
        if (mapEntry->IsNonRaidDungeon())
#elif MANGOSBOT_ONE
        if (mapEntry->IsNonRaidDungeon() && ((map && map->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL) || (bot->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL)))
#else
        if (mapEntry->IsNonRaidDungeon() && ((map && map->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL) || (bot->GetDifficulty(false) == DUNGEON_DIFFICULTY_NORMAL)))
#endif
        {
            if (!bot->CanEnterNewInstance(state ? state->GetInstanceId() : 0))
            {
                return false;
            }
        }

        // Map's state check
        if (map && map->IsDungeon())
        {
            // cannot enter if the instance is full (player cap), GMs don't count, must not check when teleporting around the same map
            if (bot->GetMapId() != area->target_mapId)
            {
                if (((DungeonMap*)map)->GetPlayersCountExceptGMs() >= ((DungeonMap*)map)->GetMaxPlayers())
                {
                    return false;
                }

                // In Combat check
                if (map && map->GetInstanceData() && map->GetInstanceData()->IsEncounterInProgress())
                {
                    return false;
                }

                // Bind Checks
#ifdef MANGOSBOT_ZERO
                InstancePlayerBind* pBind = bot->GetBoundInstance(area->target_mapId);
#elif MANGOSBOT_ONE
                InstancePlayerBind* pBind = bot->GetBoundInstance(area->target_mapId, bot->GetDifficulty());
#else
                InstancePlayerBind* pBind = bot->GetBoundInstance(area->target_mapId, bot->GetDifficulty(mapEntry->IsRaid()));
#endif
                if (pBind && pBind->perm && pBind->state != state)
                {
                    return false;
                }

                if (pBind && pBind->perm && pBind->state != map->GetPersistentState())
                {
                    return false;
                }
            }
        }

        return true;
    }

    return false;
}

void PlayerbotAI::Unmount()
{
    if ((bot->IsMounted() || bot->GetMountID()) && !bot->IsTaxiFlying())
    {
        bot->RemoveSpellsCausingAura(SPELL_AURA_MOUNTED);
        bot->Unmount();

        bot->UpdateSpeed(MOVE_RUN, true);
        bot->UpdateSpeed(MOVE_RUN, false);

        if (bot->IsFlying())
        {
            bot->GetMotionMaster()->MoveFall();
        }
    }
}

bool PlayerbotAI::IsStateActive(BotState state) const
{
    return currentEngine == engines[(uint8)state];
}

time_t PlayerbotAI::GetCombatStartTime() const
{
    return aiObjectContext->GetValue<time_t>("combat start time")->Get();
}

void PlayerbotAI::OnCombatStarted()
{
    if(!IsStateActive(BotState::BOT_STATE_COMBAT))
    {
        // twow-repo#602 ROT-01 X1 (AiPlayerbot.Rotation.RestGate): an open rest episode ends on the combat start (switch first).
        if (sPlayerbotAIConfig.rotationRestGate)
            RestGateValue::OnCombatStarted(this);

        // Reset the combat start timestamp
        aiObjectContext->GetValue<time_t>("combat start time")->Set(time(0));

        // Update stay position on location when combat starts
        if (HasStrategy("stay", BotState::BOT_STATE_COMBAT) && !HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT))
        {
            aiObjectContext->GetValue<PositionEntry>("pos", "stay")->Set(PositionEntry(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId()));
        }

        // Stop follow movement on combat start
        if (!(HasStrategy("follow", BotState::BOT_STATE_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_COMBAT)) &&
            (HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
        {
            StopMoving();
        }

        // twow-repo#541 (audit A23): with the single list "has attackers" reads the full "attackers"; reset that
        // one, so the first check after the bot's own attack/pull sees the new target.
        if (sPlayerbotAIConfig.perfAttackersSingleList)
            aiObjectContext->GetValue<std::list<ObjectGuid>>("attackers")->Reset();
        else
            aiObjectContext->GetValue<std::list<ObjectGuid>>("attackers", 1)->Reset();
        aiObjectContext->GetValue<bool>("has attackers")->Reset();

        ChangeEngine(BotState::BOT_STATE_COMBAT);
        if (bot->IsSitState())
        {
            ResetAIInternalUpdateDelay();
        }
    }
}

void PlayerbotAI::OnCombatEnded()
{
    if (!IsStateActive(BotState::BOT_STATE_NON_COMBAT))
    {
        // Reset the combat start timestamp
        aiObjectContext->GetValue<time_t>("combat start time")->Set(0);

        // Stop following on combat end
        if ((HasStrategy("follow", BotState::BOT_STATE_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_COMBAT)) &&
            !(HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
        {
            StopMoving();
        }

        ChangeEngine(BotState::BOT_STATE_NON_COMBAT);
    }
}

void PlayerbotAI::OnDeath()
{
    if (!IsStateActive(BotState::BOT_STATE_DEAD) && !sServerFacade.IsAlive(bot))
    {
        // A bot that already has a corpse AND the ghost flag did not just die — it died
        // earlier and is corpse-running. The engine transiently leaves DEAD state during
        // the corpse run (e.g. on the graveyard teleport), so DeathTrigger
        // (!inDeadState && !isAlive) re-fires and OnDeath would otherwise log/count the
        // same death a second time — the "killer=none phantom death at the graveyard"
        // that inflated every death metric ~2x. A genuine fresh death always has no corpse
        // and no ghost flag yet (both spawn/set only after death, during release-spirit).
        // Restore the DEAD engine state so the corpse run continues, then bail without
        // re-logging or re-incrementing the death count.
        if (bot->GetCorpse() && bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
        {
            ChangeEngine(BotState::BOT_STATE_DEAD);
            return;
        }

        StopMoving();

        Player* master = GetMaster();
        AiObjectContext* context = aiObjectContext;
        // Start of the bounded wait for an active real-player master (#276).
        SET_AI_VALUE(time_t, "death time", time(nullptr));
        // #307: a fishing spot the bot died at is not kept for the next attempt.
        RESET_AI_VALUE2(WorldPosition, "custom position", "fish spot");
        if (!HasActivePlayerMaster() && !bot->InBattleGround())
        {
            SET_AI_VALUE(uint32, "death count", AI_VALUE(uint32, "death count") + 1);

            // Hotfix 8.36 (twow-repo#544): a death soon after a far-move arrival (owner: no ambush on arrival).
            {
                LastMovement& farMove = AI_VALUE(LastMovement&, "last movement");
                if (farMove.farMoveArrivedAt && time(nullptr) - farMove.farMoveArrivedAt <= time_t(far_move::ArriveDeathSeconds))
                {
                    far_move::SharedCounters().arriveDeaths.fetch_add(1, std::memory_order_relaxed);
                    // twow-repo#601 (OB-00 28.10.2026): with ActivityTrace one line per such death, so a cand run judges its deaths
                    // veto with and without the far-move arrival deaths per cohort (arrived_s: seconds since the arrival). Log only.
                    if (sPlayerbotAIConfig.activityTrace)
                        sLog.outBasic("[FarMoveDeath] bot=%u level=%u map=%u zone=%u x=%.0f y=%.0f after_farmove=1 arrived_s=%u cohort=%c",
                            bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(), bot->GetPositionY(),
                            uint32(time(nullptr) - farMove.farMoveArrivedAt), ai::cohort::Letter(bot->GetGUIDLow()));
                }
                // twow-repo#601 cand4 lever (ii) (CLI-PATH 31.10.2026), log only with ActivityTrace: the trip behind an arrival
                // death (the far-move target and the travel target's purpose / quest / entry) in its own line next to
                // [FarMoveDeath] (same bot, same second), so the guard is judged at the destination and not at the death point;
                // deaths up to ArriveDeathLateSeconds after the arrival as [FarMoveDeathLate] (outside the arrive_deaths count).
                uint32 const arrivedSeconds = farMove.farMoveArrivedAt ? uint32(time(nullptr) - farMove.farMoveArrivedAt) : 0;
                if (sPlayerbotAIConfig.activityTrace && farMove.farMoveArrivedAt && arrivedSeconds <= far_move::ArriveDeathLateSeconds)
                {
                    TravelTarget* tripTarget = AI_VALUE(TravelTarget*, "travel target");
                    TravelDestination const* tripDest = tripTarget ? tripTarget->GetDestination() : nullptr;
                    QuestTravelDestination const* tripQuest = tripDest ? dynamic_cast<QuestTravelDestination const*>(tripDest) : nullptr;
                    sLog.outBasic("%s bot=%u level=%u cohort=%c arrived_s=%u purpose=%u quest=%u entry=%d map=%u tx=%.0f ty=%.0f x=%.0f y=%.0f",
                        arrivedSeconds <= far_move::ArriveDeathSeconds ? "[FarMoveDeathTrip]" : "[FarMoveDeathLate]",
                        bot->GetGUIDLow(), bot->GetLevel(), ai::cohort::Letter(bot->GetGUIDLow()), arrivedSeconds,
                        tripDest ? uint32(tripDest->GetPurpose()) : 0u, tripQuest ? tripQuest->GetQuestId() : 0u,
                        tripDest ? tripDest->GetEntry() : 0, farMove.farMoveTarget.getMapId(), farMove.farMoveTarget.getX(),
                        farMove.farMoveTarget.getY(), bot->GetPositionX(), bot->GetPositionY());
                }
            }

            // twow-repo#601 (CLI-PATH ArriveSafe A/B, 28.10.2026): cohort B's share of arrive_deaths (A = total - b), no switch.
            if (ai::cohort::InB(bot->GetGUIDLow()))
            {
                LastMovement const& farMove = AI_VALUE(LastMovement&, "last movement");
                if (farMove.farMoveArrivedAt && time(nullptr) - farMove.farMoveArrivedAt <= time_t(far_move::ArriveDeathSeconds))
                    far_move::SharedCounters().arriveDeathsB.fetch_add(1, std::memory_order_relaxed);
            }

            if (sPlayerbotAIConfig.hasLog("deaths.csv"))
            {
                WorldPosition botPos(bot);

                std::ostringstream out;
                out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                out << bot->GetName() << ",";
                out << std::fixed << std::setprecision(2);

                out << std::to_string(bot->getRace()) << ",";
                out << std::to_string(bot->getClass()) << ",";
                float subLevel = ((float)bot->GetLevel() + ((float)bot->GetUInt32Value(PLAYER_XP) / (float)bot->GetUInt32Value(PLAYER_NEXT_LEVEL_XP)));

                out << subLevel << ",";

                botPos.printWKT(out);

                AiObjectContext* context = GetAiObjectContext();

                Unit* ctarget = AI_VALUE(Unit*, "current target");

                if (ctarget)
                {
                    out << "\"" << ctarget->GetName() << "\"," << ctarget->GetLevel() << "," << ctarget->GetHealthPercent() << ",";
                }
                else
                    out << "\"none\",0,100,";

                std::list<ObjectGuid> targets = AI_VALUE_LAZY(std::list<ObjectGuid>, "all targets");

                out << "\"";

                // twow-repo#602 ROT-01 F6: the death already cleared every victim (Unit::SetDeathState -> CombatStop), so the adds come
                // from the snapshot taken while the bot fought (DeathAddsPolicy.h); a unit that still has the bot as victim comes first.
                std::vector<uint64> live;
                for (auto target : targets)
                {
                    if (!target.IsCreature())
                        continue;

                    Unit* unit = GetUnit(target);
                    if (unit && unit->GetVictim() == bot)
                        live.push_back(target.GetRawValue());
                }
                std::vector<uint64> const addGuids = ai::death_adds::MergeAdds(live, deathAdds,
                    ai::death_adds::Fresh(deathAdds, WorldTimer::getMSTime()), ctarget ? ctarget->GetObjectGuid().GetRawValue() : 0);

                uint32 adds = 0;

                for (uint64 const guid : addGuids)
                {
                    Unit* unit = GetUnit(ObjectGuid(guid));
                    // Intended (OB-10 review): adds = attackers still alive at the death; a mob the bot killed itself did not kill it.
                    if (!unit || !unit->IsAlive())
                        continue;

                    out << unit->GetName() << "(" << unit->GetLevel() << ")";

                    adds++;
                }

                out << "\"," << std::to_string(adds);

                TravelTarget* travelTarget = AI_VALUE(TravelTarget*, "travel target");
                std::string travelInfo = "none";
                // #307: an expired or abandoned target is not where the bot died.
                if (travelTarget && travelTarget->GetDestination() && travelTarget->IsActiveForDeathAttribution())
                    travelInfo = travelTarget->GetDestination()->GetTitle();
                out << ",\"" << travelInfo << "\"";

                sPlayerbotAIConfig.log("deaths.csv", out.str().c_str());
            }

            // Re-deaths at camps (CLI-ROT adds analysis 25.10.2026; DestinationDeaths.CampBlock, DangerMap.CountAddDeaths): the living
            // attackers at the death = the living adds of the fight snapshot (as in deaths.csv) + the target if it lives. Read only when
            // one of the two switches is on; one "all targets" read per death.
            // twow-repo#679 (switch audit #10c): CampBlock keeps the count per bot, so only a bot it computes for reads it (lever 2 shadow,
            // CLI-ROT 22.11.2026: in modes 2 / 3 the other cohort records in shadow, mode 4 every bot; 0 = nobody, as before).
            // DangerMap.CountAddDeaths pools the deaths of ALL bots into the shared map that the cohort B bots read, so every bot still counts.
            // The GrindAvoid lever reads it for the [Lever2] death line.
            // twow-repo#575 A3 step 4 S4-4 (AiPlayerbot.Danger.Memory): the same set gives the real killer, the highest living attacker,
            // for the shared map's new field (every bot's death while the key is not 0; only DangerAt reads it, the legacy readers
            // keep the current target). With nobody alive the current target is the killer, as before.
            bool const lever2Camp = ai::camp_block::Computes(sPlayerbotAIConfig.destinationDeathsCampBlock);
            bool const lever2Grind = grind_cap::LeverComputes(sPlayerbotAIConfig.grindAvoidLever, sPlayerbotAIConfig.grindAvoidLeverMaxDeaths);
            uint32 deathAttackers = 0;
            uint32 realKillerLevel = 0;
            if (lever2Camp || lever2Grind || sPlayerbotAIConfig.dangerMapCountAddDeaths ||
                sPlayerbotAIConfig.dangerMemory)
            {
                Unit* const deathTarget = AI_VALUE(Unit*, "current target");
                std::list<ObjectGuid> const deathTargets = AI_VALUE_LAZY(std::list<ObjectGuid>, "all targets");
                std::vector<uint64> live;
                for (ObjectGuid const& guid : deathTargets)
                    if (Unit* unit = guid.IsCreature() ? GetUnit(guid) : nullptr; unit && unit->GetVictim() == bot)
                        live.push_back(guid.GetRawValue());
                for (uint64 const guid : ai::death_adds::MergeAdds(live, deathAdds, ai::death_adds::Fresh(deathAdds, WorldTimer::getMSTime()),
                         deathTarget ? deathTarget->GetObjectGuid().GetRawValue() : 0))
                    if (Unit* unit = GetUnit(ObjectGuid(guid)); unit && unit->IsAlive())
                    {
                        ++deathAttackers;
                        realKillerLevel = std::max<uint32>(realKillerLevel, unit->GetLevel());
                    }
                if (deathTarget && deathTarget->IsAlive())
                {
                    ++deathAttackers;
                    realKillerLevel = std::max<uint32>(realKillerLevel, deathTarget->GetLevel());
                }
                if (!realKillerLevel && deathTarget && deathTarget->GetTypeId() == TYPEID_UNIT)
                    realKillerLevel = deathTarget->GetLevel();
                if (!sPlayerbotAIConfig.dangerMemory)
                    realKillerLevel = 0;
            }

            // P2 planner review 282711fa section 3 (OB-10 e8ed76b9; AiPlayerbot.ActivityTrace.DeathContext, default 0): one
            // [DeathContext] line per death - the killer's entry, level, rank and elite flag, the planner's pick and tier, the quest level
            // against the bot level and the bot's band row. Log only; deaths.csv above stays byte-identical. Here, before the consumers
            // below change anything (danger map, grind avoid, OnDeathAtDestination expires the target, the current target is cleared).
            if (sPlayerbotAIConfig.activityTraceDeathContext)
                LogDeathContext();

            // Lever 2 shadow (CLI-ROT 22.11.2026, OB-10 d947fa34): one [Lever2] death line per death of a roster bot on its own in the
            // open world while CampBlock or the GrindAvoid lever computes - whether the death position lay in the bot's active camp ring
            // and whether the killer entry was lever-avoided, both BEFORE this death is recorded below, and whether the bot's last judged
            // choice / pick was blocked (last=none: no judged selection in the last 1800 s). Log only.
            if ((lever2Camp || lever2Grind) && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !HasRealPlayerMaster() &&
                !bot->GetMap()->IsDungeon() && !bot->InBattleGround())
            {
                uint32 const lever2Now = uint32(time(nullptr));
                Unit* const lever2Killer = AI_VALUE(Unit*, "current target");
                uint32 const killerEntry = lever2Killer && lever2Killer->GetTypeId() == TYPEID_UNIT ? lever2Killer->GetEntry() : 0;
                bool campInRing = false;
                if (lever2Camp)
                    if (TravelTarget* const campTarget = AI_VALUE(TravelTarget*, "travel target"))
                    {
                        WorldPosition const here(bot);
                        campInRing = campTarget->IsCampBlocked(&here);
                    }
                bool const killerLever = lever2Grind && killerEntry && grind_cap::LeverAvoids().IsAvoided(bot->GetGUIDLow(), killerEntry, lever2Now);
                bool const killerBase = sPlayerbotAIConfig.grindAvoidMaxDeaths && killerEntry &&
                    grind_cap::Avoids().IsAvoided(bot->GetGUIDLow(), killerEntry, lever2Now);
                bool const campRecent = lever2CampAt && lever2Now - lever2CampAt <= 1800;
                char const* const campLast = !lever2Camp || !campRecent ? "none" :
                    lever2CampKind == 1 ? "skip" : lever2CampKind == 2 ? "quest" : "0";
                auto const last = [lever2Now](uint32 at, bool would) { return !at || lever2Now - at > 1800 ? "none" : would ? "1" : "0"; };
                sLog.outBasic("[Lever2] death bot=%u cohort=%c level=%u attackers=%u camp_in_ring=%u camp_applied=%u camp_last=%s "
                    "killer_entry=%u killer_lever_avoided=%u killer_base_avoided=%u lever_applied=%u grind_last=%s",
                    bot->GetGUIDLow(), ai::cohort::Letter(bot->GetGUIDLow()), bot->GetLevel(), deathAttackers, campInRing ? 1u : 0u,
                    ai::camp_block::Applies(sPlayerbotAIConfig.destinationDeathsCampBlock, bot->GetGUIDLow()) ? 1u : 0u,
                    campLast, killerEntry, killerLever ? 1u : 0u, killerBase ? 1u : 0u,
                    grind_cap::LeverApplies(sPlayerbotAIConfig.grindAvoidLever, bot->GetGUIDLow()) && lever2Grind ? 1u : 0u,
                    lever2Grind ? last(lever2GrindAt, lever2GrindWould) : "none");
            }

            // twow-repo#656 (AiPlayerbot.Grind.SafePull): a death with 2+ living attackers (the target + the adds, as above) within
            // DeathWindowS of a risk-rule pick writes one [SafePull] death line - whether the fatal target is the rule's pick, its risk
            // and the distance pick's, and how many attackers were in the pick's counted set. Log only; the pick is used once.
            if (ai::safe_pull::Computes(sPlayerbotAIConfig.grindSafePull) && safePullLast.at)
            {
                uint32 const age = uint32(time(nullptr)) - safePullLast.at;
                if (age <= ai::safe_pull::DeathWindowS)
                {
                    Unit* const deathTarget = AI_VALUE(Unit*, "current target");
                    std::list<ObjectGuid> const deathTargets = AI_VALUE_LAZY(std::list<ObjectGuid>, "all targets");
                    std::vector<uint64> live;
                    for (ObjectGuid const& guid : deathTargets)
                        if (Unit* unit = guid.IsCreature() ? GetUnit(guid) : nullptr; unit && unit->GetVictim() == bot)
                            live.push_back(guid.GetRawValue());
                    std::vector<uint64> attackers;
                    for (uint64 const guid : ai::death_adds::MergeAdds(live, deathAdds, ai::death_adds::Fresh(deathAdds, WorldTimer::getMSTime()),
                             deathTarget ? deathTarget->GetObjectGuid().GetRawValue() : 0))
                        if (Unit* unit = GetUnit(ObjectGuid(guid)); unit && unit->IsAlive())
                            attackers.push_back(guid);
                    if (deathTarget && deathTarget->IsAlive())
                        attackers.push_back(deathTarget->GetObjectGuid().GetRawValue());
                    if (attackers.size() >= 2)
                    {
                        sLog.outBasic("[SafePull] death bot=%u cohort=%c class=%u level=%u applied=%u target_is_pick=%u risk=%u pick_risk=%u "
                            "attackers=%u counted=%u age_s=%u",
                            bot->GetGUIDLow(), ai::cohort::Letter(bot->GetGUIDLow()), uint32(bot->getClass()), bot->GetLevel(),
                            uint32(safePullLast.applied), uint32(deathTarget && deathTarget->GetObjectGuid().GetRawValue() == safePullLast.target),
                            safePullLast.risk, safePullLast.pickRisk, uint32(attackers.size()),
                            ai::safe_pull::CountedAmong(safePullLast, attackers.data(), uint32(attackers.size())), age);
                        ai::safe_pull::counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0].deaths.fetch_add(1, std::memory_order_relaxed);
                    }
                }
                safePullLast = ai::safe_pull::LastPick();
            }

            // #307: shared danger map. Every bot death to a mob in the open
            // world is pooled (roster or not); real players never feed it.
            if (sPlayerbotAIConfig.dangerMapEnabled && !IsRealPlayer() && !bot->GetMap()->IsDungeon())
                RecordDangerMapDeath(bot, AI_VALUE(Unit*, "current target"), deathAttackers, realKillerLevel);

            if ((sPlayerbotAIConfig.grindAvoidMaxDeaths || lever2Grind) && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
                RecordGrindDeath(this, bot, AI_VALUE(Unit*, "current target"));

            // G4: a death loop at one spot (graveyard among mobs above the
            // bot) is counted apart from "death count", which XP resets.
            RecordDeathForLoop();
            // twow-repo#575 A3 step 4 S4-1 (AiPlayerbot.Revive.CorpseRunFirst): own deaths for the loop rule at the corpse;
            // S4-4 (AiPlayerbot.Danger.Memory): the same ring is DangerAt's per-bot layer.
            if (ai::cohort::Applies(sPlayerbotAIConfig.reviveCorpseRunFirst, bot->GetGUIDLow()) ||
                ai::cohort::Applies(sPlayerbotAIConfig.dangerMemory, bot->GetGUIDLow()))
            {
                ai::corpse_first::DeathMark mark;
                mark.atSeconds = uint32(time(nullptr));
                mark.mapId = bot->GetMapId();
                mark.x = bot->GetPositionX();
                mark.y = bot->GetPositionY();
                RecordCorpseFirstDeath(mark);
            }
            // #422: death series and environmental gathering deaths.
            RecordDeathForSeries();
            // Hotfix 8.1: deaths of a bot on a tank path.
            if (tankPathOn)
                ++tankPathWindow.deaths;
            // twow-repo#602 T3 (CombatRule.TankTargetTrace): a death in the open group-fight episode (grp_deaths).
            if (tankTargetFight.sampledIn)
                tankTargetFight.cur.died = true;

            // #307: a death on a completed-quest turn-in route counts against
            // that route, so a revived bot does not walk back into the same mobs.
            if (TravelTarget* travelTarget = AI_VALUE(TravelTarget*, "travel target"))
            {
                travelTarget->OnDeathOnTurnInRoute();
                // #307: and every other destination (fishing, gathering, grind, ...).
                travelTarget->OnDeathAtDestination();
                // Re-deaths at camps (DestinationDeaths.CampBlock): the death position, whatever the travel target.
                travelTarget->OnCampDeath(deathAttackers);
            }
        }

        SET_AI_VALUE(Unit*, "current target", nullptr);
        SET_AI_VALUE(Unit*, "enemy player target", nullptr);
        SET_AI_VALUE(Unit*, "pull target", nullptr);
        SET_AI_VALUE(ObjectGuid, "attack target", ObjectGuid());
        SET_AI_VALUE(LootObject, "loot target", LootObject());
        SET_AI_VALUE(time_t, "combat start time", 0);
        SET_AI_VALUE2(bool, "manual bool", "enemies near corpse", false);
        SET_AI_VALUE2(bool, "manual bool", "enemies near graveyard", false);
        // twow-repo#602 ROT-01 X1 (AiPlayerbot.Rotation.RestGate): an open rest episode ends on the death (switch first).
        if (sPlayerbotAIConfig.rotationRestGate)
            RestGateValue::OnDeath(this);
        ChangeEngine(BotState::BOT_STATE_DEAD);
    }
}

void PlayerbotAI::OnResurrected()
{
    if (IsStateActive(BotState::BOT_STATE_DEAD) && sServerFacade.IsAlive(bot))
    {
        // Stop following on resurrected
        if ((HasStrategy("follow", BotState::BOT_STATE_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_COMBAT)) &&
            !(HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
        {
            StopMoving();
        }

        ChangeEngine(BotState::BOT_STATE_NON_COMBAT);
    }
}

void PlayerbotAI::HandleCommands()
{
    ExternalEventHelper helper(aiObjectContext);
    std::list<ChatCommandHolder> delayed;
    // Audit A29 (twow-repo#563): take one command at a time under the lock and run it outside, so a command
    // that queues another one (same pass, as before) cannot deadlock and the AsyncPackets thread never waits
    // for a command to finish.
    while (true)
    {
        std::optional<ChatCommandHolder> next;
        {
            std::scoped_lock lock(chatCommandsMutex);
            if (chatCommands.empty())
                break;
            next.emplace(chatCommands.front());
            chatCommands.pop();
        }
        ChatCommandHolder& holder = *next;

        // twow-repo#563 part 2: the owner travels as an ObjectGuid; resolve it here, on the bot's thread. A sender who logged out while the
        // command waited is gone - drop the command and count it (an empty guid = no owner, not dropped).
        Player* directiveOwner = nullptr;
        if (!holder.GetOwnerGuid().IsEmpty())
        {
            // the bot's own commands (HandleCommand(..., *bot) from actions) resolve to the bot itself, also while it is not in the world
            directiveOwner = holder.GetOwnerGuid() == bot->GetObjectGuid() ? bot : ObjectAccessor::FindPlayer(holder.GetOwnerGuid());
            if (!directiveOwner)
            {
                static std::atomic<uint32> ownerGoneDrops{0};
                uint32 const n = ownerGoneDrops.fetch_add(1, std::memory_order_relaxed) + 1;
                if (n == 1 || n % 100 == 0)
                    sLog.outBasic("[ChatCmd] owner gone, command dropped bot=%u kind=%u drops=%u", bot ? bot->GetGUIDLow() : 0, uint32(holder.GetKind()), n);
                continue;
            }
        }

        // twow-repo#563 part 3: measurement only - how often the resolved owner stands on another Map object (another region thread) than the bot;
        // the actions still read that owner from this thread (named in the PR as the follow-up, no behaviour change).
        if (directiveOwner && !SameMapObject(bot, directiveOwner))
        {
            static std::atomic<uint32> ownerOtherMap{0};
            uint32 const n = ownerOtherMap.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n == 1 || n % 100 == 0)
                sLog.outBasic("[ChatCmd] owner on another Map object bot=%u kind=%u count=%u", bot ? bot->GetGUIDLow() : 0, uint32(holder.GetKind()), n);
        }

        // twow-repo#563 part 3: currentChat is written here, on the bot's thread, from the channel the sender used (it used to be written by
        // HandleCommand on the AsyncPackets thread and read by TellPlayer on the bot thread)
        auto applyReplyChannel = [this](ChatCommandHolder& h)
        {
            currentChat = h.GetReplyChannel() < 0 ? std::pair<ChatMsg, time_t>(CHAT_MSG_WHISPER, 0)
                                                  : std::pair<ChatMsg, time_t>(ChatMsg(h.GetReplyChannel()), time(0) + 3);
        };

        // twow-repo#563 part 4: a command whose action reads or writes the owner's containers (group, spell book, inventory; see
        // OwnerContainerCommandPolicy.h) is not run for an owner on another Map object (another region thread): answered and counted instead.
        // Every other command runs as before; an owner on the bot's own Map object is never restricted.
        auto crossRegionRestricted = [this, directiveOwner](ChatCommandHolder& h) -> bool
        {
            ChatCommandKind const kind = h.GetKind();
            if ((kind != ChatCommandKind::Chat && kind != ChatCommandKind::DoAction) || !directiveOwner || directiveOwner == bot || SameMapObject(bot, directiveOwner))
                return false;

            std::string text = h.GetCommand();
            std::string const linked = ChatHelper::parseValue("command", text);
            if (!linked.empty())
                text = linked;
            if (!ai::owner_cmd::IsContainerReadingCommand(text))
                return false;

            static std::atomic<uint32> restricted{0};
            uint32 const n = restricted.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n == 1 || n % 100 == 0)
                sLog.outBasic("[ChatCmd] cross-region command restricted bot=%u kind=%u count=%u", bot ? bot->GetGUIDLow() : 0, uint32(kind), n);
            if (h.GetType() == CHAT_MSG_WHISPER)
                TellPlayer(directiveOwner, "You are in another area; I can't do that from here. Come closer");
            return true;
        };

        // twow-repo#563: directives queued by HandleCommand run here, on the bot's thread, in queue order.
        if (holder.GetKind() != ChatCommandKind::Chat)
        {
            applyReplyChannel(holder);
            if (crossRegionRestricted(holder))
                continue;
            switch (holder.GetKind())
            {
                case ChatCommandKind::Incoming:
                    // security check, chat filter and dispatch: everything that reads the bot (twow-repo#563 part 3)
                    if (directiveOwner)
                        ProcessIncomingChat(holder.GetType(), holder.GetCommand(), *directiveOwner, holder.GetReplyChannel(), holder.GetInviteCheckDone());
                    break;
                case ChatCommandKind::DoAction:
                {
                    Event event("do", "", directiveOwner);
                    DoSpecificAction(holder.GetCommand(), event);
                    break;
                }
                case ChatCommandKind::Reset:
                    Reset(true);
                    break;
                case ChatCommandKind::LogoutCancel:
                    if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
                    {
                        if (holder.GetType() == CHAT_MSG_WHISPER && directiveOwner)
                            TellPlayer(directiveOwner, BOT_TEXT("logout_cancel"));

                        WorldPacket p;
                        bot->GetSession()->HandleLogoutCancelOpcode(p);
                        SetShouldLogOut(false);
                    }
                    break;
                case ChatCommandKind::Logout:
                    if (!(bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut()))
                    {
                        if (holder.GetType() == CHAT_MSG_WHISPER && directiveOwner)
                            TellPlayer(directiveOwner, BOT_TEXT("logout_start"));

                        if (master && GetBotMgr(master))
                            SetShouldLogOut(true);
                    }
                    break;
                case ChatCommandKind::Wait:
                {
                    std::string const remaining = holder.GetCommand();
                    uint32 const delay = atof(remaining.c_str()) * static_cast<uint32>(IN_MILLISECONDS);
                    if (delay > 20000)
                    {
                        if (directiveOwner)
                            TellPlayer(directiveOwner, "Max wait time is 20 seconds!");
                        break;
                    }

                    IncreaseAIInternalUpdateDelay(delay);
                    isWaiting = true;
                    if (directiveOwner)
                        TellPlayer(directiveOwner, "Waiting for " + remaining + " seconds!");
                    break;
                }
                case ChatCommandKind::QueueWalk:
                {
                    // the group walk used to run on the AsyncPackets thread; here it reads the group on the bot's thread
                    int index = 1;
                    if (Group* group = bot->GetGroup())
                    {
                        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                        {
                            if (ref->getSource() == master)
                                continue;

                            if (ref->getSource() == bot)
                                break;

                            index++;
                        }
                    }
                    ChatCommandHolder walked(holder.GetCommand(), holder.GetOwnerGuid(), holder.GetType(), time(0) + index, ChatCommandKind::Chat);
                    walked.SetReplyChannel(holder.GetReplyChannel());
                    delayed.push_back(walked);
                    break;
                }
                default:
                    break;
            }
            continue;
        }

        time_t checkTime = holder.GetTime();
        if (checkTime && time(0) < checkTime)
        {
            delayed.push_back(holder);
            continue;
        }

        applyReplyChannel(holder);
        if (crossRegionRestricted(holder))
            continue;
        std::string command = holder.GetCommand();
        Player* owner = directiveOwner;
        if (!helper.ParseChatCommand(command, owner) && holder.GetType() == CHAT_MSG_WHISPER)
        {
            //ostringstream out; out << "Unknown command " << command;
            //TellPlayer(out);
            //helper.ParseChatCommand("help");
        }
    }

    std::scoped_lock lock(chatCommandsMutex);
    for (std::list<ChatCommandHolder>::iterator i = delayed.begin(); i != delayed.end(); ++i)
    {
        chatCommands.push(*i);
    }
}

void PlayerbotAI::QueueChatCommand(ChatCommandHolder const& cmd)
{
    std::scoped_lock lock(chatCommandsMutex);
    // twow-repo#563 part 3: raw chat is queued before the security check (which now runs on the bot thread), so a stalled bot must not collect
    // unbounded chat. 256 pending raw chats per bot is far above any real use; drops are counted and logged.
    if (cmd.GetKind() == ChatCommandKind::Incoming && chatCommands.size() >= 256)
    {
        static std::atomic<uint32> incomingDrops{0};
        uint32 const n = incomingDrops.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n == 1 || n % 100 == 0)
            sLog.outBasic("[ChatCmd] incoming chat dropped, queue full bot=%u drops=%u", bot ? bot->GetGUIDLow() : 0, n);
        return;
    }
    chatCommands.push(cmd);
}

void PlayerbotAI::PublishRosterSnapshot()
{
    // twow-repo#698 (bot thread only): the role and group state that other threads (the roster list, built in a player's command thread) used
    // to read from the strategy maps and the Group. A role changes with strategy switches, not per tick: at most every RefreshIntervalMs.
    uint32 const nowMs = WorldTimer::getMSTime();
    if (!ai::roster_snapshot::RefreshDue(rosterSnapshotAtMs, nowMs, rosterSnapshot.load(std::memory_order_relaxed) != 0))
        return;

    rosterSnapshotAtMs = nowMs;
    uint32 const role = PlayerbotAI::IsTankFor(bot, bot) ? ai::roster_snapshot::RoleTank
        : PlayerbotAI::IsHealFor(bot, bot) ? ai::roster_snapshot::RoleHeal
        : ai::roster_snapshot::RoleDps;
    uint32 group = ai::roster_snapshot::GroupFree;
    if (Group* botGroup = bot->GetGroup())
        group = botGroup->IsRaidGroup() ? ai::roster_snapshot::GroupRaid : ai::roster_snapshot::GroupParty;
    rosterSnapshot.store(ai::roster_snapshot::Pack(role, group), std::memory_order_relaxed);
}

void PlayerbotAI::UpdateAIInternal(uint32 elapsed, bool minimal)
{
    SC_PHASE("UpdateAIInternal.entry", bot ? bot->GetName() : "(null)");
    if (bot->IsBeingTeleported() || !bot->IsInWorld())
        return;

    PublishRosterSnapshot();   // twow-repo#698

    // twow-repo#602 (AiPlayerbot.Rotation.TankKitFromLevel, TankKitPolicy.h): a level-up does not rebuild the strategies, so a warrior
    // reaching 10 or a protection paladin reaching 16 would keep its DPS kit until the next relog; a level change across the key level
    // rebuilds them once - only for random bots the switch applies to (GetPlayerKitTab gates the same way; a player-controlled bot keeps
    // its own strategies, OB-10 28.10.); the first pass only records the level.
    if (sPlayerbotAIConfig.rotationTankKitFromLevel && ai::tank_kit::Applies(sPlayerbotAIConfig.rotationTankKitFromLevel, bot->GetGUIDLow()) &&
        sRandomPlayerbotMgr.IsRandomBot(bot))
    {
        uint32 const level = bot->GetLevel();
        if (level != tankKitLevel)
        {
            // only a bot on its tank tab changes its kit at the crossing (an arms warrior reaching 10 stays arms: no rebuild); the tab
            // is the kit base tab, so a warrior without talent points counts with its path's tab (tank-kit path default, OB-00 29.10.)
            bool const crossed = ai::tank_kit::CrossesKey(bot->getClass(), tankKitLevel, level) &&
                ai::tank_kit::IsTankTab(bot->getClass(), AiFactory::GetPlayerKitBaseTab(bot));
            tankKitLevel = level;
            if (crossed)
            {
                ai::tank_kit::rebuilt.fetch_add(1, std::memory_order_relaxed);
                ResetStrategies();
            }
        }
    }

    std::string mapString = WorldPosition(bot).isInstance() ? "I" : std::to_string(bot->GetMapId());
    auto pmo = sPerformanceMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::UpdateAIInternal " + mapString, nullptr, bot->GetMapId(), bot->GetInstanceId());

    ExternalEventHelper helper(aiObjectContext);

    // chat replies
    std::list<ChatQueuedReply> delayedResponses;
    {
        std::scoped_lock lock(chatRepliesMutex);
        while (!chatReplies.empty())
        {
            ChatQueuedReply holder = chatReplies.front();
            time_t checkTime = holder.m_time;
            if (checkTime && time(0) < checkTime)
            {
                delayedResponses.push_back(holder);
                chatReplies.pop();
                continue;
            }
            ChatReplyAction::ChatReplyDo(bot, holder.m_type, holder.m_guid1, holder.m_guid2, holder.m_msg, holder.m_chanName, holder.m_name);
            chatReplies.pop();
        }

        for (std::list<ChatQueuedReply>::iterator i = delayedResponses.begin(); i != delayedResponses.end(); ++i)
        {
            chatReplies.push(*i);
        }
    }
    // logout if logout timer is ready or if instant logout is possible
    if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
    {
        WorldSession* botWorldSessionPtr = bot->GetSession();
        bool logout = botWorldSessionPtr->ShouldLogOut(time(nullptr));
        if (!master || master->GetSession()->GetState() != WORLD_SESSION_STATE_READY)
            logout = true;

        if (bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || bot->IsTaxiFlying() ||
            botWorldSessionPtr->GetSecurity() >= (AccountTypes)sWorld.getConfig(CONFIG_UINT32_INSTANT_LOGOUT))
        {
            logout = true;
        }

        if (master && (master->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || master->IsTaxiFlying() ||
            (master->GetSession() && master->GetSession()->GetSecurity() >= (AccountTypes)sWorld.getConfig(CONFIG_UINT32_INSTANT_LOGOUT))))
        {
            logout = true;
        }

        if (logout && !bot->GetSession()->ShouldLogOut(time(nullptr)))
        {
            if (master && GetBotMgr(master))
            {
                GetBotMgr(master)->LogoutPlayerBot(bot->GetObjectGuid().GetRawValue());
            }
            else
            {
                sRandomPlayerbotMgr.LogoutPlayerBot(bot->GetObjectGuid().GetRawValue());
            }
            return;
        }

        SetAIInternalUpdateDelay(sPlayerbotAIConfig.reactDelay);
        return;
    }

    // LLM-012: drain any pending async chat-packet futures here, on this
    // bot's own world-thread tick, rather than off a detached thread. See
    // UpdateDelayedPackets()/SendDelayedPacket()/ReceiveDelayedPacket().
    UpdateDelayedPackets(elapsed);

    // The other half of the same round trip: what a dialogue provider asked
    // this bot to DO. Same tick, same thread, same reason.
    RunPendingDialogueCommands();

    SC_PHASE("UpdateAIInternal.botOutgoingPackets", bot ? bot->GetName() : "(null)");
    botOutgoingPacketHandlers.Handle(helper);
    SC_PHASE("UpdateAIInternal.masterIncomingPackets", bot ? bot->GetName() : "(null)");
    masterIncomingPacketHandlers.Handle(helper);
    SC_PHASE("UpdateAIInternal.masterOutgoingPackets", bot ? bot->GetName() : "(null)");
    masterOutgoingPacketHandlers.Handle(helper);

    // twow-repo#726 PULL-SELF (AiPlayerbot.Grind.PullToSelf, default 0): the open grind pull episode samples the attacker count
    // (at most once a second); nothing is open while the switch computes for nobody.
    if (pullSelfEpisode.open)
        UpdatePullSelfEpisode();

    UpdateDeathAddsSnapshot();

    SC_PHASE("UpdateAIInternal.DoNextAction", bot ? bot->GetName() : "(null)");
	DoNextAction(minimal);
    SC_PHASE("UpdateAIInternal.exit", bot ? bot->GetName() : "(null)");
}

// twow-repo#790 (rework diagnosis, AiPlayerbot.Path.TransportDeckDiag): called from UpdateAI only while a window is open (key on).
// Same preconditions as the fell-off branch (not a real player's bot, not teleporting, on a vessel of its own map, not moving
// to a transport); the master branch before it is not excluded, master=1 marks a bot with a master. used = the answer the
// fell-off branch takes (deck test only with TransportBoardFix and a ride record). Log only; at most 40 lines per window.
void PlayerbotAI::TraceTransportDeckDiag()
{
    uint32 const nowMs = WorldTimer::getMSTime();
    uint32 const sinceAck = WorldTimer::getMSTimeDiff(transportDeckDiagAckMs, nowMs);
    if (sinceAck > 5000)
    {
        transportDeckDiagAckMs = 0;
        return;
    }
    Transport* const transport = bot->GetTransport();
    if (transportDeckDiagLines >= 40 || !transport || HasRealPlayerMaster() || bot->IsBeingTeleported() ||
        bot->GetMapId() != transport->GetMapId() || isMovingToTransport)
        return;
    ++transportDeckDiagLines;
    WorldPosition here(bot);
    bool const onStatic = here.isOnTransport(transport, false);
    bool const onDeck = here.isOnTransport(transport, true);
    bool const fixedRide = MovementAction::HasFixedRide(this);
    bool const used = (sPlayerbotAIConfig.pathTransportBoardFix && fixedRide) ? onDeck : onStatic;
    uint32 const mapChangeMs = transport->GetLastMapChangeMs();
    int32 const sinceMapChange = mapChangeMs ? int32(WorldTimer::getMSTimeDiff(mapChangeMs, nowMs)) : -1;
    sLog.outBasic("[TransportDeckDiag] bot=%u entry=%u t_guid=%u map=%u inst=%u n=%u since_ack_ms=%u since_map_change_ms=%d "
        "dist=%.1f on_static=%u on_deck=%u fixed_ride=%u used=%u master=%u off_z=%.1f",
        bot->GetGUIDLow(), transport->GetEntry(), transport->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(),
        transportDeckDiagLines, sinceAck, sinceMapChange, here.distance(WorldPosition(transport)), onStatic ? 1u : 0u,
        onDeck ? 1u : 0u, fixedRide ? 1u : 0u, used ? 1u : 0u, GetMaster() ? 1u : 0u, bot->GetTransOffsetZ());
}

// U1 (AiPlayerbot.Death.AcceptResurrectFirst, mode != 0): the bot answered an offer; waited_ms since the offer arrived.
void PlayerbotAI::NoteResurrectAccepted()
{
    if (!sPlayerbotAIConfig.deathAcceptResurrectFirst)
        return;
    uint32 const offeredMs = resurrectOfferMs.exchange(0);
    if (!offeredMs)
        return;
    sLog.outBasic("[ResOffer] state=accepted bot=%u applied=%u waited_ms=%u", bot->GetGUIDLow(),
        ai::cohort::Applies(sPlayerbotAIConfig.deathAcceptResurrectFirst, bot->GetGUIDLow()) ? 1u : 0u,
        uint32(WorldTimer::getMSTimeDiff(offeredMs, WorldTimer::getMSTime())));
}

// U1 (AiPlayerbot.Food.EatAtCritical, only with mode != 0): [EatCritical] state=start (applied=1, the food node is active) or
// state=would (applied=0, control), the same condition for both, then state=end after 30 s or at death. Log only.
void PlayerbotAI::UpdateEatCriticalTrace()
{
    if (!bot->IsInWorld())
        return;
    bool const alive = bot->IsAlive();
    uint8 const hpPct = alive && bot->GetMaxHealth() ?
        uint8(static_cast<float>(bot->GetHealth()) / bot->GetMaxHealth() * 100) : 0;   // as the "health" value
    bool const candidate = alive && currentState == BotState::BOT_STATE_NON_COMBAT && hpPct < sPlayerbotAIConfig.criticalHealth;
    bool const eating = alive && !bot->IsStandState() &&
        (bot->HasAuraType(SPELL_AURA_MOD_REGEN) || bot->HasAuraType(SPELL_AURA_OBS_MOD_HEALTH));
    ai::eat_critical::Step const step =
        ai::eat_critical::Advance(eatCritical, WorldTimer::getMSTime(), alive, candidate, eating);
    if (step == ai::eat_critical::Step::None)
        return;

    bool const applied = ai::cohort::Applies(sPlayerbotAIConfig.foodEatAtCritical, bot->GetGUIDLow());
    if (step == ai::eat_critical::Step::Start)
        sLog.outBasic("[EatCritical] state=%s bot=%u applied=%u hp_pct=%u combat=%u attackers=%u has_food=%u",
            applied ? "start" : "would", bot->GetGUIDLow(), applied ? 1u : 0u, uint32(hpPct), bot->IsInCombat() ? 1u : 0u,
            uint32(bot->GetAttackers().size()),
            aiObjectContext->GetValue<std::list<Item*>>("inventory items", "food")->Get().empty() ? 0u : 1u);
    else
        sLog.outBasic("[EatCritical] state=end bot=%u applied=%u hp_pct_end=%u dead_within_30s=%u ate_ms=%d",
            bot->GetGUIDLow(), applied ? 1u : 0u, uint32(hpPct), alive ? 0u : 1u, eatCritical.ateMs);
}

void PlayerbotAI::HandleTeleportAck()
{
    if (IsRealPlayer() && bot->IsBeingTeleportedFar())
        return;

    StopMoving();

	if (bot->IsBeingTeleportedNear())
	{
        if (!bot->GetMotionMaster()->empty())
            if (MovementGenerator* movgen = bot->GetMotionMaster()->top())
                movgen->Interrupt(*bot);

       /* WorldLocation dest = bot->GetTeleportDest();
        bot->Relocate(dest.coord_x, dest.coord_y, dest.coord_z, dest.orientation);*/

		WorldPacket p = WorldPacket(MSG_MOVE_TELEPORT_ACK, 8 + 4 + 4);
#ifdef MANGOSBOT_TWO
        p << bot->GetObjectGuid().WriteAsPacked();
#else
        p << bot->GetObjectGuid();
#endif
		p << bot->GetLastCounterForMovementChangeType(TELEPORT); // movement counter the core is waiting to ACK
		p << (uint32) time(0); // time - not currently used
        bot->GetSession()->HandleMoveTeleportAckOpcode(p);
        NoteTeleportAck();   // R9-2 (twow-repo#575): the ack confirms the site's source, else teleport_ack (D7)

        // add delay to simulate teleport delay
        SetAIInternalUpdateDelay(urand(1000, 2000));
	}
	else if (bot->IsBeingTeleportedFar())
	{
        // twow-repo#790 (S3b-2 step 3, AiPlayerbot.Path.TransportTeleportTrace, default 0): a passenger of a transport that changed
        // map (Transport::TeleportTransport, TELE_TO_NOT_LEAVE_TRANSPORT) - the destination before the ack, the result after it.
        Transport const* const traceTransport = sPlayerbotAIConfig.pathTransportTeleportTrace ? bot->GetTransport() : nullptr;
        uint32 const traceEntry = traceTransport ? traceTransport->GetEntry() : 0;
        uint32 const traceDestMap = traceTransport ? bot->GetTeleportDest().mapId : 0;
        float const traceDestX = traceTransport ? bot->GetTeleportDest().x : 0.0f;
        float const traceDestY = traceTransport ? bot->GetTeleportDest().y : 0.0f;
        bot->GetSession()->HandleMoveWorldportAckOpcode();
        NoteTeleportAck();   // R9-2 (twow-repo#575): the ack confirms the site's source, else teleport_ack (D7)
        // twow-repo#790 (S3b-2 step 4, AiPlayerbot.Path.TransportAckReplace, default 1 since the MODELFIX ADOPT 03.12.2026): the core's worldport
        // ack places a passenger before Map::Add, which does nothing, so the bot is in world at its old-map x/y; put it on its
        // vessel now, in this call, before any AI tick can run the fell-off check. Only in world, on a vessel of its own map.
        if (sPlayerbotAIConfig.pathTransportAckReplace && bot->IsInWorld() && bot->GetTransport() &&
            bot->GetTransport()->GetMapId() == bot->GetMapId())
            ReplaceTransportPassengerAfterFarAck();
        if (traceTransport)
            TraceTransportTeleportAck(traceEntry, traceDestMap, traceDestX, traceDestY);
        // twow-repo#790 (rework diagnosis, AiPlayerbot.Path.TransportDeckDiag, default 0): open the 5 s deck window (the
        // same-map condition is checked per line in TraceTransportDeckDiag).
        if (sPlayerbotAIConfig.pathTransportDeckDiag && bot->IsInWorld() && bot->GetTransport())
        {
            transportDeckDiagAckMs = std::max<uint32>(WorldTimer::getMSTime(), 1u);
            transportDeckDiagLines = 0;
        }

        // add delay to simulate teleport delay
        SetAIInternalUpdateDelay(urand(2000, 5000));
	}

    if (IsRealPlayer())
        bot->SendHeartBeat();

    Reset();
}

// twow-repo#790 (S3b-2 step 4): only called with the key on, for a bot in world on a vessel of its own map (HandleTeleportAck).
// Transport::UpdatePassengerPosition puts the bot at the vessel's position plus its passenger offset (Map::PlayerRelocation);
// the core skipped exactly this for the not-yet-added player. One line per call (a far ack while on a vessel: rare, no budget).
void PlayerbotAI::ReplaceTransportPassengerAfterFarAck()
{
    Transport* const transport = bot->GetTransport();
    if (!transport)
        return;
    float const before = bot->GetDistance2dToCenter(transport->GetPositionX(), transport->GetPositionY());
    transport->UpdatePassengerPosition(bot);
    float const after = bot->GetDistance2dToCenter(transport->GetPositionX(), transport->GetPositionY());
    sLog.outBasic("[TransportAckReplace] entry=%u map=%u inst=%u dist_before=%.1f dist_after=%.1f",
        transport->GetEntry(), bot->GetMapId(), bot->GetInstanceId(), before, after);
}

// twow-repo#790 (S3b-2 step 3 diagnosis, AiPlayerbot.Path.TransportTeleportTrace): only called with the key on, so with 0 there is no
// state, no line and no extra call. Both lines are rare (a far ack while on a transport; a fell-off removal), so no line budget.
void PlayerbotAI::TraceTransportTeleportAck(uint32 entry, uint32 destMap, float destX, float destY)
{
    transportFarAckMs = std::max<uint32>(WorldTimer::getMSTime(), 1u);
    Transport const* const transport = bot->GetTransport();
    float const dist = transport ? bot->GetDistance2dToCenter(transport->GetPositionX(), transport->GetPositionY()) : -1.0f;
    sLog.outBasic("[TransportTeleport] ack bot=%u level=%u entry=%u dest_map=%u dest_x=%.1f dest_y=%.1f map=%u inst=%u x=%.1f y=%.1f z=%.1f "
        "in_world=%u on_transport=%u t_map=%d t_inst=%d t_x=%.1f t_y=%.1f t_z=%.1f dist=%.1f off_x=%.1f off_y=%.1f off_z=%.1f",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), entry, destMap, destX, destY, bot->GetMapId(), bot->GetInstanceId(), bot->GetPositionX(),
        bot->GetPositionY(), bot->GetPositionZ(), bot->IsInWorld() ? 1u : 0u, transport ? 1u : 0u,
        transport ? int32(transport->GetMapId()) : -1, transport ? int32(transport->GetInstanceId()) : -1,
        transport ? transport->GetPositionX() : 0.0f, transport ? transport->GetPositionY() : 0.0f, transport ? transport->GetPositionZ() : 0.0f,
        dist, bot->GetTransOffsetX(), bot->GetTransOffsetY(), bot->GetTransOffsetZ());
}

void PlayerbotAI::TraceTransportTeleportFellOff()
{
    Transport* const transport = bot->GetTransport();
    if (!transport)
        return;
    WorldPosition here(bot);
    // The two answers of the fell-off test (WorldPosition::isOnTransport): the static test and the TransportBoardFix deck test.
    bool const onStatic = here.isOnTransport(transport, false);
    bool const fixedRide = MovementAction::HasFixedRide(this);
    bool const onDeck = here.isOnTransport(transport, true);
    uint32 const nowMs = WorldTimer::getMSTime();
    int32 const sinceAck = transportFarAckMs ? int32(WorldTimer::getMSTimeDiff(transportFarAckMs, nowMs)) : -1;
    sLog.outBasic("[TransportTeleport] felloff bot=%u level=%u entry=%u map=%u inst=%u x=%.1f y=%.1f z=%.1f t_map=%u t_inst=%u t_x=%.1f "
        "t_y=%.1f t_z=%.1f dist=%.1f on_static=%u on_deck=%u fixed_ride=%u since_far_ack_ms=%d off_x=%.1f off_y=%.1f off_z=%.1f",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), transport->GetEntry(), bot->GetMapId(), bot->GetInstanceId(), bot->GetPositionX(),
        bot->GetPositionY(), bot->GetPositionZ(), transport->GetMapId(), transport->GetInstanceId(), transport->GetPositionX(),
        transport->GetPositionY(), transport->GetPositionZ(), here.distance(WorldPosition(transport)),
        onStatic ? 1u : 0u, onDeck ? 1u : 0u, fixedRide ? 1u : 0u, sinceAck, bot->GetTransOffsetX(), bot->GetTransOffsetY(),
        bot->GetTransOffsetZ());
}

void PlayerbotAI::Reset(bool full)
{
    // A3 step 3 arbiter shadow: a reset is a lifecycle write unless a caller (the manager's teleport or rescue) named its family.
    ai::supervisor::WriterScope const writerScope = ai::supervisor::WriterScope::IfEmpty(ai::supervisor::WriterId::Lifecycle);
    AiObjectContext* context = aiObjectContext;

    if (bot->IsTaxiFlying())
        return;

    if (!HasActivePlayerMaster() && currentEngine == engines[(uint8)BotState::BOT_STATE_COMBAT] && sServerFacade.IsInCombat(bot) && time(0) - AI_VALUE(time_t,"combat start time") > 5 * MINUTE)
    {
        bot->CombatStop();
    }

    currentEngine = engines[(uint8)BotState::BOT_STATE_NON_COMBAT];
    currentState = BotState::BOT_STATE_NON_COMBAT;
    ResetAIInternalUpdateDelay();
    reactionEngine->Reset();
    whispers.clear();

    PullStrategy* strategy = PullStrategy::Get(this);
    if (strategy)
        strategy->OnPullEnded();

    RESET_AI_VALUE(Unit*,"old target");
    RESET_AI_VALUE(Unit*,"current target");
    RESET_AI_VALUE(Unit*,"pull target");
    RESET_AI_VALUE(ObjectGuid,"attack target");
    RESET_AI_VALUE(GuidPosition,"rpg target");
    RESET_AI_VALUE(LootObject,"loot target");
    RESET_AI_VALUE(uint32,"lfg proposal");
    RESET_AI_VALUE(time_t,"combat start time");
    bot->SetSelectionGuid(ObjectGuid());

    LastSpellCast & lastSpell = AI_VALUE(LastSpellCast&,"last spell cast");
    lastSpell.Reset();

    if (bot->GetTradeData())
        bot->TradeCancel(true);

    if (full)
    {
        RESET_AI_VALUE(LastMovement&,"last movement");
        RESET_AI_VALUE(LastMovement&,"last area trigger");
        RESET_AI_VALUE(LastMovement&,"last taxi");

        TravelTarget* target = AI_VALUE(TravelTarget*, "travel target");
        sTravelMgr.SetNullTravelTarget(target);
        target->SetStatus(TravelStatus::TRAVEL_STATUS_EXPIRED);
        target->SetExpireIn(1000);

        *AI_VALUE(FutureDestinations*, "future travel destinations") = FutureDestinations();
        RESET_AI_VALUE2(std::string, "manual string", "future travel purpose");
        RESET_AI_VALUE2(int, "manual int", "future travel relevance");

        InterruptSpell();

        StopMoving();

        jumpTime = 0;
        fallAfterJump = false;
        ResetJumpDestination();

        WorldSession* botWorldSessionPtr = bot->GetSession();
        bool logout = botWorldSessionPtr->ShouldLogOut(time(nullptr));

        // cancel logout
        if (!logout && (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut()))
        {
            WorldPacket p;
            bot->GetSession()->HandleLogoutCancelOpcode(p);
            TellPlayer(GetMaster(), BOT_TEXT("logout_cancel"));
        }
    }

    AI_VALUE(std::set<ObjectGuid>&,"ignore rpg target").clear();

    if (bot->IsTaxiFlying())
    {
#ifdef MANGOS
        bot->m_taxi.ClearTaxiDestinations();
#endif
        bot->OnTaxiFlightEject(true);
    }

    if (full)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            engines[i]->Init();
        }
    }
}

namespace
{
    // twow-repo#563 part 3: constant tables, never written after start (the former lazily filled shared channel map and unsecured-command set were
    // written by whichever bot handled the first chat, off-thread and shared by all bots).
    struct ChatChannelPrefix { char const* prefix; ChatMsg channel; };
    ChatChannelPrefix const kChatChannelPrefixes[] =
    {
        { "#w ", CHAT_MSG_WHISPER }, { "#p ", CHAT_MSG_PARTY }, { "#r ", CHAT_MSG_RAID }, { "#a ", CHAT_MSG_ADDON }, { "#g ", CHAT_MSG_GUILD },
    };

    char const* const kUnsecuredCommands[] =
    {
        "who", "where", "wts", "sendmail", "invite", "leave", "join", "lfg", "guild invite", "guild leave",
    };
}

bool PlayerbotAI::IsAllowedCommand(std::string text)
{
    for (char const* command : kUnsecuredCommands)
    {
        if (text.find(command) == 0)
            return true;
    }

    return false;
}

void PlayerbotAI::HandleCommand(uint32 type, const std::string& text, Player& fromPlayer, const uint32 lang)
{
    // twow-repo#563 part 3: this function runs on the AsyncPackets thread and only handles the text. Everything that reads the bot (security
    // check, chat filter, dispatch) is queued as ChatCommandKind::Incoming and runs in ProcessIncomingChat on the bot's own thread.
    std::string filtered = text;

    // pure string test; the INVITE security check itself runs in ProcessIncomingChat
    bool const inviteCheckDone = IsAllowedCommand(filtered);

    if (type == CHAT_MSG_ADDON)
        return;

    if (filtered.find("BOT\t") == 0) //Mangosbot has BOT prefix so we remove that.
        filtered = filtered.substr(4);
    else if (lang == LANG_ADDON) //Other addon messages should not command bots.
        return;

    if (type == CHAT_MSG_SYSTEM)
        return;

    if (filtered.find(sPlayerbotAIConfig.commandSeparator) != std::string::npos)
    {
        std::vector<std::string> commands;
        split(commands, filtered, sPlayerbotAIConfig.commandSeparator.c_str());
        for (std::vector<std::string>::iterator i = commands.begin(); i != commands.end(); ++i)
        {
            HandleCommand(type, *i, fromPlayer);
        }
        return;
    }

    if (!sPlayerbotAIConfig.commandPrefix.empty())
    {
        if (filtered.find(sPlayerbotAIConfig.commandPrefix) != 0)
            return;

        filtered = filtered.substr(sPlayerbotAIConfig.commandPrefix.size());
    }

    // reply channel of the sender: stored in the holder, applied by the bot thread when the command runs
    int32 replyChannel = -1;
    for (ChatChannelPrefix const& entry : kChatChannelPrefixes)
    {
        if (filtered.find(entry.prefix) == 0)
        {
            filtered = filtered.substr(3);
            replyChannel = int32(entry.channel);
            break;
        }
    }

    filtered = trim(filtered);
    ChatCommandHolder incoming(filtered, &fromPlayer, type, 0, ChatCommandKind::Incoming);
    incoming.SetReplyChannel(replyChannel);
    incoming.SetInviteCheckDone(inviteCheckDone);
    QueueChatCommand(incoming);
}

void PlayerbotAI::ProcessIncomingChat(uint32 type, std::string text, Player& fromPlayer, int32 replyChannel, bool inviteCheckDone)
{
    // twow-repo#563 part 3: bot thread (called from HandleCommands). The reads of the bot below used to run on the AsyncPackets thread.
    if (!inviteCheckDone && !GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE, type != CHAT_MSG_WHISPER, &fromPlayer))
        return;

    currentChat = replyChannel < 0 ? std::pair<ChatMsg, time_t>(CHAT_MSG_WHISPER, 0) : std::pair<ChatMsg, time_t>(ChatMsg(replyChannel), time(0) + 3);

    // directives and commands queued from here keep the sender's reply channel
    auto enqueue = [this, replyChannel](ChatCommandHolder holder)
    {
        holder.SetReplyChannel(replyChannel);
        QueueChatCommand(holder);
    };

    std::string filtered = chatFilter.Filter(text);
    if (filtered.empty())
        return;

    if (!IsAllowedCommand(filtered) && !GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, type != CHAT_MSG_WHISPER, &fromPlayer))
        return;

    // #354: the remote diagnostic reply used to run before the full check above.
    if (filtered.substr(0, 6) == "debug ")
    {
        std::string response = HandleRemoteCommand(filtered.substr(6));
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_ADDON, response.c_str(), LANG_ADDON,
                CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());
        sServerFacade.SendPacket(&fromPlayer, data);
        return;
    }

    if (type == CHAT_MSG_RAID_WARNING && filtered.find(bot->GetName()) != std::string::npos && filtered.find("award") == std::string::npos)
    {
        ChatCommandHolder cmd("warning", &fromPlayer, type);
        enqueue(cmd);
        return;
    }

    if ((filtered.size() > 2 && filtered.substr(0, 2) == "d ") || (filtered.size() > 3 && filtered.substr(0, 3) == "do "))
    {
        // twow-repo#563: queued, run by HandleCommands on the bot's thread (this function runs on the AsyncPackets thread).
        std::string action = filtered.substr(filtered.find(" ") + 1);
        enqueue(ChatCommandHolder(action, &fromPlayer, type, 0, ChatCommandKind::DoAction));
    }
    if (ChatHelper::parseValue("command", filtered).substr(0, 3) == "do ")
    {
        std::string action = ChatHelper::parseValue("command", filtered);
        action = action.substr(3);
        enqueue(ChatCommandHolder(action, &fromPlayer, type, 0, ChatCommandKind::DoAction));
    }
    else if (type != CHAT_MSG_WHISPER && filtered.size() > 6 && filtered.substr(0, 6) == "queue ")
    {
        // twow-repo#563 part 2: the group walk (bot->GetGroup, master) runs in HandleCommands on the bot's thread
        std::string remaining = filtered.substr(filtered.find(" ") + 1);
        enqueue(ChatCommandHolder(remaining, &fromPlayer, type, 0, ChatCommandKind::QueueWalk));
    }
    else if (filtered == "reset")
    {
        enqueue(ChatCommandHolder(filtered, &fromPlayer, type, 0, ChatCommandKind::Reset));   // twow-repo#563
    }
    else if (filtered == "logout")
    {
        // twow-repo#563 part 2: state check, reply and SetShouldLogOut run in HandleCommands on the bot's thread
        enqueue(ChatCommandHolder(filtered, &fromPlayer, type, 0, ChatCommandKind::Logout));
    }
    else if (filtered == "logout cancel")
    {
        // twow-repo#563: the state check and the cancel run in HandleCommands on the bot's thread.
        enqueue(ChatCommandHolder(filtered, &fromPlayer, type, 0, ChatCommandKind::LogoutCancel));
    }
    else if ((filtered.size() > 5) && (filtered.substr(0, 5) == "wait ") && (filtered.find("wait for attack") == std::string::npos))
    {
        // twow-repo#563 part 2: delay, isWaiting and the replies run in HandleCommands on the bot's thread
        std::string remaining = filtered.substr(filtered.find(" ") + 1);
        enqueue(ChatCommandHolder(remaining, &fromPlayer, type, 0, ChatCommandKind::Wait));
        return;
    }
    else
    {
        SC_LOG("chat-cmd queued bot=%s from=%s type=%u text='%s'",
               bot ? bot->GetName() : "(null)",
               fromPlayer.GetName(),
               (unsigned)type,
               filtered.c_str());
        ChatCommandHolder cmd(filtered, &fromPlayer, type);
        enqueue(cmd);
    }
}

void PlayerbotAI::HandleBotOutgoingPacket(const WorldPacket& packet)
{
    //if (packet.empty())
    //    return;

	switch (packet.GetOpcode())
	{
	case SMSG_QUESTGIVER_QUEST_COMPLETE:
	{
		// twow-repo#724 (logging only): Player::SendQuestReward writes the quest id first. Read here on the bot's thread (packet
		// inbox, before the quest book's snapshot); the book labels the quest turned_in when it left the log (repeatable quests are
		// never "rewarded" by Player::GetQuestRewardStatus).
		// twow-repo#640 TELE-01 Stage B (AiPlayerbot.Telemetry.Enable, default 0): a turn-in of the bot's hour (RewardQuest with
		// announce = true, the only RewardQuest that sends this packet; the bot's announce = false calls note it next to
		// NoteQuestRewarded, so one reward is noted once). Off: one config read. First in the case: the planner, quest book and
		// [QuestElite] blocks below are pinned in their order by their own contracts.
		if (sPlayerbotAIConfig.telemetryEnable && packet.size() >= 4)
		{
			WorldPacket p(packet);
			p.rpos(0);
			uint32 teleQuestId;
			p >> teleQuestId;
			TeleNoteTurnIn(teleQuestId);
		}
		// twow-repo#601 (AiPlayerbot.ActivityTrace.TurnIn, log only, default 0): the [QuestTurnIn] line of the packet reward source.
		// Player::SendQuestReward writes quest id, 0x03, xp, money (below max level; at max level 0 and the max-level money).
		// It checks the level after GiveXP: a turn-in that dings the cap sends xp 0 and the max-level money (core packet as is).
		// Off: one config read.
		if (sPlayerbotAIConfig.activityTraceTurnIn && packet.size() >= 16)
		{
			WorldPacket p(packet);
			p.rpos(0);
			uint32 traceQuestId, traceFlags, traceXp, traceMoney;
			p >> traceQuestId >> traceFlags >> traceXp >> traceMoney;
			TurnInTracePacket(traceQuestId, traceXp, static_cast<int32>(traceMoney));
		}
		// A3 step 3 planner P-2b (AiPlayerbot.Planner, default 0; OB-10 B2): the planner's own reward note, with or without a quest
		// book (the planner labels a repeatable quest that left the log quest_reward by it). Off: one config read.
		if (sPlayerbotAIConfig.planner && packet.size() >= 4)
		{
			WorldPacket p(packet);
			p.rpos(0);
			uint32 plannerQuestId;
			p >> plannerQuestId;
			plannerRewardNotes_.Note(plannerQuestId);
		}
		if (questBook_ && packet.size() >= 4)
		{
			WorldPacket p(packet);
			p.rpos(0);
			uint32 questId;
			p >> questId;
			questBook_->OnRewarded(questId);
		}
		// WS30-ELITE-QUEST-01 (QuestElite.Defer, default 0): the [QuestElite] reward line of the packet reward source (announce = true;
		// the announce = false sources call it next to NoteQuestRewarded). Off: one config read.
		if (sPlayerbotAIConfig.questEliteDefer && packet.size() >= 4)
		{
			WorldPacket p(packet);
			p.rpos(0);
			uint32 eliteQuestId;
			p >> eliteQuestId;
			NoteEliteQuestReward(eliteQuestId);
		}
		return;
	}
	case SMSG_SPELL_FAILURE:
	{
		WorldPacket p(packet);
		p.rpos(0);
		ObjectGuid casterGuid;
        p >> casterGuid.ReadAsPacked();
		if (casterGuid != bot->GetObjectGuid())
			return;

		uint32 spellId;
		p >> spellId;
		SpellInterrupted(spellId);
		return;
	}
	case SMSG_SPELL_DELAYED:
	{
		WorldPacket p(packet);
		p.rpos(0);
		ObjectGuid casterGuid;
        p >> casterGuid.ReadAsPacked();

		if (casterGuid != bot->GetObjectGuid())
			return;

		uint32 delaytime;
		p >> delaytime;
		if (delaytime <= 1000)
            IncreaseAIInternalUpdateDelay(delaytime);
		return;
	}
    case SMSG_EMOTE: // do not react to NPC emotes
    {
        WorldPacket p(packet);
        ObjectGuid source;
        uint32 emoteId;
        p.rpos(0);
        p >> emoteId >> source;
        if (source.IsPlayer())
            botOutgoingPacketHandlers.AddPacket(packet);

        return;
    }
    case SMSG_MESSAGECHAT: // do not react to self or if not ready to reply
    {
        if (!AllowActivity())
            return;

        WorldPacket p(packet);
#ifndef MANGOSBOT_ZERO
        if (!p.empty() && (p.GetOpcode() == SMSG_MESSAGECHAT || p.GetOpcode() == SMSG_GM_MESSAGECHAT))
#else
        if (!p.empty() && p.GetOpcode() == SMSG_MESSAGECHAT)
#endif
        {
            p.rpos(0);
            uint8 msgtype, chatTag;
            uint32 lang, textLen, unused;
            ObjectGuid guid1, guid2;
            std::string name, chanName, message;
            p >> msgtype >> lang;

            // filter msg type
            switch (msgtype)
            {
            case CHAT_MSG_CHANNEL:
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
#ifdef MANGOSBOT_TWO
            case CHAT_MSG_PARTY_LEADER:
#endif
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                break;
            default:
                return;
                break;
            }

#ifdef MANGOSBOT_ZERO
            switch (msgtype)
            {
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_YELL:
                p >> guid1 >> guid2;
                break;
            case CHAT_MSG_CHANNEL:
                p >> chanName >> unused >> guid1;
                break;
            default:
                p >> guid1;
                break;
            }

            if (guid1.IsEmpty() || p.size() > 0x1000)
                return;

            p >> textLen >> message >> chatTag;
#endif
#ifdef MANGOSBOT_ONE
            p >> guid1 >> unused;
            if (guid1.IsEmpty() || p.size() > 0x1000)
                return;

            switch (msgtype)
            {
            case CHAT_MSG_CHANNEL:
                p >> chanName;
                [[fallthrough]];
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                p >> guid2;
                p >> textLen >> message >> chatTag;
                break;
            default:
                break;
            }
#endif
#ifdef MANGOSBOT_TWO
            p >> guid1 >> unused;
            if (guid1.IsEmpty() || p.size() > 0x1000)
                return;

            if (p.GetOpcode() == SMSG_GM_MESSAGECHAT)
            {
                p >> textLen;
                p >> name;
            }

            switch (msgtype)
            {
            case CHAT_MSG_CHANNEL:
                p >> chanName;
                [[fallthrough]];
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_PARTY_LEADER:
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                p >> guid2;
                p >> textLen >> message >> chatTag;
                break;
            default:
                break;
            }
#endif

            bool isAiChat = sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3);

            if (m_recordIncommingMessages)
            {
                std::string recievedMessage = message;

                std::string senderName;
                if(!sObjectMgr.GetPlayerNameByGUID(guid1, senderName))
                    senderName = "unknown";

                std::string recievedChatType;

                //Add chat type prefix before recieved message. Ie. for Guilg "guild:".
                switch (msgtype)
                {
                    case CHAT_MSG_SAY:
                        recievedChatType = "says";
                        break;
                    case CHAT_MSG_YELL:
                        recievedChatType = "yells";
                        break;
                    case CHAT_MSG_PARTY:
                        recievedChatType = "party";
                        break;
#ifdef MANGOSBOT_TWO
                    case CHAT_MSG_PARTY_LEADER:
                        recievedChatType = "party leader";
                        break;
#endif
                    case CHAT_MSG_GUILD:
                        recievedChatType = "guild";
                        break;
                    case CHAT_MSG_OFFICER:
                        recievedChatType = "officer";
                        break;
                    case CHAT_MSG_WHISPER:
                        //Get player name for whisper and add "<whispe:" before message.
                        recievedChatType = "whispers";
                        break;
                    case CHAT_MSG_CHANNEL: //Channel needs channel name to be added as prefix, so we add "c:" before channel name.
                        recievedChatType = chanName;
                        break;
                    default:
                        break;
                }

                recievedMessage = "[" + senderName + "] " + recievedChatType + ": " + recievedMessage;

                m_recordedMessages.push_back(recievedMessage);
            }

            if (isAiChat && (lang == LANG_ADDON || message.find("d:") == 0))
                return;

            if (guid1 != bot->GetObjectGuid()) // do not reply to self
            {
                // try to always reply to real player
                time_t lastChat = GetAiObjectContext()->GetValue<time_t>("last said", "chat")->Get();
                bool isPaused = time(0) < lastChat;
                bool shouldReply = false;
                bool isFromFreeBot = false;
                sObjectMgr.GetPlayerNameByGUID(guid1, name);
                uint32 accountId = sObjectMgr.GetPlayerAccountIdByGUID(guid1);
                isFromFreeBot = sPlayerbotAIConfig.IsInRandomAccountList(accountId);
                if (!isFromFreeBot)
                {

                    isFromFreeBot = sPlayerbotAIConfig.IsFreeAltBot(guid1);

                    if (isFromFreeBot)
                    {
                        Player* player = sObjectMgr.GetPlayer(guid1);
                        if (player && IsRealPlayer(player))
                            isFromFreeBot = false;
                    }
                }

                bool isMentioned = message.find(bot->GetName()) != std::string::npos;
                

                ChatChannelSource chatChannelSource = GetChatChannelSource(bot, msgtype, chanName);

                if (!isAiChat || isFromFreeBot)
                {
                    // random bot speaks, chat CD
                    if ((isFromFreeBot || isAiChat) && isPaused)
                        return;

                    // BG: react only if mentioned or if not channel and real player spoke
                    if (bot->InBattleGround() && !(isMentioned || (msgtype != CHAT_MSG_CHANNEL && !isFromFreeBot)))
                        return;

                    if (HasRealPlayerMaster() && guid1 != GetMaster()->GetObjectGuid())
                        return;

                    if (lang == LANG_ADDON)
                        return;

                    if (boost::algorithm::istarts_with(message, sPlayerbotAIConfig.toxicLinksPrefix)
                        && (GetChatHelper()->ExtractAllItemIds(message).size() > 0 || GetChatHelper()->ExtractAllQuestIds(message).size() > 0)
                        && sPlayerbotAIConfig.toxicLinksRepliesChance)
                    {
                        if (urand(0, 50) > 0 || urand(1, 100) > sPlayerbotAIConfig.toxicLinksRepliesChance)
                        {
                            return;
                        }
                    }
                    else if ((GetChatHelper()->ExtractAllItemIds(message).count(19019) && sPlayerbotAIConfig.thunderfuryRepliesChance))
                    {
                        if (urand(0, 60) > 0 || urand(1, 100) > sPlayerbotAIConfig.thunderfuryRepliesChance)
                        {
                            return;
                        }
                    }
                    else
                    {
                        if (isFromFreeBot && urand(0, 20))
                            return;

                        if (msgtype == CHAT_MSG_GUILD && (!sPlayerbotAIConfig.guildRepliesRate || urand(1, 100) >= sPlayerbotAIConfig.guildRepliesRate))
                            return;

                        if (!isFromFreeBot)
                        {
                            if (!isMentioned && urand(0, 4))
                                return;
                        }
                        else
                        {
                            if (urand(0, 20 + 10 * isMentioned))
                                return;
                        }
                    }
                }

                MANGOS_ASSERT(!message.empty());     
                QueueChatResponse(msgtype, guid1, ObjectGuid(), message, chanName, name, isAiChat);
                GetAiObjectContext()->GetValue<time_t>("last said", "chat")->Set(time(0) + urand(5, 25));

                return;
            }

            if (isAiChat)
            {
                ChatChannelSource chatChannelSource = GetBotAI(bot)->GetChatChannelSource(bot, msgtype, chanName);

                std::string llmChannel;

                if (!sPlayerbotAIConfig.llmGlobalContext)
                    llmChannel = ((chatChannelSource == ChatChannelSource::SRC_WHISPER) ? name : std::to_string(chatChannelSource));

                AiObjectContext* context = aiObjectContext;
                std::string llmContext = AI_VALUE(std::string, "manual string::llmcontext" + llmChannel);
                llmContext = llmContext + " " + bot->GetName() + ":" + message;
                PlayerbotLLMInterface::LimitContext(llmContext, llmContext.size());
                SET_AI_VALUE(std::string, "manual string::llmcontext" + llmChannel, llmContext);
            }
        }

        return;
    }
    case SMSG_MOVE_KNOCK_BACK: // handle knockbacks
    {
        if (!sPlayerbotAIConfig.useKnockback || !HasPlayerNearby())
            return;

        WorldPacket p(packet);
        p.rpos(0);

        ObjectGuid guid;
        uint32 counter;
        float vcos, vsin, horizontalSpeed, verticalSpeed = 0.f;

        p >> guid.ReadAsPacked() >> counter >> vcos >> vsin >> horizontalSpeed >> verticalSpeed;
        verticalSpeed = -verticalSpeed;

        // stop casting
        InterruptSpell(false);

        // stop movement
        StopMoving();

        float timeToLand, distToLand, maxHeight;
        bool goodLanding = true;
        float angleRadian = (vsin > 0) ? acos(vcos) : -acos(vcos);
        float angle = angleRadian;
        std::vector<WorldPosition> path;
        WorldPosition dest_calculated = JumpAction::CalculateJumpParameters(WorldPosition(bot), bot, angle, verticalSpeed, horizontalSpeed, timeToLand, distToLand, maxHeight, goodLanding, path, 200.f);
        bool jumpInPlace = horizontalSpeed == 0.f;
        if (!dest_calculated)
        {
            sLog.outDetail("Knockback fail to calculate");
            return;
        }

        // set fall height for fall damage calculations
        bot->SetFallInformation(0, maxHeight);

        // fix height
        if (goodLanding)
        {
            float ox = dest_calculated.getX();
            float oy = dest_calculated.getY();
            float oz = dest_calculated.getZ();
            bot->UpdateAllowedPositionZ(ox, oy, oz);
            // set to fall after land if not at the ground
            if (fabs(oz - dest_calculated.getZ()) > 5.0f)
            {
                SetFallAfterJump();
            }
            else
            {
                dest_calculated = WorldPosition(dest_calculated.getMapId(), ox, oy, oz);
            }

        }
        else
            SetFallAfterJump();


        // add moveflags
#ifdef MANGOSBOT_ZERO
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_JUMPING);
        bot->m_movementInfo.AddMovementFlag(MOVEFLAG_BACKWARD);
#else
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_FALLING);
        bot->m_movementInfo.AddMovementFlag(MOVEFLAG_BACKWARD);
#endif

        // send ack
        WorldPacket ack(CMSG_MOVE_KNOCK_BACK_ACK);
        bot->m_movementInfo.jump.cosAngle = vcos;
        bot->m_movementInfo.jump.sinAngle = vsin;
        bot->m_movementInfo.jump.zspeed = -verticalSpeed;
        bot->m_movementInfo.jump.xyspeed = horizontalSpeed;
#ifdef MANGOSBOT_TWO
        ack << bot->GetObjectGuid().WriteAsPacked();
#else
        ack << bot->GetObjectGuid();
#endif
        ack << uint32(0);
        ack << bot->m_movementInfo;
        bot->GetSession()->HandleMoveKnockBackAck(ack);

        // write jump time
        uint32 curTime = sWorld.GetCurrentMSTime();
        jumpTime = curTime + sWorld.GetAverageDiff() + (uint32)(timeToLand * static_cast<uint32>(IN_MILLISECONDS)) + 1000;
        SetJumpDestination(dest_calculated);

        // set highest jump point to relocate
        WorldPosition highestPoint = dest_calculated;
        for (auto& point : path)
        {
            if (point.getZ() > highestPoint.getZ())
                highestPoint = point;
        }

        bot->Relocate(highestPoint.getX(), highestPoint.getY(), highestPoint.getZ());
        //bot->m_movementInfo.ChangePosition(dest_calculated.getX(), dest_calculated.getY(), dest_calculated.getZ(), bot->GetOrientation());
        sLog.outDetail("%s: KNOCKBACK x: %f, y: %f, z: %f, time: %f, dist: %f, maxHeight: %f inPlace: %u, landTime: %u", bot->GetName(), dest_calculated.getX(), dest_calculated.getY(), dest_calculated.getZ(), timeToLand, distToLand, maxHeight, jumpInPlace, jumpTime);
        return;
    }
	default:
		// log group invite arrivals so we
		// can verify the auto-accept handler fires. If we see this line in
		// the server log but no subsequent "AcceptInvitationAction" event,
		// the strategy/trigger is registered but the action isn't being
		// scheduled — points us at engine priority or trigger.Check() bugs.
		if (packet.GetOpcode() == SMSG_GROUP_INVITE) {
			SC_LOG("bot=%s received SMSG_GROUP_INVITE — queued for 'group invite' trigger",
			       bot ? bot->GetName() : "(null)");
		}
		// twow-repo#602 ROT-01 D0 (AiPlayerbot.Rotation.CastTrace): the server's answer to the bot's own casts, classic
		// layout u32 spell, u8 status (0 ok / 2 fail), u8 result. The packet still goes to its handler.
		if (sPlayerbotAIConfig.rotationCastTrace && packet.GetOpcode() == SMSG_CAST_RESULT && bot)
		{
			std::size_t const size = packet.size();
			uint32 const spellId = size >= 4 ? packet.read<uint32>(0) : 0;
			uint8 const status = size >= 5 ? packet.read<uint8>(4) : 0;
			uint8 const result = size >= 6 ? packet.read<uint8>(5) : 0;
			ai::rot_cast_rt::RecordServer(bot->getClass(), ai::cohort::InB(bot->GetGUIDLow()), spellId,
				ai::rot_cast::ServerCode(size, status, result));
			// twow-repo#602 ROT-01 U2 retest (AiPlayerbot.Rotation.CastFunnel, needs CastTrace): the funnel's server step.
			if (sPlayerbotAIConfig.rotationCastFunnel)
			{
				std::uint16_t const code = ai::rot_cast::ServerCode(size, status, result);
				ai::cast_funnel::Record(ai::cast_funnel::IndexOfId(spellId),
					ai::cast_funnel::ServerStage(code, ai::rot_cast::ResultOk, ai::rot_cast::ServerOther, ai::rot_cast::ServerShort), code);
			}
		}
		// twow-repo#602 ROT-01 f1 (AiPlayerbot.Rotation.ArcanePowerTrace, log only): a cast the server confirmed while Arcane Power is up.
		if (sPlayerbotAIConfig.rotationArcanePowerTrace && packet.GetOpcode() == SMSG_CAST_RESULT && bot && packet.size() >= 5)
			TraceArcanePowerServer(packet.read<uint32>(0), packet.read<uint8>(4) == 0);
		// twow-repo#333 M2-T (AiPlayerbot.ProfessionUse.Trace): an item the bot created (crafted or conjured) - the created flag of
		// SMSG_ITEM_PUSH_RESULT (ProfessionUsePolicy.h). Log only; the packet still goes to its handler.
		if (sPlayerbotAIConfig.professionUseTrace && packet.GetOpcode() == SMSG_ITEM_PUSH_RESULT && bot)
		{
			std::size_t const size = packet.size();
			bool const forBot = size >= ai::profession_use::kPushSize && packet.read<uint64>(0) == bot->GetObjectGuid().GetRawValue();
			uint32 const created = forBot ? packet.read<uint32>(ai::profession_use::kPushCreatedOffset) : 0;
			if (ai::profession_use::PushCreated(size, forBot, created))
			{
				uint32 const itemId = packet.read<uint32>(ai::profession_use::kPushItemOffset);
				uint32 const count = packet.read<uint32>(ai::profession_use::kPushCountOffset);
				ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);
				sLog.outBasic("[ProfCount] event=created bot=%u level=%u item=%u count=%u quality=%u class=%u subclass=%u conjured=%u signature=%u",
					bot->GetGUIDLow(), bot->GetLevel(), itemId, count, proto ? proto->Quality : 0, proto ? proto->Class : 0,
					proto ? proto->SubClass : 0, proto && proto->IsConjuredConsumable() ? 1 : 0, proto && proto->HasSignature() ? 1 : 0);
			}
		}
		// U1 (AiPlayerbot.Death.AcceptResurrectFirst, mode != 0): count offered resurrections in both cohorts (applied=0|1).
		if (sPlayerbotAIConfig.deathAcceptResurrectFirst && packet.GetOpcode() == SMSG_RESURRECT_REQUEST && bot)
		{
			resurrectOfferMs = std::max<uint32>(WorldTimer::getMSTime(), 1u);
			sLog.outBasic("[ResOffer] state=offered bot=%u applied=%u", bot->GetGUIDLow(),
				ai::cohort::Applies(sPlayerbotAIConfig.deathAcceptResurrectFirst, bot->GetGUIDLow()) ? 1u : 0u);
		}
		botOutgoingPacketHandlers.AddPacket(packet);
	}
}

void PlayerbotAI::WatchTeleportHold(uint32 holdMs)
{
    // twow-repo#333 finding 4 (TeleportCastPolicy.h): the caller found its teleport PREPARING in the generic slot (holdMs > 0).
    Spell* const spell = holdMs ? bot->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
    if (!spell)
    {
        ai::teleport_cast::Clear(teleportHold);
        return;
    }
    ai::teleport_cast::Arm(teleportHold, uint64(uintptr_t(spell)), spell->m_spellInfo->Id, WorldTimer::getMSTime(), holdMs);
}

void PlayerbotAI::SpellInterrupted(uint32 spellid)
{
    LastSpellCast& lastSpell = aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get();
    if (!spellid || lastSpell.id != spellid)
        return;

    time_t now = time(0);
    if (now <= lastSpell.time)
        return;

    uint32 castTimeSpent = 1000 * (now - lastSpell.time);
    uint32 globalCooldown = CalculateGlobalCooldown(lastSpell.id);
    if (castTimeSpent < globalCooldown)
        SetAIInternalUpdateDelay(globalCooldown - castTimeSpent);
    else
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.reactDelay);

    lastSpell.id = 0;
}

int32 PlayerbotAI::CalculateGlobalCooldown(uint32 spellid)
{
    if (!spellid)
        return 0;

    int32 globalCooldown = 0;
    SpellEntry const* spellEntry = sSpellTemplate.LookupEntry<SpellEntry>(spellid);
    if (spellEntry)
    {
        globalCooldown = spellEntry->StartRecoveryTime;
    }

    return globalCooldown > 0 ? globalCooldown : sPlayerbotAIConfig.reactDelay;
}

void PlayerbotAI::HandleMasterIncomingPacket(const WorldPacket& packet)
{
    masterIncomingPacketHandlers.AddPacket(packet);
}

void PlayerbotAI::HandleMasterOutgoingPacket(const WorldPacket& packet)
{
    masterOutgoingPacketHandlers.AddPacket(packet);
}

void PlayerbotAI::ChangeEngine(BotState type)
{
    Engine* engine = engines[(uint8)type];

    if (currentEngine != engine)
    {
        currentEngine = engine;
        currentState = type;
        ReInitCurrentEngine();

        switch (type)
        {
        case BotState::BOT_STATE_COMBAT:
            sLog.outDebug( "=== %s COMBAT ===", bot->GetName());
            break;
        case BotState::BOT_STATE_NON_COMBAT:
            sLog.outDebug( "=== %s NON-COMBAT ===", bot->GetName());
            break;
        case BotState::BOT_STATE_DEAD:
            sLog.outDebug( "=== %s DEAD ===", bot->GetName());
            break;
        case BotState::BOT_STATE_REACTION:
            sLog.outDebug("=== %s REACTION ===", bot->GetName());
            break;
        default: break;
        }
    }
}


void PlayerbotAI::DoNextAction(bool min)
{
    SC_PHASE("DoNextAction.entry", bot ? bot->GetName() : "(null)");
    if (!bot->IsInWorld() || bot->IsBeingTeleported() || (GetMaster() && GetMaster()->IsBeingTeleported()))
    {
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        return;
    }

    // if in combat but stuck with old data - clear targets
    SC_PHASE("DoNextAction.staleTargetCheck", bot ? bot->GetName() : "(null)");
    if (currentEngine == engines[(uint8)BotState::BOT_STATE_NON_COMBAT] && sServerFacade.IsInCombat(bot))
    {
        if (aiObjectContext->GetValue<Unit*>("current target")->Get() != NULL ||
            aiObjectContext->GetValue<ObjectGuid>("attack target")->Get() != ObjectGuid() ||
            aiObjectContext->GetValue<Unit*>("dps target")->Get() != NULL)
        {
            Reset();
        }
    }

    bool minimal = !AllowActivity();

    // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; AiPlayerbot.ActivityTrace.StuckReason, log only, default 0): the start of
    // this bot's newest non-combat pass and whether it is minimal, read only by the [StuckReason] line. Off: one config read.
    if (sPlayerbotAIConfig.activityTraceStuckReason && currentEngine == engines[(uint8)BotState::BOT_STATE_NON_COMBAT])
        stuckReasonPass = ai::stuck_reason::PassRecord{ WorldTimer::getMSTime(), uint8((minimal || min) ? 1 : 0), 1 };

    SC_PHASE("DoNextAction.engineDoNextAction", bot ? bot->GetName() : "(null)");
    Engine* const engine = currentEngine;
    bool const executed = engine->DoNextAction(NULL, 0, (minimal || min), bot->IsTaxiFlying());
    // twow-repo#541 (audit A17): read by UpdateAI only when AiPlayerbot.Perf.CombatIdleYield is on.
    combatIdleTick = !executed && engine == engines[(uint8)BotState::BOT_STATE_COMBAT] && currentEngine == engine;
    SC_PHASE("DoNextAction.afterEngine", bot ? bot->GetName() : "(null)");

    if (!bot->IsInWorld()) //Teleport out of bg
        return;

    if (minimal)
    {
        if (!MovementAction::MinimalMove(this) && !bot->isAFK() && !bot->InBattleGround() && !HasRealPlayerMaster())
            bot->ToggleAFK();

        SetAIInternalUpdateDelay(sPlayerbotAIConfig.passiveDelay);
        return;
    }
    else if (bot->isAFK())
        bot->ToggleAFK();


    Group *group = bot->GetGroup();

    // A test-harness login keeps its externally-assigned master. The two
    // self-heals below both fire on the harness setup (the GM driver is
    // deliberately neither a group member nor the group leader): the first
    // cleared the master and RESET STRATEGIES, the harness's react-delay
    // repair reinstated the master a tick later, and the pair ping-ponged
    // once per second on every run member (gdb backtrace 2026-08-24,
    // 500+ resets per bot in 8 minutes, action queue wiped each pass).
    bool const externallyManagedMaster =
        sRandomPlayerbotMgr.IsExternallyManaged(bot->GetGUIDLow());

    //Remove bot masters not in our group.
    if (!externallyManagedMaster && master && master != bot && !HasActivePlayerMaster() && (!group || group->GetLeaderGuid() != master->GetObjectGuid()))
    {
        master = IsRealPlayer() ? bot : nullptr;
        SetMaster(master);
        ResetStrategies();
    }

    // test BG master set
    if (!externallyManagedMaster && (!master || !HasActivePlayerMaster()) && group && !IsRealPlayer())
    {
        //Ideally we want to have the leader as master.
        Player* newMaster = GetGroupMaster();
        Player* playerMaster = nullptr;

        //Are there any non-bot players in the group?
        if (!newMaster || GetBotAI(newMaster))
            for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
            {
                Player* member = gref->getSource();

                if (!member)
                    continue;

                if (member == bot)
                    continue;

                if (member == newMaster)
                    continue;

                if (!member->IsInWorld())
                    continue;

                if (!member->IsInGroup(bot, true))
                    continue;

                //Do not make bots your master if they are nog group leader.
                if (GetBotAI(member) && !bot->InBattleGround())
                    continue;

                if (bot->InBattleGround())
                    continue;

                // same BG
                if (bot->InBattleGround() && bot->GetBattleGround()->GetTypeId() == BATTLEGROUND_AV && !GetBotAI(member) && member->InBattleGround() && bot->GetMapId() == member->GetMapId())
                {
                    // TODO disable move to objective if have master in bg
                    continue;

                    if (!group->SameSubGroup(bot, member))
                        continue;

                    if (member->GetLevel() < bot->GetLevel())
                        continue;

                    // follow real player only if he has more honor/arena points
                    bool isArena = false;
#ifndef MANGOSBOT_ZERO
                    if (bot->GetBattleGround()->IsArena())
                        isArena = true;
#endif
                    if (isArena)
                    {
                        if (group->IsLeader(member->GetObjectGuid()))
                        {
                            playerMaster = member;
                            break;
                        }
                        else
                            continue;
                    }
                    else
                    {
#ifndef MANGOSBOT_ZERO
                        uint32 honorpts = member->GetHonorPoints();
                        if (bot->GetHonorPoints() && honorpts < bot->GetHonorPoints())
                            continue;
#else
                        if (bot->GetHonorRankInfo().rank >= member->GetHonorRankInfo().rank)
                            continue;
#endif
                    }

                    playerMaster = member;
                    continue;
                }

                newMaster = member;
                break;
            }

        if (!newMaster && playerMaster)
        {
            newMaster = playerMaster;
        }

        if (newMaster && (!master || master != newMaster) && bot != newMaster)
        {
            master = newMaster;
            SetMaster(newMaster);
            ResetStrategies();

            if (sRandomPlayerbotMgr.IsFreeBot(bot))
            {
                std::string defaultMovementStrategy = GetDefaultMovementStrategy();
                ChangeStrategy("+" + defaultMovementStrategy, BotState::BOT_STATE_NON_COMBAT);
            }

            if (GetMaster() == GetGroupMaster())
            {
                TellPlayer(master, BOT_TEXT("hello_follow"));
            }
            else
            {
                TellPlayer(master, BOT_TEXT("hello"));
            }
        }
    }

    // fix bots in BG not having proper strategies
#ifdef MANGOSBOT_ZERO
    if (bot->InBattleGround() && !HasStrategy("battleground", BotState::BOT_STATE_NON_COMBAT))
        ResetStrategies();
#else
    if ((bot->InBattleGround() && (!bot->IsBeingTeleported() && !bot->InArena()) && !HasStrategy("battleground", BotState::BOT_STATE_NON_COMBAT)) || ((!bot->IsBeingTeleported()&&bot->InArena()) && !HasStrategy("arena", BotState::BOT_STATE_NON_COMBAT)))
        ResetStrategies();
#endif

    if (master && master->IsInWorld())
	{
		if (master->m_movementInfo.HasMovementFlag(MOVEFLAG_WALK_MODE) && sServerFacade.GetDistance2d(bot, master) < 20.0f) bot->m_movementInfo.AddMovementFlag(MOVEFLAG_WALK_MODE);
		else bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_WALK_MODE);

        if (master->IsSitState() && aiInternalUpdateDelay < 1000)
        {
            if (!sServerFacade.isMoving(bot) && sServerFacade.GetDistance2d(bot, master) < 10.0f)
                bot->SetStandState(UNIT_STAND_STATE_SIT);
        }
        else if (aiInternalUpdateDelay < 1000)
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        if (!group && sRandomPlayerbotMgr.IsFreeBot(bot) && !IsRealPlayer())
        {
            GetBotAI(bot)->SetMaster(nullptr);
        }
	}
	else if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_WALK_MODE)) bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_WALK_MODE);
    else if ((aiInternalUpdateDelay < 1000) && bot->IsSitState()) bot->SetStandState(UNIT_STAND_STATE_STAND);

#ifndef MANGOSBOT_ZERO
    if (bot->IsFlying() && !bot->IsFreeFlying())
    {
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING2);
#endif
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_CAN_FLY))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_CAN_FLY);
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);
    }
#endif

    if (bot->IsTaxiFlying())
    {
        return;
    }
}

void PlayerbotAI::ReInitCurrentEngine()
{
    InterruptSpell();
    // twow-repo#541 (L0, AiPlayerbot.BotUpdateTrace): the cost of this rebuild as "S:engine init <us>" in the engine
    // trace, so a combat-entry Init shows up in [BotUpdateSlow]. Off: no clock read, no entry.
    bool const traceInit = sPlayerbotAIConfig.botUpdateTrace;
    std::uint64_t const initStartUs = traceInit ? ai::bot_update::NowUs() : 0;
    currentEngine->Init();
    if (traceInit)
        currentEngine->TraceNote("S:engine init %lluus", (unsigned long long)ai::bot_update::SinceUs(initStartUs));
}

void PlayerbotAI::ChangeStrategy(const std::string& names, BotState type)
{
    // twow-repo#541 (audit A21, AiPlayerbot.Perf.LazyEngineInit): with the switch on, an engine that is neither the
    // running one nor the reaction engine takes the new strategy set at once but rebuilds its triggers only when it is
    // activated (ChangeEngine/Reset(true) call Init() anyway; Engine::DoNextAction catches Reset(false)). The reaction
    // engine runs its triggers next to the current one (ReactionEngine::FindReaction) and the running engine defers to
    // the end of its walk as before, so both stay eager. !engine->initMode comes first: a half-built AI (constructor
    // before currentEngine/reactionEngine are set, ResetStrategies) never reads the pointers. Switch off = as before.
    if(type == BotState::BOT_STATE_ALL)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            Engine* engine = engines[i];
            if (engine)
            {
                engine->ChangeStrategy(names, sPlayerbotAIConfig.perfLazyEngineInit && !engine->initMode && engine != currentEngine && engine != reactionEngine);
            }
        }
    }
    else
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            engine->ChangeStrategy(names, sPlayerbotAIConfig.perfLazyEngineInit && !engine->initMode && engine != currentEngine && engine != reactionEngine);
        }
    }
}

void PlayerbotAI::PrintStrategies(Player* requester, BotState type)
{
    if (type == BotState::BOT_STATE_ALL)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            Engine* engine = engines[i];
            if (engine)
            {
                engine->PrintStrategies(requester, BotStateToString(BotState(i)));
            }
        }
    }
    else
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            engine->PrintStrategies(requester, BotStateToString(type));
        }
    }
}

void PlayerbotAI::ClearStrategies(BotState type)
{
    if (type == BotState::BOT_STATE_ALL)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            Engine* engine = engines[i];
            if (engine)
            {
                engine->removeAllStrategies();
            }
        }
    }
    else
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            engine->removeAllStrategies();
        }
    }
}

std::list<std::string_view> PlayerbotAI::GetStrategies(BotState type)
{
    // Can't get all strategies for all engines
    if (type != BotState::BOT_STATE_ALL)
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            return engine->GetStrategies();
        }
    }

    return std::list<std::string_view>();
}

bool PlayerbotAI::CanDoSpecificAction(const std::string& name, bool isUseful, bool isPossible)
{
    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        Engine* engine = engines[i];
        if(engine)
        {
            if(engine->CanExecuteAction(name, isUseful, isPossible))
            {
                return true;
            }
        }
    }

    return false;
}

bool PlayerbotAI::DoSpecificAction(const std::string& name, Event event, bool silent)
{
    Player* requester = event.getOwner();
    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        Engine* engine = engines[i];
        if(engine)
        {
            ActionResult res = engine->ExecuteAction(name, event);
            switch (res)
            {
                case ACTION_RESULT_OK:
                {
                    if (!silent)
                    {
                        PlaySound(TEXTEMOTE_NOD);
                    }

                    return true;
                }

                case ACTION_RESULT_IMPOSSIBLE:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": impossible";
                        TellError(requester, out.str());
                        PlaySound(TEXTEMOTE_NO);
                    }

                    return false;
                }

                case ACTION_RESULT_USELESS:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": useless";
                        TellError(requester, out.str());
                        PlaySound(TEXTEMOTE_NO);
                    }

                    return false;
                }

                case ACTION_RESULT_FAILED:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": failed";
                        TellError(requester, out.str());
                    }

                    return false;
                }

                default:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": unknown action";
                        TellError(requester, out.str());
                    }

                    return false;
                }
            }
        }
        else
        {
            if (!silent)
            {
                std::ostringstream out;
                out << name << ": engine not ready";
                TellError(requester, out.str());
            }
        }
    }

    return false;
}

bool PlayerbotAI::PlaySound(uint32 emote)
{
    if (EmotesTextSoundEntry const* soundEntry = FindTextSoundEmoteFor(emote, bot->getRace(), bot->getGender()))
    {
        bot->PlayDistanceSound(soundEntry->SoundId);
        return true;
    }

    return false;
}

bool PlayerbotAI::PlayEmote(uint32 emote)
{
    WorldPacket data(SMSG_TEXT_EMOTE);
    data << (TextEmotes)emote;
    data << urand(0, EmoteAction::GetNumberOfEmoteVariants((TextEmotes)emote, bot->getRace(), bot->getGender()) - 1);
    data << ((master && (sServerFacade.GetDistance2d(bot, master) < 30.0f) && urand(0, 1)) ? master->GetObjectGuid() : (bot->GetSelectionGuid() && urand(0, 1)) ? bot->GetSelectionGuid() : ObjectGuid());
    bot->GetSession()->HandleTextEmoteOpcode(data);

    return false;
}

bool PlayerbotAI::ContainsStrategy(StrategyType type)
{
    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        if(engines[i])
        {
            if (engines[i]->ContainsStrategy(type))
            {
                return true;
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasStrategy(const std::string& name, BotState type)
{
    // Can't check the strategy for all engines at once
    if(type != BotState::BOT_STATE_ALL)
    {
        const uint8 typeIndex = (uint8)type;
        if (engines[typeIndex])
        {
            return engines[typeIndex]->HasStrategy(name);
        }
    }

    return false;
}

void PlayerbotAI::ResetStrategies(bool autoLoad)
{
    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        engines[i]->initMode = true;
        engines[i]->removeAllStrategies();
    }

    AiFactory::AddDefaultCombatStrategies(bot, this, engines[(uint8)BotState::BOT_STATE_COMBAT]);
    AiFactory::AddDefaultNonCombatStrategies(bot, this, engines[(uint8)BotState::BOT_STATE_NON_COMBAT]);
    AiFactory::AddDefaultDeadStrategies(bot, this, engines[(uint8)BotState::BOT_STATE_DEAD]);
    AiFactory::AddDefaultReactionStrategies(bot, this, reactionEngine);
    if (autoLoad && HasPlayerRelation()) sPlayerbotDbStore.Load(this);

    // A role handed out by the dungeon finder wins over both the talent spec
    // and the stored strategy set - hence applied last. addStrategy() drops the
    // sibling spec strategy by itself and does nothing for classes that cannot
    // fill the role, so a mage stays a mage.
    if (m_forcedRole)
    {
        char const* roleStrategy = m_forcedRole == 1 ? "tank" : (m_forcedRole == 2 ? "heal" : "dps");
        engines[(uint8)BotState::BOT_STATE_COMBAT]->addStrategy(roleStrategy);
        engines[(uint8)BotState::BOT_STATE_NON_COMBAT]->addStrategy(roleStrategy);
        sLog.outBasic("LFT: %s strategies rebuilt as %s", bot->GetName(), roleStrategy);
    }

    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        engines[i]->initMode = false;
        engines[i]->Init();
    }

    // twow-repo#602 ROT-01 D0 (AiPlayerbot.Rotation.CastTrace): [RotRole] when the bot's strategy set, spec tab or forced
    // role changed since its last line (also called from the World thread while the maps are idle).
    if (sPlayerbotAIConfig.rotationCastTrace)
    {
        std::string const combatList = engines[(uint8)BotState::BOT_STATE_COMBAT]->ListStrategies();
        std::string const nonCombatList = engines[(uint8)BotState::BOT_STATE_NON_COMBAT]->ListStrategies();
        int const tab = AiFactory::GetPlayerSpecTab(bot);
        int const majority = AiFactory::GetPlayerMajorityTab(bot);   // twow-repo#602 R06a: a majority flip is a new line
        uint64 const signature = uint64(std::hash<std::string>()(combatList)) ^
            (uint64(std::hash<std::string>()(nonCombatList)) * 0xC2B2AE3D27D4EB4FULL) ^
            (uint64(uint8(tab)) << 40) ^ (uint64(m_forcedRole) << 48) ^ (uint64(uint8(majority)) << 56);
        uint32 const guid = bot->GetGUIDLow();
        uint32 suppressed = 0;
        if (ai::rot_cast_rt::RoleLineDue(guid, signature, uint32(time(nullptr)), suppressed))
            sLog.outBasic("%s", ai::rot_cast::FormatRoleLine(guid, bot->GetName(), bot->getClass(), bot->GetLevel(),
                ai::cohort::Letter(guid), tab, majority, AiFactory::GetPremadePathName(bot), IsTank(bot), IsHeal(bot), m_forcedRole,
                sRandomPlayerbotMgr.IsFreeBot(bot), sRandomPlayerbotMgr.IsPersistentRosterMember(guid), autoLoad, suppressed,
                combatList, nonCombatList).c_str());
    }
}

bool PlayerbotAI::IsRanged(Player* player, bool inGroup)
{
    PlayerbotAI* botAi = GetBotAIOnMapOf(bot, player);   // twow-repo#697: another region's bot is not read
    if (botAi)
    {
        bool isRanged = botAi->ContainsStrategy(STRATEGY_TYPE_RANGED);
        if (inGroup || isRanged)
            return isRanged;
    }

    switch (player->getClass())
    {
    case CLASS_PALADIN:
    case CLASS_WARRIOR:
    case CLASS_ROGUE:
#ifdef MANGOSBOT_TWO
    case CLASS_DEATH_KNIGHT:
#endif
        return false;
    case CLASS_DRUID:
        return !HasAnyAuraOf(player, "cat form", "bear form", "dire bear form", NULL);
    }
    return true;
}

bool PlayerbotAI::IsMelee(Player* player, bool inGroup)
{
    return !IsRanged(player, inGroup);
}

namespace
{
death_loop::Settings DeathLoopSettings()
{
    death_loop::Settings settings;
    settings.maxDeaths = sPlayerbotAIConfig.deathLoopMaxDeaths;
    settings.windowSeconds = sPlayerbotAIConfig.deathLoopWindowSeconds;
    settings.radius = sPlayerbotAIConfig.deathLoopRadius;
    return settings;
}
}

void PlayerbotAI::RecordDeathForLoop()
{
    death_loop::Death death;
    death.atSeconds = uint32(time(nullptr));
    death.mapId = bot->GetMapId();
    death.x = bot->GetPositionX();
    death.y = bot->GetPositionY();
    death_loop::Record(recentDeaths, death, DeathLoopSettings());

    // twow-repo#541 A39 (AiPlayerbot.DeathLoop.Escape): a death in an area of the hostile faction (guards) is a
    // loop at once; a death soon after an evacuation means the evacuation did not break the loop.
    if (sPlayerbotAIConfig.deathLoopEscape)
    {
        // twow-repo#629 G1 (AiPlayerbot.DeathLoop.HostileAreaOutsideDungeons): not inside a dungeon (DeathLoopPolicy.h).
        Map const* map = bot->FindMap();
        lastDeathHostileArea = death_loop::HostileAreaDeath(WorldPosition(bot).isEnemyHomeZoneFor(bot->GetTeam()),
            map && map->IsDungeon(), sPlayerbotAIConfig.deathLoopHostileAreaOutsideDungeons);
        if (lastDeathHostileArea)
            death_loop::EscapeCounter(death_loop::EscapeHostileDeath).fetch_add(1, std::memory_order_relaxed);
        if (death_loop::RepeatAfterEscape(death.atSeconds, lastDeathLoopEscapeAt, sPlayerbotAIConfig.deathLoopWindowSeconds))
            death_loop::EscapeCounter(death_loop::EscapeRepeat).fetch_add(1, std::memory_order_relaxed);
    }

    // twow-repo#601/#602 G2 (AiPlayerbot.DeathLoop.FarEscape): the latest death is the loop centre of an escape; a death
    // soon after a revive close to it extends the short life streak (DeathLoopPolicy.h). A bot led by a real player follows its
    // player: no streak (OB-10 review of #702).
    if (ai::cohort::Applies(sPlayerbotAIConfig.deathLoopFarEscape, bot->GetGUIDLow()) && !HasRealPlayerMaster())
    {
        lastLoopDeath = death;
        lastLoopDeathZone = bot->GetZoneId();
        uint32 const aliveSeconds = shortLife.reviveAt && death.atSeconds >= shortLife.reviveAt ? death.atSeconds - shortLife.reviveAt : 0;
        if (death_loop::RecordShortLifeDeath(shortLife, death.atSeconds, death.mapId, death.x, death.y, sPlayerbotAIConfig.deathLoopRadius))
            sLog.outBasic("[DeathLoop] state=short_life guid=%u level=%u map=%u zone=%u deaths=%u alive_s=%u max_alive_s=%u radius=%.0f",
                bot->GetGUIDLow(), bot->GetLevel(), death.mapId, lastLoopDeathZone, shortLife.streak, aliveSeconds,
                death_loop::ShortLifeSeconds, sPlayerbotAIConfig.deathLoopRadius);
    }
}

void PlayerbotAI::RecordReviveForLoop()
{
    if (ai::cohort::Applies(sPlayerbotAIConfig.deathLoopFarEscape, bot->GetGUIDLow()) && !HasRealPlayerMaster())
        death_loop::RecordRevive(shortLife, uint32(time(nullptr)), bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY());
}

bool PlayerbotAI::GetLatestLoopDeath(death_loop::Death& death, uint32& zoneId) const
{
    if (!lastLoopDeath.atSeconds)
        return false;
    death = lastLoopDeath;
    zoneId = lastLoopDeathZone;
    return true;
}

// P2 planner review 282711fa section 3 (OB-10 e8ed76b9; AiPlayerbot.ActivityTrace.DeathContext, default 0): the [DeathContext] line,
// called from OnDeath on the bot's own thread (the same UpdateAI pass as Supervisor::Tick). It reads this bot, units on its own map
// (GetUnit), its own supervisor plan, quest templates and the published band table, and writes nothing but the log line.
void PlayerbotAI::LogDeathContext()
{
    AiObjectContext* context = GetAiObjectContext();
    ai::death_context::Fields f;
    f.bot = bot->GetGUIDLow();
    f.name = bot->GetName();
    f.epoch = static_cast<unsigned long long>(time(nullptr));
    f.level = bot->GetLevel();
    uint32 const nextXp = bot->GetUInt32Value(PLAYER_NEXT_LEVEL_XP);
    f.xpPct = nextXp ? uint32(uint64(bot->GetUInt32Value(PLAYER_XP)) * 100u / nextXp) : 0u;
    f.cohort = ai::cohort::Letter(f.bot);
    f.map = bot->GetMapId();
    bot->GetZoneAndAreaId(f.zone, f.area);
    f.x = bot->GetPositionX();
    f.y = bot->GetPositionY();
    f.z = bot->GetPositionZ();

    // The killer (DeathContextPolicy.h KillerOf): the units of the fight as deaths.csv merges them (live victims, then the fresh
    // snapshot, never the current target), each looked up once on the bot's map.
    Unit* const target = AI_VALUE(Unit*, "current target");
    std::list<ObjectGuid> const targets = AI_VALUE_LAZY(std::list<ObjectGuid>, "all targets");
    std::vector<uint64> live;
    for (ObjectGuid const& guid : targets)
        if (Unit* unit = guid.IsCreature() ? GetUnit(guid) : nullptr; unit && unit->GetVictim() == bot)
            live.push_back(guid.GetRawValue());
    std::vector<uint64> const addGuids = ai::death_adds::MergeAdds(live, deathAdds, ai::death_adds::Fresh(deathAdds, WorldTimer::getMSTime()),
        target ? target->GetObjectGuid().GetRawValue() : 0);
    std::vector<Unit*> addUnits;
    std::vector<ai::death_context::UnitFacts> addFacts;
    for (uint64 const guid : addGuids)
    {
        Unit* const unit = GetUnit(ObjectGuid(guid));
        if (!unit)
            continue;
        ai::death_context::UnitFacts facts;
        facts.present = true;
        facts.alive = unit->IsAlive();
        facts.level = unit->GetLevel();
        addUnits.push_back(unit);
        addFacts.push_back(facts);
        if (!facts.alive)
            continue;
        ++f.attackers;
        f.addsMaxLevel = std::max(f.addsMaxLevel, facts.level);
        Creature const* const creature = dynamic_cast<Creature const*>(unit);
        if (creature && creature->GetCreatureInfo() && ai::death_context::EliteRank(creature->GetCreatureInfo()->Rank))
            ++f.addsElite;
    }
    ai::death_context::UnitFacts targetFacts;
    if (target)
    {
        targetFacts.present = true;
        targetFacts.alive = target->IsAlive();
        targetFacts.level = target->GetLevel();
        if (targetFacts.alive)
            ++f.attackers;
    }
    ai::death_context::KillerPick const pick = ai::death_context::KillerOf(targetFacts, addFacts.data(), addFacts.size());
    f.src = pick.src;
    Unit* const killer = pick.src == ai::death_context::KillerSrc::Add ? addUnits[pick.addIndex] :
        pick.src == ai::death_context::KillerSrc::None ? nullptr : target;
    if (killer)
    {
        f.killerEntry = killer->GetTypeId() == TYPEID_UNIT ? killer->GetEntry() : 0u;
        f.killerLow = killer->GetGUIDLow();
        f.killerPlayer = killer->GetTypeId() == TYPEID_PLAYER;
        f.killerLevel = killer->GetLevel();
        Creature const* const creature = dynamic_cast<Creature const*>(killer);
        f.killerRank = creature && creature->GetCreatureInfo() ? uint32(creature->GetCreatureInfo()->Rank) : 0u;
        f.killerElite = creature && ai::death_context::EliteRank(f.killerRank);
        f.killerAlive = killer->IsAlive();
        f.killerHpPct = uint32(killer->GetHealthPercent());
    }

    // The travel target as it is before OnDeathAtDestination below expires it.
    if (TravelTarget* const travel = AI_VALUE(TravelTarget*, "travel target"))
    {
        f.travelStatus = uint32(travel->GetStatus());
        if (TravelDestination const* const dest = travel->GetDestination())
        {
            f.travelPurpose = uint32(dest->GetPurpose());
            f.travelEntry = dest->GetEntry();
            if (QuestTravelDestination const* const quest = dynamic_cast<QuestTravelDestination const*>(dest))
                f.travelQuest = quest->GetQuestId();
        }
    }

    // The planner (own supervisor; GetSupervisor never creates one): the pick, the last plan's tier and the supervisor mode.
    if (ai::supervisor::Supervisor* const sup = GetSupervisor())
    {
        ai::planner::PlanState const& plan = sup->Plan();
        ai::planner::Pick const& planPick = plan.pick;
        f.planHas = planPick.has;
        if (planPick.has)
        {
            f.planKind = ai::planner::KindName(planPick.kind);
            f.planQuest = planPick.questId;
            f.planDest = planPick.destKey;
            f.planZone = planPick.zone;
            f.planAgeS = planPick.sinceMs ? uint32(WorldTimer::getMSTime() - planPick.sinceMs) / 1000u : 0u;
            f.planForced = planPick.forced;
        }
        f.planTier = ai::death_context::TierText(plan.lastTier);
        f.mode = ai::supervisor::ModeName(sup->CurrentMode());
    }

    // The quest: the planner's pick, else the travel target's; its level against the bot level.
    f.questId = f.planQuest ? f.planQuest : f.travelQuest;
    if (f.questId)
        if (Quest const* const quest = sObjectMgr.GetQuestTemplate(f.questId))
        {
            f.questLevel = int32(quest->GetQuestLevel());
            f.questMin = quest->GetMinLevel();
            f.questDelta = ai::death_context::QuestDelta(f.questLevel, f.level);
        }

    // The bot's band row by the planner's own key and level rule (the planner stays the one band table reader).
    if (ai::band_table::Row const* const row = ai::planner_shadow::BandRowOf(bot))
    {
        f.bandMin = row->minLevel;
        f.bandMax = row->maxLevel;
        f.bandZone = row->zoneId;
        f.bandMob = row->mobLevel;
    }

    char line[ai::death_context::LineMax];
    int const n = ai::death_context::Format(f, line, sizeof(line));
    if (n > 0 && std::size_t(n) < sizeof(line))
        sLog.outBasic("%s", line);
}

void PlayerbotAI::RecordDeathForSeries()
{
    // Roster bots on their own only; a bot led by a real player follows its player.
    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || HasRealPlayerMaster())
        return;

    uint32 const now = uint32(time(nullptr));
    if (deathSeries.Record(now))
        sLog.outBasic("[DeathSeries] state=cautious bot=%u level=%u deaths=%u window_s=%u minutes=%u map=%u zone=%u",
            bot->GetGUIDLow(), bot->GetLevel(), uint32(deathSeries.deaths.size()), ai::death_series::WindowSeconds,
            ai::death_series::CautiousSeconds / 60, bot->GetMapId(), bot->GetZoneId());

    // A death without a killer on the way to / at a gathering destination
    // counts for the whole purpose (Shanie: fatigue on the way to fishing spots).
    bool const hasTarget = aiObjectContext->GetValue<Unit*>("current target")->Get() != nullptr;
    uint32 const attackers = aiObjectContext->GetValue<uint8>("my attacker count")->Get();
    if (!ai::death_series::IsEnvironmentalDeath(hasTarget, attackers))
        return;

    TravelTarget* target = aiObjectContext->GetValue<TravelTarget*>("travel target")->Get();
    if (!target || !target->IsActiveForDeathAttribution() || !target->GetDestination())
        return;

    uint32 const gatherPurposes = uint32(TravelDestinationPurpose::GatherSkinning) | uint32(TravelDestinationPurpose::GatherMining) |
        uint32(TravelDestinationPurpose::GatherHerbalism) | uint32(TravelDestinationPurpose::GatherFishing);
    uint32 const purpose = uint32(target->GetDestination()->GetPurpose()) & gatherPurposes;
    if (purpose && gatherDeaths.RecordEnvironmentalDeath(purpose, now))
        sLog.outBasic("[DeathSeries] state=purpose_suppressed bot=%u level=%u purpose=%u minutes=%u map=%u zone=%u",
            bot->GetGUIDLow(), bot->GetLevel(), purpose, ai::death_series::PurposeSuppressSeconds / 60,
            bot->GetMapId(), bot->GetZoneId());
}

// twow-repo#575 (PATH-01 F4, AiPlayerbot.CustomRaceStartZones, option B): the straight walk to the island machine crossed the
// scorpid field around the spirit healer (wave-0 A/B: 89 of 110 scorpid deaths carried 41169). The travel graph knows the
// way round it (v3 dropped the link through the field, v3.3 adds the lumber-yard node 1861): one spline = a navmesh path
// from the bot to its nearest node, then the route's stored walk-link points (complete links only), run like A20's
// precomputed path. Unitless A* (no hearthstone / portal stubs, no node writes beyond getRoute's own); the shared graph lock
// is held only while the points are copied. False: no graph walk - the caller walks straight as before, and one
// machine_walk_fallback line (at most every 10 minutes per bot) names why.
bool PlayerbotAI::WalkToMachineByGraph(float x, float y, float z, uint32 now)
{
    namespace sz = ai::start_zone;
    if (!sz::UsesGraphWalk(sPlayerbotAIConfig.customRaceStartZones, bot->GetDistance(x, y, z)))
        return false;
    // The walk dispatched before is still on its way (another movement replaced it: re-plan).
    if (now < machineWalkUntil && bot->IsMoving() && bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
        return true;

    auto fallback = [&](char const* reason)
    {
        if (now >= machineWalkFallbackLog)
        {
            machineWalkFallbackLog = now + 600;
            sLog.outBasic("[Travel] state=machine_walk_fallback bot=%u level=%u reason=%s", bot->GetGUIDLow(), bot->GetLevel(), reason);
        }
        return false;
    };

    WorldPosition const botPos(bot);
    WorldPosition const machinePos(bot->GetMapId(), x, y, z);
    std::vector<WorldPosition> route;
    WorldPosition firstNode;
    uint32 routeNodes = 0;
    {
        std::shared_lock<std::shared_timed_mutex> graphLock(sTravelNodeMap.m_nMapMtx, std::defer_lock);
        if (!graphLock.try_lock_for(std::chrono::milliseconds(50)))
            return fallback("lock");
        std::vector<TravelNode*> const goals = sTravelNodeMap.getNodes(machinePos, sz::GraphWalkMachineNodeYards);
        std::vector<TravelNode*> const starts = sTravelNodeMap.getNodes(botPos, sz::GraphWalkStartYards);
        if (goals.empty() || starts.empty())
            return fallback("no_node");
        if (starts.front() == goals.front())
            return fallback("at_machine_node");
        firstNode = *starts.front()->getPosition();
        TravelNodeRoute nodeRoute = sTravelNodeMap.getRoute(starts.front(), goals.front(), nullptr);
        std::vector<TravelNode*> const& nodes = nodeRoute.getNodes();
        for (size_t i = 0; i + 1 < nodes.size(); ++i)
        {
            auto const link = nodes[i]->getPaths()->find(nodes[i + 1]);
            if (link == nodes[i]->getPaths()->end() || link->second.getPathType() != TravelNodePathType::walk ||
                !link->second.getComplete())
                return fallback("link");
            std::vector<WorldPosition> const points = link->second.getPath();
            if (points.empty())
                return fallback("link");
            route.insert(route.end(), route.empty() ? points.begin() : std::next(points.begin()), points.end());
        }
        routeNodes = uint32(nodes.size());
        if (route.size() < 2)
            return fallback("no_route");
    }

#ifdef MANGOSBOT_ZERO
    // From the bot to the first node on the navmesh (nothing to add when it stands at the node).
    std::vector<G3D::Vector3> pointPath;
    if (botPos.distance(firstNode) > sz::GraphWalkNodeReach)
    {
        PathFinder prefix(bot);
        prefix.calculate(firstNode.getX(), firstNode.getY(), firstNode.getZ());
        if (!(prefix.getPathType() & PATHFIND_NORMAL) || prefix.getPath().size() < 2)
            return fallback("prefix");
        pointPath.assign(prefix.getPath().begin(), prefix.getPath().end());
        pointPath.pop_back();   // the node itself is the route's first point
    }
    else
        pointPath.push_back(G3D::Vector3(botPos.getX(), botPos.getY(), botPos.getZ()));
    float prefixLength = 0.0f;
    for (std::size_t i = 1; i < pointPath.size(); ++i)
        prefixLength += (pointPath[i] - pointPath[i - 1]).length();
    std::vector<G3D::Vector3> const routePoints = WorldPosition().toPointsArray(route);
    std::size_t const routeStart = pointPath.size();
    pointPath.insert(pointPath.end(), routePoints.begin(), routePoints.end());
    for (std::size_t i = routeStart; i < pointPath.size(); ++i)
        bot->UpdateAllowedPositionZ(pointPath[i].x, pointPath[i].y, pointPath[i].z);
    float const length = prefixLength + WorldPosition().getPathLength(route);
    float const speed = std::max(bot->GetSpeed(MOVE_RUN), 1.0f);
    bot->GetMotionMaster()->MovePoint(0, x, y, z, MOVE_RUN_MODE | MOVE_PATHFINDING, pointPath, false, false);
    machineWalkUntil = now + uint32(length / speed) + 10;
    sLog.outBasic("[Travel] state=machine_walk bot=%u level=%u nodes=%u points=%u yd=%.0f", bot->GetGUIDLow(), bot->GetLevel(),
        routeNodes, uint32(pointPath.size()), length);
    return true;
#else
    return fallback("build");
#endif
}

void PlayerbotAI::UpdateTankPathDiag(uint32 now)
{
    if (now - tankPathLastSample < ai::tank_path_diag::SampleSeconds)
        return;
    tankPathLastSample = now;

    bool const on = HasStrategy("tank rogue", BotState::BOT_STATE_COMBAT) || HasStrategy("tank shaman", BotState::BOT_STATE_COMBAT);
    tankPathOn = on;
    // The first time per session only: a strategy reset that drops and re-adds
    // the tank strategy neither logs again nor clears the running window.
    if (on && !tankPathWindow.start)
    {
        tankPathWindow.Restart(now);
        sLog.outBasic("[TankPath] state=on bot=%u name=%s class=%u level=%u strategy=%s map=%u zone=%u",
            bot->GetGUIDLow(), bot->GetName(), uint32(bot->getClass()), bot->GetLevel(),
            bot->getClass() == CLASS_ROGUE ? "tank rogue" : "tank shaman", bot->GetMapId(), bot->GetZoneId());
    }
    if (!tankPathOn)
        return;

    bool holdsAggro = false;
    bool const combat = bot->IsInCombat();
    if (combat)
    {
        for (Unit* attacker : bot->getAttackers())
        {
            if (attacker && attacker->GetVictim() == bot)
            {
                holdsAggro = true;
                break;
            }
        }
    }
    tankPathWindow.Sample(combat, holdsAggro);

    if (!tankPathWindow.Due(now))
        return;

    // Only in a group or an instance - that is where a tank has to tank.
    Group* const group = bot->GetGroup();
    if (group || bot->GetMap()->IsDungeon())
        sLog.outBasic("[TankPath] state=summary bot=%u level=%u group=%u group_size=%u map=%u instance=%u pulls=%u combat_s=%u aggro_held_pct=%u taunts=%u deaths=%u",
            bot->GetGUIDLow(), bot->GetLevel(), group ? 1u : 0u, group ? uint32(group->GetMembersCount()) : 0u,
            bot->GetMapId(), bot->GetInstanceId(), tankPathWindow.pulls, tankPathWindow.combatSamples * ai::tank_path_diag::SampleSeconds,
            tankPathWindow.AggroPercent(), tankPathWindow.taunts, tankPathWindow.deaths);
    tankPathWindow.Restart(now);
}

// twow-repo#602 T3 (AiPlayerbot.CombatRule.TankTargetTrace; design DESIGN-TANKTARGETTRACE-v0.2, OB-10 05.12.2026). Log only: the
// bot's own group-fight episode. Edges from the active engine (every way out of a fight: OnCombatEnded, death, the Reset path).
// Reads only this bot, its own hostile references and the mobs on them (same Map), and its group's member list.
void PlayerbotAI::UpdateTankTargetTrace(uint32 now)
{
    ai::tank_target::BotFight& tt = tankTargetFight;
    if (!sPlayerbotAIConfig.combatRuleTankTargetTrace)
    {
        if (tt.sampledIn)
        {
            tt.sampledIn = false;
            tt.inFight.store(false, std::memory_order_release);
        }
        return;
    }
    if (now == tt.lastSample)
        return;
    tt.lastSample = now;

    bool const inCombat = currentEngine == engines[(uint8)BotState::BOT_STATE_COMBAT];
    Group* const group = bot->GetGroup();
    if (!tt.sampledIn)
    {
        if (!inCombat || !group)
            return;
        // Enter edge: a new episode.
        tt.cur = ai::tank_target::FightAcc();
        tt.cur.start = now;
        tt.cur.end = now;
        tt.cur.tank = HasStrategy("tank assist", BotState::BOT_STATE_COMBAT);
        tt.cur.priest = ai::combat_rule::HealerPriest(uint32(bot->getClass()), AiFactory::GetPlayerKitTab(bot));
        tt.cur.cohortB = ai::cohort::InB(bot->GetGUIDLow());
        tt.prevVictim = 0;
        tt.mobs.Clear();
        tt.sampledIn = true;
        tt.inFight.store(true, std::memory_order_release);
    }

    if (inCombat)
    {
        tt.cur.end = now;
        if (!tt.cur.tank || !group)
            return;
        ++tt.cur.tankS;
        // switch / switch_off: the tank's own victim changed after its first target of the fight.
        if (Unit* const victim = bot->GetVictim())
        {
            uint64 const victimGuid = victim->GetObjectGuid().GetRawValue();
            if (victimGuid != tt.prevVictim)
            {
                if (tt.prevVictim)
                {
                    ++tt.cur.switches;
                    Unit* const victimOfVictim = victim->GetVictim();
                    bool const onTank = victimOfVictim == bot;
                    bool const onMember = victimOfVictim && victimOfVictim->IsPlayer() && group->IsMember(victimOfVictim->GetObjectGuid());
                    if (!onTank && !onMember)
                        ++tt.cur.switchOff;
                }
                tt.prevVictim = victimGuid;
            }
        }
        // lost: a mob with the tank on its threat list that had the tank as victim and now has a group member, the tank alive and
        // within 30 yd of it.
        for (HostileReference* ref = sServerFacade.GetHostileRefManager(bot).getFirst(); ref; ref = ref->next())
        {
            Unit* const mob = ref->getSource()->getOwner();
            if (!mob)
                continue;
            Unit* const mobVictim = mob->GetVictim();
            uint64 const mobGuid = mob->GetObjectGuid().GetRawValue();
            if (mobVictim == bot)
                tt.mobs.NoteOnTank(mobGuid);
            else if (mobVictim && mobVictim->IsPlayer() && group->IsMember(mobVictim->GetObjectGuid()) && bot->IsAlive() &&
                     bot->GetDistance(mob) <= 30.0f && tt.mobs.NoteOnMember(mobGuid))
                ++tt.cur.lost;
        }
        return;
    }

    // Exit edge: publish the episode, then clear inFight (release) - members read the snapshot only after seeing inFight false.
    tt.cur.end = now;
    tt.last.Publish(tt.cur);
    tt.sampledIn = false;
    tt.inFight.store(false, std::memory_order_release);
    ai::tank_target::Global().exits.fetch_add(1, std::memory_order_relaxed);
    EmitTankTargetFight(now);
}

// The last member out writes the group fight's line. Members are read only on this Map object (GetBotAIOnMapOf) and only through
// their atomics (inFight acquire, then the snapshot); members on another Map are counted as off_map.
void PlayerbotAI::EmitTankTargetFight(uint32 now)
{
    ai::tank_target::Counters& c = ai::tank_target::Global();
    Group* const group = bot->GetGroup();
    ai::tank_target::FightAcc const self = tankTargetFight.last.Read();
    ai::tank_target::FightLine line;
    uint32 size = 0;
    uint32 sameMap = 0;
    uint32 offMap = 0;
    bool realPlayer = !sRandomPlayerbotMgr.IsFreeBot(bot) || HasRealPlayerMaster();
    if (group)
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            ++size;
            Player* const member = ref->getSource();
            if (!member || !SameMapObject(bot, member))
            {
                ++offMap;
                continue;
            }
            PlayerbotAI* const memberAi = GetBotAIOnMapOf(bot, member);
            if (!memberAi || !sRandomPlayerbotMgr.IsFreeBot(member))
            {
                realPlayer = true;
                continue;
            }
            ++sameMap;
            ai::tank_target::BotFight const& fight = memberAi->TankTargetFight();
            if (fight.inFight.load(std::memory_order_acquire))
                return;   // not the last one out: the member still in the fight writes the line
            ai::tank_target::FightAcc const episode = fight.last.Read();
            if (ai::tank_target::Overlaps(episode, self))
                line.Add(episode);
        }
    }

    c.ends.fetch_add(1, std::memory_order_relaxed);
    if (!group)
    {
        c.droppedDisband.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (realPlayer)
    {
        c.droppedRealPlayer.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!line.HasKit())
    {
        c.droppedNoKit.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!ai::tank_target::GlobalClaims().Claim(group->GetId(), line.start, now))
    {
        c.dedup.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    c.emitted.fetch_add(1, std::memory_order_relaxed);
    if (line.Mixed())
        c.mixed.fetch_add(1, std::memory_order_relaxed);
    if (offMap)
        c.offMapFights.fetch_add(1, std::memory_order_relaxed);
    sLog.outBasic("[CombatRule] part=TankTarget group=%u size=%u same_map=%u off_map=%u fighters=%u dur_s=%u tanks=%u/%u priests=%u/%u "
        "switch=%u/%u switch_off=%u/%u lost=%u/%u tank_s=%u/%u heal=%u/%u dmg=%u/%u mf_imp=%u/%u grp_deaths=%u mixed=%u map=%u",
        group->GetId(), size, sameMap, offMap, line.fighters, line.Duration(), line.tanks[0], line.tanks[1], line.priests[0],
        line.priests[1], line.switches[0], line.switches[1], line.switchOff[0], line.switchOff[1], line.lost[0], line.lost[1],
        line.tankS[0], line.tankS[1], line.heal[0], line.heal[1], line.dmg[0], line.dmg[1], line.mfImp[0], line.mfImp[1],
        line.grpDeaths, line.Mixed() ? 1u : 0u, bot->GetMapId());
}

void PlayerbotAI::NoteTankTargetImpossible(std::string const& actionName)
{
    if (tankTargetFight.sampledIn && tankTargetFight.cur.priest && actionName == "mind flay")
        ++tankTargetFight.cur.mfImp;
}

bool PlayerbotAI::IsInDeathLoop() const
{
    // twow-repo#541 A39: with DeathLoop.Escape a death among the hostile faction's guards needs no repeat.
    if (sPlayerbotAIConfig.deathLoopEscape && lastDeathHostileArea)
        return true;
    // twow-repo#601/#602 G2 (AiPlayerbot.DeathLoop.FarEscape): ShortLifeDeaths deaths in a row soon after a revive, the
    // latest within the window (a bot revived without the repop does not stay in the loop).
    if (death_loop::IsShortLifeLoop(shortLife) && uint32(time(nullptr)) - lastLoopDeath.atSeconds <= sPlayerbotAIConfig.deathLoopWindowSeconds &&
        ai::cohort::Applies(sPlayerbotAIConfig.deathLoopFarEscape, bot->GetGUIDLow()))
        return true;
    return death_loop::IsLoop(recentDeaths, uint32(time(nullptr)), DeathLoopSettings());
}

bool PlayerbotAI::IsTankFor(Player const* asker, Player* player, bool inGroup)
{
    PlayerbotAI* botAi = GetBotAIOnMapOf(asker, player);   // twow-repo#697: another region's bot is not read
    if (botAi)
    {
        bool isTank = botAi->ContainsStrategy(STRATEGY_TYPE_TANK);
        if (inGroup || isTank)
            return isTank;
    }

    BotRoles botRoles = AiFactory::GetPlayerRoles(player);

    return (botRoles & BOT_ROLE_TANK) != 0;
}

bool PlayerbotAI::IsHealFor(Player const* asker, Player* player, bool inGroup)
{
    PlayerbotAI* botAi = GetBotAIOnMapOf(asker, player);   // twow-repo#697: another region's bot is not read
    if (botAi)
    {
        bool isHeal = botAi->ContainsStrategy(STRATEGY_TYPE_HEAL);
        if (inGroup || isHeal)
            return isHeal;
    }

    BotRoles botRoles = AiFactory::GetPlayerRoles(player);

    return (botRoles & BOT_ROLE_HEALER) != 0;
}

namespace MaNGOS
{

    class UnitByGuidInRangeCheck
    {
    public:
        UnitByGuidInRangeCheck(WorldObject const* obj, ObjectGuid guid, float range) : i_obj(obj), i_range(range), i_guid(guid) {}
        WorldObject const& GetFocusObject() const { return *i_obj; }
        bool operator()(Unit* u)
        {
            return u->GetObjectGuid() == i_guid && i_obj->IsWithinDistInMap(u, i_range);
        }
    private:
        WorldObject const* i_obj;
        float i_range;
        ObjectGuid i_guid;
    };

    class GameObjectByGuidInRangeCheck
    {
    public:
        GameObjectByGuidInRangeCheck(WorldObject const* obj, ObjectGuid guid, float range) : i_obj(obj), i_range(range), i_guid(guid) {}
        WorldObject const& GetFocusObject() const { return *i_obj; }
        bool operator()(GameObject* u)
        {
            if (u && i_obj->IsWithinDistInMap(u, i_range) && sServerFacade.isSpawned(u) && u->GetGOInfo() && u->GetObjectGuid() == i_guid)
                return true;

            return false;
        }
    private:
        WorldObject const* i_obj;
        float i_range;
        ObjectGuid i_guid;
    };

};


Unit* PlayerbotAI::GetUnit(ObjectGuid guid)
{
    if (!guid)
        return NULL;

    // FindMap, not GetMap: GetMap asserts on a bot without a map and this
    // core's MANGOS_ASSERT throws, which killed the server from inside a
    // loot check while a bot was mid-teleport. The null test right below
    // has always been here - it just could never fire.
    Map* map = bot->FindMap();
    if (!map)
        return NULL;

    return sObjectAccessor.GetUnit(*bot, guid);
}

Unit* PlayerbotAI::GetUnit(CreatureDataPair const* creatureDataPair)
{
    if (!creatureDataPair)
        return NULL;

    ObjectGuid guid(HIGHGUID_UNIT, creatureDataPair->second.creature_id[0], creatureDataPair->first);

    if (!guid)
        return NULL;

    Map* map = sMapMgr.FindMap(creatureDataPair->second.position.mapid);

    if (!map)
        return NULL;

    return map->GetUnit(guid);
}


Creature* PlayerbotAI::GetCreature(ObjectGuid guid) const
{
    if (!guid)
        return NULL;

    // FindMap, not GetMap: GetMap asserts on a bot without a map and this
    // core's MANGOS_ASSERT throws, which killed the server from inside a
    // loot check while a bot was mid-teleport. The null test right below
    // has always been here - it just could never fire.
    Map* map = bot->FindMap();
    if (!map)
        return NULL;

    return map->GetCreature(guid);
}

Creature* PlayerbotAI::GetAnyTypeCreature(ObjectGuid guid) const
{
    if (!guid)
        return NULL;

    // FindMap, not GetMap: GetMap asserts on a bot without a map and this
    // core's MANGOS_ASSERT throws, which killed the server from inside a
    // loot check while a bot was mid-teleport. The null test right below
    // has always been here - it just could never fire.
    Map* map = bot->FindMap();
    if (!map)
        return NULL;

    return map->GetAnyTypeCreature(guid);
}

GameObject* PlayerbotAI::GetGameObject(ObjectGuid guid)
{
    if (!guid)
        return NULL;

    // FindMap, not GetMap: GetMap asserts on a bot without a map and this
    // core's MANGOS_ASSERT throws, which killed the server from inside a
    // loot check while a bot was mid-teleport. The null test right below
    // has always been here - it just could never fire.
    Map* map = bot->FindMap();
    if (!map)
        return NULL;

    return map->GetGameObject(guid);
}

GameObject* PlayerbotAI::GetGameObject(GameObjectDataPair const* gameObjectDataPair)
{
    if (!gameObjectDataPair)
        return NULL;

    ObjectGuid guid(HIGHGUID_GAMEOBJECT, gameObjectDataPair->second.id, gameObjectDataPair->first);

    if (!guid)
        return NULL;

    Map* map = sMapMgr.FindMap(gameObjectDataPair->second.position.mapid);

    if (!map)
        return NULL;

    return map->GetGameObject(guid);
}

WorldObject* PlayerbotAI::GetWorldObject(ObjectGuid guid)
{
    if (!guid)
        return NULL;

    // FindMap, not GetMap: GetMap asserts on a bot without a map and this
    // core's MANGOS_ASSERT throws, which killed the server from inside a
    // loot check while a bot was mid-teleport. The null test right below
    // has always been here - it just could never fire.
    Map* map = bot->FindMap();
    if (!map)
        return NULL;

    return map->GetWorldObject(guid);
}

std::vector<Player*> PlayerbotAI::GetPlayersInGroup()
{
    std::vector<Player*> members;

    Group* group = bot->GetGroup();

    if (!group)
        return members;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();

        if (GetBotAI(member) && !GetBotAI(member)->IsRealPlayer())
            continue;

        members.push_back(ref->getSource());
    }

    return members;
}

void PlayerbotAI::DropQuest(uint32 questIdToDrop, char const* reason)
{
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        if (questId == questIdToDrop)
        {
            if (Quest const* q = sObjectMgr.GetQuestTemplate(questIdToDrop))
                sPlayerbotAIConfig.logEvent(this, "QuestDropped", q->GetTitle(), std::to_string(questIdToDrop));
            sLog.outBasic("[QuestDrop] bot=%u level=%u quest=%u status=%u reason=%s",
                bot->GetGUIDLow(), bot->GetLevel(), questIdToDrop, uint32(status), reason);

            bot->SetQuestSlot(slot, 0);

            //We ignore unequippable quest items in this case, its' still be equipped
            bot->TakeQuestSourceItem(questId, false);

            bot->SetQuestStatus(questId, QUEST_STATUS_NONE);
            bot->getQuestStatusMap()[questId].m_rewarded = false;

            //TODO should probably also remove quest items?

            return;
        }
    }
}

std::vector<const Quest*> PlayerbotAI::GetAllCurrentQuests()
{
    std::vector<const Quest*> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        result.push_back(sObjectMgr.GetQuestTemplate(questId));
    }

    return result;
}

std::vector<const Quest*> PlayerbotAI::GetCurrentIncompleteQuests()
{
    std::vector<const Quest*> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        QuestStatus status = bot->GetQuestStatus(questId);
        if (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
        {
            result.push_back(sObjectMgr.GetQuestTemplate(questId));
        }
    }

    return result;
}

std::set<uint32> PlayerbotAI::GetAllCurrentQuestIds()
{
    std::set<uint32> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        result.insert(questId);
    }

    return result;
}

std::set<uint32> PlayerbotAI::GetCurrentIncompleteQuestIds()
{
    std::set<uint32> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        QuestStatus status = bot->GetQuestStatus(questId);
        if (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
        {
            result.insert(questId);
        }
    }

    return result;
}

const Quest* PlayerbotAI::GetCurrentIncompleteQuestWithId(uint32 pQuestId)
{
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        if (pQuestId == questId && status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
            return sObjectMgr.GetQuestTemplate(questId);
    }

    return nullptr;
}

bool PlayerbotAI::HasCurrentIncompleteQuestWithId(uint32 pQuestId)
{
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        if (pQuestId == questId && status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
            return true;
    }

    return false;
}

/*
* @return vector of pair<quest, count>
*/
std::vector<std::pair<const Quest*, uint32>> PlayerbotAI::GetCurrentQuestsRequiringItemId(uint32 itemId)
{
    std::vector<std::pair<const Quest*, uint32>> result;

    if (!itemId)
    {
        return result;
    }

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        const Quest* quest = sObjectMgr.GetQuestTemplate(questId);
        for (uint8 i = 0; i < std::size(quest->ReqItemId); ++i)
        {
            if (quest->ReqItemId[i] == itemId)
            {
                result.push_back(std::pair(quest, quest->ReqItemCount[i]));
                break;
            }
        }
    }

    return result;
}

const AreaTableEntry* PlayerbotAI::GetCurrentArea()
{
    return GetAreaEntryByAreaID(sServerFacade.GetAreaId(bot));
}

const AreaTableEntry* PlayerbotAI::GetCurrentZone()
{
    return GetAreaEntryByAreaID(sTerrainMgr.GetZoneId(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()));
}

/*
* @return localized area_name
*/
std::string PlayerbotAI::GetLocalizedAreaName(const AreaTableEntry* entry)
{
    // Penqle's area_name is single char* (no locale array).
    return entry && entry->area_name ? std::string(entry->area_name) : std::string();
}

bool PlayerbotAI::IsInCapitalCity()
{
    AreaTableEntry const* current_area = GetAreaEntryByAreaID(sServerFacade.GetAreaId(bot));
    if (!current_area)
    {
        return false;
    }
    return current_area->flags & AREA_FLAG_CAPITAL;
}

ChatChannelSource PlayerbotAI::GetChatChannelSource(Player* bot, uint32 type, std::string channelName)
{
    if (type == CHAT_MSG_CHANNEL)
    {
        if (channelName == "World")
        {
            return ChatChannelSource::SRC_WORLD;
        }
        else
        {
            ChannelMgr* cMgr = channelMgr(bot->GetTeam());
            if (!cMgr)
            {
                return ChatChannelSource::SRC_UNDEFINED;
            }

            const Channel* channel = cMgr->GetChannel(channelName, bot);

            if (channel)
            {
                switch (channel->GetChannelId())
                {
                case ChatChannelId::GENERAL:
                {
                    return ChatChannelSource::SRC_GENERAL;
                }
                case ChatChannelId::TRADE:
                {
                    return ChatChannelSource::SRC_TRADE;
                }
                case ChatChannelId::LOCAL_DEFENSE:
                {
                    return ChatChannelSource::SRC_LOCAL_DEFENSE;
                }
                case ChatChannelId::WORLD_DEFENSE:
                {
                    return ChatChannelSource::SRC_WORLD_DEFENSE;
                }
                case ChatChannelId::LOOKING_FOR_GROUP:
                {
                    return ChatChannelSource::SRC_LOOKING_FOR_GROUP;
                }
                case ChatChannelId::GUILD_RECRUITMENT:
                {
                    return ChatChannelSource::SRC_GUILD_RECRUITMENT;
                }
                default:
                    return ChatChannelSource::SRC_UNDEFINED;
                }
            }
        }
    }
    else
    {
        switch (type)
        {
        case CHAT_MSG_WHISPER:
        {
            return ChatChannelSource::SRC_WHISPER;
        }
        case CHAT_MSG_SAY:
        {
            return ChatChannelSource::SRC_SAY;
        }
        case CHAT_MSG_YELL:
        {
            return ChatChannelSource::SRC_YELL;
        }
        case CHAT_MSG_GUILD:
        {
            return ChatChannelSource::SRC_GUILD;
        }
        case CHAT_MSG_PARTY:
#ifdef MANGOSBOT_TWO
        case CHAT_MSG_PARTY_LEADER:
#endif
        {
            return ChatChannelSource::SRC_PARTY;
        }
        case CHAT_MSG_RAID:
        case CHAT_MSG_RAID_LEADER:
        {
            return ChatChannelSource::SRC_RAID;
        }
        case CHAT_MSG_EMOTE:
        {
            return ChatChannelSource::SRC_EMOTE;
        }
        case CHAT_MSG_TEXT_EMOTE:
        {
            return ChatChannelSource::SRC_TEXT_EMOTE;
        }
        default:
            return ChatChannelSource::SRC_UNDEFINED;
        }
    }

    return ChatChannelSource::SRC_UNDEFINED;
}

bool PlayerbotAI::SayToGuild(std::string msg, bool likePlayer)
{
    if (msg.empty())
    {
        return false;
    }

    if (bot->GetGuildId())
    {
        if (Guild* guild = sGuildMgr.GetGuildById(bot->GetGuildId()))
        {

            for (auto& player : sRandomPlayerbotMgr.GetPlayers())
            {
                if (player.second->GetGuildId() == bot->GetGuildId())
                {
                    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
                        sPlayerbotAIConfig.llmBotToBotChatChance))
                    {
                        WorldPacket packet_template(CMSG_MESSAGECHAT);

                        uint32 lang = LANG_UNIVERSAL;

                        packet_template << CHAT_MSG_GUILD;
                        packet_template << LANG_UNIVERSAL;
                        packet_template << msg;

                        std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

                        if (sPlayerbotAIConfig.botChatDirect)   // Hotfix 8.9 (#474): queued chat never arrived; default off
                            bot->GetSession()->HandleMessagechatOpcode(*packetPtr);
                        return true;
                    }
                    break;
                }
            }
            if (!guild->HasRankRight(bot->GetRank(), GR_RIGHT_GCHATSPEAK))
            {
                return false;
            }

            guild->BroadcastToGuild(bot->GetSession(), msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::IsOnChannel(Channel const* channel) const
{
    return channel && channel->IsOn(bot->GetObjectGuid());
}

bool PlayerbotAI::SayToWorld(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    Channel* worldChannel = cMgr->GetOrCreateChannel("World");
    if (!worldChannel)
        return false;

    if (!worldChannel->IsOn(bot->GetObjectGuid()))
        worldChannel->Join(bot->GetObjectGuid(), "");

    worldChannel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
    return true;
}

bool PlayerbotAI::SayToGeneral(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    AreaTableEntry const* current_zone = GetCurrentZone();
    if (!current_zone)
    {
        return false;
    }

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone
        if (channel && channel->GetChannelId() == ChatChannelId::GENERAL
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(current_zone)))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToTrade(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    //can only be used in major cities (bugged in TBC, players only join City versions if they logout/login within a city)
    if (!IsInCapitalCity())
    {
        return false;
    }

#ifndef MANGOSBOT_ZERO
    //Workaround for TBC - just reroute to General chat (if bot is in city)
    //Trade and GuildRecruitment channels are broken in TBC
    //Currently in magons TBC, if you switch zones, then you join "Trade - <zone>" and "GuildRecruitment - <zone>"
    //which is a core bug, should be "Trade - City" and "GuildRecruitment - City" in both 1.12 and TBC
    //but if you (actual player) logout in a city and log back in - you join "City" versions
    return SayToGeneral(msg);
#else
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        if (channel && channel->GetChannelId() == ChatChannelId::TRADE
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(GetAreaEntryByAreaID(ImportantAreaId::CITY))))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
#endif
}

bool PlayerbotAI::SayToLFG(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

#ifndef MANGOSBOT_ZERO
    //Workaround for TBC - just reroute to General chat
    //LFG requires to be joined in LFG queue, so no point in using it
    return SayToGeneral(msg);
#else
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone
        if (channel && channel->GetChannelId() == ChatChannelId::LOOKING_FOR_GROUP)
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
#endif
}

bool PlayerbotAI::SayToLocalDefense(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    AreaTableEntry const* current_zone = GetCurrentZone();
    if (!current_zone)
    {
        return false;
    }

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone
        if (channel && channel->GetChannelId() == ChatChannelId::LOCAL_DEFENSE
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(current_zone)))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToWorldDefense(std::string msg)
{
#ifdef MANGOSBOT_ZERO
    //check if 11 honor rank
    if (bot->GetHonorRankInfo().rank < 11)
    {
        return false;
    }
#endif
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        if (channel && channel->GetChannelId() == ChatChannelId::WORLD_DEFENSE)
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToGuildRecruitment(std::string msg)
{
    //check for bot's level? level 60?
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    //can only be used in major cities
    if (!IsInCapitalCity())
    {
        return false;
    }

#ifndef MANGOSBOT_ZERO
    //Workaround for TBC - just reroute to General chat (if bot is in city)
    //Trade and GuildRecruitment channels are broken in TBC
    //Currently in magons TBC, if you switch zones, then you join "Trade - <zone>" and "GuildRecruitment - <zone>"
    //which is a core bug, should be "Trade - City" and "GuildRecruitment - City" in both 1.12 and TBC
    //but if you (actual player) logout in a city and log back in - you join "City" versions
    return SayToGeneral(msg);
#else
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone (can only be used in major cities)
        if (channel && channel->GetChannelId() == ChatChannelId::GUILD_RECRUITMENT
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(GetAreaEntryByAreaID(ImportantAreaId::CITY))))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
#endif
}

bool PlayerbotAI::SayToParty(std::string msg, bool likePlayer)
{
    if (!bot->GetGroup())
    {
        return false;
    }

    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
        sPlayerbotAIConfig.llmBotToBotChatChance))
    {
        for (auto reciever : GetPlayersInGroup())
        {
            if (likePlayer || IsRealPlayer(reciever))
            {
                WorldPacket packet_template(CMSG_MESSAGECHAT);

                uint32 lang = LANG_UNIVERSAL;

                packet_template << CHAT_MSG_PARTY;
                packet_template << LANG_UNIVERSAL;
                packet_template << msg;

                std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

                if (sPlayerbotAIConfig.botChatDirect)   // Hotfix 8.9 (#474): queued chat never arrived; default off
                    bot->GetSession()->HandleMessagechatOpcode(*packetPtr);
                return true;
            }
        }
    }

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_PARTY, msg.c_str(), LANG_UNIVERSAL, CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());

    for (auto reciever : GetPlayersInGroup())
    {
        sServerFacade.SendPacket(reciever, data);
    }

    return true;
}

bool PlayerbotAI::SayToRaid(std::string msg)
{
    if (!bot->GetGroup() || !bot->GetGroup()->IsRaidGroup())
    {
        return false;
    }

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID, msg.c_str(), LANG_UNIVERSAL, CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());

    for (auto reciever : GetPlayersInGroup())
    {
        sServerFacade.SendPacket(reciever, data);
    }

    return true;
}

bool PlayerbotAI::Yell(std::string msg, bool likePlayer)
{
    uint32 lang = LANG_UNIVERSAL;
    if (bot->GetTeam() == ALLIANCE)
    {
        lang =  LANG_COMMON;
    }
    else
    {
        lang = LANG_ORCISH;
    }

    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
        sPlayerbotAIConfig.llmBotToBotChatChance))
    {
        if (likePlayer || this->HasPlayerNearby(sWorld.getConfig(CONFIG_FLOAT_LISTEN_RANGE_YELL)))
        {
            WorldPacket packet_template(CMSG_MESSAGECHAT);

            packet_template << CHAT_MSG_YELL;
            packet_template << lang;
            packet_template << msg;

            std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

            if (sPlayerbotAIConfig.botChatDirect)   // Hotfix 8.9 (#474): queued chat never arrived; default off
                bot->GetSession()->HandleMessagechatOpcode(*packetPtr);
            return true;
        }
    }

    bot->Yell(msg, lang);

    return true;
}

bool PlayerbotAI::Say(std::string msg, bool likePlayer)
{
    uint32 lang = LANG_UNIVERSAL;
    if (bot->GetTeam() == ALLIANCE)
    {
        lang =  LANG_COMMON;
    }
    else
    {
        lang = LANG_ORCISH;
    }

    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
        sPlayerbotAIConfig.llmBotToBotChatChance))
    {
        if (likePlayer || this->HasPlayerNearby(sWorld.getConfig(CONFIG_FLOAT_LISTEN_RANGE_SAY)))
        {

            WorldPacket packet_template(CMSG_MESSAGECHAT);

            packet_template << CHAT_MSG_SAY;
            packet_template << lang;
            packet_template << msg;

            std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

            if (sPlayerbotAIConfig.botChatDirect)   // Hotfix 8.9 (#474): queued chat never arrived; default off
                bot->GetSession()->HandleMessagechatOpcode(*packetPtr);
            return true;
        }
    }

    bot->Say(msg, lang);

    return true;
}

bool PlayerbotAI::Whisper(std::string msg, std::string receiverName, bool likePlayer)
{
    ObjectGuid receiver = sObjectMgr.GetPlayerGuidByName(receiverName);
    Player* rPlayer = sObjectMgr.GetPlayer(receiver);

    if (!rPlayer)
    {
        return false;
    }

    if (rPlayer == bot)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, msg.c_str(), LANG_UNIVERSAL, bot->GetChatTag(), bot->GetObjectGuid(), bot->GetName());
        rPlayer->GetSession()->SendPacket(data);

        return true;
    }

    if (bot->GetTeam() == ALLIANCE)
    {
        bot->Whisper(msg, LANG_COMMON, receiver);
    }
    else
    {
        bot->Whisper(msg, LANG_ORCISH, receiver);
    }

    return true;
}

bool PlayerbotAI::TellPlayerNoFacing(Player* player, std::string text, PlayerbotSecurityLevel securityLevel, bool isPrivate, bool noRepeat, bool ignoreSilent)
{
    if(!player)
        return false;

    if (!ignoreSilent && HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT))
        return false;

    time_t lastSaid = whispers[text];
    if (!noRepeat || !lastSaid || (time(0) - lastSaid) >= sPlayerbotAIConfig.repeatDelay / 1000)
    {
        whispers[text] = time(0);

        if (m_recordMessages)
        {
            m_recordedMessages.push_back(text);
        }

        std::vector<Player*> recievers;

        ChatMsg type = CHAT_MSG_SYSTEM;

        if (!isPrivate && bot->GetGroup())
        {
            recievers = GetPlayersInGroup();
            if(!recievers.empty())
            {
                type = bot->GetGroup()->IsRaidGroup() ? CHAT_MSG_RAID : CHAT_MSG_PARTY;
            }
        }

        if (type == CHAT_MSG_SYSTEM && HasRealPlayerMaster())
            type = CHAT_MSG_WHISPER;

        if (type == CHAT_MSG_SYSTEM && (sPlayerbotAIConfig.randomBotSayWithoutMaster || HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT)))
            type = CHAT_MSG_SAY;

        if (type == CHAT_MSG_SYSTEM && IsRealPlayer(player))
            type = CHAT_MSG_WHISPER;

        if ((sPlayerbotAIConfig.hasLog("chat_log.csv") && HasStrategy("debug log", BotState::BOT_STATE_NON_COMBAT)) || HasStrategy("debug logname", BotState::BOT_STATE_NON_COMBAT))
        {
            std::ostringstream out;
            out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
            out << bot->GetName() << ",";
            out << std::fixed << std::setprecision(2);

            out << std::to_string(bot->getRace()) << ",";
            out << std::to_string(bot->getClass()) << ",";
            float subLevel = GetLevelFloat();

            out << subLevel << ",";
            out << std::fixed << std::setprecision(2);
            WorldPosition(bot).printWKT(out);

            out << type << ",";
            out << text;

            if (HasStrategy("debug logname", BotState::BOT_STATE_NON_COMBAT))
            {
                std::string fileName = "chat_log_";
                fileName += bot->GetName();
                fileName += ".csv";
                if (!sPlayerbotAIConfig.isLogOpen(fileName))
                    sPlayerbotAIConfig.openLog(fileName, "a", true);
                sPlayerbotAIConfig.log(fileName, out.str().c_str());
            }
            else
                sPlayerbotAIConfig.log("chat_log.csv", out.str().c_str());
        }

        WorldPacket data;

        switch (type)
        {
            case CHAT_MSG_SAY:
            {
                bot->Say(text, (bot->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                return true;
            }

            case CHAT_MSG_RAID:
            {
                this->SayToRaid(text.c_str());

                return true;
            }
            case CHAT_MSG_PARTY:
            {
                SayToParty(text.c_str());

                return true;
            }

            case CHAT_MSG_WHISPER:
            {
                if (!IsTellAllowed(player, securityLevel))
                    return false;

                if (!HasRealPlayerMaster() && !IsRealPlayer(player))
                    return false;

                whispers[text] = time(0);

                if (currentChat.second >= time(0))
                   type = currentChat.first;

                if (type == CHAT_MSG_ADDON)
                {
                    text = "BOT\t" + text;

                    ChatHandler::BuildChatPacket(data, type == CHAT_MSG_ADDON ? CHAT_MSG_PARTY : type, text.c_str(), type == CHAT_MSG_ADDON ? LANG_ADDON : LANG_UNIVERSAL, CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());
                    sServerFacade.SendPacket(player, data);
                    return true;
                }

                this->Whisper(text, player->GetName());
                return true;
            }

            default:
                return true;
        }
    }

    return true;
}

bool PlayerbotAI::TellError(Player* player, std::string text, PlayerbotSecurityLevel securityLevel, bool ignoreSilent)
{
    if (!IsTellAllowed(player, securityLevel) || !IsSafe(player) || GetBotAI(player))
        return false;

    if (!ignoreSilent && HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT))
        return false;

    PlayerbotMgr* mgr = GetBotMgr(player);
    if (mgr) mgr->TellError(bot->GetName(), text);

    return false;
}

bool PlayerbotAI::IsTellAllowed(Player* player, PlayerbotSecurityLevel securityLevel)
{
    if (!player || player->IsBeingTeleported())
        return false;

    if (!GetSecurity()->CheckLevelFor(securityLevel, true, player))
        return false;

    if (sPlayerbotAIConfig.whisperDistance && !bot->GetGroup() && sRandomPlayerbotMgr.IsFreeBot(bot) &&
            player->GetSession()->GetSecurity() < SEC_GAMEMASTER &&
            (bot->GetMapId() != player->GetMapId() || sServerFacade.GetDistance2d(bot, player) > sPlayerbotAIConfig.whisperDistance))
        return false;

    return true;
}

bool PlayerbotAI::TellPlayer(Player* player, std::string text, PlayerbotSecurityLevel securityLevel, bool isPrivate, bool ignoreSilent)
{
    if (!TellPlayerNoFacing(player, text, securityLevel, isPrivate, ignoreSilent))
        return false;

    if (player && !player->IsBeingTeleported() && !sServerFacade.isMoving(bot) && !sServerFacade.IsInCombat(bot) && bot->GetMapId() == player->GetMapId() && !bot->IsTaxiFlying() && !bot->IsFlying())
    {
        if (!sServerFacade.IsInFront(bot, player, sPlayerbotAIConfig.sightDistance, EMOTE_ANGLE_IN_FRONT))
            sServerFacade.SetFacingTo(bot, player);

        bot->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
    }

    return true;
}

bool IsRealAura(Player* bot, Aura const* aura, Unit* unit)
{
    if (!aura)
        return false;

    if (!sServerFacade.IsHostileTo(unit, bot))
        return true;

    uint32 stacks = aura->GetStackAmount();
    if (stacks >= aura->GetSpellProto()->StackAmount)
        return true;

    if (aura->GetCaster() == bot || IsPositiveSpell(aura->GetSpellProto()) || aura->IsAreaAura())
        return true;

    return false;
}

bool PlayerbotAI::HasAura(std::string name, Unit* unit, bool maxStack, bool checkIsOwner, int maxAuraAmount, bool hasMyAura, int minDuration, int auraTypeId)
{
    if (!unit)
        return false;

    std::wstring wnamepart;

    std::vector<uint32> ids = chatHelper.SpellIds(name);

    if (ids.empty())
    {
        //sLog.outError("Please add %s to spell list", name.c_str());
        if (!Utf8toWStr(name, wnamepart))
            return 0;

        wstrToLower(wnamepart);
    }

    int auraAmount = 0;

	for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
	{
        if (auraTypeId != TOTAL_AURAS && auraType != auraTypeId)
            continue;

		Unit::AuraList const& auras = unit->GetAurasByType((AuraType)auraType);

        if (auras.empty())
            continue;

        for (Unit::AuraList::const_iterator i = auras.begin(); i != auras.end(); i++)
        {
            Aura* aura = *i;
            if (!aura)
                continue;

            if (ids.empty())
            {
                const std::string auraName = aura->GetSpellProto()->SpellName[0];
                if (auraName.empty() || auraName.length() != wnamepart.length() || !Utf8FitTo(auraName, wnamepart))
                    continue;
            }
            else
            {
                if (std::find(ids.begin(), ids.end(), aura->GetSpellProto()->Id) == ids.end())
                    continue;
            }

			if (IsRealAura(bot, aura, unit))
            {
                if (hasMyAura && aura->GetHolder())
                {
                    if (aura->GetHolder()->GetCasterGuid() == bot->GetObjectGuid())
                        return true;
                    else
                        continue;
                }

                if (checkIsOwner && aura->GetHolder())
                {
                    if (aura->GetHolder()->GetCasterGuid() != bot->GetObjectGuid())
                        continue;
                }

                uint32 maxStackAmount = aura->GetSpellProto()->StackAmount;
                uint32 maxProcCharges = aura->GetSpellProto()->procCharges;

                if (maxStack)
                {
                    if (maxStackAmount && aura->GetStackAmount() >= maxStackAmount)
                        auraAmount++;

                    if (maxProcCharges && aura->GetHolder()->GetAuraCharges() >= maxProcCharges)
                        auraAmount++;
                }
                else
                    auraAmount++;

                bool minDurationPassed = true;

                if (minDuration > 0)
                {
                    int32 auraDuration = aura->GetHolder()->GetAuraDuration();
                    minDurationPassed = minDuration <= auraDuration;
                }

                if (maxAuraAmount < 0 && minDurationPassed)
                    return auraAmount > 0;
            }
		}
    }

    if (maxAuraAmount >= 0)
    {
        return auraAmount == maxAuraAmount || (auraAmount > 0 && auraAmount <= maxAuraAmount);
    }

    return false;
}

bool PlayerbotAI::HasAura(uint32 spellId, Unit* unit, bool checkOwner)
{
    Aura* aura = GetAura(spellId, unit, checkOwner);
    return aura != nullptr;
}

Aura* PlayerbotAI::GetAura(uint32 spellId, Unit* unit, bool checkIsOwner)
{
    Aura* aura = nullptr;
    if (spellId != 0 && unit)
    {
        for (uint32 effect = EFFECT_INDEX_0; effect <= EFFECT_INDEX_2; effect++)
        {
            Aura* auraTmp = ((Unit*)unit)->GetAura(spellId, (SpellEffectIndex)effect);
            if (IsRealAura(bot, auraTmp, (Unit*)unit))
            {
                if (checkIsOwner)
                {
                    if (aura->GetHolder() && aura->GetHolder()->GetCasterGuid() == bot->GetObjectGuid())
                    {
                        aura = auraTmp;
                        break;
                    }
                }
                else
                {
                    aura = auraTmp;
                    break;
                }
            }
        }
    }

    return aura;
}

Aura* PlayerbotAI::GetAura(std::string name, Unit* unit, bool checkIsOwner)
{
    if (!name.empty() && unit)
    {
        std::wstring wnamepart;
        std::vector<uint32> ids = chatHelper.SpellIds(name);

        if (ids.empty())
        {
            //sLog.outError("Please add %s to spell list", name.c_str());
            if (!Utf8toWStr(name, wnamepart))
                return 0;

            wstrToLower(wnamepart);
        }

        for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
        {
            Unit::AuraList const& auras = unit->GetAurasByType((AuraType)auraType);

            if (auras.empty())
                continue;

            for (Unit::AuraList::const_iterator i = auras.begin(); i != auras.end(); i++)
            {
                Aura* aura = *i;
                if (!aura)
                    continue;

                if (ids.empty())
                {
                    const std::string auraName = aura->GetSpellProto()->SpellName[0];
                    if (auraName.empty() || auraName.length() != wnamepart.length() || !Utf8FitTo(auraName, wnamepart))
                        continue;
                }
                else
                {
                    if (std::find(ids.begin(), ids.end(), aura->GetSpellProto()->Id) == ids.end())
                        continue;
                }

                if (IsRealAura(bot, aura, unit))
                {
                    if (checkIsOwner && aura->GetHolder())
                    {
                        if (aura->GetHolder()->GetCasterGuid() == bot->GetObjectGuid())
                        {
                            return aura;
                        }
                    }
                    else
                    {
                        return aura;
                    }
                }
            }
        }
    }

    return nullptr;
}

std::vector<Aura*> PlayerbotAI::GetAuras(Unit* unit, bool allAuras, bool positive)
{
    std::vector<Aura*> outAuras;
    for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
    {
        Unit::AuraList const& auras = unit->GetAurasByType((AuraType)auraType);

        if (auras.empty())
            continue;

        for (Unit::AuraList::const_iterator i = auras.begin(); i != auras.end(); i++)
        {
            Aura* aura = *i;
            if (aura)
            {
                if (allAuras || (positive && aura->IsPositive()) || (!positive && !aura->IsPositive()))
                {
                    outAuras.push_back(aura);
                }
            }
        }
    }

    return outAuras;
}

bool PlayerbotAI::HasAnyAuraOf(Unit* player, ...)
{
    if (!player)
        return false;

    va_list vl;
    va_start(vl, player);

    const char* cur;
    do {
        cur = va_arg(vl, const char*);
        if (cur && HasAura(cur, player)) {
            va_end(vl);
            return true;
        }
    }
    while (cur);

    va_end(vl);
    return false;
}

bool PlayerbotAI::GetSpellRange(std::string name, float* maxRange, float* minRange)
{
    // Copied from Spell::GetMinMaxRange
    const uint32 spellId = aiObjectContext->GetValue<uint32>("spell id", name)->Get();
    if(spellId)
    {
        const SpellEntry* spellInfo = sServerFacade.LookupSpellInfo(spellId);
        if (spellInfo)
        {
            const SpellRangeEntry* spellRangeEntry = sServerFacade.LookupSpellRangeEntry(spellInfo->rangeIndex);
            if(spellRangeEntry)
            {
                float spellMinRange = 0.0f, spellMaxRange = 0.0f, rangeMod = 0.0f;
                if (spellRangeEntry->Flags & SPELL_RANGE_FLAG_MELEE)
                {
                    rangeMod = bot->GetCombinedCombatReach(bot, true, 0.f);
                }
                else
                {
                    float meleeRange = 0.0f;
                    if (spellRangeEntry->Flags & SPELL_RANGE_FLAG_RANGED)
                    {
                        meleeRange = bot->GetCombinedCombatReach(bot, true, 0.f);
                    }

                    spellMinRange = spellRangeEntry->minRange + meleeRange;
                    spellMaxRange = spellRangeEntry->maxRange;
                }

                if (spellInfo->HasAttribute(SPELL_ATTR_USES_RANGED_SLOT))
                {
                    if (Item* rangedWeapon = bot->GetWeaponForAttack(RANGED_ATTACK))
                    {
                        spellMaxRange *= rangedWeapon->GetProto()->RangedModRange * 0.01f;
                    }
                }

                if (Player* modOwner = bot->GetSpellModOwner())
                {
                    modOwner->ApplySpellMod(spellInfo->Id, SPELLMOD_RANGE, spellMaxRange);
                }

                spellMaxRange += rangeMod;

                if(maxRange)
                {
                    *maxRange = spellMaxRange;
                }

                if(minRange)
                {
                    *minRange = spellMinRange;
                }

                return true;
            }
        }
    }

    return false;
}

uint32 PlayerbotAI::GetSpellCastDuration(Spell* spell)
{
    uint32 spellDuration = 0;
    if(spell)
    {
        const SpellEntry* const pSpellInfo = spell->m_spellInfo;
        spellDuration = spell->GetCastTime();
        if (IsChanneledSpell(pSpellInfo))
        {
            int32 duration = GetSpellDuration(pSpellInfo);
            if (duration > 0)
            {
                spellDuration += duration;
            }
        }

        spellDuration = ceil(spellDuration);

        // fix Feign Death
        if (pSpellInfo->Id == 5384)
        {
            spellDuration = 1000;
        }
        // fix cannibalize
        else if (pSpellInfo->Id == 20577)
        {
            spellDuration = 10000;
        }

        uint32 globalCooldown = CalculateGlobalCooldown(pSpellInfo->Id);
        if (spellDuration < (int32)globalCooldown)
        {
            spellDuration = globalCooldown;
        }
    }

    return spellDuration + sPlayerbotAIConfig.reactDelay;
}

bool PlayerbotAI::HasSpell(std::string name) const
{
    return HasSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get());
}

bool PlayerbotAI::HasSpell(uint32 spellid) const
{
    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid))
    {
        return true;
    }
    else if (bot->HasSpell(spellid))
    {
        return true;
    }

    return false;
}

SpellCastResult PlayerbotAI::CheckSpellTargetAlignment(SpellEntry const* spellInfo, Unit* target)
{
    // Consider neutral spells (spells that are neither positive or negative (e.g. feign death, hunter traps, ...)
    bool neutralSpell;
    if (sPlayerbotAIConfig.perfStaticSpellLists)  // twow-repo#541 (audit A16): constant array, no per-call std::list
        neutralSpell = ai::spelllists::IsNeutralSpell(spellInfo->Id);
    else
    {
        const std::list<uint32> neutralSpells = { 1499, 5384, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
        neutralSpell = std::find(neutralSpells.begin(), neutralSpells.end(), spellInfo->Id) != neutralSpells.end();
    }
    if (neutralSpell)
        return SPELL_CAST_OK;

    const bool positiveSpell = IsPositiveSpell(spellInfo);
    if (positiveSpell && sServerFacade.IsHostileTo(bot, target))
        return SPELL_FAILED_TARGET_ENEMY;

    if (!positiveSpell && sServerFacade.IsFriendlyTo(bot, target))
        return SPELL_FAILED_TARGET_FRIENDLY;

    return SPELL_CAST_OK;
}

// twow-repo#602 (AiPlayerbot.Rotation.LosCacheMs, LosCachePolicy.h): one line-of-sight verdict per bot, kept for LosCacheMs, so the
// cast checks and the reach prerequisites of a pass do not ask the VMap about the same unseen target again and again.
bool PlayerbotAI::LosCacheGet(ObjectGuid guid, bool& inLos) const
{
    if (guid != losCacheGuid || !ai::los_cache::Fresh(sPlayerbotAIConfig.rotationLosCacheMs, WorldTimer::getMSTimeDiff(losCacheAt, WorldTimer::getMSTime())))
        return false;
    inLos = losCacheInLos;
    return true;
}

void PlayerbotAI::LosCacheSet(ObjectGuid guid, bool inLos)
{
    if (!sPlayerbotAIConfig.rotationLosCacheMs)
        return;
    losCacheGuid = guid;
    losCacheInLos = inLos;
    losCacheAt = WorldTimer::getMSTime();
}

bool PlayerbotAI::IsWithinLosCached(Unit* target)
{
    bool inLos = true;
    if (LosCacheGet(target->GetObjectGuid(), inLos))
        return inLos;
    inLos = bot->IsWithinLOSInMap(target, true);
    LosCacheSet(target->GetObjectGuid(), inLos);
    return inLos;
}

bool PlayerbotAI::CanCastSpell(std::string name, Unit* target, uint8 effectMask, Item* itemTarget, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    return CanCastSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get(), target, 0, true, itemTarget, ignoreRange, ignoreInCombat, ignoreMount, checkResult);
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit* target, uint8 effectMask, bool checkHasSpell, Item* itemTarget, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    if (!spellid)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid) && pet->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_CAST_OK;
        }

        return true;
    }

    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        // Spells that can be casted while out of control
        bool castableOutOfControl;
        if (sPlayerbotAIConfig.perfStaticSpellLists)  // twow-repo#541 (audit A16): constant array, no per-call std::list
            castableOutOfControl = ai::spelllists::IsCastableOutOfControl(spellid);
        else
        {
            const std::list<uint32> ignoreOutOfControllSpells = { 642, 1020, 1499, 1953, 7744, 11958, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
            castableOutOfControl = std::find(ignoreOutOfControllSpells.begin(), ignoreOutOfControllSpells.end(), spellid) != ignoreOutOfControllSpells.end();
        }
        if (!castableOutOfControl)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_NOT_IN_CONTROL;
            }

            return false;
        }
    }

    if (!target)
        target = bot;

    if (checkHasSpell && !HasSpell(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!bot->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_READY;
        }

        return false;
    }

	SpellEntry const *spellInfo = sServerFacade.LookupSpellInfo(spellid);
	if (!spellInfo)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    // already active next melee swing spell
    if (IsNextMeleeSwingSpell(spellInfo))
    {
        Spell* autorepeatSpell = bot->GetCurrentSpell(CURRENT_MELEE_SPELL);
        if (autorepeatSpell)
        {
            if (autorepeatSpell->m_spellInfo->Id == spellInfo->Id)
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_SPELL_IN_PROGRESS;
                }

                return false;
            }
        }
    }

	if (!itemTarget)
	{
        // Consider neutral spells (spells that are neither positive or negative (e.g. feign death, hunter traps, ...)
        bool neutralSpell;
        if (sPlayerbotAIConfig.perfStaticSpellLists)  // twow-repo#541 (audit A16): constant array, no per-call std::list
            neutralSpell = ai::spelllists::IsNeutralSpell(spellid);
        else
        {
            const std::list<uint32> neutralSpells = { 1499, 5384, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
            neutralSpell = std::find(neutralSpells.begin(), neutralSpells.end(), spellid) != neutralSpells.end();
        }
        if(!neutralSpell)
        {
            const bool positiveSpell = IsPositiveSpell(spellInfo);
            if (positiveSpell && sServerFacade.IsHostileTo(bot, target))
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_TARGET_ENEMY;
                }

                return false;
            }

            if (!positiveSpell && sServerFacade.IsFriendlyTo(bot, target))
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_TARGET_FRIENDLY;
                }
                
                return false;
            }
        }

        bool damage = false;
        for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
        {
            // direct damage
            if (spellInfo->Effect[(SpellEffectIndex)i] == SPELL_EFFECT_SCHOOL_DAMAGE)
            {
                damage = true;
                break;
            }
            // periodic damage
            if (spellInfo->Effect[(SpellEffectIndex)i] == SPELL_EFFECT_APPLY_AURA && spellInfo->EffectBasePoints[i] >= 0)
            {
                if (spellInfo->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_DAMAGE)
                {
                    damage = true;
                    break;
                }
            }
        }

        if (!damage)
        {
            for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
            {
                bool immune = target->IsImmuneToSpellEffect(spellInfo, (SpellEffectIndex)i, false);
                if (immune)
                {
                    if (checkResult)
                    {
                        *checkResult = SPELL_FAILED_IMMUNE;
                    }

                    return false;
                }
            }
        }

        if (!ignoreRange && bot != target && sServerFacade.GetDistance2d(bot, target) > sPlayerbotAIConfig.sightDistance)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_OUT_OF_RANGE;
            }

            return false;
        }
	}

	ObjectGuid oldSel = bot->GetSelectionGuid();
	//bot->SetSelectionGuid(target->GetObjectGuid());
	Spell *spell = new Spell(bot, spellInfo, false);

    spell->m_targets.setUnitTarget(target);
    spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get());
    spell->m_targets.setItemTarget(spell->GetCastItem());

    // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): Arcane Power start and casts while it is up. The verdict is
    // taken here on the same Spell; it is applied after CheckCast, so the #541 block and its single restore stay as they are.
    bool const arcanePowerGuardBlocks = sPlayerbotAIConfig.rotationArcanePowerManaGuard && ArcanePowerGuardBlocks(spellInfo, spell);

    // twow-repo#541 (audit A33, AiPlayerbot.CanCastSpell.CheckPower): CheckCast below compares the power
    // against m_powerCost, which only Spell::prepare fills, so here it is 0 and every cost passes.
    // Cost exactly as prepare computes it: the same Spell (SPELLMOD_COST incl. Clearcasting and
    // Inner Focus), then every mod charge that computation dropped is handed back. Done BEFORE
    // CheckCast so only cost mods are restored and CheckCast sees the state it sees today.
    ai::spellpower::PowerVerdict powerVerdict = ai::spellpower::PowerVerdict::Unchecked;
    if (checkHasSpell && sPlayerbotAIConfig.canCastSpellChecksPower)
    {
        uint32 powerCost = Spell::CalculatePowerCost(spellInfo, bot, spell, spell->GetCastItem());
        bot->RestoreSpellMods(spell);
        if (bot->HasOption(PLAYER_CHEAT_NO_POWER))
            powerCost = 0;

        bool const healthCost = spellInfo->powerType == POWER_HEALTH;
        bool const knownPowerType = spellInfo->powerType < MAX_POWERS;
        powerVerdict = ai::spellpower::Evaluate(spell->GetCastItem() != nullptr, healthCost, knownPowerType, powerCost,
            bot->GetHealth(), knownPowerType ? bot->GetPower(Powers(spellInfo->powerType)) : 0);
    }

    SpellCastResult result = spell->CheckCast(true);
    delete spell;
	//if (oldSel)
	//	bot->SetSelectionGuid(oldSel);

    if (checkResult)
    {
        *checkResult = result;
    }

    if (arcanePowerGuardBlocks)
    {
        if (checkResult)
            *checkResult = SPELL_FAILED_NO_POWER;
        return false;
    }

    bool canCast = false;
    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            canCast = true;
            break;
        case SPELL_FAILED_OUT_OF_RANGE:
        case SPELL_FAILED_LINE_OF_SIGHT:
            canCast = ignoreRange;
            break;
        case SPELL_FAILED_AFFECTING_COMBAT:
            canCast = ignoreInCombat;
            break;
        case SPELL_FAILED_NOT_MOUNTED:
            canCast = ignoreMount;
            break;
        default:
            break;
    }

    // twow-repo#541 (audit A33): only a pass can turn into a fail (Unchecked = switch off, cast item, unknown
    // power type keeps the old answer); checkResult changes only in that case.
    if (canCast && ai::spellpower::Blocks(powerVerdict))
    {
        if (checkResult)
        {
            *checkResult = powerVerdict == ai::spellpower::PowerVerdict::NoHealth ? SPELL_FAILED_CASTER_AURASTATE : SPELL_FAILED_NO_POWER;
        }

        return false;
    }

    return canCast;
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, GameObject* goTarget, uint8 effectMask, bool checkHasSpell, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    if (!spellid)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid) && pet->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_CAST_OK;
        }

        return true;
    }

    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        // Spells that can be casted while out of control
        bool castableOutOfControl;
        if (sPlayerbotAIConfig.perfStaticSpellLists)  // twow-repo#541 (audit A16): constant array, no per-call std::list
            castableOutOfControl = ai::spelllists::IsCastableOutOfControl(spellid);
        else
        {
            const std::list<uint32> ignoreOutOfControllSpells = { 642, 1020, 1499, 1953, 7744, 11958, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
            castableOutOfControl = std::find(ignoreOutOfControllSpells.begin(), ignoreOutOfControllSpells.end(), spellid) != ignoreOutOfControllSpells.end();
        }
        if (!castableOutOfControl)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_NOT_IN_CONTROL;
            }

            return false;
        }
    }

    if (checkHasSpell && !HasSpell(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!bot->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_READY;
        }

        return false;
    }

    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellid);
    if (!spellInfo)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    bool damage = false;
    for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
    {
        if (spellInfo->Effect[(SpellEffectIndex)i] == SPELL_EFFECT_SCHOOL_DAMAGE)
        {
            damage = true;
            break;
        }
    }

    if (sServerFacade.GetDistance2d(bot, goTarget) > sPlayerbotAIConfig.sightDistance)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_OUT_OF_RANGE;
        }

        return false;
    }

    //ObjectGuid oldSel = bot->GetSelectionGuid();
    bot->SetSelectionGuid(goTarget->GetObjectGuid());
    Spell* spell = new Spell(bot, spellInfo, false);

    spell->m_targets.setGOTarget(goTarget);
    spell->SetCastItem(aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get());
    spell->m_targets.setItemTarget(spell->GetCastItem());

    // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): Arcane Power start and casts while it is up.
    if (sPlayerbotAIConfig.rotationArcanePowerManaGuard && ArcanePowerGuardBlocks(spellInfo, spell))
    {
        delete spell;
        if (checkResult)
            *checkResult = SPELL_FAILED_NO_POWER;
        return false;
    }

    SpellCastResult result = spell->CheckCast(true);
    delete spell;
    //if (oldSel)
    //    bot->SetSelectionGuid(oldSel);

    if (checkResult)
    {
        *checkResult = result;
    }

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        case SPELL_FAILED_OUT_OF_RANGE:
            return ignoreRange;
        case SPELL_FAILED_AFFECTING_COMBAT:
            return ignoreInCombat;
        case SPELL_FAILED_NOT_MOUNTED:
            return ignoreMount;
        default:
            return false;
    }
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, float x, float y, float z, uint8 effectMask, bool checkHasSpell, Item* itemTarget, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    if (!spellid)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid) && pet->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_CAST_OK;
        }

        return true;
    }

    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        // Spells that can be casted while out of control
        bool castableOutOfControl;
        if (sPlayerbotAIConfig.perfStaticSpellLists)  // twow-repo#541 (audit A16): constant array, no per-call std::list
            castableOutOfControl = ai::spelllists::IsCastableOutOfControl(spellid);
        else
        {
            const std::list<uint32> ignoreOutOfControllSpells = { 642, 1020, 1499, 1953, 7744, 11958, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
            castableOutOfControl = std::find(ignoreOutOfControllSpells.begin(), ignoreOutOfControllSpells.end(), spellid) != ignoreOutOfControllSpells.end();
        }
        if (!castableOutOfControl)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_NOT_IN_CONTROL;
            }

            return false;
        }
    }

    if (checkHasSpell && !HasSpell(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellid);
    if (!spellInfo)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!itemTarget)
    {
        if (sqrt(bot->GetDistance(x,y,z, DIST_CALC_NONE)) > sPlayerbotAIConfig.sightDistance)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_OUT_OF_RANGE;
            }

            return false;
        }
    }

    Spell* spell = new Spell(bot, spellInfo, false);

    spell->m_targets.setDestination(x, y, z);
    spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get());
    spell->m_targets.setItemTarget(spell->GetCastItem());

    // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): Arcane Power start and casts while it is up.
    if (sPlayerbotAIConfig.rotationArcanePowerManaGuard && ArcanePowerGuardBlocks(spellInfo, spell))
    {
        delete spell;
        if (checkResult)
            *checkResult = SPELL_FAILED_NO_POWER;
        return false;
    }

    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    if (checkResult)
    {
        *checkResult = result;
    }

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        case SPELL_FAILED_OUT_OF_RANGE:
            return ignoreRange;
        case SPELL_FAILED_AFFECTING_COMBAT:
            return ignoreInCombat;
        case SPELL_FAILED_NOT_MOUNTED:
            return ignoreMount;
        default:
            return false;
    }
}

uint8 PlayerbotAI::GetHealthPercent(const Unit& target) const
{
   return (static_cast<float>(target.GetHealth()) / target.GetMaxHealth()) * 100;
}

uint8 PlayerbotAI::GetHealthPercent() const
{
   return GetHealthPercent(*bot);
}

uint8 PlayerbotAI::GetManaPercent(const Unit& target) const
{
   return (static_cast<float>(target.GetPower(POWER_MANA)) / target.GetMaxPower(POWER_MANA)) * 100;
}

uint8 PlayerbotAI::GetManaPercent() const
{
   return GetManaPercent(*bot);
}

bool PlayerbotAI::CastSpell(std::string name, Unit* target, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    bool result = CastSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get(), target, itemTarget, waitForSpell, outSpellDuration);
    if (result)
    {
        aiObjectContext->GetValue<time_t>("last spell cast time", name)->Set(time(0));
    }

    return result;
}

bool PlayerbotAI::CastSpell(uint32 spellId, Unit* target, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    if (!spellId)
        return false;

    if (!target)
        target = bot;

    // Catches both "no target given" (defaulted to self above) and "current target"
    // having already resolved to the bot's own Unit* before CastSpell was ever called -
    // the latter sailed past the old !target-only check with a perfectly valid non-null
    // pointer that just happened to be self, so a harmful spell like Fireball could still
    // land on the caster.
    if (target == bot)
    {
        SpellEntry const* fallbackSpellInfo = sServerFacade.LookupSpellInfo(spellId);
        if (fallbackSpellInfo && CheckSpellTargetAlignment(fallbackSpellInfo, bot) != SPELL_CAST_OK)
        {
            sLog.outDetail("PlayerbotAI::CastSpell: %s target resolved to self for harmful spell %u - refusing to self-cast", bot->GetName(), spellId);
            return false;
        }
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellId))
    {
        return CastPetSpell(spellId, target);
    }

    aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
    aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    MotionMaster &mm = *bot->GetMotionMaster();

    if (bot->IsFlying() || bot->IsTaxiFlying())
        return false;

	//bot->clearUnitState(UNIT_STAT_CHASE);
	//bot->clearUnitState(UNIT_STAT_FOLLOW);

	bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

	ObjectGuid oldSel = bot->GetSelectionGuid();
	bot->SetSelectionGuid(target->GetObjectGuid());

    WorldObject* faceTo = target;
    if (!sServerFacade.IsInFront(bot, faceTo, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT))
    {
        sServerFacade.SetFacingTo(bot, faceTo);
        // ServerFacade::SetFacingTo only turns instantly (Unit::SetOrientation) while the bot
        // is stationary; while moving it's a spline-based turn that takes real time to finish,
        // which is what this GCD-delay-and-retry was guarding against. For a stationary bot
        // the facing was just corrected synchronously above, so proceed with this same cast
        // attempt instead of deferring - deferring here against a moving target (wandering
        // wildlife, etc.) meant the target had already drifted again by the retry, so the bot
        // never actually caught up and stayed stuck failing to cast indefinitely.
        if (!HasRealPlayerMaster() && !bot->IsStopped())
            failWithDelay = true;
    }

    if (failWithDelay)
    {
        if(waitForSpell)
        {
            SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        }

        if(outSpellDuration)
        {
            *outSpellDuration = sPlayerbotAIConfig.globalCoolDown;
        }

        return false;
    }

    const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);
    Spell *spell = new Spell(bot, pSpellInfo, false);

    SpellCastTargets targets;
    if ((pSpellInfo->Targets & TARGET_FLAG_ITEM) || spellId == 1804)
    {
        spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get());
        targets.setItemTarget(spell->GetCastItem());

        if (bot->GetTradeData())
        {
            bot->GetTradeData()->SetSpell(spellId);
			delete spell;
            return true;
        }
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        if (aoe.coord_x != 0)
            targets.setDestination(aoe.coord_x, aoe.coord_y, aoe.coord_z);
        else if (target && target->GetObjectGuid() != bot->GetObjectGuid())
            targets.setDestination(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setDestination(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }
    else
    {
        targets.setUnitTarget(target);
    }

    if (spellId == 1953) // simulate blink coordinates
    {
        float angle = bot->GetOrientation();
        float distance = 20.0f;
        float fx = bot->GetPositionX() + cos(angle) * distance;
        float fy = bot->GetPositionY() + sin(angle) * distance;
        float fz = bot->GetPositionZ();

        float ox, oy, oz;
        bot->GetPosition(ox, oy, oz);
//#ifdef MANGOSBOT_TWO
//        bot->GetMap()->GetHitPosition(ox, oy, oz + max_height, fx, fy, fz, bot->GetPhaseMask(), -0.5f);
//#else
//        bot->GetMap()->GetHitPosition(ox, oy, oz + 2.0f, fx, fy, fz, -0.5f);
//#endif
        bot->UpdateAllowedPositionZ(fx, fy, fz);
        targets.setDestination(fx, fy, fz);
    }

    // twow-repo#333 P1-w (CastWhileMovingPolicy.h): whether this is a loot cast with its target found.
    bool lootTargetFound = false;
    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
        GameObject* go = GetGameObject(loot.guid);
        if (go && sServerFacade.isSpawned(go))
        {
            targets.setGOTarget(go);
            faceTo = go;
            lootTargetFound = true;
        }
        else
        {
            Unit* creature = GetUnit(loot.guid);
            if (creature)
            {
                targets.setUnitTarget(creature);
                faceTo = creature;
                lootTargetFound = true;
            }
        }
    }
    bool const lootCast = ai::cast_moving::IsLootCast(pSpellInfo->Effect[0], lootTargetFound, targets.getItemTarget() != nullptr);

    // Fail the cast if the bot is moving and the spell is a casting/channeled spell
    if (sServerFacade.isMoving(bot) && ((GetSpellCastTime(pSpellInfo, bot, spell) > 0) || (IsChanneledSpell(pSpellInfo) && (GetSpellDuration(pSpellInfo) > 0))))
    {
        // always fail when jumping
        if (IsJumping() || bot->IsFalling())
        {
            spell->cancel();
            return false;
        }

        StopMoving();

        // fail if not with real player to avoid movement glitches
        // twow-repo#333 P1-w (M1r run 4): a loot cast stays - its cancel failed the action, the next action moved the bot again
        // and every try cancelled (skinning, mining, herbs, chests, quest objects never opened).
        // twow-repo#602 (AiPlayerbot.Rotation.CastStopFirst, CastWhileMovingPolicy.h): with the switch every cast casts after the
        // stop - the same loop hit the combat casts (hunt2: 47k cancels, 740 streaks of 10 or more).
        bool const activeMaster = HasActivePlayerMaster();
        // A bot StopMoving() cannot stop (vehicle, far teleport) keeps the old cancel: its cast would be interrupted at once.
        bool const castStopFirst = ai::cast_moving::CastStopFirstApplies(sPlayerbotAIConfig.rotationCastStopFirst, bot->GetGUIDLow())
            && !sServerFacade.isMoving(bot);
        if (ai::cast_moving::CastByStopFirst(activeMaster, lootCast, castStopFirst))
            ai::cast_moving::castAfterStop.fetch_add(1, std::memory_order_relaxed);
        if (ai::cast_moving::CancelAfterStop(activeMaster, lootCast, castStopFirst))
        {
            if (sPlayerbotAIConfig.rotationCastStopFirst)
                ai::cast_moving::cancelled.fetch_add(1, std::memory_order_relaxed);

            if (waitForSpell)
            {
                SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
            }

            spell->cancel();
            return false;
        }
    }

    for (uint32 j = 0; j < MAX_EFFECT_INDEX; ++j)
    {
        uint8 slot = 0;
        switch (pSpellInfo->Effect[j])
        {
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT1: slot = 0; break;
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT2: slot = 1; break;
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT3: slot = 2; break;
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT4: slot = 3; break;
        default: continue;
        }

        if (ObjectGuid guid = bot->m_ObjectSlotGuid[slot])
        {
            Map* const goMap = bot ? bot->FindMap() : nullptr;
            if (GameObject* obj = goMap ? goMap->GetGameObject(guid) : nullptr)
            {
                //Object is not mine because I created an object with same guid on different map. 
                //Make object mine, remove it from my list and give it back to the original owner.
                if (obj->GetOwnerGuid() != bot->GetObjectGuid())
                {
                    ObjectGuid ownerGuid = obj->GetOwnerGuid();
                    obj->SetOwnerGuid(bot->GetObjectGuid());
                    obj->SetLootState(GO_JUST_DEACTIVATED);

                    bot->RemoveGameObject(obj, false, pSpellInfo->Id != obj->GetSpellId());
                    bot->m_ObjectSlotGuid[slot].Clear();

                    obj->SetOwnerGuid(ownerGuid);
                }
            }
        }
    }


    SpellCastResult spellSuccess = spell->SpellStart(&targets);

    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        if (!spell->m_targets.getItemTarget())
        {
            LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
            if (!loot.IsLootPossible(bot))
            {
                spell->cancel();
                //delete spell;
                return false;
            }
        }
    }

    if (spellSuccess != SPELL_CAST_OK)
        return false;

    PlayAttackEmote(6);

    if(waitForSpell)
    {
        WaitForSpellCast(spell);
    }

    if(outSpellDuration)
    {
        *outSpellDuration = GetSpellCastDuration(spell);
    }

    if (spell->GetCastTime() || (IsChanneledSpell(pSpellInfo) && GetSpellDuration(pSpellInfo) > 0))
        aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, target->GetObjectGuid(), time(0));

    RecordGroupBuff(pSpellInfo, target);

    // Hotfix 8.1: taunts of a bot on a tank path (attack-me effect or taunt aura).
    if (tankPathOn)
    {
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (pSpellInfo->Effect[i] == SPELL_EFFECT_ATTACK_ME || pSpellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT)
            {
                ++tankPathWindow.taunts;
                break;
            }
        }
    }

    // twow-repo#602 T3 (CombatRule.TankTargetTrace): heal and damage casts of a healer priest in an open group-fight episode.
    if (tankTargetFight.sampledIn && tankTargetFight.cur.priest)
    {
        bool healEffect = false;
        bool periodicHeal = false;
        bool schoolDamage = false;
        bool periodicDamage = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            healEffect = healEffect || pSpellInfo->Effect[i] == SPELL_EFFECT_HEAL;
            schoolDamage = schoolDamage || pSpellInfo->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE;
            periodicHeal = periodicHeal || pSpellInfo->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL;
            periodicDamage = periodicDamage || pSpellInfo->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_DAMAGE;
        }
        if (ai::tank_target::IsHealCast(healEffect, periodicHeal))
            ++tankTargetFight.cur.heal;
        if (ai::tank_target::IsDamageCast(schoolDamage, periodicDamage))
            ++tankTargetFight.cur.dmg;
    }

    aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (oldSel)
        bot->SetSelectionGuid(oldSel);

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " <<ChatHelper::formatSpell(pSpellInfo);
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return true;
}

bool PlayerbotAI::CastSpell(uint32 spellId, GameObject* goTarget, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    if (!spellId)
        return false;

    aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
    aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    MotionMaster& mm = *bot->GetMotionMaster();

    if (bot->IsFlying() || bot->IsTaxiFlying())
        return false;

    //bot->clearUnitState(UNIT_STAT_CHASE);
    //bot->clearUnitState(UNIT_STAT_FOLLOW);

    bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

    WorldObject* faceTo = goTarget;
    if (!sServerFacade.IsInFront(bot, faceTo, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT))
    {
        sServerFacade.SetFacingTo(bot, faceTo);
        //failWithDelay = true;
    }

    if (failWithDelay)
    {
        if (waitForSpell)
        {
            SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        }

        if (outSpellDuration)
        {
            *outSpellDuration = sPlayerbotAIConfig.globalCoolDown;
        }

        return false;
    }

    const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);
    Spell* spell = new Spell(bot, pSpellInfo, false);

    SpellCastTargets targets;
    if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        if (aoe.coord_x != 0)
            targets.setDestination(aoe.coord_x, aoe.coord_y, aoe.coord_z);
        else if (goTarget && goTarget->GetObjectGuid() != bot->GetObjectGuid())
            targets.setDestination(goTarget->GetPositionX(), goTarget->GetPositionY(), goTarget->GetPositionZ());
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setDestination(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }

    targets.setGOTarget(goTarget);
    spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get());
    targets.setItemTarget(spell->GetCastItem());

    if (goTarget->GetGoType() == GAMEOBJECT_TYPE_CHEST)
    {
        auto context = GetAiObjectContext();
        AI_VALUE(LootObjectStack*, "available loot")->Add(goTarget->GetObjectGuid());
    }

    if (spellId == 1953) // simulate blink coordinates
    {
        float angle = bot->GetOrientation();
        float distance = 20.0f;
        float fx = bot->GetPositionX() + cos(angle) * distance;
        float fy = bot->GetPositionY() + sin(angle) * distance;
        float fz = bot->GetPositionZ();

        float ox, oy, oz;
        bot->GetPosition(ox, oy, oz);
        //#ifdef MANGOSBOT_TWO
        //        bot->GetMap()->GetHitPosition(ox, oy, oz + max_height, fx, fy, fz, bot->GetPhaseMask(), -0.5f);
        //#else
        //        bot->GetMap()->GetHitPosition(ox, oy, oz + 2.0f, fx, fy, fz, -0.5f);
        //#endif
        bot->UpdateAllowedPositionZ(fx, fy, fz);
        targets.setDestination(fx, fy, fz);
    }

    // Fail the cast if the bot is moving and the spell is a casting/channeled spell
    if (sServerFacade.isMoving(bot) && ((GetSpellCastTime(pSpellInfo, bot, spell) > 0) || (IsChanneledSpell(pSpellInfo) && (GetSpellDuration(pSpellInfo) > 0))))
    {
        // always fail when jumping
        if (IsJumping() || bot->IsFalling())
        {
            spell->cancel();
            return false;
        }

        StopMoving();

        // fail if not with real player to avoid movement glitches
        // twow-repo#602 (AiPlayerbot.Rotation.CastStopFirst, CastWhileMovingPolicy.h): with the switch the cast goes on after the stop.
        bool const activeMaster = HasActivePlayerMaster();
        // A bot StopMoving() cannot stop (vehicle, far teleport) keeps the old cancel: its cast would be interrupted at once.
        bool const castStopFirst = ai::cast_moving::CastStopFirstApplies(sPlayerbotAIConfig.rotationCastStopFirst, bot->GetGUIDLow())
            && !sServerFacade.isMoving(bot);
        if (ai::cast_moving::CastByStopFirst(activeMaster, false, castStopFirst))
            ai::cast_moving::castAfterStop.fetch_add(1, std::memory_order_relaxed);
        if (ai::cast_moving::CancelAfterStop(activeMaster, false, castStopFirst))
        {
            if (sPlayerbotAIConfig.rotationCastStopFirst)
                ai::cast_moving::cancelled.fetch_add(1, std::memory_order_relaxed);

            if (waitForSpell)
            {
                SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
            }

            spell->cancel();
            return false;
        }
    }

    SpellCastResult spellSuccess = spell->SpellStart(&targets);
    if (spellSuccess != SPELL_CAST_OK)
        return false;

    PlayAttackEmote(6);

    if (waitForSpell)
    {
        WaitForSpellCast(spell);
    }

    if (outSpellDuration)
    {
        *outSpellDuration = GetSpellCastDuration(spell);
    }

    if (spell->GetCastTime() || (IsChanneledSpell(pSpellInfo) && GetSpellDuration(pSpellInfo) > 0))
        aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, goTarget->GetObjectGuid(), time(0));

    aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::formatSpell(pSpellInfo);
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return true;
}

bool PlayerbotAI::CastSpell(uint32 spellId, float x, float y, float z, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    if (!spellId)
        return false;

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellId))
    {
        return CastPetSpell(spellId, nullptr);
    }

    aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
    aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    MotionMaster& mm = *bot->GetMotionMaster();

    if (bot->IsFlying() || bot->IsTaxiFlying())
        return false;

    bot->clearUnitState(UNIT_STAT_CHASE);
    bot->clearUnitState(UNIT_STAT_FOLLOW);

    bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

    ObjectGuid oldSel = bot->GetSelectionGuid();

    if (!sServerFacade.isMoving(bot)) sServerFacade.SetFacingTo(bot, bot->GetAngleAt(bot->GetPositionX(), bot->GetPositionY(), x, y));

    if (failWithDelay)
    {
        if (waitForSpell)
        {
            SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        }

        if (outSpellDuration)
        {
            *outSpellDuration = sPlayerbotAIConfig.globalCoolDown;
        }

        return false;
    }

    const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);
    Spell* spell = new Spell(bot, pSpellInfo, false);

    SpellCastTargets targets;
    if ((pSpellInfo->Targets & TARGET_FLAG_ITEM) || spellId == 1804)
    {
        spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get());
        targets.setItemTarget(spell->GetCastItem());

        if (bot->GetTradeData())
        {
            bot->GetTradeData()->SetSpell(spellId);
            delete spell;
            return true;
        }
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        targets.setDestination(x, y, z);
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setDestination(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }
    else
    {
        return false;
    }

    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        return false;
    }

    // Fail the cast if the bot is moving and the spell is a casting/channeled spell
    if (sServerFacade.isMoving(bot) && ((GetSpellCastTime(pSpellInfo, bot, spell) > 0) || (IsChanneledSpell(pSpellInfo) && (GetSpellDuration(pSpellInfo) > 0))))
    {
        // always fail when jumping
        if (IsJumping() || bot->IsFalling())
        {
            spell->cancel();
            return false;
        }

        StopMoving();

        // fail if not with real player to avoid movement glitches
        // twow-repo#602 (AiPlayerbot.Rotation.CastStopFirst, CastWhileMovingPolicy.h): with the switch the cast goes on after the stop.
        bool const activeMaster = HasActivePlayerMaster();
        // A bot StopMoving() cannot stop (vehicle, far teleport) keeps the old cancel: its cast would be interrupted at once.
        bool const castStopFirst = ai::cast_moving::CastStopFirstApplies(sPlayerbotAIConfig.rotationCastStopFirst, bot->GetGUIDLow())
            && !sServerFacade.isMoving(bot);
        if (ai::cast_moving::CastByStopFirst(activeMaster, false, castStopFirst))
            ai::cast_moving::castAfterStop.fetch_add(1, std::memory_order_relaxed);
        if (ai::cast_moving::CancelAfterStop(activeMaster, false, castStopFirst))
        {
            if (sPlayerbotAIConfig.rotationCastStopFirst)
                ai::cast_moving::cancelled.fetch_add(1, std::memory_order_relaxed);

            if (waitForSpell)
            {
                SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
            }

            spell->cancel();
            return false;
        }
    }

    // twow-repo#602 (AiPlayerbot.Rotation.CastStopFirst): with the switch a moving bot's Blizzard / Volley / Flamestrike gets
    // here; a start that fails (range, sight, power) returns false as in the other overloads, not true with a cast wait.
    SpellCastResult const startResult = spell->SpellStart(&targets);
    if (startResult != SPELL_CAST_OK && ai::cast_moving::CastStopFirstApplies(sPlayerbotAIConfig.rotationCastStopFirst, bot->GetGUIDLow()))
        return false;

    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        if (!spell->m_targets.getItemTarget())
        {
            LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
            if (!loot.IsLootPossible(bot))
            {
                spell->cancel();
                //delete spell;
                return false;
            }
        }
    }

    if (waitForSpell)
    {
        WaitForSpellCast(spell);
    }

    if (outSpellDuration)
    {
        *outSpellDuration = GetSpellCastDuration(spell);
    }

    aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, bot->GetObjectGuid(), time(0));
    aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (oldSel)
        bot->SetSelectionGuid(oldSel);

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::formatSpell(pSpellInfo);
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return true;
}

bool PlayerbotAI::CastPetSpell(uint32 spellId, Unit* target)
{
    Pet* pet = bot->GetPet();
    if (pet && spellId && pet->HasSpell(spellId))
    {
        auto IsAutocastActive = [&pet, &spellId]() -> bool
        {
            for (AutoSpellList::iterator i = pet->m_autospells.begin(); i != pet->m_autospells.end(); ++i)
            {
                if (*i == spellId)
                {
                    return true;
                }
            }

            return false;
        };

        // Send pet spell action packet
        uint8 flag = ACT_PASSIVE;
        if (IsAutocastable(spellId))
        {
            flag = IsAutocastActive() ? ACT_ENABLED : ACT_DISABLED;
        }

        uint32 command = (flag << 24) | spellId;

        WorldPacket data(CMSG_PET_ACTION);
        data << pet->GetObjectGuid();
        data << command;
        data << (target ? target->GetObjectGuid() : ObjectGuid());
        bot->GetSession()->HandlePetAction(data);
        return true;
    }

    return false;
}

bool PlayerbotAI::CanCastVehicleSpell(uint32 spellId, Unit* target)
{
#ifdef MANGOSBOT_TWO
    if (!spellId)
        return false;

    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (!transportInfo || !transportInfo->IsOnVehicle())
        return false;

    Unit* vehicle = (Unit*)transportInfo->GetTransport();

    // do not allow if no spells
    VehicleSeatEntry const* seat = transportInfo ? vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat()) : nullptr;
    if (seat && !seat->HasFlag(SEAT_FLAG_CAN_CAST))
        return false;

    bool canControl = seat ? (seat->HasFlag(SEAT_FLAG_CAN_CONTROL)) : false;

    if (!vehicle)
        return false;

    Unit* spellTarget = target;

    if (!spellTarget)
        spellTarget = vehicle;

    if (!spellTarget)
        return false;

#ifdef MANGOS
    if (vehicle->HasSpellCooldown(spellId))
        return false;
#endif
#ifdef CMANGOS
    if (!vehicle->IsSpellReady(spellId))
        return false;
#endif

    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellId);
    if (!spellInfo)
        return false;

    // check BG siege position set in BG Tactics
    PositionEntry siegePos = GetAiObjectContext()->GetValue<ai::PositionMap&>("position")->Get()["bg siege"];

    // do not cast spell on self if spell is location based
    if (!(siegePos.isSet() || spellTarget != vehicle) && spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        return false;

    uint32 CastingTime = !IsChanneledSpell(spellInfo) ? GetSpellCastTime(spellInfo, vehicle) : GetSpellDuration(spellInfo);

    if (CastingTime && vehicle->IsMoving())
        return false;

    if (vehicle != spellTarget && sServerFacade.GetDistance2d(vehicle, spellTarget) > 120.0f)
        return false;

    if (!target && siegePos.isSet())
    {
        if (sServerFacade.GetDistance2d(vehicle, siegePos.x, siegePos.y) > 120.0f)
            return false;
    }

    Spell* spell = new Spell(vehicle, spellInfo, false);

    WorldLocation dest;
    if (siegePos.isSet())
        dest = WorldLocation(bot->GetMapId(), siegePos.x, siegePos.y, siegePos.z, 0);
    else if (spellTarget != vehicle)
        dest = WorldLocation(spellTarget->GetMapId(), spellTarget->GetPosition());

    if (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        spell->m_targets.setDestination(dest.coord_x, dest.coord_y, dest.coord_z);
    else if (spellTarget != vehicle)
    {
        spell->m_targets.setUnitTarget(spellTarget);
    }

    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    switch (result)
    {
    case SPELL_FAILED_NOT_INFRONT:
    case SPELL_FAILED_NOT_STANDING:
    case SPELL_FAILED_UNIT_NOT_INFRONT:
    case SPELL_FAILED_MOVING:
    case SPELL_FAILED_TRY_AGAIN:
    case SPELL_CAST_OK:
        return true;
    default:
        return false;
    }
#endif
    return false;
}

bool PlayerbotAI::CastVehicleSpell(uint32 spellId, Unit* target, float projectileSpeed, bool needTurn)
{
#ifdef MANGOSBOT_TWO
    if (!spellId)
        return false;

    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (!transportInfo || !transportInfo->IsOnVehicle())
        return false;

    Unit* vehicle = (Unit*)transportInfo->GetTransport();

    // do not allow if no spells
    VehicleSeatEntry const* seat = transportInfo ? vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat()) : nullptr;
    if (!seat->HasFlag(SEAT_FLAG_CAN_CAST))
        return false;

    bool canControl = seat ? (seat->HasFlag(SEAT_FLAG_CAN_CONTROL)) : false;
    bool canTurn = seat ? (seat->HasFlag(SEAT_FLAG_ALLOW_TURNING)) : false;

    if (!vehicle)
        return false;

    Unit* spellTarget = target;

    if (!spellTarget)
        spellTarget = vehicle;

    if (!spellTarget)
        return false;

    SpellEntry const* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);

    // check BG siege position set in BG Tactics
    PositionEntry siegePos = GetAiObjectContext()->GetValue<ai::PositionMap&>("position")->Get()["bg siege"];
    if (!target && siegePos.isSet())
    {
        if (sServerFacade.GetDistance2d(vehicle, siegePos.x, siegePos.y) > 120.0f)
            return false;
    }

    // do not cast spell on self if spell is location based
    if (!(siegePos.isSet() || spellTarget != vehicle) && pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        return false;

    if (canControl)
    {
        //aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
        //aiObjectContext->GetValue<time_t>("stay time")->Set(0);
    }

    MotionMaster& mm = *vehicle->GetMotionMaster();

    //bot->clearUnitState(UNIT_STAT_CHASE);
    //bot->clearUnitState(UNIT_STAT_FOLLOW);

    //ObjectGuid oldSel = bot->GetSelectionGuid();
    //bot->SetSelectionGuid(target->GetObjectGuid());

    // turn vehicle if target is not in front
    bool failWithDelay = false;
    if (spellTarget != vehicle && (canControl || canTurn) && needTurn)
    {
        if (!sServerFacade.IsInFront(vehicle, spellTarget, 100.0f, CAST_ANGLE_IN_FRONT))
        {
            vehicle->SetFacingToObject(spellTarget);
            failWithDelay = true;
        }
    }

    if (siegePos.isSet() && (canControl || canTurn))
    {
        vehicle->SetFacingTo(vehicle->GetAngle(siegePos.x, siegePos.y));
    }

    if (failWithDelay)
    {
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        return false;
    }

    Spell* spell = new Spell(vehicle, pSpellInfo, false);

    SpellCastTargets targets;
    if ((spellTarget != vehicle || siegePos.isSet()) && pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation dest;
        if (spellTarget != vehicle)
            dest = WorldLocation(spellTarget->GetMapId(), spellTarget->GetPosition());
        else if (siegePos.isSet())
            dest = WorldLocation(bot->GetMapId(), siegePos.x + frand(-5.0f, 5.0f), siegePos.y + frand(-5.0f, 5.0f), siegePos.z, 0.0f);
        else
            return false;

        targets.setDestination(dest.coord_x, dest.coord_y, dest.coord_z);
        targets.setSpeed(projectileSpeed);
        float distanceToDest = sqrt(vehicle->GetPosition().GetDistance(Position(dest.coord_x, dest.coord_y, dest.coord_z, 0.0f)));
        float elev = 0.01f;
        if (distanceToDest < 25.0f)
            elev = 0.04f;
        else if (distanceToDest < 55.0f)
            elev = 0.22f;
        else if (distanceToDest < 85.0f)
            elev = 0.42f;
        else if (distanceToDest < 95.0f)
            elev = 0.70f;
        else if (distanceToDest < 110.0f)
            elev = 0.88f;
        else
            elev = 1.0f;

        targets.setElevation(elev);
    }
    if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setSource(vehicle->GetPositionX(), vehicle->GetPositionY(), vehicle->GetPositionZ());
    }

    if (target && !(pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION))
    {
        targets.setUnitTarget(spellTarget);
    }

#ifdef MANGOS
    spell->prepare(&targets);
#endif
#ifdef CMANGOS
    spell->SpellStart(&targets);
#endif

    if (canControl && !vehicle->IsStopped() && spell->GetCastTime())
    {
        vehicle->StopMoving();
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        spell->cancel();
        //delete spell;
        return false;
    }

    WaitForSpellCast(spell);

    //aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, target->GetObjectGuid(), time(0));
    //aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting Vehicle Spell" << ChatHelper::formatSpell(pSpellInfo);
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return true;
#endif
    return false;
}

bool PlayerbotAI::IsInVehicle(bool canControl, bool canCast, bool canAttack, bool canTurn, bool fixed, std::string vehicleName)
{
#ifdef MANGOSBOT_TWO
    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (!transportInfo || !transportInfo->GetTransport() || !transportInfo->IsOnVehicle())
        return false;

    // get vehicle
    Unit* vehicle = (Unit*)transportInfo->GetTransport();
    if (!vehicle || !vehicle->IsAlive())
        return false;

    if (!vehicleName.empty())
    {
        std::wstring wnamepart;

        if (!Utf8toWStr(vehicleName, wnamepart))
            return 0;

        wstrToLower(wnamepart);
        char firstSymbol = tolower(vehicleName[0]);
        int spellLength = wnamepart.length();

        const char* name = vehicle->GetName();
        if (tolower(name[0]) != firstSymbol || strlen(name) != spellLength || !Utf8FitTo(name, wnamepart))
            return false;
    }

    if (!vehicle->GetVehicleInfo())
        return false;

    // get seat
    VehicleSeatEntry const* seat = vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat());
    if (!seat)
        return false;

    if (!(canControl || canCast || canAttack || canTurn || fixed))
        return true;

    if (canControl)
        return seat->HasFlag(SEAT_FLAG_CAN_CONTROL) && (vehicle->GetVehicleInfo()->GetVehicleEntry()->m_flags & VEHICLE_FLAG_FIXED_POSITION) == 0;

    if (canCast)
        return seat->HasFlag(SEAT_FLAG_CAN_CAST);

    if (canAttack)
        return seat->HasFlag(SEAT_FLAG_CAN_ATTACK);

    if (canTurn)
        return seat->HasFlag(SEAT_FLAG_ALLOW_TURNING);

    if (fixed)
        return vehicle->GetVehicleInfo()->GetVehicleEntry()->m_flags & VEHICLE_FLAG_FIXED_POSITION;

#endif
    return false;
}

void PlayerbotAI::WaitForSpellCast(Spell *spell)
{
    SetAIInternalUpdateDelay(GetSpellCastDuration(spell));
}

void PlayerbotAI::InterruptSpell(bool withMeleeAndAuto)
{
    for (int type = CURRENT_MELEE_SPELL; type < CURRENT_CHANNELED_SPELL; type++)
    {
        if (!withMeleeAndAuto)
        {
            if (type == CURRENT_MELEE_SPELL || type == CURRENT_AUTOREPEAT_SPELL)
                continue;
        }
        Spell* currentSpell = bot->GetCurrentSpell((CurrentSpellTypes)type);
        if (currentSpell && currentSpell->CanBeInterrupted())
        {
            bot->InterruptSpell((CurrentSpellTypes)type);
            SpellInterrupted(currentSpell->m_spellInfo->Id);
        }
    }
}

bool PlayerbotAI::RemoveAura(const std::string& name)
{
    const Aura* aura = GetAura(name, bot);
    if (aura)
    {
        const uint32 spellId = aura->GetSpellProto()->Id;
        if (spellId > 0)
        {
            bot->RemoveAurasDueToSpell(spellId);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, std::string spell, uint8 effectMask)
{
	uint32 spellid = aiObjectContext->GetValue<uint32>("spell id", spell)->Get();
	if (!spellid || !target->IsNonMeleeSpellCasted(true))
		return false;

	SpellEntry const *spellInfo = sServerFacade.LookupSpellInfo(spellid);
	if (!spellInfo)
		return false;

	for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
	{
		if ((spellInfo->InterruptFlags & SPELL_INTERRUPT_FLAG_COMBAT) && spellInfo->PreventionType == SPELL_PREVENTION_TYPE_SILENCE)
			return true;

		if ((spellInfo->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST) &&
			!target->IsImmuneToSpellEffect(spellInfo, (SpellEffectIndex)i, true))
			return true;

        if ((spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AURA) && spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE)
            return true;
	}

	return false;
}

bool PlayerbotAI::HasAuraToDispel(Unit* target, uint32 dispelType)
{
    bool isFriend = sServerFacade.IsFriendlyTo(bot, target);
	for (uint32 type = SPELL_AURA_NONE; type < TOTAL_AURAS; ++type)
	{
		Unit::AuraList const& auras = target->GetAurasByType((AuraType)type);
		for (Unit::AuraList::const_iterator itr = auras.begin(); itr != auras.end(); ++itr)
		{
			const Aura* aura = *itr;
			const SpellEntry* entry = aura->GetSpellProto();
			uint32 spellId = entry->Id;

			bool isPositiveSpell = IsPositiveSpell(spellId);
			if (isPositiveSpell && isFriend)
				continue;

			if (!isPositiveSpell && !isFriend)
				continue;

			if (sPlayerbotAIConfig.dispelAuraDuration && aura->GetAuraDuration() && aura->GetAuraDuration() < (int32)sPlayerbotAIConfig.dispelAuraDuration)
			    return false;

			if (canDispel(entry, dispelType))
				return true;
		}
	}
	return false;
}

#ifndef WIN32
inline int strcmpi(const char* s1, const char* s2)
{
    for (; *s1 && *s2 && (toupper(*s1) == toupper(*s2)); ++s1, ++s2);
    return *s1 - *s2;
}
#endif

bool PlayerbotAI::canDispel(const SpellEntry* entry, uint32 dispelType)
{
    if (entry->Dispel != dispelType)
        return false;

    return entry->SpellName[0].empty() ||
        (strcmpi(entry->SpellName[0].c_str(), "demon skin") &&
        strcmpi(entry->SpellName[0].c_str(), "mage armor") &&
        strcmpi(entry->SpellName[0].c_str(), "frost armor") &&
        strcmpi(entry->SpellName[0].c_str(), "wavering will") &&
        strcmpi(entry->SpellName[0].c_str(), "chilled") &&
        strcmpi(entry->SpellName[0].c_str(), "mana tap") &&
        strcmpi(entry->SpellName[0].c_str(), "ice armor"));
}

bool PlayerbotAI::IsHealSpell(const SpellEntry* spell)
{
    // Holy Light/Flash of Light
    if (spell->SpellFamilyName == SPELLFAMILY_PALADIN)
    {
        if (spell->SpellIconID == 70 ||
            spell->SpellIconID == 242)
            return true;
    }

    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        switch (spell->Effect[i])
        {
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEAL_MAX_HEALTH:
                return true;
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            case SPELL_EFFECT_APPLY_AREA_AURA_PET:
            {
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_PERIODIC_HEAL:
                        return true;
                }
                break;
            }
        }
    }
    return false;
}

bool PlayerbotAI::IsMiningNode(const GameObject* go)
{
    if (go)
    {
        const GameObjectInfo* goInfo = go->GetGOInfo();
        if (goInfo)
        {
            const LockEntry* lockInfo = sLockStore.LookupEntry(goInfo->GetLockId());
            if (lockInfo)
            {
                for (int i = 0; i < 8; ++i)
                {
                    if (lockInfo->Type[i] == LOCK_KEY_SKILL)
                    {
                        const uint32 skillId = SkillByLockType(LockType(lockInfo->Index[i]));
                        if (skillId == SKILL_MINING)
                        {
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

bool PlayerbotAI::IsHerb(const GameObject* go)
{
    if (go)
    {
        const GameObjectInfo* goInfo = go->GetGOInfo();
        if (goInfo)
        {
            const LockEntry* lockInfo = sLockStore.LookupEntry(goInfo->GetLockId());
            if (lockInfo)
            {
                for (int i = 0; i < 8; ++i)
                {
                    if (lockInfo->Type[i] == LOCK_KEY_SKILL)
                    {
                        const uint32 skillId = SkillByLockType(LockType(lockInfo->Index[i]));
                        if (skillId == SKILL_HERBALISM)
                        {
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasSpellItems(uint32 spellId, const Item* castItem) const
{
    const SpellEntry* spellEntry = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
    if (spellEntry)
    {
        if (HasCheat(BotCheatMask::item))
        {
            return true;
        }
        else
        {
            if (!bot->CanNoReagentCast(spellEntry))
            {
                for (uint32 i = 0; i < MAX_SPELL_REAGENTS; ++i)
                {
                    if (spellEntry->Reagent[i] <= 0)
                    {
                        continue;
                    }

                    uint32 itemid = spellEntry->Reagent[i];
                    uint32 itemcount = spellEntry->ReagentCount[i];

                    // if CastItem is also spell reagent
                    if (castItem && castItem->GetEntry() == itemid)
                    {
                        const ItemPrototype* proto = castItem->GetProto();
                        if (!proto)
                        {
                            return false;
                        }

                        for (uint8 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
                        {
                            // CastItem will be used up and does not count as reagent
                            int32 charges = castItem->GetSpellCharges(s);
                            if (proto->Spells[s].SpellCharges < 0 && abs(charges) < 2)
                            {
                                ++itemcount;
                                break;
                            }
                        }
                    }

                    if (!bot->HasItemCount(itemid, itemcount))
                    {
                        return false;
                    }
                }
            }

            // check totem-item requirements (items presence in inventory)
            uint32 totems = MAX_SPELL_TOTEMS;
            for (auto i : spellEntry->Totem)
            {
                if (i != 0)
                {
                    if (bot->HasItemCount(i, 1))
                    {
                        totems -= 1;
                    }
                }
                else
                {
                    totems -= 1;
                }
            }

            if (totems != 0)
            {
                return false;
            }
        }
    }

    return false;
}

void PlayerbotAI::DurabilityLoss(Item* item, double percent)
{
    if (item)
    {
        const uint32 pCurrDurability = item->GetUInt32Value(ITEM_FIELD_DURABILITY);
        const uint32 pMaxDurability = item->GetUInt32Value(ITEM_FIELD_MAXDURABILITY);
        if (pMaxDurability)
        {
            if (!HasCheat(BotCheatMask::repair))
            {
                // Break item
                uint32 pDurabilityLoss = std::max(uint32(pMaxDurability * percent), 1U);
                bot->DurabilityPointsLoss(item, pDurabilityLoss);
            }
            else if (pCurrDurability < pMaxDurability)
            {
                // Repair if broken
#ifdef MANGOSBOT_ZERO
                bot->DurabilityRepair(item->GetPos(), false, 0.0f);
#else
                bot->DurabilityRepair(item->GetPos(), false, 0.0f, false);
#endif
            }
        }
    }
}

bool IsAlliance(uint8 race)
{
    // twow-repo#379 (hotfix 8.21): the core mask knows every Alliance race, including the Turtle
    // high elf (10), which the old list missed (wrong faction in IsOpposing, security, AH, say).
#ifndef MANGOSBOT_ZERO
    if (race == RACE_DRAENEI)
        return true;
#endif
    return race > 0 && race < MAX_RACES && ((1u << (race - 1)) & RACEMASK_ALLIANCE) != 0;
}

uint32 PlayerbotAI::GetFixedBotNumber(BotTypeNumber typeNumber, uint32 maxNum, float cyclePerMin, bool ignoreGuid)
{
    uint8 seedNumber = uint8(typeNumber);
    std::mt19937 rng(seedNumber);
    uint32 randseed = rng();                                       //Seed random number
    uint32 randnum = randseed;                                     //Semi-random.
    
    if (!ignoreGuid)
        randnum += bot->GetGUIDLow();                              //but fixed number for each bot.

    if (cyclePerMin > 0)
    {
        uint32 cycle = floor(WorldTimer::getMSTime() / (1000));    //Semi-random number adds 1 each second.
        cycle = cycle * cyclePerMin / 60;                          //Cycles cyclePerMin per minute.
        randnum += cycle;                                          //Make the random number cylce.
    }
    randnum = (randnum % (maxNum+1));                              //Loops the randomnumber at maxNum. Bassically removes all the numbers above 99.
    return randnum;                                                //Now we have a number unique for each bot between 0 and maxNum that increases by cyclePerMin.
}

GrouperType PlayerbotAI::GetGrouperType()
{
    AiObjectContext* context = GetAiObjectContext();
    int32 grouperOverride = AI_VALUE2(int32, "manual saved int", "grouper override");

    if (grouperOverride >= 0)
        return GrouperType(grouperOverride);

    uint32 maxGroupType = sPlayerbotAIConfig.randomBotRaidNearby ? 100 : 95;
    uint32 grouperNumber = GetFixedBotNumber(BotTypeNumber::GROUPER_TYPE_NUMBER, maxGroupType, 0);

    //20% solo
    //50% member
    //20% leader
    //10% raider

    if (grouperNumber < 20 && !HasRealPlayerMaster())
        return GrouperType::SOLO;
    if (grouperNumber < 75)
        return GrouperType::MEMBER;
    if (grouperNumber < 80 || bot->GetLevel() < 3)
        return GrouperType::LEADER_2;
    if (grouperNumber < 85 || bot->GetLevel() < 5)
        return GrouperType::LEADER_3;
    if (grouperNumber < 90 || bot->GetLevel() < 7)
        return GrouperType::LEADER_4;
    if (grouperNumber <= 95 || bot->GetLevel() < 9)
        return GrouperType::LEADER_5;
#ifdef MANGOSBOT_ZERO
    if (grouperNumber <= 97)
        return GrouperType::RAIDER_20;
#else
    if (grouperNumber <= 97)
        return GrouperType::RAIDER_10;
#endif
   return GrouperType::RAIDER_MAX;
}

GuilderType PlayerbotAI::GetGuilderType()
{
    AiObjectContext* context = GetAiObjectContext();
    int32 guilderOverride = AI_VALUE2(int32, "manual saved int", "guilder override");

    if (guilderOverride >= 0)
        return GuilderType(guilderOverride);

    uint32 grouperNumber = GetFixedBotNumber(BotTypeNumber::GUILDER_TYPE_NUMBER, 100, 0);

    if (grouperNumber < 20 && !HasRealPlayerMaster())
        return GuilderType::SOLO;
    if (grouperNumber < 30)
        return GuilderType::TINY;
    if (grouperNumber < 40)
        return GuilderType::SMALL;
    if (grouperNumber < 60)
        return GuilderType::MEDIUM;
    if (grouperNumber < 80)
        return GuilderType::LARGE;

    return GuilderType::MASSIVE;
}

uint32 PlayerbotAI::GetMaxPreferedGuildSize()
{
    uint32 maxSize = (uint8)GetGuilderType();

    if (!bot->GetGuildId()) return maxSize;

    Guild* guild =sGuildMgr.GetGuildById(bot->GetGuildId());

    uint32 maxRank = guild->GetRanksSize();

    MemberSlot* botMember = guild->GetMemberSlot(bot->GetObjectGuid());

    if (!botMember->RankId) return maxSize;

    uint32 memberMod = (botMember->RankId * 20) / maxRank;

    return (maxSize * (100 - memberMod)) / 100;
}

bool PlayerbotAI::HasPlayerNearby(WorldPosition pos, float range)
{
    if (!range)
        range = pos.getVisibilityDistance();

    float sqRange = range * range;
    bool nearPlayer = false;
    for (auto& i : sRandomPlayerbotMgr.GetPlayers())
    {
        Player* player = i.second;
        if (!player->IsGameMaster() || player->isGMVisible())
        {
            if (player->GetMapId() != bot->GetMapId())
                continue;

            if (pos.sqDistance(WorldPosition(player)) < sqRange)
                nearPlayer = true;

            // if player is far check farsight/cinematic camera
            Camera& viewPoint = player->GetCamera();
            WorldObject* viewObj = viewPoint.GetBody();
            if (viewObj && viewObj != player)
            {
                if (pos.sqDistance(WorldPosition(viewObj)) < sqRange)
                    nearPlayer = true;
            }
        }
    }

    return nearPlayer;
}

bool PlayerbotAI::HasPlayerNearby(float range)
{
    return HasPlayerNearby(bot, range);
}

bool PlayerbotAI::HasManyPlayersNearby(uint32 trigerrValue, float range)
{
    float sqRange = range * range;
    uint32 found = 0;

    for (auto& i : sRandomPlayerbotMgr.GetPlayers())
    {
        Player* player = i.second;
        if ((!player->IsGameMaster() || player->isGMVisible()) && sServerFacade.GetDistance2d(player, bot) < sqRange)
        {
            found++;

            if (found >= trigerrValue)
                return true;
        }
    }
    return false;
}

bool PlayerbotAI::ChannelHasRealPlayer(std::string channelName)
{
    if (ChannelMgr* cMgr = channelMgr(bot->GetTeam()))
    {

        if (Channel* chn = cMgr->GetChannel(channelName, bot))
        {
            ChannelAcces* chna = reinterpret_cast<ChannelAcces*>(chn);

            for (auto& player : sRandomPlayerbotMgr.GetPlayers())
                if (chna->IsOn(player.second->GetObjectGuid()))
                    return true;
        }
    }

    return false;
}

/*
enum ActivityType
{
    GRIND_ACTIVITY = 1,
    RPG_ACTIVITY = 2,
    TRAVEL_ACTIVITY = 3,
    OUT_OF_PARTY_ACTIVITY = 4,
    PACKET_ACTIVITY = 5,
    DETAILED_MOVE_ACTIVITY = 6,
    PARTY_ACTIVITY = 7
    ALL_ACTIVITY = 8
};

   General function to check if a bot is allowed to be active or not.
   This function should be checked first before doing heavy-workload.


*/

ActivePiorityType PlayerbotAI::GetPriorityType()
{
    //First priority - priorities disabled or has player master. Always active.
    if (sPlayerbotAIConfig.disableActivityPriorities || HasRealPlayerMaster())
        return ActivePiorityType::HAS_REAL_PLAYER_MASTER;

    //Self bot in a group with a bot master.
    if (IsRealPlayer())
        return ActivePiorityType::IS_REAL_PLAYER;

    Group* group = bot->GetGroup();
    if (group)
    {
        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->getSource();

            if (!member || !member->IsInWorld())
                continue;

            if (member == bot)
                continue;

            if (!GetBotAI(member) || (GetBotAI(member) && GetBotAI(member)->HasRealPlayerMaster()))
                return ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER;
        }
    }

    if (bot->IsBeingTeleported()) //We might end up in a bg so stay active.
        return ActivePiorityType::IN_BATTLEGROUND;

    if (WorldPosition(bot).isBg())
        return ActivePiorityType::IN_BATTLEGROUND;

    AiObjectContext* context = GetAiObjectContext();

    if (AI_VALUE2(bool, "manual bool", "is running test"))
        return ActivePiorityType::IS_RUNNING_TEST;

    if (!WorldPosition(bot).isOverworld())
    {
        if (!sPlayerbotAIConfig.enableMinimalMove)
            return ActivePiorityType::IN_INSTANCE;
        else
        {
            LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
            if (lastMove.lastPath.empty())
                return ActivePiorityType::IN_INSTANCE;
        }
    }

    if (HasPlayerNearby())
        return ActivePiorityType::VISIBLE_FOR_PLAYER;

    if (sPlayerbotAIConfig.guildOrderAlwaysActive && bot->IsInWorld() && bot->GetGuildId())
    {
        AiObjectContext* context = GetAiObjectContext();
        GuildOrder guildOrder = AI_VALUE(GuildOrder, "guild order");
        if (guildOrder.IsValid())
            return ActivePiorityType::IS_ALWAYS_ACTIVE;
    }

    if (sServerFacade.IsInCombat(bot))
        return ActivePiorityType::IN_COMBAT;

    if (HasPlayerNearby(WorldPosition(bot).getVisibilityDistance() + sPlayerbotAIConfig.reactDistance))
        return ActivePiorityType::NEARBY_PLAYER;

    if (sPlayerbotAIConfig.IsFreeAltBot(bot) || HasStrategy("travel once", BotState::BOT_STATE_NON_COMBAT))
        return ActivePiorityType::IS_ALWAYS_ACTIVE;

    if (bot->InBattleGroundQueue())
        return ActivePiorityType::IN_BG_QUEUE;

    bool isLFG = false;
#ifdef MANGOSBOT_TWO
    /*if (group)
    {
    if (sLFGMgr.GetQueueInfo(group->GetObjectGuid()))
    {
    isLFG = true;
    }
    }
    if (sLFGMgr.GetQueueInfo(bot->GetObjectGuid()))
    {
    isLFG = true;
    }*/
#endif

    if (isLFG)
        return ActivePiorityType::IN_LFG;

    if (sPlayerbotAIConfig.enableMinimalMove)
    {
        AiObjectContext* context = GetAiObjectContext();
        LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
        if (lastMove.lastPath.empty() && !urand(0, 5))
            return ActivePiorityType::NO_PATH;
    }

    //If has real players - slow down continents without player
    //This means we first disable bots in a different continent/area.
    if (sRandomPlayerbotMgr.GetPlayers().empty())
        return ActivePiorityType::IN_EMPTY_SERVER;

    // friends always active
    for (auto& i : sRandomPlayerbotMgr.GetPlayers())
    {
        Player* player = i.second;
        if (!player || !player->IsInWorld())
            continue;

        if (player->GetSocial()->HasFriend(bot->GetObjectGuid()))
            return ActivePiorityType::PLAYER_FRIEND;
    }

    // real guild always active if member+
    if (IsInRealGuild())
        return ActivePiorityType::PLAYER_GUILD;

    Map* const realMap = bot->FindMap();
    if (bot->IsBeingTeleported() || !bot->IsInWorld() || !realMap ||
        !realMap->HasRealPlayers())
        return ActivePiorityType::IN_INACTIVE_MAP;

    if (!bot->GetMap()->HasActiveZone(bot->GetZoneId()))
        return ActivePiorityType::IN_ACTIVE_MAP;

    return ActivePiorityType::IN_ACTIVE_AREA;
}

//Returns the lower and upper bracket for bots to be active.
//Ie. 10,20 means all bots in this bracket will be inactive below 10% activityMod, all bots in this bracket will be active above 20% activityMod and scale between those values.
std::pair<uint32, uint32> PlayerbotAI::GetPriorityBracket(ActivePiorityType type)
{
    switch (type)
    {
    case ActivePiorityType::HAS_REAL_PLAYER_MASTER:
    case ActivePiorityType::IS_REAL_PLAYER:
    case ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER:
    case ActivePiorityType::VISIBLE_FOR_PLAYER:
    case ActivePiorityType::IN_BATTLEGROUND:
    case ActivePiorityType::IS_RUNNING_TEST:
        return { 0,0 };
    case ActivePiorityType::IN_INSTANCE:
        return { 0,5 };
    case ActivePiorityType::IS_ALWAYS_ACTIVE:
        return { 0,0 };
    case ActivePiorityType::IN_COMBAT:
    {
        if (sPlayerbotAIConfig.limitCombatActivity)
            return { 99,100 };

        return { 0,10 };
    }
    case ActivePiorityType::IN_BG_QUEUE:
        return { 0,20 };
    case ActivePiorityType::IN_LFG:
        return { 0,30 };
    case ActivePiorityType::NEARBY_PLAYER:
        return { 0,40 };
    case ActivePiorityType::PLAYER_FRIEND:
    case ActivePiorityType::PLAYER_GUILD:
        return { 0,50 };
    case ActivePiorityType::NO_PATH:
        return { 50, 99};
    case ActivePiorityType::IN_ACTIVE_AREA:
    case ActivePiorityType::IN_EMPTY_SERVER:
        return { 50,100 }; //Note lower 100 means multiply by activity percentage.
    case ActivePiorityType::IN_ACTIVE_MAP:
        return { 70,100 };
    case ActivePiorityType::IN_INACTIVE_MAP:
        return { 80,100 };
    default :
        return { 90, 100 };
    }

    return { 90, 100 };
}

bool PlayerbotAI::AllowActive(ActivityType activityType)
{
    // Hotfix 8.33 (twow-repo#544, v37 test realm: "move to travel target" 11 ms per tick with
    // DisableActivityPriorities = 1, every bot path-finding every step): a roster bot on its own,
    // out of combat on a continent and with no player within visibility + react distance, moves the
    // cheap way (MovementAction without detailed move: timed hops along the route). Any player
    // nearby, a real master or combat keeps the detailed move. AiPlayerbot.RosterFarMove = 0: off.
    if (activityType == DETAILED_MOVE_ACTIVITY && sPlayerbotAIConfig.rosterFarMove && !HasRealPlayerMaster() &&
        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !sServerFacade.IsInCombat(bot) &&
        WorldPosition(bot).isOverworld() &&
        !HasPlayerNearby(WorldPosition(bot).getVisibilityDistance() + sPlayerbotAIConfig.reactDistance))
        return false;

    ActivePiorityType type = GetPriorityType();

    if (activityType == DETAILED_MOVE_ACTIVITY)
    {
        switch (type)
        {
        case ActivePiorityType::HAS_REAL_PLAYER_MASTER:
        case ActivePiorityType::IS_REAL_PLAYER:
        case ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER:
        case ActivePiorityType::IN_INSTANCE:
        case ActivePiorityType::VISIBLE_FOR_PLAYER:
        case ActivePiorityType::IN_COMBAT:
        case ActivePiorityType::NEARBY_PLAYER:
        case ActivePiorityType::IS_RUNNING_TEST:
            return true;
            break;
        case ActivePiorityType::IS_ALWAYS_ACTIVE:
        case ActivePiorityType::IN_BG_QUEUE:
        case ActivePiorityType::IN_LFG:
        case ActivePiorityType::PLAYER_FRIEND:
        case ActivePiorityType::PLAYER_GUILD:
        case ActivePiorityType::NO_PATH:
        case ActivePiorityType::IN_ACTIVE_AREA:
        case ActivePiorityType::IN_EMPTY_SERVER:
        case ActivePiorityType::IN_ACTIVE_MAP:
        case ActivePiorityType::IN_INACTIVE_MAP:
        default:
            break;
        }
    }
    else if (activityType == REACT_ACTIVITY)
    {
        switch (type)
        {
        case ActivePiorityType::HAS_REAL_PLAYER_MASTER:
        case ActivePiorityType::IS_REAL_PLAYER:
        case ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER:
        case ActivePiorityType::IN_INSTANCE:
        case ActivePiorityType::IS_ALWAYS_ACTIVE:
        case ActivePiorityType::IS_RUNNING_TEST:
        case ActivePiorityType::IN_COMBAT:
            return true;
        case ActivePiorityType::VISIBLE_FOR_PLAYER:
            if (sPlayerbotAIConfig.forceActiveWhenNearPlayer)
                return true;
            break;
        case ActivePiorityType::NEARBY_PLAYER:
        case ActivePiorityType::IN_BG_QUEUE:
        case ActivePiorityType::IN_LFG:
        case ActivePiorityType::PLAYER_FRIEND:
        case ActivePiorityType::PLAYER_GUILD:
        case ActivePiorityType::NO_PATH:
        case ActivePiorityType::IN_ACTIVE_AREA:
        case ActivePiorityType::IN_EMPTY_SERVER:
        case ActivePiorityType::IN_ACTIVE_MAP:
        case ActivePiorityType::IN_INACTIVE_MAP:
        default:
            break;
        }
    }

    std::pair<uint8, uint8> priorityBracket = GetPriorityBracket(type);

    float activityPercentage = sRandomPlayerbotMgr.getActivityPercentage(); //Activity between 0 and 100.

    if (!priorityBracket.second) //No scaling
        return true;

    if (priorityBracket.first >= activityPercentage)
        return false;
    if (priorityBracket.second <= activityPercentage && priorityBracket.second < 100)
        return true;

    float activePerc = (activityPercentage - priorityBracket.first) / (priorityBracket.second - priorityBracket.first);

    activePerc *= (priorityBracket.second == 100) ? sPlayerbotAIConfig.botActiveAlone : 100;

    uint32 ActivityNumber = GetFixedBotNumber(BotTypeNumber::ACTIVITY_TYPE_NUMBER, 100, activePerc * 0.01f); //The last number if the amount it cycles per min. Currently set to 1% of the active bots.

    return ActivityNumber <= (activePerc);           //The given percentage of bots should be active and rotate 1% of those active bots each minute.
}

bool PlayerbotAI::AllowActivity(ActivityType activityType, bool checkNow)
{
    if (!allowActiveCheckTimer[activityType])
        allowActiveCheckTimer[activityType] = time(NULL);

    if (!checkNow && time(NULL) < (allowActiveCheckTimer[activityType] + 5))
        return allowActive[activityType];

    bool allowed = AllowActive(activityType);
    allowActive[activityType] = allowed;
    allowActiveCheckTimer[activityType] = time(NULL);
    return allowed;
}

// twow-repo#333 M2 shadow counter (OB-00 06.11.2026; log only): the item cheat stood in for an item. Nothing without the Trace key.
void PlayerbotAI::NoteCheatItem(ai::cheat_item::Site site, uint32 amount)
{
    if (!sPlayerbotAIConfig.cheatItemTrace || !amount)
        return;

    cheatItemCounts.Add(site, amount);
}

// One "[CheatItem]" line per bot and kFlushSeconds window with the window's increments (all sites, fixed columns); a window
// with nothing counted writes no line. The first call only starts the window.
void PlayerbotAI::FlushCheatItem()
{
    if (!sPlayerbotAIConfig.cheatItemTrace || !bot)
        return;

    uint64 const now = uint64(time(nullptr));
    if (!cheatItemWindowStart)
    {
        cheatItemWindowStart = now;
        return;
    }

    if (!ai::cheat_item::ShouldFlush(now, cheatItemWindowStart))
        return;

    if (cheatItemCounts.Any())
        sLog.outBasic("[CheatItem] bot=%u level=%u class=%u seconds=%u %s", bot->GetGUIDLow(), bot->GetLevel(), bot->getClass(),
            uint32(now - cheatItemWindowStart), ai::cheat_item::Format(cheatItemCounts).c_str());

    cheatItemCounts.Reset();
    cheatItemWindowStart = now;
}

bool PlayerbotAI::HasCheat(BotCheatMask mask) const
{
    if (((uint32)mask & (uint32)cheatMask) != 0)
        return true;

    if (sRandomPlayerbotMgr.IsRandomBot(bot))
    {
        if (((uint32)mask & sPlayerbotAIConfig.rndBotCheatMask) != 0)
            return true;
    }
    else
    {
        if (((uint32)mask & sPlayerbotAIConfig.botCheatMask) != 0)
            return true;
    }

    return false;
}

bool PlayerbotAI::IsOpposing(Player* player)
{
    return IsOpposing(player->getRace(), bot->getRace());
}

bool PlayerbotAI::IsOpposing(uint8 race1, uint8 race2)
{
    return (IsAlliance(race1) && !IsAlliance(race2)) || (!IsAlliance(race1) && IsAlliance(race2));
}

void PlayerbotAI::RemoveShapeshift()
{
    RemoveAura("bear form");
    RemoveAura("dire bear form");
    RemoveAura("moonkin form");
    RemoveAura("travel form");
    RemoveAura("cat form");
    RemoveAura("flight form");
    RemoveAura("swift flight form");
    RemoveAura("aquatic form");
    RemoveAura("ghost wolf");
    RemoveAura("tree of life");
}

uint32 PlayerbotAI::GetEquipGearScore(Player* player, bool withBags, bool withBank)
{
    std::vector<uint32> gearScore(EQUIPMENT_SLOT_END);
    uint32 twoHandScore = 0;

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            _fillGearScoreData(player, item, &gearScore, twoHandScore);
    }

    if (withBags)
    {
        // check inventory
        for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore);
        }

        // check bags
        for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        {
            if (Bag* pBag = (Bag*)player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* item2 = pBag->GetItemByPos(j))
                        _fillGearScoreData(player, item2, &gearScore, twoHandScore);
                }
            }
        }
    }

    if (withBank)
    {
        for (uint8 i = BANK_SLOT_ITEM_START; i < BANK_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore);
        }

        for (uint8 i = BANK_SLOT_BAG_START; i < BANK_SLOT_BAG_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                if (item->IsBag())
                {
                    Bag* bag = (Bag*)item;
                    for (uint8 j = 0; j < bag->GetBagSize(); ++j)
                    {
                        if (Item* item2 = bag->GetItemByPos(j))
                            _fillGearScoreData(player, item2, &gearScore, twoHandScore);
                    }
                }
            }
        }
    }

    uint8 count = EQUIPMENT_SLOT_END - 2;   // ignore body and tabard slots
    uint32 sum = 0;

    // check if 2h hand is higher level than main hand + off hand
    if (gearScore[EQUIPMENT_SLOT_MAINHAND] + gearScore[EQUIPMENT_SLOT_OFFHAND] < twoHandScore * 2)
    {
        gearScore[EQUIPMENT_SLOT_OFFHAND] = 0;  // off hand is ignored in calculations if 2h weapon has higher score
        --count;
        gearScore[EQUIPMENT_SLOT_MAINHAND] = twoHandScore;
    }

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
       sum += gearScore[i];
    }

    if (count)
    {
        uint32 res = uint32(sum / count);
        return res;
    }
    else
        return 0;
}

uint32 PlayerbotAI::GetEquipStatsValue(Player* player)
{
    uint32 statsValue = 0;
    uint32 specId = sRandomItemMgr.GetPlayerSpecId(player);

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            statsValue += sRandomItemMgr.GetStatWeight(item->GetProto()->ItemId, specId);
    }

    return statsValue;
}

void PlayerbotAI::_fillGearScoreData(Player *player, Item* item, std::vector<uint32>* gearScore, uint32& twoHandScore)
{
    if (!item)
        return;

    if (player->CanUseItem(item->GetProto()) != EQUIP_ERR_OK)
        return;

    uint8 type   = item->GetProto()->InventoryType;
    uint32 level = item->GetProto()->ItemLevel;

    switch (type)
    {
        case INVTYPE_2HWEAPON:
            twoHandScore = std::max(twoHandScore, level);
            break;
        case INVTYPE_WEAPON:
        case INVTYPE_WEAPONMAINHAND:
            (*gearScore)[SLOT_MAIN_HAND] = std::max((*gearScore)[SLOT_MAIN_HAND], level);
            break;
        case INVTYPE_SHIELD:
        case INVTYPE_WEAPONOFFHAND:
        case INVTYPE_HOLDABLE:
            (*gearScore)[EQUIPMENT_SLOT_OFFHAND] = std::max((*gearScore)[EQUIPMENT_SLOT_OFFHAND], level);
            break;
        case INVTYPE_THROWN:
        case INVTYPE_RANGEDRIGHT:
        case INVTYPE_RANGED:
        case INVTYPE_QUIVER:
        case INVTYPE_RELIC:
            (*gearScore)[EQUIPMENT_SLOT_RANGED] = std::max((*gearScore)[EQUIPMENT_SLOT_RANGED], level);
            break;
        case INVTYPE_HEAD:
            (*gearScore)[EQUIPMENT_SLOT_HEAD] = std::max((*gearScore)[EQUIPMENT_SLOT_HEAD], level);
            break;
        case INVTYPE_NECK:
            (*gearScore)[EQUIPMENT_SLOT_NECK] = std::max((*gearScore)[EQUIPMENT_SLOT_NECK], level);
            break;
        case INVTYPE_SHOULDERS:
            (*gearScore)[EQUIPMENT_SLOT_SHOULDERS] = std::max((*gearScore)[EQUIPMENT_SLOT_SHOULDERS], level);
            break;
        case INVTYPE_BODY:
            (*gearScore)[EQUIPMENT_SLOT_BODY] = std::max((*gearScore)[EQUIPMENT_SLOT_BODY], level);
            break;
        case INVTYPE_CHEST:
        case INVTYPE_ROBE:
            (*gearScore)[EQUIPMENT_SLOT_CHEST] = std::max((*gearScore)[EQUIPMENT_SLOT_CHEST], level);
            break;
        case INVTYPE_WAIST:
            (*gearScore)[EQUIPMENT_SLOT_WAIST] = std::max((*gearScore)[EQUIPMENT_SLOT_WAIST], level);
            break;
        case INVTYPE_LEGS:
            (*gearScore)[EQUIPMENT_SLOT_LEGS] = std::max((*gearScore)[EQUIPMENT_SLOT_LEGS], level);
            break;
        case INVTYPE_FEET:
            (*gearScore)[EQUIPMENT_SLOT_FEET] = std::max((*gearScore)[EQUIPMENT_SLOT_FEET], level);
            break;
        case INVTYPE_WRISTS:
            (*gearScore)[EQUIPMENT_SLOT_WRISTS] = std::max((*gearScore)[EQUIPMENT_SLOT_WRISTS], level);
            break;
        case INVTYPE_HANDS:
            (*gearScore)[EQUIPMENT_SLOT_HANDS] = std::max((*gearScore)[EQUIPMENT_SLOT_HANDS], level);
            break;
        // equipped gear score check uses both rings and trinkets for calculation, assume that for bags/banks it is the same
        // with keeping second highest score at second slot
        case INVTYPE_FINGER:
        {
            if ((*gearScore)[EQUIPMENT_SLOT_FINGER1] < level)
            {
                (*gearScore)[EQUIPMENT_SLOT_FINGER2] = (*gearScore)[EQUIPMENT_SLOT_FINGER1];
                (*gearScore)[EQUIPMENT_SLOT_FINGER1] = level;
            }
            else if ((*gearScore)[EQUIPMENT_SLOT_FINGER2] < level)
                (*gearScore)[EQUIPMENT_SLOT_FINGER2] = level;
            break;
        }
        case INVTYPE_TRINKET:
        {
            if ((*gearScore)[EQUIPMENT_SLOT_TRINKET1] < level)
            {
                (*gearScore)[EQUIPMENT_SLOT_TRINKET2] = (*gearScore)[EQUIPMENT_SLOT_TRINKET1];
                (*gearScore)[EQUIPMENT_SLOT_TRINKET1] = level;
            }
            else if ((*gearScore)[EQUIPMENT_SLOT_TRINKET2] < level)
                (*gearScore)[EQUIPMENT_SLOT_TRINKET2] = level;
            break;
        }
        case INVTYPE_CLOAK:
            (*gearScore)[EQUIPMENT_SLOT_BACK] = std::max((*gearScore)[EQUIPMENT_SLOT_BACK], level);
            break;
        default:
            break;
    }
}

std::string PlayerbotAI::BotStateToString(BotState state)
{
    switch (state)
    {
        case BotState::BOT_STATE_COMBAT: return "Combat";
        case BotState::BOT_STATE_NON_COMBAT: return "Non Combat";
        case BotState::BOT_STATE_DEAD: return "Dead";
        case BotState::BOT_STATE_REACTION: return "Reaction";
        default: return "";
    }
}

std::string PlayerbotAI::GetDefaultMovementStrategy()
{
    // Player master -> follow
    if (HasActivePlayerMaster())
        return "follow";

    // Bot/no master -> wander
    return "wander";
}

void PlayerbotAI::EnsureDefaultMovementStrategy(Player* requester)
{
    std::string movement = GetDefaultMovementStrategy();

    for (BotState state : { BotState::BOT_STATE_REACTION, BotState::BOT_STATE_NON_COMBAT })
    {
        if (HasStrategy("stay", state))
            ChangeStrategy("-stay", state);

        if (!HasStrategy(movement, state))
            ChangeStrategy("+" + movement, state);
    }

    if (requester)
    {
        TellPlayerNoFacing(
            requester,
            "Welcome back!",
            PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,
            false
        );
    }
}

std::string PlayerbotAI::HandleRemoteCommand(std::string command)
{
    if (command == "state")
    {
        switch (currentState)
        {
        case BotState::BOT_STATE_COMBAT:
            return "combat";
        case BotState::BOT_STATE_DEAD:
            return "dead";
        case BotState::BOT_STATE_NON_COMBAT:
            return "non-combat";
        default:
            return "unknown";
        }
    }
    else if (command == "position")
    {
        std::ostringstream out; out << bot->GetPositionX() << " " << bot->GetPositionY() << " " << bot->GetPositionZ() << " " << bot->GetMapId() << " " << bot->GetOrientation();
        uint32 area = sServerFacade.GetAreaId(bot);
        if (const AreaTableEntry* areaEntry = GetAreaEntryByAreaID(area))
        {
            if (AreaTableEntry const* zoneEntry = areaEntry->zone ? GetAreaEntryByAreaID(areaEntry->zone) : areaEntry)
                out << " |" << zoneEntry->area_name[0] << "|";
        }
        return out.str();
    }
    else if (command == "tpos")
    {
        Unit* target = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (!target) {
            return "";
        }

        std::ostringstream out; out << target->GetPositionX() << " " << target->GetPositionY() << " " << target->GetPositionZ() << " " << target->GetMapId() << " " << target->GetOrientation();
        return out.str();
    }
    else if (command == "target")
    {
        Unit* target = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (!target) {
            return "";
        }

        return target->GetName();
    }
    else if (command == "hp")
    {
        int pct = (int)((static_cast<float> (bot->GetHealth()) / bot->GetMaxHealth()) * 100);
        std::ostringstream out; out << pct << "%";

        Unit* target = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (!target) {
            return out.str();
        }

        pct = (int)((static_cast<float> (target->GetHealth()) / target->GetMaxHealth()) * 100);
        out << " / " << pct << "%";
        return out.str();
    }
    else if (command == "combat")
    {
        std::ostringstream out;

        bool unitFlagInCombat = bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IN_COMBAT);
        out << "UNIT_FLAG_IN_COMBAT: " << (unitFlagInCombat ? "SET" : "clear");

        out << ", IsInCombat(): " << (bot->IsInCombat() ? "true" : "false");

        out << ", CMaNGOS attackers: " << bot->getAttackers().size();

        Unit* victim = bot->GetVictim();
        out << ", victim: " << (victim ? victim->GetName() : "none");

        out << " | BotAI: current target: ";
        Unit* aiTarget = *GetAiObjectContext()->GetValue<Unit*>("current target");
        if (aiTarget)
        {
            out << aiTarget->GetName() << " (" << aiTarget->GetObjectGuid().GetCounter() << ")";
            bool isInvalid = GetAiObjectContext()->GetValue<bool>("invalid target", "current target")->Get();
            out << ", invalid: " << (isInvalid ? "YES" : "no");
        }
        else
        {
            out << "none";
        }

        bool hasAttackers = GetAiObjectContext()->GetValue<bool>("has attackers")->Get();
        out << ", has attackers: " << (hasAttackers ? "true" : "false");

        out << " | Selection: " << bot->GetSelectionGuid().GetCounter();

        return out.str();
    }
    else if (command == "strategy")
    {
        return currentEngine->ListStrategies();
    }
    else if (command == "action")
    {
        return currentEngine->GetLastAction();
    }
    else if (command == "values")
    {
        return GetAiObjectContext()->FormatValues();
    }
    else if (command == "travel")
    {
        std::ostringstream out;

        TravelTarget* target = GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get();

        if (target->GetGroupmember() && target->GetGroupmember().GetPlayer())
            out << target->GetGroupmember().GetPlayer()->GetName() << "'s ";

        if (target->GetDestination()) {
            out << "Target: " << target->GetDestination()->GetTitle();
        }

        if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_NONE)
        {
            out << "\nStatus: ";
            if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_READY)
                out << "ready";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_PREPARE)
                out << "preparing";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_TRAVEL)
                out << (target->IsForced() ? "forced traveling" : "traveling");
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_WORK)
                out << "working";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_COOLDOWN)
                out << "cooldown";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << "expired";

            if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << " [for " << (target->GetTimeLeft() / 1000) << "s]";

            if (target->GetRetryCount(true) || target->GetRetryCount(false))
                out << "(retry " << target->GetRetryCount(true) << "/" << target->GetRetryCount(false) << ")";           
        }

        return out.str();
    }
    else if (command == "traveldetail")
    {
        std::ostringstream out;

        TravelTarget* target = GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get();

        if (target->GetGroupmember() && target->GetGroupmember().GetPlayer())
            out << target->GetGroupmember().GetPlayer()->GetName() << "'s ";

        if (target->GetDestination()) {
            out << target->GetDestination()->GetShortName() << " travel target";

            out << "\nTarget: " << target->GetDestination()->GetTitle();

            out << "\nDistance " << round(target->GetDestination()->DistanceTo(bot)) << "y";

            if (*target->GetPosition())
            {
                out << "\nLocation: " << target->GetPosition()->getAreaName();
                out << " (" << round(target->GetPosition()->distance(bot)) << "y)";
            }
        }
        
        if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_NONE)
        {
            out << "\nStatus: ";
            if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_READY)
                out << "ready";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_PREPARE)
                out << "preparing";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_TRAVEL)
                out << (target->IsForced() ? "forced traveling" : "traveling");
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_WORK)
                out << "working";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_COOLDOWN)
                out << "cooldown";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << "expired";

            if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << " [for " << (target->GetTimeLeft() / 1000) << "s]";

            if (target->GetRetryCount(true) || target->GetRetryCount(false))
                out << "(retry " << target->GetRetryCount(true) << "/" << target->GetRetryCount(false) << ")";

            if (target->GetConditions().size())
            {
                out << "\nConditions: ";

                for (auto& condition : target->GetConditions())
                {
                    AiObjectContext* context = GetAiObjectContext();
                    out << condition;
                    if (AI_VALUE(bool, condition))
                        out << " (true)";
                    else
                        out << " (false)";

                    if (condition != target->GetConditions().back())
                        out << ", ";
                }
            }
        }

        return out.str();
    }
    else if (command.find("budget") == 0)
    {
        std::string sub;

        if (command.size() > 7)
            sub = command.substr(7);

        std::ostringstream out;

        AiObjectContext* context = GetAiObjectContext();

        if (sub.empty())
        {
            out << "Current money: " << ChatHelper::formatMoney(bot->GetMoney()) << " free to use:" << ChatHelper::formatMoney(AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::anything)) << "\n";
            out << "Purpose: Needed | Available\n";
        }

        for (uint32 i = 1; i < (uint32)NeedMoneyFor::anything; i++)
        {
            NeedMoneyFor needMoneyFor = NeedMoneyFor(i);

            std::unordered_map<NeedMoneyFor, std::string> needStrMap =
            { { NeedMoneyFor::none, "nothing"},
              { NeedMoneyFor::repair, "repair"},
              { NeedMoneyFor::ammo, "ammo"},
              { NeedMoneyFor::spells, "spells"},
              { NeedMoneyFor::travel, "travel"},
              { NeedMoneyFor::consumables, "consumables"},
              { NeedMoneyFor::gear, "gear"},
              { NeedMoneyFor::guild, "guild"},
              { NeedMoneyFor::tradeskill, "tradeskill"},
              { NeedMoneyFor::skilltraining, "skilltraining"},
              { NeedMoneyFor::ah, "ah"},
              { NeedMoneyFor::mount, "mount"},
              { NeedMoneyFor::anything, "anything"}};

            if (!sub.empty() && needStrMap.at(needMoneyFor).find(sub) == std::string::npos)
                continue;

            out <<  needStrMap.at(needMoneyFor);

            out << ": " << ChatHelper::formatMoney(AI_VALUE2(uint32, "money needed for", i)) << " | " << ChatHelper::formatMoney(AI_VALUE2(uint32, "free money for", i));

            if (i != (uint32)NeedMoneyFor::mount)
                out << "\n";
        }

        return out.str();
    }
    std::ostringstream out; out << "invalid command: " << command;
    return out.str();
}

bool PlayerbotAI::HasSkill(SkillType skill)
{
    return bot->HasSkill(skill) && bot->GetSkillValue(skill) > 0;
}

bool ChatHandler::HandlePlayerbotCommand(char* args)
{
    return PlayerbotMgr::HandlePlayerbotMgrCommand(this, args);
}

bool ChatHandler::HandleRandomPlayerbotCommand(char* args)
{
    return RandomPlayerbotMgr::HandlePlayerbotConsoleCommand(this, args);
}

//Dummy handler until Chat.h can be modified.
bool ChatHandler::HandleAhBotCommand(char* args)
{
    return false;
}

float PlayerbotAI::GetRange(std::string type)
{
    float val = 0;

    if (type == "follow" && bot->GetGroup() && bot->GetGroup()->IsRaidGroup())
        type = "followraid";

    if (aiObjectContext) val = aiObjectContext->GetValue<float>("range", type)->Get();
    if (abs(val) >= 0.1f) return val;

    if (type == "spell") return sPlayerbotAIConfig.spellDistance;
    if (type == "shoot") return sPlayerbotAIConfig.shootDistance;
    if (type == "flee") return sPlayerbotAIConfig.fleeDistance;
    if (type == "heal") return sPlayerbotAIConfig.healDistance;
    if (type == "follow") return sPlayerbotAIConfig.followDistance;
    if (type == "guard") return sPlayerbotAIConfig.sightDistance;
    if (type == "followraid") return sPlayerbotAIConfig.raidFollowDistance;
    if (type == "wandermin") return sPlayerbotAIConfig.wanderMinDistance;
    if (type == "wandermax") return sPlayerbotAIConfig.wanderMaxDistance;
    if (type == "attack") return 0;
    return 0;
}

//Copy from reputation GetFactionReaction
ReputationRank PlayerbotAI::GetFactionReaction(FactionTemplateEntry const* thisTemplate, FactionTemplateEntry const* otherTemplate)
{
    MANGOS_ASSERT(thisTemplate)
        MANGOS_ASSERT(otherTemplate)

        // Original logic begins

        if (otherTemplate->factionGroupMask & thisTemplate->enemyGroupMask)
            return REP_HOSTILE;

    if (thisTemplate->enemyFaction[0] && otherTemplate->faction)
    {
        for (unsigned int i : thisTemplate->enemyFaction)
        {
            if (i == otherTemplate->faction)
                return REP_HOSTILE;
        }
    }

    if (otherTemplate->factionGroupMask & thisTemplate->friendGroupMask)
        return REP_FRIENDLY;

    if (thisTemplate->friendFaction[0] && otherTemplate->faction)
    {
        for (unsigned int i : thisTemplate->friendFaction)
        {
            if (i == otherTemplate->faction)
                return REP_FRIENDLY;
        }
    }

    if (thisTemplate->factionGroupMask & otherTemplate->friendGroupMask)
        return REP_FRIENDLY;

    if (otherTemplate->friendFaction[0] && thisTemplate->faction)
    {
        for (unsigned int i : otherTemplate->friendFaction)
        {
            if (i == thisTemplate->faction)
                return REP_FRIENDLY;
        }
    }
    return REP_NEUTRAL;
}

bool PlayerbotAI::AddAura(Unit* unit, uint32 spellId)
{
    // number or [name] Shift-click form |color|Hspell:spell_id|h[name]|h|r or Htalent form

    SpellEntry const* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
    if (!spellInfo)
        return false;

    if (!IsSpellAppliesAura(spellInfo, (1 << EFFECT_INDEX_0) | (1 << EFFECT_INDEX_1) | (1 << EFFECT_INDEX_2)) &&
        !IsSpellHaveEffect(spellInfo, SPELL_EFFECT_PERSISTENT_AREA_AURA))
    {
        return false;
    }

    SpellAuraHolder* holder = CreateSpellAuraHolder(spellInfo, unit, unit, unit);

    for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        uint8 eff = spellInfo->Effect[i];
        if (eff >= MAX_SPELL_EFFECTS)
            continue;
        if (IsAreaAuraEffect(eff) ||
            eff == SPELL_EFFECT_APPLY_AURA ||
            eff == SPELL_EFFECT_PERSISTENT_AREA_AURA)
        {
            int32 basePoints = spellInfo->CalculateSimpleValue(SpellEffectIndex(i));
            int32 damage = basePoints;
            Aura* aur = CreateAura(spellInfo, SpellEffectIndex(i), &damage, holder, unit);
            holder->AddAura(aur, SpellEffectIndex(i));
        }
    }
    if (!unit->AddSpellAuraHolder(holder))
        holder = nullptr;

    return true;
}

void PlayerbotAI::InventoryIterateItems(IterateItemsVisitor* visitor, IterateItemsMask mask)
{
    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS)
        InventoryIterateItemsInBags(visitor);

    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP)
        InventoryIterateItemsInEquip(visitor);

    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BANK)
        InventoryIterateItemsInBank(visitor);

    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BUYBACK)
        InventoryIterateItemsInBuyBack(visitor);
}

std::vector<Bag*> PlayerbotAI::GetEquippedAnyBags()
{
    std::vector<Bag*> bags;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* bag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            bags.push_back(bag);
        }
    }

    return bags;
}

std::vector<Bag*> PlayerbotAI::GetEquippedQuivers()
{
    std::vector<Bag*> bags;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* bag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (bag->GetProto()->Class == ITEM_CLASS_QUIVER)
            {
                bags.push_back(bag);
            }
        }
    }

    return bags;
}

std::vector<Item*> PlayerbotAI::GetInventoryAndEquippedItems()
{
    std::vector<Item*> items;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    items.push_back(pItem);
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; slot++)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        {
            items.push_back(pItem);
        }
    }

    return items;
}

std::vector<Item*> PlayerbotAI::GetInventoryItems()
{
    std::vector<Item*> items;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    items.push_back(pItem);
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    return items;
}

uint32 PlayerbotAI::GetInventoryItemsCountWithId(uint32 itemId)
{
    uint32 count = 0;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    if (pItem->GetProto()->ItemId == itemId)
                    {
                        count += pItem->GetCount();
                    }
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                count += pItem->GetCount();
            }
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                count += pItem->GetCount();
            }
        }
    }

    return count;
}

bool PlayerbotAI::HasItemInInventory(uint32 itemId)
{

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    if (pItem->GetProto()->ItemId == itemId)
                    {
                        return true;
                    }
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                return true;
            }
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                return true;
            }
        }
    }

    return false;
}

/*
* @return true if has stacks which are not full for these items
*/
bool PlayerbotAI::HasNotFullStacksInBagsForLootItems(LootItemList &lootItemList)
{
    for (auto lootItem : lootItemList)
    {
        for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        {
            if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* pItem = pBag->GetItemByPos(j))
                    {
                        if (pItem->GetProto()->ItemId == lootItem.itemId
                            && pItem->GetCount() < pItem->GetMaxStackCount())
                        {
                            return true;
                        }
                    }
                }
            }
        }

        for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        {
            if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                if (pItem->GetProto()->ItemId == lootItem.itemId
                    && pItem->GetCount() < pItem->GetMaxStackCount())
                {
                    return true;
                }
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasQuestItemsInWOLootList(WorldObject* wo)
{
    if (!wo)
        return false;

    LootItemList lootItemList = {};

    // Penqle's loot is on Creature/GameObject; dispatch via cast.
    Loot* woLoot = nullptr;
    if (wo->IsCreature()) woLoot = ((Creature*)wo)->m_loot;
    else if (wo->IsGameObject()) woLoot = ((GameObject*)wo)->m_loot;
    if (woLoot)
        woLoot->GetLootItemsListFor(bot, lootItemList);

    if (HasQuestItemsInLootList(lootItemList))
    {
        return true;
    }

    return false;
}

bool PlayerbotAI::HasQuestItemsInLootList(LootItemList &lootItemList)
{
    for (auto lootItem : lootItemList)
    {
        if (lootItem.lootItemType == LOOTITEM_TYPE_QUEST)
        {
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::CanLootSomethingFromWO(WorldObject* wo)
{
    if (!wo)
        return false;

    ObjectGuid guid = wo->GetObjectGuid();
    if (guid.IsCreature())
    {
        Creature* creature = GetCreature(guid);
        if (creature && sServerFacade.GetDeathState(creature) == CORPSE)
        {
            if (creature->m_loot->GetGoldAmount() > 0)
            {
                return true;
            }
            LootItemList lootItemList = {};

            if (creature->m_loot)
                creature->m_loot->GetLootItemsListFor(bot, lootItemList);

            if (HasNotFullStacksInBagsForLootItems(lootItemList))
            {
                return true;
            }
        }
    }
    else if (wo->IsGameObject())
    {
        GameObject* go = GetGameObject(guid);
        if (go)
        {
            LootItemList lootItemList = {};

            if (go->m_loot)
                go->m_loot->GetLootItemsListFor(bot, lootItemList);

            if (HasNotFullStacksInBagsForLootItems(lootItemList))
            {
                return true;
            }
        }
    }

    return false;
}

void PlayerbotAI::InventoryIterateItemsInBags(IterateItemsVisitor* visitor)
{
    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            if (!visitor->Visit(pItem))
                return;

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            if (!visitor->Visit(pItem))
                return;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                if (Item* pItem = pBag->GetItemByPos(j))
                    if (!visitor->Visit(pItem))
                        return;
}

void PlayerbotAI::InventoryIterateItemsInEquip(IterateItemsVisitor* visitor)
{
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; slot++)
    {
        Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pItem)
            continue;

        if (!visitor->Visit(pItem))
            return;
    }
}

void PlayerbotAI::InventoryIterateItemsInBank(IterateItemsVisitor* visitor)
{
    for (uint8 slot = BANK_SLOT_ITEM_START; slot < BANK_SLOT_ITEM_END; slot++)
    {
        Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pItem)
            continue;

        if (!visitor->Visit(pItem))
            return;
    }

    for (int i = BANK_SLOT_BAG_START; i < BANK_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pBag)
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* pItem = pBag->GetItemByPos(j))
                    {
                        if (!pItem)
                            continue;

                        if (!visitor->Visit(pItem))
                            return;
                    }
                }
            }
        }
    }

}

void PlayerbotAI::InventoryIterateItemsInBuyBack(IterateItemsVisitor* visitor)
{
    for (uint8 slot = BUYBACK_SLOT_START; slot < BUYBACK_SLOT_END; slot++)
    {
        Item* pItem = bot->GetItemFromBuyBackSlot(slot);
        if (!pItem)
            continue;

        if (!visitor->Visit(pItem))
            return;
    }
}

bool compare_items(const ItemPrototype* proto1, const ItemPrototype* proto2)
{
    if (proto1->Class != proto2->Class)
        return proto1->Class > proto2->Class;

    if (proto1->SubClass != proto2->SubClass)
        return proto1->SubClass < proto2->SubClass;

    if (proto1->Quality != proto2->Quality)
        return proto1->Quality < proto2->Quality;

    if (proto1->ItemLevel != proto2->ItemLevel)
        return proto1->ItemLevel > proto2->ItemLevel;

    return false;
}

bool compare_items_by_level(const Item* item1, const Item* item2)
{
    return compare_items(item1->GetProto(), item2->GetProto());
}

void PlayerbotAI::InventoryTellItems(Player* player, std::map<uint32, int> itemMap, std::map<uint32, bool> soulbound)
{
    std::list<ItemPrototype const*> items;
    for (std::map<uint32, int>::iterator i = itemMap.begin(); i != itemMap.end(); i++)
    {
        items.push_back(sObjectMgr.GetItemPrototype(i->first));
    }

    items.sort(compare_items);

    uint32 oldClass = -1;
    for (std::list<ItemPrototype const*>::iterator i = items.begin(); i != items.end(); i++)
    {
        ItemPrototype const* proto = *i;

        if (proto->Class != oldClass)
        {
            oldClass = proto->Class;
            switch (proto->Class)
            {
            case ITEM_CLASS_CONSUMABLE:
                TellPlayer(player, "--- consumable ---");
                break;
            case ITEM_CLASS_CONTAINER:
                TellPlayer(player, "--- container ---");
                break;
            case ITEM_CLASS_WEAPON:
                TellPlayer(player, "--- weapon ---");
                break;
            case ITEM_CLASS_ARMOR:
                TellPlayer(player, "--- armor ---");
                break;
            case ITEM_CLASS_REAGENT:
                TellPlayer(player, "--- reagent ---");
                break;
            case ITEM_CLASS_PROJECTILE:
                TellPlayer(player, "--- projectile ---");
                break;
            case ITEM_CLASS_TRADE_GOODS:
                TellPlayer(player, "--- trade goods ---");
                break;
            case ITEM_CLASS_RECIPE:
                TellPlayer(player, "--- recipe ---");
                break;
            case ITEM_CLASS_QUIVER:
                TellPlayer(player, "--- quiver ---");
                break;
            case ITEM_CLASS_QUEST:
                TellPlayer(player, "--- quest items ---");
                break;
            case ITEM_CLASS_KEY:
                TellPlayer(player, "--- keys ---");
                break;
            case ITEM_CLASS_MISC:
                TellPlayer(player, "--- other ---");
                break;
            }
        }

        InventoryTellItem(player, proto, itemMap[proto->ItemId], soulbound[proto->ItemId]);
    }
}

void PlayerbotAI::InventoryTellItem(Player* player, ItemPrototype const* proto, int count, bool soulbound)
{
    std::ostringstream out;
    out << GetChatHelper()->formatItem(proto, count);
    if (soulbound)
        out << " (soulbound)";
    TellPlayer(player, out.str());
}

#define VISIT_MASK(visitmask) \
    InventoryIterateItems(&visitor, visitmask);\
    found.insert(visitor.GetResult().begin(), visitor.GetResult().end())

#define VISIT \
    InventoryIterateItems(&visitor, mask);\
    found.insert(visitor.GetResult().begin(), visitor.GetResult().end())

#define RETURN_SORT_FOUND \
    std::list<Item*> result; \
    for (std::set<Item*>::iterator i = found.begin(); i != found.end(); ++i)\
        result.push_back(*i); \
    result.sort(compare_items_by_level); \
    return result

#define RETURN_FOUND \
    std::list<Item*> result; \
    for (std::set<Item*>::iterator i = found.begin(); i != found.end(); ++i)\
        result.push_back(*i); \
    return result


std::list<Item*> PlayerbotAI::InventoryParseItems(std::string text, IterateItemsMask mask)
{
    if (text.empty())
    {
        std::list<Item*> result;
        return result;
    }

    AiObjectContext* context = aiObjectContext;

    std::set<Item*> found;
    size_t pos = text.find(" ");
    int count = pos != std::string::npos ? atoi(text.substr(pos + 1).c_str()) : 999;

    //Look for item id's in the command.
    ItemIds ids = GetChatHelper()->parseItems(text);
    if (!ids.empty() && text.find("usage ") == std::string::npos)
    {
        for (ItemIds::iterator i = ids.begin(); i != ids.end(); i++)
        {
            FindItemByIdVisitor visitor(*i);
            VISIT;
        }

        //We want to stop looking if we found items from links or ids. However if the command is like "all 3" itemId 3 will be found. If so keep looking for more items.
        if (text.find("Hfound:") != -1 || text.find("Hitem:") != -1 || pos == std::string::npos)
        {
            RETURN_SORT_FOUND;
        }
    }

    if (text == "all" || text == "*")
    {
        FindAllItemVisitor visitor;
        VISIT_MASK(mask);
        RETURN_SORT_FOUND;
    }
    else if (text == "equip")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_EQUIP);
        RETURN_SORT_FOUND;
    }
    else if (text == "inventory")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
        RETURN_SORT_FOUND;
    }
    else if (text == "bank")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BANK))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BANK);
        RETURN_SORT_FOUND;
    }
    else if (text == "buyback")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BUYBACK))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BUYBACK);
        RETURN_SORT_FOUND;
    }
    else if (text == "food" || text == "conjured food")
    {
        FindFoodVisitor visitor(bot, 11, (text == "conjured food"));
        VISIT;
    }
    else if (text == "drink" || text == "water" || text == "conjured drink" || text == "conjured water")
    {
        FindFoodVisitor visitor(bot, 59, (text == "conjured drink" || text == "conjured water"));
        VISIT;
    }
    else if (text == "mana potion")
    {
        FindPotionVisitor visitor(bot, SPELL_EFFECT_ENERGIZE);
        VISIT;
        // twow-repo#333 T24 POTFIX (AiPlayerbot.PotionFind.BySpell): the visitor decides alone. No name fallback below,
        // which also returned recipes and Craftsman's Writs ("Recipe: Major Mana Potion") and potions the bot cannot use.
        if (visitor.BySpell())
        {
            RETURN_SORT_FOUND;
        }
    }
    else if (text == "healing potion")
    {
        FindPotionVisitor visitor(bot, SPELL_EFFECT_HEAL);
        VISIT;
        // twow-repo#333 T24 POTFIX (AiPlayerbot.PotionFind.BySpell): as for "mana potion".
        if (visitor.BySpell())
        {
            RETURN_SORT_FOUND;
        }
    }
    else if (text == "mount")
    {
        FindMountVisitor visitor(bot);
        VISIT;
    }
    else if (text == "pet")
    {
        FindPetVisitor visitor(bot);
        VISIT;
    }
    else if (text == "ammo")
    {
        Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        if (pItem)
        {
            FindAmmoVisitor visitor(bot, pItem->GetProto()->SubClass);
            VISIT;
        }
    }
    else if (text == "recipe")
    {
        FindRecipeVisitor visitor(bot);
        VISIT;
    }
    else if (text == "open")
    {
        FindOpenItemVisitor visitor(bot);
        VISIT;
    }
    else if (text == "quest")
    {
        FindQuestItemVisitor visitor(bot);
        VISIT;
    }
    else if (text.find("usage ") == 0)
    {
        FindItemUsageVisitor visitor(bot, ItemUsage(stoi(text.substr(6))));
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
    }
    else if (text == "tradeskill")
    {
        FindItemUsageVisitor visitor(bot, ItemUsage::ITEM_USAGE_SKILL);
        VISIT;
    }
    else if (text == "use")
    {
        FindItemUsageVisitor visitor(bot, ItemUsage::ITEM_USAGE_USE);
        VISIT;
    }
    else if (text == "ah")
    {
        FindItemUsageVisitor visitor(bot, ItemUsage::ITEM_USAGE_AH);
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);

        visitor = FindItemUsageVisitor(bot, ItemUsage::ITEM_USAGE_BROKEN_AH);
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
    }
    else if (text == "vendor")
    {
        bool vendorAH = AI_VALUE(uint8, "bag space") > 80 && !urand(0, 10);
        FindVendorItemsVisitor visitor(bot, vendorAH);
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);      
    }

    uint32 quality = GetChatHelper()->parseItemQuality(text);
    if (quality != MAX_ITEM_QUALITY)
    {
        FindItemsByQualityVisitor visitor(quality, count);
        VISIT;
    }

    uint32 itemClass = MAX_ITEM_CLASS, itemSubClass = 0;
    GetChatHelper()->parseItemClass(text, &itemClass, &itemSubClass);
    if (itemClass != MAX_ITEM_CLASS)
    {
        FindItemsByClassVisitor visitor(itemClass, itemSubClass);
        VISIT;
    }

    uint32 fromSlot = GetChatHelper()->parseSlot(text);
    if (fromSlot != EQUIPMENT_SLOT_END)
    {
        if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP)
        {
            Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, fromSlot);
            if (item)
                found.insert(item);
        }

        FindItemBySlotVisitor visitor(bot, fromSlot);
        VISIT;
    }

    ItemIds outfit = InventoryFindOutfitItems(text);
    if (!outfit.empty())
    {
        FindItemByIdsVisitor visitor(outfit);
        VISIT;
    }

    if (found.size() == 0 && quality == MAX_ITEM_QUALITY && itemClass == MAX_ITEM_CLASS && fromSlot == EQUIPMENT_SLOT_END && outfit.empty())
    {
        FindNamedItemVisitor visitor(bot, text);
        VISIT;
    }

    RETURN_SORT_FOUND;
}

uint32 PlayerbotAI::InventoryGetItemCount(FindItemVisitor* visitor, IterateItemsMask mask)
{
    InventoryIterateItems(visitor, mask);
    uint32 count = 0;
    std::list<Item*>& items = visitor->GetResult();
    for (std::list<Item*>::iterator i = items.begin(); i != items.end(); ++i)
    {
        Item* item = *i;
        count += item->GetCount();
    }
    return count;
}

ItemIds PlayerbotAI::InventoryFindOutfitItems(std::string name)
{
    AiObjectContext* context = GetAiObjectContext();
    std::list<std::string>& outfits = AI_VALUE(std::list<std::string>&, "outfit list");
    for (std::list<std::string>::iterator i = outfits.begin(); i != outfits.end(); ++i)
    {
        std::string outfit = *i;
        if (name == InventoryParseOutfitName(outfit))
            return InventoryParseOutfitItems(outfit);
    }
    return std::set<uint32>();
}

void PlayerbotAI::AccelerateRespawn(Creature* creature, float accelMod)
{
    if (!creature)
        return;

    if (!sPlayerbotAIConfig.respawnModForPlayerBots && HasRealPlayerMaster())
        return;

    if (!sPlayerbotAIConfig.respawnModForInstances && !WorldPosition(creature).isOverworld())
        return;

    AiObjectContext* context = aiObjectContext;
    if (!accelMod)
    {
        if (!sPlayerbotAIConfig.respawnModHostile && !sPlayerbotAIConfig.respawnModNeutral)
            return;

        uint32 playersNr = AI_VALUE_LAZY(std::list<ObjectGuid>, "nearest friendly players").size()+1;


        if (playersNr <= sPlayerbotAIConfig.respawnModThreshold)
            return;

        playersNr = std::min(playersNr - sPlayerbotAIConfig.respawnModThreshold, sPlayerbotAIConfig.respawnModMax);

        accelMod = playersNr * (creature->CanAttackOnSight(bot) ? sPlayerbotAIConfig.respawnModHostile : sPlayerbotAIConfig.respawnModNeutral) * 0.01f;
    }

    if (!accelMod)
        return;

    uint32 m_respawnDelay;
    uint32 m_corpseAccelerationDecayDelay;

    if (accelMod >= 1)
    {
        m_respawnDelay = 0;
        m_corpseAccelerationDecayDelay = 0;
    }
    else
    {
        CreatureData const* data = sObjectMgr.GetCreatureData(creature->GetDbGuid());

        if (!data)
            return;

        m_respawnDelay = data->GetRandomRespawnTime() * IN_MILLISECONDS;
        m_corpseAccelerationDecayDelay = MINIMUM_LOOTING_TIME;

        uint32 totalDelay = m_respawnDelay + m_corpseAccelerationDecayDelay;

        if (m_respawnDelay < totalDelay * accelMod)
        {
            if ((m_corpseAccelerationDecayDelay- ((totalDelay * accelMod) - m_respawnDelay)) < 0)
                sLog.outError("m_corpseAccelerationDecayDelay: %d, totalDelay: %d, accelMod: %f, m_respawnDelay: %d", m_corpseAccelerationDecayDelay, totalDelay, accelMod, m_respawnDelay);

            m_corpseAccelerationDecayDelay -= (totalDelay * accelMod) - m_respawnDelay;
            m_respawnDelay = 0;
        }
        else
            m_respawnDelay -= totalDelay * accelMod;
    }

    creature->SetRespawnDelay(m_respawnDelay / IN_MILLISECONDS,true);

    if (!m_corpseAccelerationDecayDelay && creature->m_loot)
    {
        // LootAccess wraps Loot* now.
        LootAccess lootAccess(creature->m_loot);

        if (lootAccess.IsLootedForAll()) //No loot left. Just despawn the corpse.
        {
            creature->RemoveCorpse();
            return;
        }

        uint32 defaultDelay = 2 * MINUTE;

        CreatureInfo const* cinfo = creature->GetCreatureInfo();

        if (cinfo->CorpseDelay)
            defaultDelay = cinfo->CorpseDelay;
        else if (sObjectMgr.IsEncounter(creature->GetEntry(), creature->GetMapId()))
        {
            // encounter boss forced decay timer to 1h
            defaultDelay = 3600;                               // TODO: maybe add that to config file
        }
        else
        {
            switch (cinfo->Rank)
            {
            case CREATURE_ELITE_RARE:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_RARE);
                break;
            case CREATURE_ELITE_ELITE:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_ELITE);
                break;
            case CREATURE_ELITE_RAREELITE:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_RAREELITE);
                break;
            case CREATURE_ELITE_WORLDBOSS:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_WORLDBOSS);
                break;
            default:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_NORMAL);
                break;
            }
        }

        defaultDelay *= static_cast<uint32>(IN_MILLISECONDS) / (1+accelMod);

        //We will decrease the loot time by a factor capping at 20 seconds.
        m_corpseAccelerationDecayDelay = std::max(uint32(20 * static_cast<uint32>(IN_MILLISECONDS)), defaultDelay);
        creature->SetCorpseAccelerationDelay(m_corpseAccelerationDecayDelay);

        creature->ReduceCorpseDecayTimer();
        return;
    }
    MANGOS_ASSERT(m_corpseAccelerationDecayDelay < 24 * HOUR * static_cast<uint32>(IN_MILLISECONDS));
    creature->SetCorpseAccelerationDelay(m_corpseAccelerationDecayDelay);
}

std::list<Unit*> PlayerbotAI::GetAllHostileUnitsAroundWO(WorldObject* wo, float distanceAround)
{
    std::list<Unit*> hostileUnits;
    // Search around the world object `wo` (e.g. a lootable corpse) but judge hostility from
    // the BOT's perspective. The 2-arg ctor used the object itself as the friendly-reference,
    // so for a creature corpse it asked "is the dead mob friendly to u?" (flagging neutral
    // critters and even friendly guards as hostile), and for a non-Unit object (GameObject)
    // it set the reference to nullptr and crashed. Passing `bot` fixes both.
    MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck u_check(wo, bot, distanceAround);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(hostileUnits, u_check);
    Cell::VisitAllObjects(wo, searcher, distanceAround);

    // AnyUnfriendlyUnitInObjectRangeCheck uses !IsFriendlyTo (reaction < REP_FRIENDLY), which
    // includes neutral critters and wolves. Strip them out — only units the bot is truly hostile
    // to (reaction <= REP_HOSTILE) are real threats that should block looting.
    hostileUnits.remove_if([this](Unit* u) { return !bot->IsHostileTo(u); });

    return hostileUnits;
}

std::list<Unit*> PlayerbotAI::GetAllHostileNPCNonPetUnitsAroundWO(WorldObject* wo, float distanceAround)
{
    std::list<Unit*> hostileUnitsNonPlayers;
    for (auto hostileUnit : GetAllHostileUnitsAroundWO(wo, distanceAround))
    {
        if (!hostileUnit->IsPlayer() && !hostileUnit->IsCorpse())
        {
            if (hostileUnit->IsCreature())
            {
                Creature* creature = GetCreature(hostileUnit->GetObjectGuid());
                if (!creature || (creature && creature->IsPet()))
                {
                    continue;
                }
            }

            hostileUnitsNonPlayers.push_back(hostileUnit);
        }
    }

    return hostileUnitsNonPlayers;
}

// LLM-012: no thread, no captured session/handler pointer. The future is
// just parked in pendingSessionPackets; UpdateDelayedPackets() -- called
// from this bot's own tick on the world thread -- polls it and re-resolves
// bot->GetSession() at the moment each packet is actually delivered. See the
// comment on the declaration in PlayerbotAI.h for what this replaces.
void PlayerbotAI::SendDelayedPacket(futurePackets futPackets)
{
    DelayedPacketBatch batch;
    batch.futPackets = std::move(futPackets);
    pendingSessionPackets.push_back(std::move(batch));
}

void PlayerbotAI::ReceiveDelayedPacket(futurePackets futPackets)
{
    DelayedPacketBatch batch;
    batch.futPackets = std::move(futPackets);
    pendingReceivePackets.push_back(std::move(batch));
}

template <typename Deliver>
void PlayerbotAI::DrainDelayedPacketBatches(std::vector<PlayerbotAI::DelayedPacketBatch>& batches, uint32 elapsed, Deliver deliver)
{
    for (auto it = batches.begin(); it != batches.end();)
    {
        PlayerbotAI::DelayedPacketBatch& batch = *it;

        if (batch.futPackets.valid() && batch.futPackets.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            bool wasEmpty = batch.ready.empty();
            try
            {
                for (auto& delayedPacket : batch.futPackets.get())
                    batch.ready.push(delayedPacket);
            }
            catch (std::exception const& e)
            {
                // The async LLM/HTTP task threw. futPackets.get() only rethrows
                // once (the future is now invalid either way), and we are on
                // the world thread here -- not a detached thread -- so this
                // catch is what keeps that exception from taking the whole
                // process down via std::terminate().
                sLog.outError("PlayerbotAI: delayed chat packet generation threw: %s", e.what());
            }
            catch (...)
            {
                sLog.outError("PlayerbotAI: delayed chat packet generation threw an unknown exception");
            }

            // The original code slept for the *first* packet's own delay
            // before sending it too (it was inside the same for-loop as every
            // other packet). Arm the countdown here so that delay is honored
            // instead of firing the first packet the instant the future
            // resolves.
            if (wasEmpty && !batch.ready.empty())
                batch.pendingDelayMs = batch.ready.front().second;
        }

        while (!batch.ready.empty() && batch.pendingDelayMs <= 0)
        {
            std::pair<WorldPacket, uint32> delayedPacket = std::move(batch.ready.front());
            batch.ready.pop();
            deliver(delayedPacket.first);
            batch.pendingDelayMs = batch.ready.empty() ? 0 : batch.ready.front().second;
        }

        if (!batch.ready.empty())
            batch.pendingDelayMs -= (int64)elapsed;

        if (batch.Done())
            it = batches.erase(it);
        else
            ++it;
    }
}

namespace
{
    // The reachability the chat managers enforce BEFORE they call
    // HandleCommand, re-applied here because this call does not come through
    // them.
    //
    // HandleCommand itself does no proximity, group, guild or channel
    // filtering at all -- PlayerbotMgr::HandleCommand and
    // RandomPlayerbotMgr::HandleCommand do it on the way in, and every existing
    // caller is one of those. A dialogue command that skipped these would be a
    // command a player could NOT have caused by typing, which is exactly the
    // property this feature is built on. The numbers are copied from
    // RandomPlayerbotMgr::HandleCommand rather than re-derived.
    //
    // Anything not listed is refused. A world, general, trade or LFG channel
    // has no equivalent in those managers (a command there reaches a bot only
    // if it shares the channel, which is a weaker relationship than any of
    // these), and refusing is the conservative half of the guess.
    bool DialogueCommandReaches(Player* bot, Player& speaker, uint32 chatType)
    {
        switch (chatType)
        {
            case CHAT_MSG_WHISPER:
                // Addressed to this bot by name; that IS the relationship.
                return true;
            case CHAT_MSG_SAY:
                return bot->GetMapId() == speaker.GetMapId() &&
                       sServerFacade.GetDistance2d(bot, &speaker) <= 25.0f;
            case CHAT_MSG_YELL:
                return bot->GetMapId() == speaker.GetMapId() &&
                       sServerFacade.GetDistance2d(bot, &speaker) <= 300.0f;
            case CHAT_MSG_PARTY:
            case CHAT_MSG_RAID:
                return speaker.IsInGroup(bot, true);
            case CHAT_MSG_GUILD:
                return bot->GetGuildId() && bot->GetGuildId() == speaker.GetGuildId();
            default:
                return false;
        }
    }
}

void PlayerbotAI::UpdateDeathAddsSnapshot()
{
    if (!bot->IsAlive())
        return;   // keep the last snapshot: OnDeath reads it on this tick or the next
    if (!bot->IsInCombat())
    {
        deathAdds.Clear();
        return;
    }
    Unit::AttackerSet const& attackers = bot->getAttackers();
    uint32 const nowMs = WorldTimer::getMSTime();
    if (!ai::death_adds::Due(deathAdds, nowMs, uint32(attackers.size())))
        return;
    deathAdds.Begin(nowMs, uint32(attackers.size()));
    for (Unit* unit : attackers)
        if (unit && unit->IsCreature() && !deathAdds.Add(unit->GetObjectGuid().GetRawValue()))
            break;
}

// twow-repo#726 PULL-SELF (AiPlayerbot.Grind.PullToSelf; PullSelfPolicy.h): a pull opens one episode, in both cohorts while
// the switch computes (shadow = the comparison arm). Called by AttackAnythingAction after the attack started, and by the tank's pull
// request in a dungeon (dungeon = true, C4). Battlegrounds are not measured.
void PlayerbotAI::OpenPullSelfEpisode(bool dungeon)
{
    if (!ai::pull_self::Computes(sPlayerbotAIConfig.grindPullToSelf) || HasRealPlayerMaster() || bot->InBattleGround())
        return;
    if (pullSelfEpisode.open)
        UpdatePullSelfEpisode();   // a new pull while the old one is open: the old one is closed by the sample below if over
    if (pullSelfEpisode.open)
    {
        // still the same fight: a chained pull belongs to the open episode; a tank's dungeon pull marks it (the grind pull of the
        // same target opened it first with dungeon = 0)
        if (dungeon)
            pullSelfEpisode.dungeon = true;
        return;
    }
    uint32 const nowMs = WorldTimer::getMSTime();
    pullSelfEpisode = ai::pull_self::Episode();
    pullSelfEpisode.open = true;
    pullSelfEpisode.applied = ai::pull_self::Applies(sPlayerbotAIConfig.grindPullToSelf, bot->GetGUIDLow());
    pullSelfEpisode.dungeon = dungeon;
    pullSelfEpisode.startMs = nowMs;
    pullSelfEpisode.lastSampleMs = nowMs;
    pullSelfEpisode.maxAttackers = uint32(bot->getAttackers().size());
}

void PlayerbotAI::UpdatePullSelfEpisode()
{
    using namespace ai::pull_self;
    uint32 const nowMs = WorldTimer::getMSTime();
    uint32 const age = WorldTimer::getMSTimeDiff(pullSelfEpisode.startMs, nowMs);
    bool const dead = !bot->IsAlive();
    bool const inCombat = bot->IsInCombat();
    if (!pullSelfEpisode.engaged)
    {
        // The walk / charge to the target: not yet a fight. Not an adds episode when no combat follows - but counted as dropped
        // (OB-10 V2, 28.11.2026: a death on the approach is the #653 class; the death guard itself comes from deaths.csv per alive hour).
        if (dead || age >= EngageMaxMs)
        {
            Counters& d = counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0];
            (dead ? d.droppedDead : d.droppedNoEngage).fetch_add(1, std::memory_order_relaxed);
            pullSelfEpisode = Episode();
            return;
        }
        if (!inCombat)
            return;
        pullSelfEpisode.engaged = true;
        pullSelfEpisode.engagedMs = nowMs;
        pullSelfEpisode.lastSampleMs = nowMs;
    }
    // The episode ends at the combat end, at the bot's death, or after EpisodeMaxMs from the pull.
    bool const over = dead || age >= EpisodeMaxMs || !inCombat;
    if (!over && pullSelfEpisode.maxAttackers && WorldTimer::getMSTimeDiff(pullSelfEpisode.lastSampleMs, nowMs) < SampleMs)
        return;
    pullSelfEpisode.lastSampleMs = nowMs;
    if (!dead)
    {
        uint32 const n = uint32(bot->getAttackers().size());
        if (n > pullSelfEpisode.maxAttackers)
        {
            // late = the maximum rose more than LateMs after the fight began (#653: the late joiner, median +12 s)
            if (pullSelfEpisode.maxAttackers && n > 1 && WorldTimer::getMSTimeDiff(pullSelfEpisode.engagedMs, nowMs) > LateMs)
                pullSelfEpisode.late = true;
            pullSelfEpisode.maxAttackers = n;
        }
    }
    else if (ai::death_adds::Fresh(deathAdds, nowMs) && deathAdds.attackers > pullSelfEpisode.maxAttackers)
        pullSelfEpisode.maxAttackers = deathAdds.attackers;   // the attacker set before OnDeath (DeathAddsPolicy.h)
    if (!over)
        return;
    Counters& c = counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0];
    uint32 const adds = Adds(pullSelfEpisode.maxAttackers);
    c.pulls.fetch_add(1, std::memory_order_relaxed);
    c.adds.fetch_add(adds, std::memory_order_relaxed);
    if (adds)
        c.pullsWithAdds.fetch_add(1, std::memory_order_relaxed);
    if (pullSelfEpisode.late)
        c.lateAdds.fetch_add(1, std::memory_order_relaxed);
    if (dead)
        c.pullDeaths.fetch_add(1, std::memory_order_relaxed);
    if (bot->getClass() == CLASS_WARRIOR)
    {
        c.warPulls.fetch_add(1, std::memory_order_relaxed);
        c.warAdds.fetch_add(adds, std::memory_order_relaxed);
        if (adds)
            c.warPullsWithAdds.fetch_add(1, std::memory_order_relaxed);
        if (dead)
            c.warPullDeaths.fetch_add(1, std::memory_order_relaxed);
    }
    // One line per episode for the guid-cluster and faction x role readout (OB-10 parity rule 2, f372de71); budgeted.
    if (TakeLineBudget(uint32(time(nullptr))))
        sLog.outBasic("[PullSelf] pull bot=%u cohort=%c class=%u level=%u dungeon=%u applied=%u max_attackers=%u adds=%u late=%u "
            "died=%u charged=%u blocked=%u ms=%u", bot->GetGUIDLow(), ai::cohort::Letter(bot->GetGUIDLow()), uint32(bot->getClass()),
            uint32(bot->GetLevel()), uint32(pullSelfEpisode.dungeon), uint32(pullSelfEpisode.applied), pullSelfEpisode.maxAttackers, adds,
            uint32(pullSelfEpisode.late), uint32(dead), uint32(pullSelfEpisode.charged), uint32(pullSelfEpisode.blocked), age);
    else
        c.linesDropped.fetch_add(1, std::memory_order_relaxed);
    pullSelfEpisode = Episode();
}

uint32 PlayerbotAI::PullSelfNeighbours(Unit* target, float* nearest)
{
    using namespace ai::pull_self;
    if (nearest)
        *nearest = -1.0f;
    // creature targets only (C1/C4 never ask for a player): no foreign player position is read
    if (!target || !target->IsCreature() || !target->IsInWorld() || target->FindMap() != bot->FindMap())
        return 0;
    uint32 const nowMs = WorldTimer::getMSTime();
    uint64 const raw = target->GetObjectGuid().GetRawValue();
    if (pullSelfScan.target == raw && WorldTimer::getMSTimeDiff(pullSelfScan.atMs, nowMs) < SampleMs)
    {
        if (nearest)
            *nearest = pullSelfScan.nearest;
        return pullSelfScan.neighbours;
    }
    auto const t0 = std::chrono::steady_clock::now();
    float const radius = float(sPlayerbotAIConfig.grindPullToSelfRadius);
    NeighbourTally tally;   // the whole list is walked (no early stop at the cap), so nearest is exact
    for (ObjectGuid const& guid : aiObjectContext->GetValue<std::list<ObjectGuid>>("possible targets")->Get())
    {
        // the target itself never counts (else nearest = 0.0; CLI-ROT 28.11.2026)
        if (guid == target->GetObjectGuid())
            continue;
        Unit* unit = GetUnit(guid);
        // creatures only (no player, no pet): HARM-RACE - no foreign player data is read; the same Map object as the bot
        if (!unit || !unit->IsCreature() || ((Creature*)unit)->IsPet() || !unit->IsInWorld() || unit->FindMap() != bot->FindMap())
            continue;
        // idle hostiles only: a creature already fighting is not pulled by the Charge, an attacker of the bot is in the fight anyway
        if (!unit->IsAlive() || unit->IsInCombat() || !bot->IsHostileTo(unit))
            continue;
        tally.Note(sServerFacade.GetDistance2d(unit, target), radius);
    }
    uint32 const us = uint32(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
    if (Computes(sPlayerbotAIConfig.grindPullToSelf))   // the minute counters are only taken while the switch computes
    {
        Counters& c = counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0];
        c.scans.fetch_add(1, std::memory_order_relaxed);
        c.micros.fetch_add(us, std::memory_order_relaxed);
    }
    pullSelfScan.target = raw;
    pullSelfScan.atMs = nowMs;
    pullSelfScan.neighbours = tally.count;
    pullSelfScan.nearest = tally.nearest;
    pullSelfScan.micros = us;
    if (nearest)
        *nearest = tally.nearest;
    return tally.count;
}

void PlayerbotAI::RunPendingDialogueCommands()
{
    if (!bot || !bot->IsInWorld())
        return;

    BotDialogueCommandRequest request;
    while (TakeBotDialogueCommand(bot->GetGUIDLow(), request))
    {
        char const* text = BotDialogueCommandText(request.command);
        if (!text || !*text)
        {
            // QueueBotDialogueCommand already refuses these; this is the same
            // check on the other side of a thread boundary, because "the enum
            // value I do not know" must never become "some other command".
            sLog.outError("PlayerbotAI: bot %s was asked for dialogue command %u, which maps to nothing; ignored",
                bot->GetName(), uint32(request.command));
            continue;
        }

        // Re-resolved now, on the world thread, from a GUID: the speaker may
        // have logged out during the model call, and this is the moment the
        // pointer is allowed to exist.
        Player* speaker = sObjectAccessor.FindPlayer(ObjectGuid(HIGHGUID_PLAYER, request.speakerGuidLow));
        if (!speaker || speaker == bot || !speaker->IsInWorld() || !speaker->GetSession())
            continue;

        if (!DialogueCommandReaches(bot, *speaker, request.chatType))
            continue;

        // The whole feature, in one line. Same entry point, same arguments,
        // same PlayerbotSecurity gates: if this speaker could not have made
        // this bot follow by typing "follow", they cannot make it follow by
        // saying so either, and the refusal happens inside HandleCommand where
        // it always has.
        HandleCommand(request.chatType, text, *speaker, request.lang);
    }
}

void PlayerbotAI::UpdateDelayedPackets(uint32 elapsed)
{
    if (!pendingSessionPackets.empty())
    {
        DrainDelayedPacketBatches(pendingSessionPackets, elapsed, [this](WorldPacket const& packet)
        {
            // WHY re-resolve here rather than trust a stored WorldSession*:
            // the future backing this batch can take an arbitrary amount of
            // real time to resolve (LLM/HTTP round trip); by the time it does,
            // this bot may have logged out or the session may otherwise be
            // gone. bot->GetSession() is the live pointer, checked every time.
            if (WorldSession* session = bot ? bot->GetSession() : nullptr)
            {
                // Bot sessions have no network socket, so packets placed in
                // WorldSession::_recvQueue are never consumed:
                // CanProcessPackets() deliberately returns false for them.
                // These CMSG_MESSAGECHAT packets were assembled internally
                // from a validated dialogue result and we are already on the
                // bot's world-thread tick, so dispatch them through the normal
                // chat opcode handler directly.  QueuePacket() remains the
                // correct fallback for any future non-chat caller.
                if (packet.GetOpcode() == CMSG_MESSAGECHAT)
                {
                    WorldPacket chatPacket(packet);
                    session->HandleMessagechatOpcode(chatPacket);
                }
                else
                    session->QueuePacket(packet);
            }
        });
    }

    if (!pendingReceivePackets.empty())
    {
        DrainDelayedPacketBatches(pendingReceivePackets, elapsed, [this](WorldPacket const& packet)
        {
            botOutgoingPacketHandlers.AddPacket(packet);
        });
    }
}

PlayerbotHolder* PlayerbotAI::GetHolder() const
{
    if (sRandomPlayerbotMgr.IsRandomBot(bot))
        return &sRandomPlayerbotMgr;

    if (bot->GetMaster())
        return GetBotMgr(static_cast<Player*>(bot->GetMaster()));

    return GetBotMgr(bot);
}

std::string PlayerbotAI::InventoryParseOutfitName(std::string outfit)
{
    int pos = outfit.find("=");
    if (pos == -1) return "";
    return outfit.substr(0, pos);
}

ItemIds PlayerbotAI::InventoryParseOutfitItems(std::string text)
{
    ItemIds itemIds;

    uint8 pos = text.find("=") + 1;
    while (pos < text.size())
    {
        int endPos = text.find(',', pos);
        if (endPos == -1)
            endPos = text.size();

        std::string idC = text.substr(pos, endPos - pos);
        uint32 id = atol(idC.c_str());
        pos = endPos + 1;
        if (id)
            itemIds.insert(id);
    }

    return itemIds;
}

void PlayerbotAI::Ping(float x, float y)
{
    WorldPacket data(MSG_MINIMAP_PING, (8 + 4 + 4));
    data << bot->GetObjectGuid();
    data << x;
    data << y;

    if (bot->GetGroup())
    {
        bot->GetGroup()->BroadcastPacket(
#ifdef MANGOS
            & data,
#endif
#ifdef CMANGOS
            data,
#endif
            true, -1, bot->GetObjectGuid());
    }
    else
    {
        bot->GetSession()->SendPacket(
#ifdef MANGOS
            & data
#endif
#ifdef CMANGOS
            data
#endif
            );
    }
}

void PlayerbotAI::Poi(float x, float y, std::string icon_name, Player* player, uint32 flags, uint32 icon, uint32 icon_data)
{
    if (!player)
        player = master;

    if (!player)
        return;

    WorldPacket data(SMSG_GOSSIP_POI, (4 + 4 + 4 + 4 + 4 + 10)); // guess size
    data << flags;
    data << x;
    data << y;
    data << icon;
    data << icon_data;
    data << icon_name;

    sServerFacade.SendPacket(player, data);
}

//Find Poison ...Natsukawa
Item* PlayerbotAI::FindPoison() const
{
   // list out items in main backpack
   for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; slot++)
   {
      Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
      if (pItem)
      {
         const ItemPrototype* const pItemProto = pItem->GetProto();

         if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
            continue;

         if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == 6)
            return pItem;
      }
   }
   // list out items in other removable backpacks
   for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
   {
      const Bag* const pBag = (Bag *)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
      if (pBag)
         for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
         {
            Item* const pItem = bot->GetItemByPos(bag, slot);
            if (pItem)
            {
               const ItemPrototype* const pItemProto = pItem->GetProto();

               if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
                  continue;

               if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == 6)
                  return pItem;
            }
         }
   }
   return NULL;
}

Item* PlayerbotAI::FindConsumable(uint32 displayId) const
{
   // list out items in main backpack
   for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; slot++)
   {
      Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
      if (pItem)
      {
         const ItemPrototype* const pItemProto = pItem->GetProto();

         if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
            continue;

         if ((pItemProto->Class == ITEM_CLASS_CONSUMABLE || pItemProto->Class == ITEM_CLASS_TRADE_GOODS) && pItemProto->DisplayInfoID == displayId)
            return pItem;
      }
   }
   // list out items in other removable backpacks
   for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
   {
      const Bag* const pBag = (Bag *)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
      if (pBag)
         for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
         {
            Item* const pItem = bot->GetItemByPos(bag, slot);
            if (pItem)
            {
               const ItemPrototype* const pItemProto = pItem->GetProto();

               if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
                  continue;

               if ((pItemProto->Class == ITEM_CLASS_CONSUMABLE || pItemProto->Class == ITEM_CLASS_TRADE_GOODS) && pItemProto->DisplayInfoID == displayId)
                  return pItem;
            }
         }
   }
   return NULL;
}

Item* PlayerbotAI::FindBandage() const
{
   // list out items in main backpack
   for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; slot++)
   {
      Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
      if (pItem)
      {
         const ItemPrototype* const pItemProto = pItem->GetProto();

         if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
            continue;
#ifdef MANGOSBOT_ZERO
         if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_FOOD)
#else
         if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_BANDAGE)
#endif
            return pItem;
      }
   }
   // list out items in other removable backpacks
   for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
   {
      const Bag* const pBag = (Bag *)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
      if (pBag)
         for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
         {
            Item* const pItem = bot->GetItemByPos(bag, slot);
            if (pItem)
            {
               const ItemPrototype* const pItemProto = pItem->GetProto();

               if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
                  continue;

#ifdef MANGOSBOT_ZERO
               if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_FOOD)
#else
               if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_BANDAGE)
#endif
                  return pItem;
            }
         }
   }
   return nullptr;
}

static const uint32 uPriorizedSharpStoneIds[8] =
{
    ADAMANTITE_SHARPENING_DISPLAYID, FEL_SHARPENING_DISPLAYID, ELEMENTAL_SHARPENING_DISPLAYID, DENSE_SHARPENING_DISPLAYID,
    SOLID_SHARPENING_DISPLAYID, HEAVY_SHARPENING_DISPLAYID, COARSE_SHARPENING_DISPLAYID, ROUGH_SHARPENING_DISPLAYID
};

static const uint32 uPriorizedWeightStoneIds[8] =
{
    ADAMANTITE_WEIGHTSTONE_DISPLAYID, FEL_WEIGHTSTONE_DISPLAYID, ELEMENTAL_SHARPENING_DISPLAYID, DENSE_WEIGHTSTONE_DISPLAYID,
    SOLID_WEIGHTSTONE_DISPLAYID, HEAVY_WEIGHTSTONE_DISPLAYID, COARSE_WEIGHTSTONE_DISPLAYID, ROUGH_WEIGHTSTONE_DISPLAYID
};

/**
 * FindStoneFor()
 * return Item* Returns sharpening/weight stone item eligible to enchant a bot weapon
 *
 * params:weapon Item* the weap�n the function should search and return a enchanting item for
 * return nullptr if no relevant item is found in bot inventory, else return a sharpening or weight
 * stone based on the weapon subclass
 *
 */
Item* PlayerbotAI::FindStoneFor(Item* weapon) const
{
    Item* stone;
    ItemPrototype const* pProto = weapon->GetProto();
    if (pProto && pProto->Class == ITEM_CLASS_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD || pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD2
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE2
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER))
    {
        for (uint8 i = 0; i < countof(uPriorizedSharpStoneIds); ++i)
        {
            stone = FindConsumable(uPriorizedSharpStoneIds[i]);
            if (stone)
                return stone;
        }
    }
    else if (pProto && pProto->Class == ITEM_CLASS_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE2))
    {
        for (uint8 i = 0; i < countof(uPriorizedWeightStoneIds); ++i)
        {
            stone = FindConsumable(uPriorizedWeightStoneIds[i]);
            if (stone)
                return stone;
        }
    }

    return nullptr;
}

static const uint32 uPriorizedWizardOilIds[5] =
{
    MINOR_WIZARD_OIL, LESSER_WIZARD_OIL, BRILLIANT_WIZARD_OIL, WIZARD_OIL, SUPERIOR_WIZARD_OIL
};

static const uint32 uPriorizedManaOilIds[4] =
{
   MINOR_MANA_OIL, LESSER_MANA_OIL, BRILLIANT_MANA_OIL, SUPERIOR_MANA_OIL,
};

Item* PlayerbotAI::FindOilFor(Item* weapon) const
{
    Item* oil = nullptr;
    ItemPrototype const* pProto = weapon->GetProto();

    const std::vector<uint32> uPriorizedWizardOilIds = { MINOR_WIZARD_OIL, LESSER_WIZARD_OIL, BRILLIANT_WIZARD_OIL, WIZARD_OIL, SUPERIOR_WIZARD_OIL };
    const std::vector<uint32> uPriorizedManaOilIds = { MINOR_MANA_OIL, LESSER_MANA_OIL, BRILLIANT_MANA_OIL, SUPERIOR_MANA_OIL };

    if (pProto && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD || pProto->SubClass == ITEM_SUBCLASS_WEAPON_STAFF || pProto->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER))
    {
        for (uint8 i = 0; i < uPriorizedWizardOilIds.size(); i++)
        {
            oil = FindConsumable(uPriorizedWizardOilIds[i]);
            if (!oil && i < uPriorizedManaOilIds.size())
            {
                oil = FindConsumable(uPriorizedManaOilIds[i]);
            }

            if(oil)
            {
                break;
            }
        }
    }
    else if (pProto && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE2))
    {
        for (uint8 i = 0; i < uPriorizedManaOilIds.size(); i++)
        {
            oil = FindConsumable(uPriorizedManaOilIds[i]);
            if (!oil && i < uPriorizedWizardOilIds.size())
            {
                oil = FindConsumable(uPriorizedWizardOilIds[i]);
            }

            if (oil)
            {
                break;
            }
        }
    }

    return oil;
}

// twow-repo#333 M2 Crafting.Consumables (owner list 07.11.2026, item 1): true when proto is one of the stones or oils that
// FindStoneFor / FindOilFor would pick for this weapon - the same weapon rules, display id lists and checks as FindConsumable
// (consumable or trade goods, usable by the bot), but without looking into the bags, so the item usage can keep a looted one.
bool PlayerbotAI::IsImbueItemFor(Item* weapon, ItemPrototype const* proto) const
{
    ItemPrototype const* pProto = weapon ? weapon->GetProto() : nullptr;
    if (!pProto || !proto || (proto->Class != ITEM_CLASS_CONSUMABLE && proto->Class != ITEM_CLASS_TRADE_GOODS) ||
        bot->CanUseItem(proto) != EQUIP_ERR_OK)
        return false;

    uint32 const displayId = proto->DisplayInfoID;
    auto const listed = [displayId](uint32 const* ids, size_t count)
    {
        return std::find(ids, ids + count, displayId) != ids + count;
    };

    if (pProto->Class == ITEM_CLASS_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD || pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD2
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE2
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER) && listed(uPriorizedSharpStoneIds, countof(uPriorizedSharpStoneIds)))
        return true;

    if (pProto->Class == ITEM_CLASS_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE2)
        && listed(uPriorizedWeightStoneIds, countof(uPriorizedWeightStoneIds)))
        return true;

    if (pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD || pProto->SubClass == ITEM_SUBCLASS_WEAPON_STAFF || pProto->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE2)
        return listed(uPriorizedWizardOilIds, countof(uPriorizedWizardOilIds)) || listed(uPriorizedManaOilIds, countof(uPriorizedManaOilIds));

    return false;
}

//  on self
void PlayerbotAI::ImbueItem(Item* item)
{
   ImbueItem(item, TARGET_FLAG_SELF, ObjectGuid());
}

//  item on unit
void PlayerbotAI::ImbueItem(Item* item, Unit* target)
{
   if (!target)
      return;

   ImbueItem(item, TARGET_FLAG_UNIT, target->GetObjectGuid());
}

//  item on equipped item
void PlayerbotAI::ImbueItem(Item* item, uint8 targetInventorySlot)
{
   if (targetInventorySlot >= EQUIPMENT_SLOT_END)
      return;

   Item* const targetItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, targetInventorySlot);
   if (!targetItem)
      return;

   ImbueItem(item, TARGET_FLAG_ITEM, targetItem->GetObjectGuid());
}

// generic item use method
#ifdef MANGOSBOT_ZERO
void PlayerbotAI::ImbueItem(Item* item, uint16 targetFlag, ObjectGuid targetGUID)
#else
void PlayerbotAI::ImbueItem(Item* item, uint32 targetFlag, ObjectGuid targetGUID)
#endif
{
   if (!item)
      return;

   uint8 bagIndex = item->GetBagSlot();
   uint8 slot = item->GetSlot();
   uint8 cast_count = 0;
   ObjectGuid item_guid = item->GetObjectGuid();

   uint32 spellId = 0;
   uint8 spell_index = 0;
   for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
   {
      if (item->GetProto()->Spells[i].SpellId > 0)
      {
         spellId = item->GetProto()->Spells[i].SpellId;
         spell_index = i;
         break;
      }
   }

   // Hotfix 8.9 (#474): [ItemUse] - read before the use, the item may be gone after it.
   bool const isBandage = item->GetProto()->Class == ITEM_CLASS_CONSUMABLE && item->GetProto()->SubClass == ITEM_SUBCLASS_BANDAGE;

#ifdef CMANGOS
   std::unique_ptr<WorldPacket> packet(new WorldPacket(CMSG_USE_ITEM, 20));
#endif
#ifdef MANGOS
   WorldPacket* packet = new WorldPacket(CMSG_USE_ITEM);
#endif

   *packet << bagIndex;
   *packet << slot;
   *packet << spell_index;
#ifdef MANGOSBOT_ZERO
   *packet << targetFlag;
#endif
#ifdef MANGOSBOT_ONE
   *packet << cast_count;
   *packet << item_guid;
   *packet << targetFlag;
#endif
#ifdef MANGOSBOT_TWO
   *packet << spellId << item_guid << uint32(0) << uint8(0);
   *packet << targetFlag;
#endif

#ifdef CMANGOS
   if (targetFlag & (TARGET_FLAG_UNIT | TARGET_FLAG_ITEM | TARGET_FLAG_GAMEOBJECT))
#endif
#ifdef MANGOS
   if (targetFlag & (TARGET_FLAG_UNIT | TARGET_FLAG_ITEM | TARGET_FLAG_OBJECT))
#endif
      *packet << targetGUID.WriteAsPacked();

#ifdef CMANGOS
   // Hotfix 8.9 (twow-repo#474): bot sessions have no socket, so a queued CMSG_USE_ITEM was
   // never processed - bandages, health items, poisons and weapon oils were never used.
   // Use the item through the player's own handler (same checks), on the bot's tick.
   bot->GetSession()->HandleUseItemOpcode(*packet);
   itemUseTrace.OnUse(bot->IsNonMeleeSpellCasted(false), isBandage, uint32(time(nullptr)));
#endif
#ifdef MANGOS
   bot->GetSession()->QueuePacket(packet);
#endif
}

void PlayerbotAI::EnchantItemT(uint32 spellid, uint8 slot, Item* item)
{
    Item* pItem = nullptr;
    if (item)
        pItem = item;
    else
        pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);

   if (!pItem)
    return;

   if (pItem->GetSlot() != slot)
       return;

#ifdef CMANGOS
   if (pItem->GetOwner() == nullptr)
       return;
#endif

#ifdef MANGOS
   SpellEntry const* spellInfo = sSpellStore.LookupEntry(spellid);
#else
   SpellEntry const* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellid);
#endif
   if (!spellInfo)
      return;

   uint32 enchantid = spellInfo->EffectMiscValue[0];
   if (!enchantid)
   {
      sLog.outError("%u: Invalid enchantid %s %s" , enchantid , " report to devs", bot->GetName());
      return;
   }

   if (!((1 << pItem->GetProto()->SubClass) & spellInfo->EquippedItemSubClassMask) &&
      !((1 << pItem->GetProto()->InventoryType) & spellInfo->EquippedItemInventoryTypeMask))
   {

      sLog.outError("%s: items could not be enchanted, wrong item type equipped", bot->GetName());

      return;
   }

#ifdef MANGOSBOT_TWO
   EnchantmentSlot enchantSlot = spellInfo->Effect[0] == SPELL_EFFECT_ENCHANT_ITEM_PRISMATIC ? PRISMATIC_ENCHANTMENT_SLOT : PERM_ENCHANTMENT_SLOT;
#else
   EnchantmentSlot enchantSlot = PERM_ENCHANTMENT_SLOT;
#endif

   bot->ApplyEnchantment(pItem, enchantSlot, false);
   pItem->SetEnchantment(enchantSlot, enchantid, 0, 0);
   bot->ApplyEnchantment(pItem, enchantSlot, true);

   sLog.outDetail("%s: items was enchanted successfully!", bot->GetName());
}

uint32 PlayerbotAI::GetBuffedCount(Player* player, std::string spellname)
{
    Group* group = bot->GetGroup();
    uint32 bcount = 0;

    if (group)
    {
        for (GroupReference *gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->getSource();
            // HARM-RACE guard pair: was `!IsInWorld() && GetMapId() != ...` (&& binds tighter: the map test ran only for a member that is not in
            // the world, so a member in another region passed): a member must be in the world AND on this bot's own Map object.
            if (!member || !member->IsInWorld() || !SameMapObject(bot, member))
                continue;

            if (!member->IsInGroup(player, true))
                continue;

            if (HasAura(spellname, member))
                bcount++;
        }
    }
    return bcount;
}

bool PlayerbotAI::CanMove()
{
    // do not allow if not vehicle driver
    if (IsInVehicle() && !IsInVehicle(true))
    {
        return false;
    }

    if (sServerFacade.IsFrozen(bot))
    {
        return false;
    }
    if (sServerFacade.IsInRoots(bot))
    {
        return false;
    }
    if (sServerFacade.IsFeared(bot))
    {
        return false;
    }
    if (sServerFacade.IsCharmed(bot))
    {
        return false;
    }
    if (bot->IsStunned())
    {
        return false;
    }
    if (bot->HasAuraType(SPELL_AURA_SPIRIT_OF_REDEMPTION))
    {
        return false;
    }
    if (bot->IsPolymorphed())
    {
        return false;
    }
    if (bot->IsTaxiFlying())
    {
        return false;
    }
    if (sServerFacade.UnitIsDead(bot) && !bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
    {
        return false;
    }
    if (bot->IsBeingTeleported())
    {
        return false;
    }
    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        return false;
    }
    if (bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CLIENT_CONTROL_LOST))
    {
        return false;
    }
    if (IsJumping())
    {
        return false;
    }
#ifdef MANGOSBOT_ONE
    if (bot->IsFalling())
    {
        return false;
    }
    if (bot->IsJumping())
    {
        return false;
    }
#else
    if (bot->IsFalling())
    {
        return false;
    }
#endif

    MotionMaster& mm = *bot->GetMotionMaster();
    MovementGeneratorType currentMotion = mm.GetCurrentMovementGeneratorType();
    
#ifdef CMANGOS
    if (currentMotion == TAXI_MOTION_TYPE)
    {
        return false;
    }
    if (currentMotion == FALL_MOTION_TYPE)
    {
        return false;
    }
#endif
#ifdef MANGOS
    if (currentMotion == FLIGHT_MOTION_TYPE)
    {
        return false;
    }
#endif
    return true;
}

void PlayerbotAI::StopMoving()
{
    if (bot->IsTaxiFlying())
        return;

    if (IsInVehicle())
        return;

    if (bot->IsBeingTeleportedFar())
        return;

    if (bot->GetTransport())
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_ONTRANSPORT);
    else
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_NONE);

    bot->InterruptMoving(true);
    MovementInfo mInfo = bot->m_movementInfo;
    float x, y, z;
    bot->GetPosition(x, y, z);
    float o = bot->GetPosition().o;
    mInfo.ChangePosition(x, y, z, o);
    WorldPacket data(MSG_MOVE_STOP);
#ifdef MANGOSBOT_TWO
    data << bot->GetObjectGuid().WriteAsPacked();
#endif
    data << mInfo;
    bot->GetSession()->HandleMovementOpcodes(data);

    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType())
    {
        bot->GetMotionMaster()->Clear(false, true);
        bot->GetMotionMaster()->MoveIdle();
    }
}

bool PlayerbotAI::IsInRealGuild()
{
    if (!bot->GetGuildId())
        return false;

    Guild* guild = sGuildMgr.GetGuildById(bot->GetGuildId());
    if (!guild)
        return false;

    uint32 leaderAccount = sObjectMgr.GetPlayerAccountIdByGUID(guild->GetLeaderGuid());
    if (!leaderAccount)
        return false;

    return !sPlayerbotAIConfig.IsInRandomAccountList(leaderAccount);
}

bool PlayerbotAI::HasPlayerRelation()
{
    if (HasRealPlayerMaster())
        return true;

    if (IsInRealGuild())
        return true;

    if (IsPlayerFriend())
        return true;

    if (!sRandomPlayerbotMgr.IsRandomBot(bot))
        return true;

    for (auto& p : sRandomPlayerbotMgr.GetPlayers())
    {
        if (p.second && p.second->GetSocial()->HasFriend(bot->GetObjectGuid()))
        {
            SetPlayerFriend(true);
            return true;
        }
    }

    return false;
}

void PlayerbotAI::QueueChatResponse(uint32 msgType, ObjectGuid guid1, ObjectGuid guid2, std::string message, std::string chanName, std::string name, bool noDelay)
{
    // twow-repo#551 (AiPlayerbot.Park.Quiet): a quiet parked bot answers whispers only - no replies to chat around it.
    if (ai::park::QuietDropsChatReply(sPlayerbotAIConfig.parkQuiet, parked, msgType == CHAT_MSG_WHISPER))
        return;

    std::scoped_lock lock(chatRepliesMutex);
    chatReplies.push(ChatQueuedReply(msgType, guid1.GetCounter(), guid2.GetCounter(), message, chanName, name, time(0) + (noDelay ? 0 : urand(inCombat ? 15 : 10, inCombat ? 30 : 20))));
}

bool PlayerbotAI::PlayAttackEmote(float chanceMultiplier)
{
    auto group = bot->GetGroup();
    if (group) chanceMultiplier /= (group->GetMembersCount() - 1);
    if ((float)urand(0, 10000) * chanceMultiplier < sPlayerbotAIConfig.attackEmoteChance * 10000.0f && bot->IsInCombat())
    {
        std::vector<uint32> sounds;
        sounds.push_back(TEXTEMOTE_OPENFIRE);
        sounds.push_back(305);
        sounds.push_back(307);
        PlaySound(sounds[urand(0, sounds.size() - 1)]);
        return true;
    }

    return false;
}

// Hotfix 8.8 (twow-repo#474): bot sessions have no socket, so packets queued with
// QueuePacket are never processed (WorldSession::CanProcessPackets) - the bobber, lifts,
// buttons, portals and quest objects were never used. Game objects now go through the
// player's own handler (same checks), called on the bot's map-thread tick from actions.
void PlayerbotAI::UseGameObjectDirect(ObjectGuid guid)
{
    WorldPacket packet(CMSG_GAMEOBJ_USE, 8);
    packet << guid;
    bot->GetSession()->HandleGameObjectUseOpcode(packet);
}

void PlayerbotAI::QueuePacket(WorldPacket& pkt)
{
    // Penqle WorldPacket has deleted copy-assign; copy-construct + move-assign.
    std::unique_ptr<WorldPacket> packet(new WorldPacket(pkt));
    bot->GetSession()->QueuePacket(std::move(packet));
}

float PlayerbotAI::GetLevelFloat() const
{
    float level = bot->GetLevel();

    uint32 nextLevelXp = bot->GetUInt32Value(PLAYER_NEXT_LEVEL_XP);

    if (!nextLevelXp)
        return level;

    uint32 xp = bot->GetUInt32Value(PLAYER_XP);

    while (xp > nextLevelXp)
    {
        level++;
        xp -= nextLevelXp;

        nextLevelXp = sObjectMgr.GetXPForLevel(level);
    }

    level += float(xp) / float(nextLevelXp);

    return level;
}

bool PlayerbotAI::CanSpellClick(Player* bot, uint32 entry)
{
#ifdef MANGOSBOT_TWO
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(entry);

    if (clickPair.first != clickPair.second)
    {
        for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
        {
            if (itr->second.questStart)
            {
                // not in expected required quest state
                if (!bot || ((!itr->second.questStartCanActive || !bot->IsActiveQuest(itr->second.questStart)) && !bot->GetQuestRewardStatus(itr->second.questStart)))
                    return false;
            }

            if (itr->second.questEnd)
            {
                // not in expected forbidden quest state
                if (!bot || bot->GetQuestRewardStatus(itr->second.questEnd))
                    return false;
            }

            return true;
        }
    }
#endif
    return false;
}

bool PlayerbotAI::CanSpellClick(ObjectGuid guid) const
{
#ifdef MANGOSBOT_TWO
    if (!guid.IsCreatureOrVehicle())
        return false;

    Creature* creature = GetAnyTypeCreature(guid);

    if (!creature)
        return CanSpellClick(bot, guid.GetEntry());

    // Check if there are spell click entries for this creature
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(guid.GetEntry());
    if (clickPair.first == clickPair.second)
        return false;

    // Check if any of the spell click entries fit the requirements for this bot
    for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
    {
        if (itr->second.IsFitToRequirements(bot, creature))
        {
            return true;
        }
    }
#endif
    return false;
}

bool PlayerbotAI::HandleSpellClick(uint32 entry) 
{
#ifdef MANGOSBOT_TWO
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(entry);

    if (clickPair.first == clickPair.second)
        return false;

    Creature* creature = nullptr;

    AiObjectContext* context = aiObjectContext;
    std::list<ObjectGuid> guids = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
    for (auto& guid : guids)
    {
        if (!guid.IsCreatureOrVehicle())
            continue;

        if (guid.GetEntry() != entry)
            continue;

        return HandleSpellClick(guid);

        break;
    }  
#endif
    return false;
}

bool PlayerbotAI::HandleSpellClick(ObjectGuid guid)
{
#ifdef MANGOSBOT_TWO
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(guid.GetEntry());

    if (clickPair.first == clickPair.second)
        return false;

    Creature* creature = nullptr;

    creature = GetAnyTypeCreature(guid);

    if (!creature)
        return false;

    for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
    {
        if (itr->second.IsFitToRequirements(bot, creature))
        {
            if (sScriptDevAIMgr.OnNpcSpellClick(bot, creature, itr->second.spellId))
                return true;

            Unit* caster = (itr->second.castFlags & 0x1) ? (Unit*)bot : (Unit*)creature;
            Unit* target = (itr->second.castFlags & 0x2) ? (Unit*)bot : (Unit*)creature;

            if (itr->second.spellId)
            {
                caster->CastSpell(target, itr->second.spellId, TRIGGERED_OLD_TRIGGERED);
                return true;
            }
            else
                sLog.outError("WorldSession::HandleSpellClick: npc_spell_click with entry %u has 0 in spell_id. Not handled custom case?", creature->GetEntry());
        }
    }
#endif
    return false;
}


// See the declaration: the group members that are actual people. Used by the
// ported dungeon-clear status publisher to address its addon packets.
std::vector<Player*> PlayerbotAI::GetRealPlayersInGroup()
{
    std::vector<Player*> out;
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return out;

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* member = gref->getSource();
        if (member && IsRealPlayer(member))
            out.push_back(member);
    }
    return out;
}

// twow-repo#628 / #627 (GroupAiRefresh.h): the world-thread managers change the group, the bot rebuilds its AI itself.
void PlayerbotAI::RequestGroupAi(uint32 request)
{
    uint32 pending = groupAiRequests.load();
    while (!groupAiRequests.compare_exchange_weak(pending, ai::group_ai_refresh::Merge(pending, request)))
        ;
}

void PlayerbotAI::ApplyGroupAiRequests()
{
    uint32 const requests = groupAiRequests.exchange(0);
    if (!requests)
        return;
    ai::group_ai_refresh::Plan const plan = ai::group_ai_refresh::PlanFor(requests);
    // A3 lever 2 (BotGroups.WritePath): LeaveGroupAction's queued leave with a bot master - its legacy tail without
    // ResetStrategies (`if (!aiMaster)`); never together with the full reset below. Never posted with the key at 0.
    if (plan.resetOnly)
        Reset();
    if (plan.reset)
    {
        // AcceptInvitationAction's / LeaveGroupAction's own sequence; the master was already set on the world thread.
        if (plan.joinStrategies && sRandomPlayerbotMgr.IsFreeBot(bot))
            ChangeStrategy("+" + GetDefaultMovementStrategy(), BotState::BOT_STATE_NON_COMBAT);
        ResetStrategies();
        if (plan.joinStrategies)
            ChangeStrategy("-lfg,-bg", BotState::BOT_STATE_NON_COMBAT);
        Reset();
    }
    // s7r (BotGroups.WorldThreadDefer): the accept tail the world-thread manager left out - only while the bot is still in a
    // group (a leave since then dropped the request), and only for the inviter of that join - still a member of this group
    // (pre-review: not whoever leads by now).
    if (plan.joinTail && bot->GetGroup())
    {
        Player* inviter = sObjectMgr.GetPlayer(ObjectGuid(HIGHGUID_PLAYER, joinTailInviter.load()));
        if (inviter && bot->GetGroup()->IsMember(inviter->GetObjectGuid()))
            DoSpecificAction("accept invitation", Event(ai::group_ai_refresh::JoinTailSource, "", inviter), true);
    }
    if (plan.follower || plan.turnIn)
        ai::quest_groups::ApplyRoleSet(this, plan.turnIn);
    // S7 StagedOps: the destination search off the world thread; a released bot (role 0) is not forced any more.
    if (plan.forceTravel && GetQuestGroupRole() != 0)
    {
        std::uint32_t questId = 0;
        int objIdx = -1;
        ai::group_ai_refresh::UnpackForce(questGroupForce.load(), questId, objIdx);
        if (questId)
            ai::quest_groups::ForceQuestTravel(bot, questId, objIdx);
    }
}

void PlayerbotAI::PostDeferredLog(std::string const& file, std::string const& line)
{
    std::lock_guard<std::mutex> guard(deferredLogMtx);
    if (!ai::deferred_log::Fits(deferredLogs.size()))
    {
        ++deferredLogsDropped;
        return;
    }
    deferredLogs.emplace_back(file, line);
    hasDeferredLogs.store(true);
}

void PlayerbotAI::DrainDeferredLogs()
{
    if (!hasDeferredLogs.exchange(false))   // no lines: no lock (the key at 0)
        return;
    std::vector<std::pair<std::string, std::string>> lines;
    uint32 dropped = 0;
    {
        std::lock_guard<std::mutex> guard(deferredLogMtx);
        if (deferredLogs.empty() && !deferredLogsDropped)
            return;
        lines.swap(deferredLogs);
        std::swap(dropped, deferredLogsDropped);
    }
    // Outside the lock, on this bot's thread: no scope here, so log() writes at once.
    for (auto const& [file, line] : lines)
    {
        if (file.empty())
            sLog.outBasic("%s", line.c_str());
        else
            sPlayerbotAIConfig.log(file, line.c_str());
    }
    if (dropped)
        sLog.outBasic("[BotGroup] event=deferred_log_dropped bot=%u lines=%u", bot ? bot->GetGUIDLow() : 0u, dropped);
}

// twow-repo#575 A3 step 4 S4-4 (AiPlayerbot.Danger.Memory, DangerMemoryPolicy.h): one read function for the danger of a place.
// Own deaths (the S4-1 ring, 30 min / 60 yd) and, with the danger map on, the shared cells at the point and its 8 neighbours by
// the real killer (QueryAt: no start exclusion, design F4). The caller applies the switch and acts on Avoid; Caution is logged only.
ai::danger_memory::Level PlayerbotAI::DangerAt(uint32 mapId, float x, float y, ai::danger_memory::Query query,
    ai::danger_memory::SharedCellCache* cache)
{
    namespace dm = ai::danger_memory;
    uint32 const now = uint32(time(nullptr));
    uint32 const own = dm::OwnDeathsNear(corpseFirstDeaths, now, mapId, x, y);
    uint32 shared = 0;
    if (sPlayerbotAIConfig.dangerMapEnabled)
    {
        danger_map::Params const params = danger_map::ConfigParams();
        danger_map::Cell const cell = danger_map::CellOf(mapId, x, y, params.cellSize);
        if (!cache || !cache->Find(cell.map, cell.x, cell.y, shared))
        {
            shared = danger_map::Instance().QueryAt(mapId, x, y, bot->GetLevel(), now, params).cells;
            if (cache)
                cache->Put(cell.map, cell.x, cell.y, shared);
        }
    }
    dm::Level const level = dm::Combine(own, shared);

    dm::Counters& counters = dm::SharedCounters();
    counters.Note(query, level, own, shared);
    if (level != dm::Level::Safe && counters.LineAllowed())
        sLog.outBasic("[Danger] bot=%u cohort=%c level_bot=%u q=%s map=%u x=%.0f y=%.0f level=%s own=%u shared=%u",
            bot->GetGUIDLow(), ai::cohort::Letter(bot->GetGUIDLow()), bot->GetLevel(), dm::QueryName(query), mapId, x, y,
            dm::LevelName(level), own, shared);
    if (counters.LogDue(now))
        sLog.outBasic("[DangerMin] target_avoid=%u arrive_avoid=%u grind_avoid=%u caution=%u own_avoid=%u shared_avoid=%u real_killer_recorded=%u",
            counters.avoid[std::size_t(dm::Query::Target)].exchange(0, std::memory_order_relaxed),
            counters.avoid[std::size_t(dm::Query::Arrive)].exchange(0, std::memory_order_relaxed),
            counters.avoid[std::size_t(dm::Query::Grind)].exchange(0, std::memory_order_relaxed),
            counters.caution.exchange(0, std::memory_order_relaxed), counters.ownAvoid.exchange(0, std::memory_order_relaxed),
            counters.sharedAvoid.exchange(0, std::memory_order_relaxed), counters.realKillerRecorded.exchange(0, std::memory_order_relaxed));
    return level;
}
