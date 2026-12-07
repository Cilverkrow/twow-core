#ifndef _RandomPlayerbotMgr_H
#define _RandomPlayerbotMgr_H

#include <mutex>
#include <shared_mutex>
#include "playerbot/QuestSearchPolicy.h"
#include "playerbot/ParkPolicy.h"
#include "playerbot/WorldBotsTracePolicy.h"
#include "playerbot/ShortcutPolicy.h"
#include "Common.h"
#include <unordered_set>
#include "PlayerbotAIBase.h"
#include "PlayerbotMgr.h"
#include "WorldThreadCommandQueue.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "WorldPosition.h"
#include <array>
#include <map>
#include <set>
#include <list>
#include <memory>
#include <chrono>
#include <tuple>

class WorldPacket;
class Player;
class Unit;
class Object;
class Item;
class PlayerbotAI;

class CachedEvent
{
public:
    CachedEvent() : value(0), lastChangeTime(0), validIn(0), data("") {}
    CachedEvent(const CachedEvent& other) : value(other.value), lastChangeTime(other.lastChangeTime), validIn(other.validIn), data(other.data) {}
    CachedEvent(uint32 value, uint32 lastChangeTime, uint32 validIn, std::string data = "") : value(value), lastChangeTime(lastChangeTime), validIn(validIn), data(data) {}

public:
    bool IsEmpty() { return !lastChangeTime; }

public:
    uint32 value, lastChangeTime, validIn;
    std::string data;
};

class PerformanceMonitorOperation;
namespace ai { namespace roster { class Service; } }

//https://gist.github.com/bradley219/5373998

class botPIDImpl;
class botPID
{
public:
    // Kp -  proportional gain
    // Ki -  Integral gain
    // Kd -  derivative gain
    // dt -  loop interval time
    // max - maximum value of manipulated variable
    // min - minimum value of manipulated variable
    botPID(double dt, double max, double min, double Kp, double Ki, double Kd);
    void adjust(double Kp, double Ki, double Kd);
    void reset();
   
    double calculate(double setpoint, double pv);
    ~botPID();

private:
    botPIDImpl* pimpl;
};

class RandomPlayerbotMgr : public PlayerbotHolder
{
    public:
        RandomPlayerbotMgr();
        virtual ~RandomPlayerbotMgr() override;
        static RandomPlayerbotMgr& instance()
        {
            static RandomPlayerbotMgr instance;
            return instance;
        }

        virtual void UpdateAIInternal(uint32 elapsed, bool minimal = false) override;
private:
        void ScaleBotActivity();
        void LogPlayerLocation();
        void DelayedFacingFix();
        void LoginFreeBots();
public:
        static void DatabasePing(QueryResult* result, uint32 pingStart, std::string db);
        void SetDatabaseDelay(std::string db, uint32 delay) {databaseDelay[db] = delay;}
        uint32 GetDatabaseDelay(std::string db) {if(databaseDelay.find(db) == databaseDelay.end()) return 0; return databaseDelay[db];}

        void LoadNamedLocations();
        bool AddNamedLocation(std::string const& name, WorldLocation const& location);
        bool GetNamedLocation(std::string const& name, WorldLocation& location);

        static bool HandlePlayerbotConsoleCommand(ChatHandler* handler, char const* args);
        bool IsRandomBot(Player* bot);
        bool IsRandomBot(uint32 bot);
        bool IsFreeBot(Player* bot) { return IsRandomBot(bot) || sPlayerbotAIConfig.IsFreeAltBot(bot); }
        bool IsFreeBot(uint32 bot) { return IsRandomBot(bot) || sPlayerbotAIConfig.IsFreeAltBot(bot); }
        void InstaRandomize(Player* bot);
        void Randomize(Player* bot);
        void RandomizeFirst(Player* bot);
        void UpdateGearSpells(Player* bot);
        // Pinned bots: kept logged in, never relocated. See PinnedBots in the config.
        bool IsPinnedBot(uint32 guidLow);
        void EnsurePinnedBotsOnline();
        bool InitializePersistentRoster();
        bool IsPersistentRosterMember(uint32 guidLow) const;
        // twow-repo#419: the current roster snapshot's members; empty when the
        // persistent roster is off or not loaded.
        std::vector<uint32> PersistentRosterGuids() const;
        bool PersistentRosterAdmissionOpen() const;
        bool PersistentRosterDestructiveMutationAllowed(uint32 guidLow) const;
        bool ValidatePersistentRosterLogin(uint32 bot, uint32& accountId, std::string& diagnostic) const;
        std::string GetPersistentRosterState() const;
        bool ApplyPersistentRosterRequest(std::string const& canonicalRequest, std::string& result);

        // Stable profession-pair plan access used by PlayerbotFactory. These
        // methods expose only the versioned plan value; the generic event
        // store remains private to RandomPlayerbotMgr.
        uint32 GetProfessionPair(uint32 bot);
        uint32 SetProfessionPair(uint32 bot, uint32 pair);

        void ScheduleTeleport(uint32 bot, uint32 time = 0);
        void ScheduleChangeStrategy(uint32 bot, uint32 time = 0);
    private:
        std::set<uint32> m_pinnedBots;
        bool m_pinnedBotsResolved = false;
        void ResolvePinnedBots();
    public:
        void HandleCommand(uint32 type, const std::string& text, Player& fromPlayer, std::string channelName = "", Team team = TEAM_BOTH_ALLOWED, uint32 lang = LANG_UNIVERSAL, const std::string& to = "");
        // WORLD THREAD ONLY. Resolves a bot guid to a Player* and its
        // PlayerbotAI and dereferences both, so it may only run where
        // the world owns those objects. Off-thread callers go through
        // PostRemoteCommand() instead.
        std::string HandleRemoteCommandOnWorldThread(std::string request);
        // Callable from ANY thread. Hands the request to the world thread
        // and returns a future for its reply; see WorldThreadCommandQueue.
        std::future<std::string> PostRemoteCommand(std::string request);
        // WORLD THREAD ONLY. Runs this tick's share of the queue above.
        void RunQueuedRemoteCommands();
        // twow-repo#597 (TICK-01, AiPlayerbot.WorldBotsHookTrace): the bot WorldScript update hooks into the
        // [WorldBots] minute window. World thread only (WorldScript::OnUpdate).
        void AddWorldBotsHook(uint64 hookUs, uint64 remoteUs, uint64 ahbotUs) { worldBotsWindow.AddHook(hookUs, remoteUs, ahbotUs); }
        void AddWorldBotsDungeonClearUs(uint64 us) { worldBotsWindow.AddDungeonClear(us); }
        void OnPlayerLogout(Player* player);
        void OnPlayerLogin(Player* player);
        void OnPlayerLoginError(uint32 bot);
        Player* GetRandomPlayer();
        PlayerBotMap& GetPlayers() { return players; };
        Player* GetPlayer(uint32 playerGuid);
        void PrintStats(uint32 requesterGuid);
        double GetBuyMultiplier(Player* bot);
        double GetSellMultiplier(Player* bot);
        void AddTradeDiscount(Player* bot, Player* master, int32 value);
        void SetTradeDiscount(Player* bot, Player* master, uint32 value);
        uint32 GetTradeDiscount(Player* bot, Player* master);
        void Refresh(Player* bot);
        void RandomTeleportForLevel(Player* bot, bool activeOnly);
        // #421 C: rescue teleport for roster bots without quest progress.
        void ProcessQuestRescues();
        std::vector<WorldLocation> QuestRescueTargets(Player* bot);
        void RandomTeleportForLevel(Player* bot) { return RandomTeleportForLevel(bot, true); }
        void RandomTeleportForRpg(Player* bot, bool activeOnly);
        void RandomTeleportForRpg(Player* bot) { return RandomTeleportForRpg(bot, true); }
        int GetMaxAllowedBotCount();
        bool ProcessBot(Player* player);
        void Revive(Player* player);
        void ChangeStrategy(Player* player);
        uint32 GetValue(Player* bot, std::string type);
        uint32 GetValue(uint32 bot, std::string type);
        int32 GetValueValidTime(uint32 bot, std::string event);
        std::string GetData(uint32 bot, std::string type);
        void SetValue(uint32 bot, std::string type, uint32 value, std::string data = "", int32 validIn = -1);
        void SetValue(Player* bot, std::string type, uint32 value, std::string data = "", int32 validIn = -1);
        void Remove(Player* bot);
        void Hotfix(Player* player, uint32 version);
        uint32 GetBattleMasterEntry(Player* bot, BattleGroundTypeId bgTypeId, bool fake = false);
        const CreatureDataPair* GetCreatureDataByEntry(uint32 entry);
        uint32 GetCreatureGuidByEntry(uint32 entry);
        void LoadBattleMastersCache();
        std::map<uint32, std::map<uint32, std::map<uint32, bool> > > NeedBots;
        std::map<uint32, std::map<uint32, std::map<uint32, uint32> > > BgBots;
        std::map<uint32, std::map<uint32, std::map<uint32, uint32> > > VisualBots;
        std::map<uint32, std::map<uint32, std::map<uint32, uint32> > > BgPlayers;
        std::map<uint32, std::map<uint32, std::map<uint32, std::map<uint32, uint32> > > > ArenaBots;
        std::map<uint32, std::map<uint32, std::map<uint32, uint32> > > Rating;
        std::map<uint32, std::map<uint32, std::map<uint32, uint32> > > Supporters;
        std::map<Team, std::vector<uint32>> LfgDungeons;
        void CheckBgQueue();
        void CheckLfgQueue();
        void CheckPlayers();
        void SaveCurTime();
        void SyncEventTimers();
        void AddOfflineGroupBots();
        static Item* CreateTempItem(uint32 item, uint32 count, Player const* player, uint32 randomPropertyId = 0);
        static InventoryResult CanEquipUnseenItem(Player* player, uint8 slot, uint16& dest, uint32 item);

        bool AddRandomBot(uint32 bot);
        bool CreateRandomBot(const std::string& name, uint8 race, uint8 cls, uint32 level);
        bool DeleteRandomBot(ObjectGuid guid);
        virtual void MovePlayerBot(uint32 guid, PlayerbotHolder* newHolder) override;

        std::map<Team, std::map<BattleGroundTypeId, std::list<uint32> > > getBattleMastersCache() { return BattleMastersCache; }
        // twow-repo#541 (audit A09, AiPlayerbot.Perf.BgMasterCacheRef): read-only view without the deep copy. Written only by
        // LoadBattleMastersCache (PlayerbotAIConfig::Initialize); readers use find() (ai::bgmaster), never operator[].
        const std::map<Team, std::map<BattleGroundTypeId, std::list<uint32> > >& getBattleMastersCacheRef() const { return BattleMastersCache; }

        float getActivityMod() { return activityMod; }
        float getActivityPercentage() { return activityMod * 100.0f; }
        void setActivityPercentage(float percentage) { activityMod = percentage / 100.0f; }

        void PrintTeleportCache();

        void AddFacingFix(uint32 mapId, uint32 instanceId, ObjectGuid guid) { facingFix[mapId][instanceId].push_back(std::make_pair(guid,time(0))); }

        bool arenaTeamsDeleted, guildsDeleted = false;

        std::mutex m_ahActionMutex;

        // Remote admin commands posted by PlayerbotCommandServer connection
        // threads, drained on the world thread by RunQueuedRemoteCommands().
        WorldThreadCommandQueue m_remoteCommandQueue;

        const std::vector<AuctionEntry>& GetAhPrices(uint32 itemId) {
            static const std::vector<AuctionEntry> emptyVector; // Avoid returning dangling refs
            auto it = ahMirror.find(itemId);
            return (it != ahMirror.end()) ? it->second : emptyVector;}
        uint32 GetPlayersLevel() { return playersLevel; }
    protected:
        virtual void OnBotLoginInternal(Player * const bot) override;
    private:
        //pid values are set in constructor
        botPID pid = botPID(1, 50, -50, 0, 0, 0);
        float activityMod = 0.25;
        std::map<std::string, uint32> databaseDelay;
        uint32 GetEventValue(uint32 bot, std::string event);
        std::string GetEventData(uint32 bot, std::string event);
        uint32 SetEventValue(uint32 bot, std::string event, uint32 value, uint32 validIn, std::string data = "");
        std::list<uint32> GetBots();
        std::list<uint32> GetBgBots(uint32 bracket);
        time_t BgCheckTimer;
        time_t LfgCheckTimer;
        time_t PlayersCheckTimer;
        time_t EventTimeSyncTimer;
        time_t OfflineGroupBotsTimer;
        uint32 AddRandomBots();
        bool ProcessBot(uint32 bot);
        void ScheduleRandomize(uint32 bot, uint32 time);
        void ProvisionPersistentRosterStarterOutfit(Player* bot);
        void ProvisionPersistentRosterBags(Player* bot);
        // twow-repo#333 GrantOnInit (ProfessionGrantPolicy.h): the apprentice ranks of the persisted profession pair at
        // login and on the periodic roster check; login = true writes not_green lines too.
        void GrantPersistentRosterProfessions(Player* bot, bool login);
        std::set<std::pair<uint32, uint32>> professionGrantFinal;   // (guid, skill) not retried until the next login
        // twow-repo#333 F1 GrantFollowRanks (ProfessionGrantPolicy.h): the follow ranks of the planned primaries the bot has, at
        // login and on the periodic roster check, called right after GrantPersistentRosterProfessions with the same arguments.
        void GrantPersistentRosterFollowRanks(Player* bot, bool login);
        std::set<std::tuple<uint32, uint32, uint32>> followRankFinal;            // (guid, skill, spell) learn_failed, not retried until the next login
        std::set<std::tuple<uint32, uint32, uint32>> followRankExpensiveLogged;  // (guid, skill, spell) too_expensive logged since the login
        bool PersistentRosterRetryReady(uint32 bot) const;
        void SchedulePersistentRosterRetry(uint32 bot, std::string const& diagnostic);
        void ClearPersistentRosterRetry(uint32 bot);
        void RandomTeleport(Player* bot);
        void RandomTeleport(Player* bot, std::vector<WorldLocation> &locs, bool hearth = false, bool activeOnly = false);
        uint32 GetZoneLevel(uint16 mapId, float teleX, float teleY, float teleZ);
        void PrepareTeleportCache();
        typedef std::list<std::string> (RandomPlayerbotMgr::*ConsoleCommandHandler) (std::string param);
        typedef std::list<std::string> (RandomPlayerbotMgr::*ConsolePlayerCommandHandler) (Player*);

        std::string consoleCmdParams;

        std::list<std::string> HandleHelp(std::string param);
        std::list<std::string> HandleConsoleReset(std::string param);
        std::list<std::string> HandleConsoleStats(std::string param);
        std::list<std::string> HandleConsoleReload(std::string param);
        std::list<std::string> HandleConsoleUpdate(std::string param);
        std::list<std::string> HandleConsolePid(std::string param);
        std::list<std::string> HandleConsoleDiff(std::string param);
        // twow-repo#541/#551: rndbot park <name|count> [game_tele name], rndbot unpark <name|count|all>.
        std::list<std::string> HandleConsolePark(std::string param);
        std::list<std::string> HandleConsoleUnpark(std::string param);
        // Async database check of a parked bot's homebind (world thread, UpdateResultQueue).
        static void ParkBindCheck(QueryResult* result, uint32 guid);
        std::list<std::string> HandleConsoleCleanMap(std::string param);
        std::list<std::string> HandleConsoleLoginDebug(std::string param);
        std::list<std::string> HandleConsolePathCheck(std::string param);
        // Override virtual methods from PlayerbotHolder
        virtual uint32 GetOrCreateAccount(Player* master, std::string& error) override;
        virtual void OnBotDeleted(uint32 botGuid, uint32 accountId) override;

    public:
        bool IsParkedBot(uint32 guid) const { return parkedBots.count(guid) != 0; }   // world thread only (parkedBots has no lock)
        // twow-repo#561 (AiPlayerbot.Park.PlayerCommand.Enable): a whispered park/unpark from a player; any thread,
        // executed in the world thread by ProcessPlayerParkRequests (public: PlayerbotMgr calls it).
        void QueuePlayerPark(uint32 botGuid, uint32 playerGuid, uint8 command);
        // The ACTIVE rotation set (the ai_playerbot_random_bots 'add' rows
        // GetBots() caches). Public read-only copy for mod-dungeon-clear's
        // test roster, which must claim characters from OUTSIDE this set:
        // the rotation logs these in and out on its own schedule and yanked
        // a live run's tank mid-dungeon.
        std::list<uint32> GetActiveRotationBots() { return GetBots(); }

        // Logins owned by an external driver: mod-dungeon-clear's test
        // harness logs its party in through THIS holder (PlayerbotMgr's
        // ownership gate refuses foreign characters), but the characters are
        // bot-account stock, so the random add-event logout policy saw them
        // as expired strays and reaped them mid-run after the two-minute
        // group grace ("leader tank vanished"). The owner marks each login
        // and clears the mark in its teardown.
        // Guarded: the DC test harness writes this from the map thread that
        // owns the run while the rotation reads it from its own update, and an
        // unordered_set is not safe across that. The same shape unguarded -
        // Player::m_visibleGUIDs - segfaulted the World thread on 2026-08-31
        // (crash_2026-08-31_11-01-01, a find() hashing against a set another
        // thread was writing). Here the damage would be quieter and worse: a
        // missed lookup silently un-shields a running party's bot.
        void SetExternallyManaged(uint32 lowGuid, bool on)
        {
            std::lock_guard<std::mutex> lock(m_externallyManagedLock);
            if (on)
                m_externallyManaged.insert(lowGuid);
            else
                m_externallyManaged.erase(lowGuid);
        }
        bool IsExternallyManaged(uint32 lowGuid) const
        {
            std::lock_guard<std::mutex> lock(m_externallyManagedLock);
            return m_externallyManaged.find(lowGuid) != m_externallyManaged.end();
        }
    private:
        std::unordered_set<uint32> m_externallyManaged;
        mutable std::mutex m_externallyManagedLock;
    public:

        static std::string GetCommandTexts(const std::string& command);
        static std::unordered_map<std::string, std::string> GetCommandTexts();
        std::list<std::string> HandleRandomizeFirst(Player* bot);
        std::list<std::string> HandleUpdateGearSpells(Player* bot);
        std::list<std::string> HandleRefresh(Player* bot);
        std::list<std::string> HandleRandomTeleportForLevel(Player* bot);
        std::list<std::string> HandleRandomTeleportForRpg(Player* bot);
        std::list<std::string> HandleRevive(Player* bot);
        std::list<std::string> HandleRandomTeleport(Player* bot);
        std::list<std::string> HandleChangeStrategy(Player* bot);
        std::list<std::string> HandleRemove(Player* bot);

        void MirrorAh();
        // twow-repo#517 stage c (owner C0, AiPlayerbot.BG.BotOnlyHonorRate): PlayerbotPlayerScript::OnHonorGain, on the
        // bot's map thread. Reads only that map's objects - no manager state.
        static void ScaleBotOnlyHonor(Player* player, float& cp, uint8 type);
        // twow-repo#595 P4 S0 (AiPlayerbot.Shortcut.*): is a real player (or a test watcher) near this point? Any
        // thread: one short lock to copy the snapshot pointer, then a scan of the copy (no player objects are read).
        // NearScope 0, a missing / stale snapshot or a zone 0 outside the radius answer Unknown.
        ai::shortcut::Near ShortcutNear(uint32 mapId, float x, float y, uint32 zoneId);
        // twow-repo#595 P4 S0 (AiPlayerbot.Shortcut.Trace): count one bot shortcut teleport as near / notnear /
        // unknown at both ends. Map thread of the bot; measurement only, the caller teleports exactly as before.
        void CountShortcut(ai::shortcut::Mech mech, Player* bot, uint32 toMapId, float toX, float toY, float toZ);
    private:
        // twow-repo#595 P4 S0: the real-player snapshot. Built only in UpdateAIInternal (world thread, after
        // sMapMgr.Update); published as a shared_ptr swap under shortcutSnapshotMutex.
        void BuildShortcutSnapshot();
        void ReportShortcut();
        std::shared_ptr<ai::shortcut::Snapshot const> ShortcutSnapshot();
        std::mutex shortcutSnapshotMutex;
        std::shared_ptr<ai::shortcut::Snapshot const> shortcutSnapshot;
        uint64 shortcutLastBuildMs = 0;   // world thread only
        PlayerBotMap players;
        int processTicks;
        std::unordered_map<std::string, WorldLocation> namedLocations;
        std::map<uint8, std::vector<WorldLocation> > locsPerLevelCache;
        std::map<uint32, std::vector<WorldLocation> > rpgLocsCache;
		std::map<uint32, std::map<uint32, std::vector<WorldLocation> > > rpgLocsCacheLevel;
        std::map<uint32, std::map<uint32, std::vector<std::pair<ObjectGuid, WorldLocation>> > > innCacheLevel;
        // #421 C: global rate limit of the rescue teleport.
        ai::quest_search::RescueLimiter questRescueLimiter;
        uint32 lastQuestRescueScan = 0;
        // twow-repo#541/#551 (rndbot park): parked bots, world thread only.
        struct ParkEntry
        {
            ai::park::Stage stage = ai::park::Stage::Travel;
            WorldLocation inn;
            uint32 area = 0;
            uint32 tries = 0;
            uint32 since = 0;
            uint32 checkAt = 0;
            bool checkPending = false;
            uint64 spotKey = 0;    // the inn or city spot (capacity count), see ParkSpotKey
            uint32 slot = 0;
            uint32 cityZone = 0;   // twow-repo#551 (Park.MaxPerCity): capital zone of the spot, 0 = none
            int32 seatHeight = -1; // twow-repo#551 (Park.Seats): chair height of the bot's seat, -1 = no seat
            bool seatedLogged = false; // twow-repo#551 (Park.Seats): [Park] state=seated written once
            ai::park::Source source = ai::park::Source::Console; // twow-repo#561 c1: who parked the bot
        };
        std::map<uint32, ParkEntry> parkedBots;
        std::map<uint64, std::set<uint32>> parkSpotSlots;  // spot key -> taken slots (capacity ai::park::SpotCapacity)
        void ReleaseParkSpot(ParkEntry const& entry);
        // twow-repo#551 (Park.Seats): chair seats per spot key, gathered once per spot from the gameobject spawns.
        std::map<uint64, std::vector<ai::park::Seat>> parkSeatCache;
        std::vector<ai::park::Seat> const& SeatsFor(WorldLocation const& spot, uint64 spotKey);
        // twow-repo#541/#551: park spots per faction (0 alliance, 1 horde), built once from the inn and rpg caches:
        // inns with the level range they serve, capital spots for the overflow.
        struct ParkInn
        {
            WorldLocation loc;
            uint32 minLevel = 0;
            uint32 maxLevel = 0;
            uint32 cityZone = 0;   // capital zone the inn lies in, 0 = none (Park.MaxPerCity)
            uint32 area = 0;       // area of the inn, for the [Park] state=caps line
        };
        std::vector<ParkInn> parkInns[2];
        std::vector<WorldLocation> parkCities[2];
        std::vector<uint32> parkCityZones[2];   // capital zone of parkCities[team][i]
        ai::park::CityCounts parkCityCounts;    // twow-repo#551 (Park.MaxPerCity): parked bots per capital zone
        bool parkSpotsBuilt = false;
        // twow-repo#551: where ParkBot put bots since the last [Park] state=share line (world thread only).
        struct ParkShare
        {
            uint32 inn = 0;
            uint32 city = 0;
            uint32 here = 0;
            uint32 overflow = 0;   // twow-repo#551 caps: parked at a spot other than the nearest one, which was full
            uint32 noSpot = 0;     // caps on and no spot left: not parked
            uint32 lastLog = 0;
        };
        ParkShare parkShare;
        void BuildParkSpots();
        void ProcessParkedBots();
        // twow-repo#561: whispered player park requests (QueuePlayerPark), drained in the world thread.
        struct PlayerParkRequest
        {
            uint32 bot = 0;
            uint32 player = 0;
            uint8 command = 0;
        };
        std::mutex playerParkMutex;
        std::vector<PlayerParkRequest> playerParkRequests;
        // twow-repo#561 follow-up (auto-leave), world thread only: park requests waiting for the bot's own leave (deadline = unix s).
        struct PlayerParkAfterLeave
        {
            PlayerParkRequest request;
            uint32 deadline = 0;
        };
        std::vector<PlayerParkAfterLeave> playerParkAfterLeave;
        // The park itself and the answer (log line + whisper) of one player request.
        void FinishPlayerPark(PlayerParkRequest const& request, Player* player, Player* bot, bool ok, std::string const& result);
        void ProcessPlayerParkRequests();
        bool ParkBot(Player* bot, std::string const& teleName, std::string& reason,
            ai::park::Source source = ai::park::Source::Console);   // twow-repo#561 c1
        void UnparkBot(Player* bot);
        // twow-repo#551 (AiPlayerbot.Park.Persist): park state in the bot event store, restored after a login.
        void PersistPark(uint32 guid, std::string const& teleName, ai::park::Source source);
        void ClearPersistedPark(uint32 guid);
        void RestoreParkedBots();
        uint32 lastParkRestore = 0;
        // twow-repo#541 P2 D0/D5: core switches and the cell source minute lines (Park.CellSourceStats; the name is from the removed grid sleep).
        void ReportParkSleep();
        void OnParkBindChecked(uint32 guid, bool found, ai::park::Point const& stored);
        // twow-repo#541: [WorldBots] per-minute cost of UpdateAIInternal in the world thread.
        ai::world_bots::Window worldBotsWindow;
        void TraceWorldBots(uint64 desiredBots, uint64 sessionsUs, uint64 processUs, uint64 otherUs, uint32 logins, uint32 acks);
        // twow-repo#517 stage a (AiPlayerbot.BG.Enable + AiPlayerbot.BG.PlayerFill): persistent-roster bots fill a
        // battleground a real player queues for. World thread only (roster branch of UpdateAIInternal).
        struct BgFillEntry
        {
            uint32 queueType = 0;
            uint32 bgTypeId = 0;
            uint32 bracket = 0;   // core bracket (Player::GetBattleGroundBracketIdFromLevel)
            uint32 team = 0;      // 0 alliance, 1 horde
            uint32 joinMs = 0;
            uint32 instanceId = 0;          // set at accept: the instance the bot was ported into
            bool startedForFill = false;    // set at accept: that instance had not begun yet (counts against the cap)
            uint32 acceptMs = 0;            // stage b: set at accept (the latest joined leaves first on a slot release)
            uint32 pairFor = 0;             // stage b: pair bot queued for this waiting real player (guid), 0 = fill
            bool own = false;               // stage c: queued by the planner for an announced bot-own match
            bool startedForOwn = false;     // stage c, set at accept: a bot-own match started that instance - never
                                            // startedForFill, so the bot-only cleanup never empties it
        };
        std::map<uint32, BgFillEntry> bgFillPending;   // queued by the manager, invite not accepted yet (<= 2 x 40 per bg)
        std::map<uint32, BgFillEntry> bgFillInBg;      // invite accepted, until the bot is out of the battleground again
        uint32 lastBgFillCheckMs = 0;
        uint32 bgFillRotate = 0;                       // guid the last candidate loop stopped at (rotating start)
        struct BgFillMinute
        {
            uint32 checks = 0;
            uint32 joins = 0;
            uint32 accepts = 0;
            uint32 returns = 0;
            uint32 leaves = 0;
            uint32 declineManaged = 0;   // V4 D2: invited fill bots that declined because the group manager holds them
            uint64 scanUsMax = 0;
            uint32 last = 0;
        };
        BgFillMinute bgFillMinute;
        void CheckBgFill();
        void UpdateBgFillMembers();
        void ScanBgFill(uint32 nowMs);
        bool IsBgFillCandidate(Player* bot) const;
        bool IsBgFillStillFree(Player* bot, PlayerbotAI* ai) const;
        bool IsBgFillInviteStillFit(Player* bot, PlayerbotAI* ai) const;
        bool LeaveBgFillQueue(Player* bot, PlayerbotAI* ai, uint32 guid, BgFillEntry const& entry, char const* reason);
        uint32 CountBgFillRunning() const;
        void ReportBgFillMinute();
        // twow-repo#517 stage b (AiPlayerbot.BG.SlotRelease): a real player waiting uninvited gets into a running
        // battleground with fill bots - pair option first (OB-00 D2), else a fill bot of his side above the minimum
        // leaves and the slot is reserved for him. Owner 16.10.: the unit is his core queue entry - a group with his own
        // bots (k members) counts as a whole, solo is k = 1. World thread only; both maps are bounded by the real players.
        struct BgFillWait
        {
            uint32 queueType = 0;
            uint32 bgTypeId = 0;
            uint32 bracket = 0;
            uint32 team = 0;          // the entry's team
            uint32 firstSeenMs = 0;   // first scan that saw the entry waiting uninvited in that queue
            uint32 seenScan = 0;      // last scan that saw it (pruned in every scan that did not)
            uint32 desiredInstanceId = 0;   // the core entry's DesiredInstanceId (0 = first available), read when due
            uint32 size = 1;          // members of the core entry (k), read when due
            bool released = false;    // at most one release decision per wait
        };
        // (real player guid, queue type): one wait per core queue entry, under its first real member the scan meets
        std::map<std::pair<uint32, uint32>, BgFillWait> bgFillWait;
        struct BgFillReservation
        {
            uint32 queueType = 0;
            uint32 bgTypeId = 0;
            uint32 bracket = 0;
            uint32 team = 0;
            uint32 instanceId = 0;
            uint32 untilMs = 0;
            uint32 size = 1;          // members of the entry the slots are reserved for
            uint32 released = 0;      // bots released for it in that decision
        };
        std::map<std::pair<uint32, uint32>, BgFillReservation> bgFillReservations;  // (real player guid, queue type): one per entry
        std::set<uint32> bgFillNewMatch;   // BgFillBracketKey of the brackets stage a queued a new match for this scan
        uint32 bgFillScanId = 0;
        void ScanBgSlotRelease(uint32 nowMs);
        bool BgFillReserved(uint32 queueType, uint32 bracket, uint32 team, uint32 nowMs) const;
        bool ReleaseBgFillBot(Player* bot, PlayerbotAI* ai);
        // twow-repo#517 stage b (Enable && PlayerFill && BotOnlyCleanup, follow-up D with OB-20): a battleground started
        // for the fill without a real player for BotOnlyGraceSeconds after IN_PROGRESS is emptied - every manager bot of
        // both sides leaves until the core deletes it, without EndBattleGround (no rewards for bots). All three bounded by
        // the started-for-fill instances, pruned once the core no longer holds the instance, cleared while it is off.
        std::map<std::pair<uint32, uint32>, uint32> bgFillNoRealSince;   // (bg type, instance) -> no real player since (ms)
        std::set<std::pair<uint32, uint32>> bgFillBotOnlyEnding;          // (bg type, instance) whose manager bots leave
        // (bg type, instance) whose grace ran out, until the core has deleted it (or a real player is still inside at
        // its end): true once its [BGBotOnlyEnd] line is written
        std::map<std::pair<uint32, uint32>, bool> bgFillBotOnlyWatch;
        void WatchBotOnlyBgs(uint32 nowMs);
        void LeaveBotOnlyBg();
        bool IsBotOnlyInvite(Player* bot, uint32 bgTypeId) const;   // invited into a watched (emptied) instance
        // (bg type, entry bracket) -> smallest waiting real-player entry per side (0 = none), read live
        void CollectBgFillWaiting(std::map<std::pair<uint32, uint32>, std::array<uint32, 2>>& waiting) const;
        // twow-repo#517 stage c (Enable && Announce && Announce.IntervalMinutes && MaxConcurrent; owner contract and C0
        // 16.10.): announced bot-own battlegrounds. World thread only (CheckBgFill). Bounded: the due lines by one
        // announcement (ai::bgfill::MaxAnnounceDue), the plan by one match (at most 2 x min candidates per side), the
        // cooldowns by the bots that announced within BotCooldownMinutes, the type history by ai::bgfill::OwnTypeHistory.
        struct BgAnnounceDue
        {
            uint32 guid = 0;
            uint32 dueMs = 0;
            uint32 team = 0;        // 0 Alliance, 1 Horde: the faction the line speaks for (its pool)
            std::string text;
        };
        std::vector<BgAnnounceDue> bgAnnounceDue;        // announcement lines not said yet, drained only in CheckBgFill
        struct BgOwnPlan
        {
            uint32 queueType = 0;   // 0 = no announced match waits
            uint32 bgTypeId = 0;
            uint32 bracket = 0;
            uint32 band = 0;        // level range (ai::bgfill::LevelBand)
            uint32 queueAtMs = 0;   // announcement + DelaySeconds
            std::array<std::vector<uint32>, 2> candidates;   // free roster bots per side at the announcement, announcers first
            std::array<uint32, 2> real = { 0, 0 };            // real players' entries of that queue and bracket (last scan)
            // Per faction (owner D3, review c4): chat lines really said (DrainBgAnnounce) and whether the server message
            // reached it (mode 1, or the mode-2 fallback for a faction none of whose lines was said). A faction with
            // neither: no queue (ai::bgfill::AnnounceSidesMissing).
            std::array<uint32, 2> said = { 0, 0 };
            std::array<bool, 2> server = { false, false };
            bool fallbackTried = false;   // the mode-2 fallback is tried once per plan
        };
        BgOwnPlan bgOwnPlan;
        // (bg type, instance) -> level range of every instance a bot-own match started, from the accept on until the core
        // no longer holds it or it ended (PruneBgOwnInstances): an own instance stays own after its own bots are gone, so
        // the bot-only cleanup never drains it. Bounded by MaxConcurrent.
        std::map<std::pair<uint32, uint32>, uint32> bgOwnInstances;
        uint32 lastBgOwnPlanMs = 0;
        uint32 bgOwnRotate = 0;                          // guid the planner's candidate loop stopped at
        std::vector<uint32> bgOwnTypes;                  // started queue types, oldest first
        std::map<uint32, uint32> bgAnnounceCooldown;     // announcer guid -> its announcement (ms)
        uint32 bgAnnounceHourStart = 0;                  // MaxPerHour window
        uint32 bgAnnounceHourLines = 0;
        bool BgOwnEnabled() const;
        void PlanBgOwn(uint32 nowMs);
        void QueueBgOwn(uint32 nowMs);
        void DrainBgAnnounce(uint32 nowMs);
        bool IsBgAnnouncerFit(Player* bot) const;
        uint32 BgOwnBand(uint32 bgTypeId, uint32 bracket) const;
        std::string BgAnnounceLevelRange(uint32 bgTypeId, uint32 bracket) const;   // owner Q2: "lo-hi", empty = none
        void CountBgOwnPerBand(std::map<uint32, uint32>& perBand) const;
        void PruneBgOwnInstances();
        // (bg type, bracket) of every running battleground with a free slot - the core tops those up from the queue first
        void CollectBgFreeSlotBrackets(std::set<std::pair<uint32, uint32>>& freeSlots) const;
        void BuildBgAnnouncePool(uint32 queueType, std::array<std::vector<std::string>, 2>& pool) const;
        uint32 SendBgAnnounceServer(uint32 queueType, uint32 bgTypeId, uint32 bracket, std::array<std::vector<std::string>, 2> const& pool,
            uint32 sides);
        // #421 C: spawn points of the rescue anchor NPCs, looked up once.
        std::map<uint32, std::vector<WorldLocation>> questRescueAnchors;
        std::map<Team, std::map<BattleGroundTypeId, std::list<uint32> > > BattleMastersCache;
        std::map<uint32, std::map<std::string, CachedEvent> > eventCache;
        // Audit A28 (twow-repo#563): GetEventValue/SetEventValue run on region threads and the world thread at
        // once; operator[] inserted into both map levels. Guarded with AiPlayerbot.X3a.ContextLock; the DB load
        // runs outside the lock.
        mutable std::shared_mutex eventCacheMutex;
        bool HasCachedEvents(uint32 bot) const;
        BarGoLink* loginProgressBar;
        std::list<uint32> currentBots;
        std::unique_ptr<ai::roster::Service> persistentRoster;
        bool persistentRosterInitialized = false;
        std::map<uint32, uint32> persistentRosterRetryAttempts;
        std::map<uint32, std::chrono::steady_clock::time_point> persistentRosterRetryAfter;
        std::list<uint32> arenaTeamMembers;
        uint32 bgBotsCount;
        uint32 playersLevel = 0;
        uint32 botCount = 0;
        uint32 activeBots = 0;        

        std::unordered_map<uint32, std::vector<std::pair<int32,int32>>> playerBotMoveLog;
        typedef std::unordered_map <uint32, std::list<float>> botPerformanceMetric;
        std::unordered_map<std::string, botPerformanceMetric> botPerformanceMetrics;
        
        std::vector<std::pair<uint32, uint32>> RpgLocationsNear(const WorldLocation pos, const std::map<uint32, std::map<uint32, std::vector<std::string>>>& areaNames, uint32 radius = 2000);
        void PushMetric(botPerformanceMetric& metric, const uint32 bot, const float value, const uint32 maxNum = 60) const;
        float GetMetricDelta(botPerformanceMetric& metric) const;

        bool showLoginWarning;
        std::unordered_map<uint32, std::unordered_map<uint32, std::vector<std::pair<ObjectGuid, time_t>>>> facingFix;

        //                   itemId,             buyout, count
        std::unordered_map < uint32, std::vector<AuctionEntry>> ahMirror;
};

#define sRandomPlayerbotMgr RandomPlayerbotMgr::instance()

#endif
