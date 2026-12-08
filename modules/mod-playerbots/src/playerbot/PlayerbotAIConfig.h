#pragma once

#include "AmmoStockPolicy.h"
#include <list>
#include <memory>
#include <shared_mutex>
#include <unordered_set>
#include <vector>
#include "Config/Config.h"
#include "Talentspec.h"
#include "SharedDefines.h"
#include "SystemConfig.h"

class Player;
class PlayerbotMgr;
class ChatHandler;

#if PLATFORM == PLATFORM_WINDOWS
inline std::string _D_AIPLAYERBOT_CONFIG = "aiplayerbot.conf";
#else
inline std::string _D_AIPLAYERBOT_CONFIG = SYSCONFDIR "aiplayerbot.conf";
#endif

enum class BotCheatMask : uint32
{
    none = 0,
    taxi = 1 << 0,
    gold = 1 << 1,
    health = 1 << 2,
    mana = 1 << 3,
    power = 1 << 4,
    item = 1 << 5,
    cooldown = 1 << 6,
    repair = 1 << 7,
    movespeed = 1 << 8,
    attackspeed = 1 << 9,
    breath = 1 << 10,
    glyph = 1 << 11,
    quest = 1 << 12,    
    maxMask = 1 << 13
};

enum class BotAutoLogin : uint32
{
    DISABLED = 0,
    LOGIN_ALL_WITH_MASTER = 1,
    LOGIN_ONLY_ALWAYS_ACTIVE = 2
};

enum class BotSelfBotLevel : uint32
{
    DISABLED = 0,
    GM_ONLY = 1,
    ACTIVE_BY_COMMAND = 2,
    ALWAYS_ALLOWED = 3,
    ACTIVE_BY_LOGIN = 4, 
    ALWAYS_ACTIVE = 5
};

enum class BotAlwaysOnline : uint32
{
    DISABLED = 0,
    ACTIVE = 1,
    DISABLED_BY_COMMAND = 2
};

enum class BotLoginCriteriaType : uint8
{
    RACECLASS = 0,
    LEVEL = 1,
    RANGE_TO_PLAYER = 2,
    MAX_LOGIN_CRITERIA = 3
};

#define MAX_GEAR_PROGRESSION_LEVEL 6

class ConfigAccess
{
private:
    std::string m_filename;
    std::string m_envVarPrefix;
    std::unordered_map<std::string, std::string> m_entries; // keys are converted to lower case.  values cannot be.

public:
    std::vector<std::string> GetValues(const std::string& name) const;
    std::mutex m_configLock;
};

struct ParsedUrl {
    std::string hostname;
    std::string path;
    int port;
    bool https;
};

//GlyphPrioritySpecMap[specId][level] = {{glyphItemId, prereqTalentSpell}};
using GlyphPriority = std::pair<uint32, uint32>;
using GlyphPriorityList = std::vector<GlyphPriority>;
using GlyphPriorityLevelMap = std::unordered_map<uint32, GlyphPriorityList>;
using GlyphPrioritySpecMap = std::unordered_map<uint32, GlyphPriorityLevelMap>;

class PlayerbotAIConfig
{
public:
    PlayerbotAIConfig();
    static PlayerbotAIConfig& instance()
    {
        static PlayerbotAIConfig instance;
        return instance;
    }

public:
    bool Initialize();
    bool IsInRandomAccountList(uint32 id);
    bool IsFreeAltBot(uint32 guid);
    bool IsFreeAltBot(Player* player) {return IsFreeAltBot(player->GetGUIDLow());}
    bool IsInRandomQuestItemList(uint32 id);
	bool IsInPvpProhibitedZone(uint32 id);

    bool enabled;
    // mod-playerbots caps how many bots one account may .add; the dungeon-clear
    // test runner reads it to size its parties. Zero keeps that gate open, the
    // same default mod-playerbots ships.
    uint32 maxAddedBots = 0;
    // mod-playerbots rest threshold: mana percent above which a bot counts as
    // rested. Their shipped default.
    uint32 highMana = 65;
    // mod-playerbots gear ceiling for auto-equip; 0 is their shipped default
    // and means unlimited, which is also the only behaviour this tree has.
    uint32 autoGearScoreLimit = 0;
    uint32 autoGearQualityLimit = 0;  // like autoGearScoreLimit: 0 = no cap (mod-dungeon-clear reads it for its test sidecar)
    bool allowGuildBots;
    bool allowMultiAccountAltBots;
    uint32 globalCoolDown, reactDelay, maxWaitForMove, expireActionTime, dispelAuraDuration, passiveDelay, repeatDelay,
        errorDelay, rpgDelay, sitDelay, returnDelay, lootDelay;
    float sightDistance, spellDistance, reactDistance, grindDistance, lootDistance, groupMemberLootDistance, groupMemberLootDistanceWithActiveMaster,
        gatheringDistance, groupMemberGatheringDistance, groupMemberGatheringDistanceWithActiveMaster, shootDistance,
        fleeDistance, tooCloseDistance, meleeDistance, followDistance, raidFollowDistance, wanderMinDistance, wanderMaxDistance, whisperDistance, contactDistance,
        aoeRadius, rpgDistance, targetPosRecalcDistance, farDistance, healDistance, healDistanceBg, aggroDistance, proximityDistance, maxFreeMoveDistance, freeMoveDelay, walkDistance;
    // twow-repo#485 (#471): a roster skinner on its own takes every item from a corpse it can
    // skin, so leftover junk no longer blocks skinning (core: TARGET_NOT_LOOTED).
    // Off by default - corpse loot rules stay unchanged; skin loot is always kept (#485).
    bool professionUseClearCorpseForSkinning = false;
    // #276: bound for any graveyard other than the one nearest the corpse
    // (alternate after repeated deaths, or near the travel target).
    float maxAlternateGraveyardDistance = 2500.0f;
    uint32 criticalHealth, lowHealth, mediumHealth, almostFullHealth;
    uint32 lowMana, mediumMana;

    uint32 openGoSpell;
    bool randomBotAutologin;
    BotAutoLogin botAutologin;
    std::string randomBotMapsAsString;
    std::vector<uint32> randomBotMaps;
    std::list<uint32> randomBotQuestItems;
    // Audit A31 (twow-repo#563): IsInRandomAccountList runs on every region thread (~7 times per UpdateAI)
    // and appends on a cache miss, while the world thread iterates the list. Access only through the methods
    // below: the lock is AiPlayerbot.X3a.ContextLock, the set is a lookup index (the list keeps its order and
    // contents exactly as before), and the LoginDatabase query runs outside the lock.
    std::list<uint32> randomBotAccounts;
    std::unordered_set<uint32> randomBotAccountIndex;
    std::unordered_set<uint32> nonRandomBotAccounts;
    mutable std::shared_mutex randomBotAccountsMutex;
    void AddRandomBotAccount(uint32 id);
    std::vector<uint32> RandomBotAccountsSnapshot() const;
    size_t RandomBotAccountCount() const;
    std::list<uint32> randomBotSpellIds;
    std::list<uint32> randomBotQuestIds;
    std::list<uint32> immuneSpellIds;
    std::list<std::pair<uint32, uint32>> freeAltBots;
    std::list<std::string> toggleAlwaysOnlineAccounts;
    std::list<std::string> toggleAlwaysOnlineChars;
    bool enableRandomTeleports;
    bool enableMinimalMove;
    uint32 randomBotTeleportDistance;
    bool randomBotTeleportNearPlayer;
    uint32 transportTeleportType;
    uint32 randomBotTeleportNearPlayerMaxAmount;
    float randomBotTeleportNearPlayerMaxAmountRadius;
    uint32 randomBotTeleportMinInterval, randomBotTeleportMaxInterval;
    uint32 randomGearMaxLevel;
    uint32 randomGearMaxDiff;
    bool randomGearUpgradeEnabled;
    bool randomGearTabards;
    bool randomGearTabardsReplaceGuild;
    bool randomGearTabardsUnobtainable;
    float randomGearTabardsChance;
    std::list<uint32> randomGearBlacklist;
    std::list<uint32> randomGearWhitelist;
    bool randomGearProgression;
    float randomGearLoweringChance;
    bool rollBadItemsWithPlayer;
    // #341: need/greed/pass by role and profession for roster bots on their own.
    bool lootRollRoleAware = false;
    bool lootRollTrace = false;
    // twow-repo#363: roster bots up to a level cap buy vendor gear upgrades.
    bool vendorGearEnabled = false;
    uint32 vendorGearMaxLevel = 30;
    uint32 vendorGearMaxSpendPercent = 50;
    uint32 vendorGearReserveCopper = 0;
    uint32 vendorGearCooldownSeconds = 600;
    bool vendorGearTrace = false;
    // OB-10 train 6 / twow-repo#363: ammo and thrown weapon stock as item counts.
    // Empty / 0 = class default (hunter 8 stacks, otherwise 2 stacks).
    std::vector<ai::ammo_stock::Tier> hunterAmmoTiers;
    bool hunterAmmoFillQuiver = false;
    uint32 thrownMaxCount = 0;
    uint32 thrownUsageFix = 1;  // twow-repo#333 P1-s: a thrown weapon is judged against the ranged slot (modes 0/1/2; 1 since P1-s-H PASS)
    float randomBotMaxLevelChance;
    float randomBotRaceVariantChance;
    float randomBotRpgChance;
    float usePotionChance;
    uint32 potionFindBySpell = 1;  // twow-repo#333 T24 POTFIX: "healing potion" / "mana potion" find subclass-0 potions by spell (modes 0/1/2/3)
    float attackEmoteChance;
    bool randomBotAutoCreate;
    uint32 minRandomBots, maxRandomBots;
    uint32 randomBotUpdateInterval, randomBotCountChangeMinInterval, randomBotCountChangeMaxInterval;
    bool randomBotTimedLogout, randomBotTimedOffline;
    uint32 minRandomBotInWorldTime, maxRandomBotInWorldTime;
    uint32 minRandomBotRandomizeTime, maxRandomBotRandomizeTime;
    uint32 minRandomBotChangeStrategyTime, maxRandomBotChangeStrategyTime;
    uint32 minRandomBotReviveTime, maxRandomBotReviveTime;
    uint32 minRandomBotPvpTime, maxRandomBotPvpTime;
    uint32 randomBotsMaxLoginsPerInterval;
    uint32 randomBotsPerInterval;
    uint32 minRandomBotsPriceChangeInterval, maxRandomBotsPriceChangeInterval;
    //Auction house settings
    bool shouldQueryAHListingsOutsideOfAH;
    std::list<uint32> ahOverVendorItemIds;
    std::list<uint32> vendorOverAHItemIds;
    bool botCheckAllAuctionListings;
    bool botsSaveEpics;
    //
    bool randomBotJoinLfg;
    bool logRandomBotJoinLfg;
    bool randomBotJoinBG;
    bool randomBotAutoJoinBG;
    // twow-repo#517 stage a: a real player queues for WSG/AB/AV, persistent-roster bots fill it (RandomPlayerbotMgr::CheckBgFill).
    // All default off; restart-only. bgEnable is the master switch of every AiPlayerbot.BG.* stage.
    bool bgEnable = false;
    bool bgPlayerFill = false;
    uint32 bgMaxConcurrent = 0;          // 0 = no bot battleground at all (fail closed)
    uint32 bgCheckIntervalSeconds = 0;   // 0 = 30 s, minimum 10 s (ai::bgfill::CheckIntervalMs)
    bool bgTrace = false;                // [BGFill] lines
    // twow-repo#517 stage b: a waiting real player gets into a running battleground with fill bots (pair option, then
    // slot release with a reservation), and a started-for-fill battleground without a real player ends. Restart-only.
    bool bgSlotRelease = false;
    uint32 bgSlotReleaseWaitSeconds = 0; // 0 = 60 s, minimum 15 s (ai::bgfill::SlotReleaseWaitMs)
    uint32 bgBotOnlyGraceSeconds = 0;    // 0 = 120 s, minimum 60 s (ai::bgfill::BotOnlyGraceMs)
    // Follow-up D (OB-20 16.10.): the bot-only cleanup has its own switch, on by default but inert without PlayerFill.
    bool bgBotOnlyCleanup = true;
    // twow-repo#517 stage c (owner contract, decision C0 16.10.): announced bot-own battlegrounds and the honor rate for
    // bots in a battleground without a real player. Restart-only; neutral defaults (no bot-own battleground, factor 1).
    bool bgAnnounce = false;
    uint32 bgAnnounceIntervalMinutes = 0;    // 0 = no bot-own battlegrounds (ai::bgfill::AnnounceIntervalMs)
    uint32 bgMaxBotBGPerBracket = 0;         // 0 = 1 per level range (ai::bgfill::MaxOwnPerBand)
    float bgBotOnlyHonorRate = 1.0f;         // 1 = neutral; <= 0 or above 1 counts as 1 (ai::bgfill::BotOnlyHonorRate)
    uint32 bgAnnounceMode = 0;               // 0 chat, 1 server message, 2 chat with server fallback (ai::bgfill::AnnounceMode)
    uint32 bgAnnounceDelaySeconds = 0;       // 0 = 60 s, minimum 20 s (ai::bgfill::AnnounceDelayMs)
    uint32 bgAnnounceBotCooldownMinutes = 0; // 0 = 60 min (ai::bgfill::AnnounceCooldownMs)
    uint32 bgAnnounceMaxPerHour = 0;         // 0 = no announcement line at all (fail closed)
    bool bgAnnounceShowLevelRange = false;   // owner Q2: each line names the bracket's level range (ai::bgfill::ExpandAnnounceText)
    // Parsed text pools [team: 0 alliance, 1 horde][0 = generic, else the queue type: 1 AV, 2 WSG, 3 AB]; an empty key
    // takes the built-in pool (ai::bgfill::BuiltInAnnouncePool).
    std::vector<std::string> bgAnnounceText[2][4];
    uint32 randomBotBracketCount;
    bool randomBotLoginAtStartup;
    uint32 randomBotTeleLevel;
    bool logInGroupOnly, logValuesPerTick;
    bool fleeingEnabled;
    bool summonAtInnkeepersEnabled;
    std::string combatStrategies, nonCombatStrategies, reactStrategies, deadStrategies;
    std::string randomBotCombatStrategies, randomBotNonCombatStrategies, randomBotReactStrategies, randomBotDeadStrategies;
    uint32 randomBotMinLevel, randomBotMaxLevel;
    float randomChangeMultiplier;
    std::string premadeLevelSpec[MAX_CLASSES][10][91]; //lvl 10 - 100
    uint32 classRaceProbabilityTotal;
    uint32 classRaceProbability[MAX_CLASSES][MAX_RACES];
    bool useFixedClassRaceCounts;
    using ClassRacePair = std::pair<uint8, uint8>;
    std::map<ClassRacePair, uint32> fixedClassRaceCounts;
    uint32 levelProbability[PLAYER_STRONG_MAX_LEVEL + 1];   // see levelBucket in PlayerbotLoginMgr.h
    ClassSpecs classSpecs[MAX_CLASSES];
    GlyphPrioritySpecMap glyphPriorityMap[MAX_CLASSES];
    bool gearProgressionSystemEnabled;
    uint32 gearProgressionSystemItemLevels[MAX_GEAR_PROGRESSION_LEVEL][2];
    int32 gearProgressionSystemItems[MAX_GEAR_PROGRESSION_LEVEL][MAX_CLASSES][4][SLOT_EMPTY];
    std::string commandPrefix, commandSeparator;
    std::string randomBotAccountPrefix;
    // Table (optionally schema-qualified) backing the playerbot event store.
    // Defaults to the historical inline name in the character database;
    // see PlayerbotDatabaseContract.h for how it is used.
    std::string eventStoreTable;
    // Character names that stay online and are never teleported away.
    // Resolved to guids by RandomPlayerbotMgr, which has the database.
    std::list<std::string> pinnedBotNames;

    // Bots per team a battleground may fill while no real player is queuing for
    // that bracket, keyed by BattleGroundTypeId. Deliberately below the
    // template maximum so a player who queues later drops into the running
    // match rather than starting a second one. Empty means no cap.
    std::map<uint32, uint32> bgBotTeamCap;

    // -1 when the type is not listed at all, otherwise the configured number.
    // Zero is meaningful: it switches the battleground off for bots entirely,
    // which is what a map disabled by the client patch needs.
    // How many battleground instances of one type and bracket bots may keep
    // running at once while nobody real is waiting. Was hardcoded to 1, which
    // took Warsong from 400 matches a day down to 12.
    uint32 bgMaxInstancesPerBracket;
    int32 GetBgBotTeamCap(uint32 bgTypeId) const
    {
        auto it = bgBotTeamCap.find(bgTypeId);
        return it == bgBotTeamCap.end() ? -1 : (int32)it->second;
    }
    uint32 randomBotAccountCount;
    bool deleteRandomBotAccounts;
    uint32 randomBotGuildCount;
    bool deleteRandomBotGuilds;
    uint32 randomBotArenaTeamCount;
    bool deleteRandomBotArenaTeams;
    std::list<uint32> randomBotArenaTeams;
	bool RandombotsWalkingRPG;
	bool RandombotsWalkingRPGInDoors;
    bool boostFollow;
    bool turnInRpg;
    bool globalSoundEffects;
    bool shareTargets;
    // twow-repo#541 (R2b): a bot without group and master skips the shared-targets lookup.
    bool soloOwnAttackersOnly;
    std::list<uint32> randomBotGuilds;
	std::list<uint32> pvpProhibitedZoneIds;
    bool enableGreet;
    bool randomBotShowHelmet;
    bool randomBotShowCloak;
    bool disableRandomLevels;
    bool instantRandomize;
    bool gearscorecheck;
    int32 levelCheck;
	bool randomBotPreQuests;
    float playerbotsXPrate;
    bool disableBotOptimizations;
    bool disableActivityPriorities;
    bool forceActiveWhenNearPlayer;
    bool limitCombatActivity;
    bool guildOrderAlwaysActive;
    uint32 botActiveAlone;
    uint32 diffWithPlayer;
    uint32 diffEmpty;
    uint32 minEnchantingBotLevel;
    uint32 randombotStartingLevel;
    bool randomBotSayWithoutMaster;
    bool randomBotInvitePlayer;
    bool randomBotGroupNearby;
    // #276: seconds a dead bot defers to an active real-player master before it
    // releases, runs to its corpse or falls back to a spirit healer. 0 = unbounded.
    uint32 deadWaitForRealMasterSeconds = 180;
    uint32 deadWaitForRealMasterInstanceSeconds = 600;
    bool randomBotRaidNearby;
    bool randomBotGuildNearby;
    bool randomBotFormGuild;
    // twow-repo#485: guilds of persistent roster bots (GuildCreateActions.cpp, RosterGuildPolicy.h).
    // 0 = off (default), the stock petition path stays. N > 0 (needs randomBotFormGuild): per faction
    // ceil(roster bots / N) bot guilds, at most MaxGuilds (0 = no cap), approved names only, recounted
    // every SnapshotSeconds (default 60, used as 10-3600). Defaults are set in Initialize() only, like
    // the neighbours, so that playerbot_config_key_usage still sees whether the members are read.
    uint32 rosterGuildBotsPerGuild;
    std::string rosterGuildNamesAlliance;
    std::string rosterGuildNamesHorde;
    uint32 rosterGuildSnapshotSeconds;
    // V2 guild model (twow-repo#548): MaxGuilds caps the faction target (0 = no cap, default); MercTrace
    // (0 = off, default) logs [RosterGuild] event=mercs, why roster bots have no guild.
    uint32 rosterGuildMaxGuilds;
    bool rosterGuildMercTrace;
    // twow-repo#485 (owner 04.10.): roster bots in a guild keep "<Class> <Tank|tree> iLvl <n>" in
    // their public guild note. 0 = off (default, notes untouched); checked at most every
    // NoteRefreshSeconds per bot (default 86400 = 24 h, used as 60-604800), written only on a change.
    bool rosterGuildNote;
    uint32 rosterGuildNoteRefreshSeconds;
    // twow-repo#485 / #518: fill roster guilds by role (RosterGuildRolePolicy.h, GuildCreateActions.cpp).
    // Tanks/Healers/Dps per guild; defaults are the owner's 7/10/28 (04.10.), active only with
    // BotsPerGuild > 0; 0/0/0 = no role quota. HealerClassMin (default on), TankClassMix (owner mix)
    // and RarePairs/RarePairMaxShare (owner: about 2.5 %) are the owner rules; TankClassSpread and
    // RareComboSpread (default off) are the generic spread caps.
    uint32 rosterGuildTanks;
    uint32 rosterGuildHealers;
    uint32 rosterGuildDps;
    bool rosterGuildHealerClassMin;
    bool rosterGuildTankClassSpread;
    bool rosterGuildRareComboSpread;
    std::string rosterGuildTankClassMix;
    std::string rosterGuildRarePairs;
    float rosterGuildRarePairMaxShare;
    // OB-40's guilds.tsv (ordinal guid faction guild role class race); "" (default) = no plan. Read
    // only in Initialize() (startup, config reload), never on a tick. The lines are published as a
    // whole (std::atomic_store) and read through RosterGuildPlanLines() (std::atomic_load), so a
    // reload never changes lines a map thread is parsing. nullptr = no PlanFile; empty = set but
    // unreadable (twow-repo#518: rejected, fail-closed).
    std::string rosterGuildPlanFile;
    std::shared_ptr<const std::vector<std::string>> rosterGuildPlanLines;
    std::shared_ptr<const std::vector<std::string>> RosterGuildPlanLines() const { return std::atomic_load(&rosterGuildPlanLines); }
    // twow-repo#485 (owner decision 5, poaching): a roster bot in a bot guild takes a real player's
    // guild invitation or charter and switches (GuildPoachPolicy.h). 0 = off (default: "already in
    // a guild" as today); at most one switch per bot and PoachCooldownSeconds (default 86400, used
    // as 3600-2592000).
    bool rosterGuildAllowPoaching;
    uint32 rosterGuildPoachCooldownSeconds;
    uint32 rosterGuildMinLevel;  // owner 05.10.2026: bot guilds only from this level, 0 = off
    // owner 04.11.2026 (via OB-00): joining a bot guild and signing a bot charter from this level (founding stays on MinLevel);
    // not set = MinLevel, so nothing changes without a profile value. 0 = off.
    uint32 rosterGuildJoinMinLevel = 0;
    bool rosterGuildFoundTravel;  // hotfix 9.1 (#485): founding trip to a guild master + charter offered to online plan members
    // twow-repo#485 (owner decision 9): roster bots on their own use bandages, healing and mana
    // potions from their bags (ConsumablesPolicy.h). UseReal 0 = off (default, legacy: cast
    // without an item under the item cheat, sold). Pct 100 = no gate beyond the trigger;
    // KeepStacks used as at least 2; Buy 0 = no purchase.
    bool rosterConsumablesUseReal;
    uint32 rosterConsumablesHealingPotionPct;
    uint32 rosterConsumablesManaPotionPct;
    uint32 rosterConsumablesKeepStacks;
    bool rosterConsumablesBuy;
    bool rosterConsumablesTrace;
    uint32 rosterConsumablesTraceCooldownSeconds;
    bool randomBotRandomPassword;
    bool inviteChat;
    bool botsSilent;
    // Opt-in diagnostic logging: when true, [BOT] log lines and per-bot action
    // log files (logs/bots/<name>_acc<id>_<timestamp>.log) are emitted. Default
    // off so production servers don't pay disk I/O / branch overhead.
    bool enableActionLog;
    std::vector<uint32> actionLogGuids;  // twow-repo#601 / #614: AiPlayerbot.ActionLog.Guids, sorted; empty = every bot
    uint32 actionLogDamageSampleEvery = 5;  // twow-repo#653: AiPlayerbot.ActionLog.DamageSampleEvery - DMG lines every Nth damage event, dealt and taken counted separately (DamageLogPolicy.h)
    bool grindGreyByLevel = true;  // twow-repo#601 / #614: AiPlayerbot.Grind.GreyByLevel - the grind "not xp" skip (#421 roster rule and the old 50-in-51 skip of all bots) by mob level, not XP::Gain
    uint32 grindLowLevelWindow = 0;  // OB-10 22.11.2026: AiPlayerbot.Grind.LowLevelWindow - L1-10 quest-first bots grind travel in the GrindMode 1 window (LowLevelWindowPolicy.h); 0 off, 1 all, 2 cohort B, 3 cohort A
    uint32 grindQuestFirstOrder = 0;  // twow-repo#601 decision order (owner 20.10.2026): AiPlayerbot.Grind.QuestFirstOrder - "attack anything" of quest-first roster bots only on quest objectives, attackers and mobs in the way; 0 off, 1 all, 2 cohort B (odd low guid)
    uint32 grindNeighbourAware = 0;  // twow-repo#602 #2 (adds analysis 25.10.2026): the stage-2 grind pick prefers a candidate with fewer neighbours that would join the fight (GrindNeighbourPolicy.h); 0 off, 1 all, 2 cohort B (A in shadow), 3 shadow only
    uint32 grindSafePull = 0;  // twow-repo#656 (#653 lever 1, OB-00 31.10.2026): the stage-2 grind pick orders the candidates by the creatures that would join the fight at the target, the fight spot or on the approach (SafePullPolicy.h); 0 off, 1 all, 2 cohort B, 3 cohort A (crossover; the other cohort in shadow), 4 shadow only
    uint32 grindCrowdPenalty = 0;  // bug fix (OB-10 27.11.2026): the grind pick ADDS the 5-yd-per-bot penalty of a crowded candidate to its distance instead of replacing the distance with it (GrindCrowdPolicy.h); 0 off (default until acceptance), 1 all, 2 cohort B, 3 cohort A
    bool threadSafeTeleportAck = true;  // twow-repo#563 X5 (CLI-ROT 02.11.2026, OB-00): a master's holder no longer acks the near teleport of a bot in world on another thread - the bot's own UpdateAI does (TeleportAckThreadPolicy.h); default on since twow-repo#676 crash B (OB-00 06.11.2026), 0 = rollback, anything else on
    uint32 grindSafePullReadyHp = 80;  // twow-repo#656: HP % a bot needs for a pick with risk >= 2 (below: no target, at most 90 s)
    uint32 grindSafePullReadyMana = 50;  // twow-repo#656: the same for mana % (mana users only)
    uint32 grindPullToSelf = 0;  // twow-repo#726 PULL-SELF (owner 27.11.2026 via OB-00): Charge only on an isolated target + step back, dungeon pull pack by pack (PullSelfPolicy.h); 0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow only
    uint32 grindPullToSelfRadius = 8;  // twow-repo#726: the isolation radius around the target, yd (6-10)
    uint32 grindPullToSelfStepBack = 3;  // twow-repo#726: the step back after a Charge, yd (0-5; 0 = no step)
    // Filename (relative to LogsDir) for the bot subsystem log. When set,
    // all sLog calls from bot .cpp files are redirected there instead of
    // writing to the main server log. Default: "bots.log". Empty = disabled.
    std::string botLogFile;
    bool enableOffSpecStrategies;
    bool useWanderAsDefaultFollowStrategy;
    std::string defaultFormation;

    uint32 guildMaxBotLimit;

    bool enableBroadcasts;
    uint32 broadcastChanceMaxValue;

    uint32 broadcastToGuildGlobalChance;
    uint32 broadcastToWorldGlobalChance;
    uint32 broadcastToGeneralGlobalChance;
    uint32 broadcastToTradeGlobalChance;
    uint32 broadcastToLFGGlobalChance;
    uint32 broadcastToLocalDefenseGlobalChance;
    uint32 broadcastToWorldDefenseGlobalChance;
    uint32 broadcastToGuildRecruitmentGlobalChance;
    uint32 broadcastToSayGlobalChance;
    uint32 broadcastToYellGlobalChance;

    uint32 broadcastChanceLootingItemPoor;
    uint32 broadcastChanceLootingItemNormal;
    uint32 broadcastChanceLootingItemUncommon;
    uint32 broadcastChanceLootingItemRare;
    uint32 broadcastChanceLootingItemEpic;
    uint32 broadcastChanceLootingItemLegendary;
    uint32 broadcastChanceLootingItemArtifact;

    uint32 broadcastChanceQuestAccepted;
    uint32 broadcastChanceQuestUpdateObjectiveCompleted;
    uint32 broadcastChanceQuestUpdateObjectiveProgress;
    uint32 broadcastChanceQuestUpdateFailedTimer;
    uint32 broadcastChanceQuestUpdateComplete;
    uint32 broadcastChanceQuestTurnedIn;

    uint32 broadcastChanceKillNormal;
    uint32 broadcastChanceKillElite;
    uint32 broadcastChanceKillRareelite;
    uint32 broadcastChanceKillWorldboss;
    uint32 broadcastChanceKillRare;
    uint32 broadcastChanceKillUnknown;
    uint32 broadcastChanceKillPet;
    uint32 broadcastChanceKillPlayer;

    uint32 broadcastChanceLevelupGeneric;
    uint32 broadcastChanceLevelupTenX;
    uint32 broadcastChanceLevelupMaxLevel;

    uint32 broadcastChanceSuggestInstance;
    uint32 broadcastChanceSuggestQuest;
    uint32 broadcastChanceSuggestGrindMaterials;
    uint32 broadcastChanceSuggestGrindReputation;
    uint32 broadcastChanceSuggestSell;
    uint32 broadcastChanceSuggestSomething;

    uint32 broadcastChanceSuggestSomethingToxic;

    uint32 broadcastChanceSuggestToxicLinks;
    std::string toxicLinksPrefix;
    uint32 toxicLinksRepliesChance;

    uint32 broadcastChanceSuggestThunderfury;
    uint32 thunderfuryRepliesChance;

    uint32 broadcastChanceGuildManagement;

    uint32 guildRepliesRate;

    uint32 botAcceptDuelMinimumLevel;

    bool talentsInPublicNote;
    bool nonGmFreeSummon;
    uint32 rosterControlGmMinSecurity;
    uint32 rosterSummonCooldownSeconds;
    // twow-repo#778: a roster bot answers a stranger's whispered command once per player and window (default off).
    bool strangerReplyEnable = false;
    uint32 strangerReplySeconds = 60;
    bool dungeonRunEnable = false;  // twow-repo#751: run driver for pure bot DUNGEON groups (T34 couples to it)
    // V2 G3 GuildFill (spec V2-G3-SPEC-20261208, owner decision 4 (a); default 0): 1 = the manager's DUNGEON groups fill the healer
    // and dps slots from the leader's guild, then mercenaries, then other bot guilds, and take no player-guild bot
    // (DungeonGroupPolicy.h PickDungeon); the dungeon_form line appends the fill_ fields. 0/1, other = 0 (one error line).
    uint32 dungeonRunGuildFill = 0;
    bool rosterListEnabled;
    uint32 rosterListMinIntervalMs;
    uint32 rosterListPageSize;
    uint32 rosterListCacheMs;

    BotSelfBotLevel selfBotLevel;
    uint32 iterationsPerTick;

    std::string autoPickReward;
    bool autoEquipUpgradeLoot;
    // #308: log one BASIC [ITEM EQUIP] line per bagged green+ weapon/armor decision.
    bool equipDiagnosticsTrace = false;
    // #308: with the auction house off, bots never mark items for it (no AH
    // usage, no AH sell/buy visits); such items go to the vendor instead.
    bool auctionHouseEnabled = true;
    bool syncQuestWithPlayer;
    bool syncQuestForPlayer;
    std::string autoTrainSpells;
    // Disabled by default: only the dedicated persistent-roster profession
    // action reads these values. Generic trainer behaviour is unchanged.
    bool professionTrainingFreeForPersistentRoster = false;
    uint32 professionTrainingStartLevel = 1;
    // twow-repo#333 GrantOnInit (owner 27./28.11.2026; ProfessionGrantPolicy.h): a roster bot learns the missing apprentice ranks of its
    // profession pair at login (no trainer, no money) and gets their starter tools; 1 all (default since the acceptance unit A,
    // 02.12.2026), 0 off = rollback, 2 cohort B, 3 cohort A.
    uint32 professionTrainingGrantOnInit = 1;
    // twow-repo#333 F1 GrantFollowRanks (ProfessionGrantPolicy.h): a roster bot learns the follow ranks (Journeyman .. Artisan) of the
    // planned primaries it has once the core trainer state is GREEN; cost as FreeForPersistentRoster says. 0 off (default), 1 all,
    // 2 cohort B, 3 cohort A; any other value = 0.
    uint32 professionTrainingGrantFollowRanks = 0;
    float professionTrainingLocalTrainerRadius = 120.0f;
    bool professionTrainingTrace = false;
    uint32 professionTrainingTraceCooldownSeconds = 300;
    // twow-repo#333 Berufe P1-a / P1-b (ProfessionTravelPolicy.h): gap-filler trips of a roster bot to the trainer of
    // a phase-one profession and to the vendor of its missing gathering tool; 0 off, 1 all, 2 cohort B (odd guid).
    uint32 professionTrainingTravel = 0;
    uint32 professionTrainingNearRadius = 0;   // P1-n: yards, 0 = off - the near trainer trip of the same mode and cohort
    // twow-repo#601 turn_in hold (CLI-Deep 28.10.2026, OB-00 go): the "an open turn-in waits" rule of the profession trips skips a
    // finished quest whose taker route is stall- or death-suppressed for that quest; 0 off (default), 1 all, 2 cohort B.
    uint32 professionTrainingTurnInGateSkipSuppressed = 0;
    // twow-repo#601 no-route gate (CLI-Deep 29.10.2026, OB-00 go, CLI-Berufe M1r6b): the same rule skips a finished quest whose last
    // turn-in route request found no taker route (every taker judged), until a request finds one; 0 off (default), 1 all, 2 cohort B.
    uint32 professionTrainingTurnInGateSkipNoRoute = 0;
    // twow-repo#333 Berufe P1-aa (OB-00 04.11.2026 after M1r run 8): an open profession trip (trainer or tool) runs without a proactive
    // "attack anything" (self-defence stays), its vendor / trainer becomes the rpg target on arrival, it ends on time, and with
    // ProfessionTraining.Trace a status line; 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid).
    uint32 professionTrainingTripNoGrind = 0;
    // twow-repo#333 Berufe P1-ab (OB-00 05.11.2026 after M1r run 9): a trainer trip is done once its own trainer teaches the bot no
    // phase-one rank any more, not only when no trainer in the world does; 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A
    // (even guid).
    uint32 professionTrainingTripDoneAtTarget = 0;
    // twow-repo#333 Berufe P1-ad (OB-00 06.11.2026 after M1r run 10): the roster guild founding trip (RosterGuild.FoundTravel) does not
    // replace an open profession trip; 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid).
    uint32 professionTrainingTripNoGuildTrip = 0;
    // twow-repo#333 Berufe P1-ae (OB-00 06.11.2026 after M1r run 10): a finished quest does not hold the profession trips while the bot
    // is in the 8.32 grind fallback (no quest request routes it); 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid).
    uint32 professionTrainingTurnInGateSkipGrindFallback = 0;
    // twow-repo#333 M2 Crafting.Consumables (owner list 07.11.2026, item 1; M2-ENTWURF §7): a roster bot on its own gets the
    // "consumables" strategy (elixirs, flasks, scrolls, buff food) and keeps its usable buff consumables and the oil / stone for its
    // main hand instead of selling them; 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid). No effect under the
    // item cheat (use consumable is useless there, nothing is kept).
    uint32 craftingConsumables = 0;
    // twow-repo#333 T24 CLSFIX (OB-00 16.11.2026, bug fix): "use consumable" derives the subclass of a subclass-0 consumable (all of
    // them on vanilla data) from its item spells - flask, elixir, scroll, potion - instead of seeing only buff food; 0 = the old
    // classifier (rollback), 1 all (default since the ABN-CONS acceptance unit 18.11.2026), 2 cohort B (odd guid), 3 cohort A.
    uint32 consumablesKindFromSpell = 1;
    // twow-repo#333 M2 Crafting.Cooking (owner list 07.11.2026, item 2; M2-ENTWURF §7): a roster bot on its own also learns cooking by
    // the profession trips, cooks the fire recipes (spell focus 4) of the craft loop and lights its own campfire (spell 818) for them;
    // 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid). The craft part needs ProfessionUse.RealReagents.
    uint32 craftingCooking = 0;
    // twow-repo#333 M2 Crafting.Survival (owner list 07.11.2026, item 3; M2-ENTWURF §7): a roster bot on its own also learns Turtle
    // Survival (skill 142) by the profession trips, its tool trip buys the Whittle and vendors sell it Whittle and Simple Wood (item
    // usage SKILL); the craft loop crafts its recipes as before. 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid).
    uint32 craftingSurvival = 0;
    // twow-repo#333 M2 Crafting.Fishing (owner list 07.11.2026, item 4; M2-ENTWURF §7): a roster bot on its own also learns fishing by
    // the profession trips and its tool trip buys a Fishing Pole; its fishing purpose starts only in the quest-first gap (and ends
    // with it). 0 off (default), 1 all, 2 cohort B (odd guid), 3 cohort A (even guid).
    uint32 craftingFishing = 0;
    uint32 professionUseToolBuy = 0;
    // twow-repo#333 P1-z (OB-00 31.10.2026, bug fix: code default 1, 0 = rollback, 2 cohort B): BuyAction "vendor" also reads the
    // vendor template items (creature_template.vendor_id), as the player's buy, the by-name buy and the vendor map already do.
    uint32 buyVendorTemplateItems = 1;
    uint32 travelRpgAreaLevelFromSpawn = 1;  // twow-repo#333 P1-v: RpgTravelDestination::IsPossible reads the area level at the spawn nearest to the bot, not at the map origin (RpgAreaLevelPolicy.h); 0 off (rollback), 1 all (default since the RALS-ABN acceptance unit 20.11.2026), 2 cohort B (odd guid)
    bool travelElevatorScanCache = false;  // BOT-12 (twow-repo#677): WorldPosition::getTransports' elevator branch walks a per-map list of the transport-type gameobject spawns, built once, instead of all gameobject spawn data on every call
    uint32 gatherQuestHerbFilter = 1;  // twow-repo#333 P1-f: a quest herb (lock 259) is picked only with its quest active (modes 0/1/2)
    // #333: roster bots use their professions while levelling.
    float professionUseGatherDistance = 0.0f;     // 0 = GatheringDistance
    bool professionUseCraft = false;
    uint32 professionUseCraftIntervalSeconds = 300;
    bool professionUseTrace = false;
    uint32 professionUseTraceCooldownSeconds = 300;
    // twow-repo#333 T28-M (OB-00 09.11.2026): one [Gathering] event=share line per roster bot on its own and online hour (the time
    // share of gathering purposes, profession trips and gathering / craft casts, GatheringTracePolicy.h); log only. 0 off, 1 on.
    uint32 gatheringTrace = 0;
    // twow-repo#333 T28b (OB-00 09.11.2026): a roster bot on its own whose herbalism / mining lags behind min(rank cap, 5 x level)
    // may pick an orange / yellow node up to gatheringPaceReachYards away (GatheringPacePolicy.h). Mode 0 off, 1 all, 2 cohort B,
    // 3 cohort A; reach 30-60 yd, default 45.
    uint32 gatheringPaceReach = 0;
    uint32 gatheringPaceReachYards = 45;
    // twow-repo#485: craft with real reagents from the bags (the item cheat
    // made every recipe look craftable). false = legacy "craft random item".
    bool professionUseRealReagents = false;
    uint32 professionUseCraftFailBackoffSeconds = 1800;
    // twow-repo#485: roster bots keep the materials of their recipes and buy
    // these vendor reagents (item ids). false / empty = legacy.
    bool professionUseKeepCraftMaterials = false;
    uint32 professionUseReagentKeepStacks = 1;
    // Hotfix 8.27: quest log rotation of stuck roster bots (8.17), tunable by reload config.
    bool questRotateEnabled = true;
    uint32 questRotateIdleSeconds = 2400;
    uint32 questRotateGraceSeconds = 1800;
    // twow-repo#524: wool rule - tailoring below WoolTierSkill keeps every linen, then first aid
    // only uses linen above FirstAidClothReserve.
    uint32 professionUseWoolTierSkill = 75;
    uint32 professionUseFirstAidClothReserve = 20;
    // twow-repo#540: start-phase spread of journeys (jitter after login, long-move budget after start).
    uint32 startupTravelJitterSeconds = 300;
    uint32 startupTravelWindowSeconds = 900;
    uint32 startupTravelMaxLongMovesPerSlot = 4;
    std::set<uint32> professionUseVendorReagents;
    std::string autoPickTalents;
    bool autoLearnTrainerSpells;
    bool autoLearnQuestSpells;
    bool autoLearnQuestTeachEffects = false;  // twow-repo#578 (b): a teaching RewSpell teaches its LEARN_SPELL targets
    bool autoLearnDroppedSpells;
    bool autoLearnTimingTrace = false;   // #351: [AutoLearn] timing per level-up/login
    // #356: roster bots get class quest tools the quest path misses + [ClassGrant] log.
    bool classGrantEnabled = false;
    bool autoDoQuests;
    bool syncLevelWithPlayers;
    uint32 syncLevelMaxAbove, syncLevelNoPlayer;
    bool syncAltLevelToMaster;
    uint32 tweakValue; //Debugging config
    float respawnModNeutral, respawnModHostile;
    uint32 respawnModThreshold, respawnModMax;
    bool respawnModForPlayerBots, respawnModForInstances;

    bool randomBotLoginWithPlayer;
    bool asyncBotLogin, preloadHolders;
    // Fail-closed, versioned GUID roster. Default is false so the legacy
    // random-bot behavior remains the complete disabled-feature path.
    bool persistentActiveRosterEnabled = false;
    bool parkHideFromBots = false;  // twow-repo#541/#551: parked bots invisible to other bots (core Player flag)
    bool buffRealPlayerStyle = false;  // twow-repo#588 (owner 14.10): buff group, then guild, strangers only once per cooldown
    uint32 buffStrangerCooldownSeconds = 900;
    bool lootGroupQuestLootBotLeader = false;  // twow-repo#627 GRP2030 (default 0): the #780 rules for a follower of a manager QUEST group (bot leader)
    bool lootGroupQuestLoot = false;  // twow-repo#780 (bug fix; code default 0 until the owner group test on realm C, then 1, 0 = rollback): group bots with a player master loot their own quest items (GroupQuestLootPolicy.h)
    bool lootHoldTravelWhileLootable = false;  // twow-repo#575 H1 (bug fix; code default 0 until its acceptance unit, then the flip pair): move to rpg / travel target and the rpg-target heal stand back while the loot target is open (LootHoldPolicy.h), 0 = as before
    uint32 lootHoldTravelWhileLootableMaxSeconds = 60;  // twow-repo#575 H1 (OB-10 review): seconds a loot target may hold the bot at most (10..600); then that loot target holds no more ([LootHold] result=expired)
    uint32 lootMoveGiveUp = 1;  // twow-repo#703 item 3 (default 1 since 703H u3 ADOPT 19.11.2026): cohort mode (0 off, 1 all, 2 cohort B, 3 cohort A; other -> 0): a roster bot on its own gives up a loot target it comes no nearer to for 30 s of trying (LootGiveUpPolicy.h)
    uint32 lootRoleWeights = 0;       // twow-repo#308 LOOT-ROLE-01: 1 = weight scale from the premade path from L1, quest reward by gain; 2 = and the owner stat table v2
    bool lootFeralFixedSpec = true;   // twow-repo#308 (owner 26.09.): bear/cat scale by the premade path, not a coin per check
    // OB-00 08.11.2026 (bug fix: code default 1, 0 = rollback): "loot chance" of a game object reads its loot template; the old
    // guid of a negative entry overflowed into the high guid, so every game object had chance 0 (LootChancePolicy.h).
    uint32 lootChanceGameObjectEntryFix = 1;
    // OB-00 08.11.2026 (lever, default 0): 1 = a game object whose drop of a quest objective item is above 5 percent becomes
    // an objective of that quest as a creature does; 0 = only through a quest item, as before the fix (QuestValues.cpp).
    uint32 questRelationGameObjectChanceDrops = 0;
    bool equipKeepWeaponsUnlessUpgrade = false;   // twow-repo#308 EQUIP-FLIP-01: hands come off only for a hand-item candidate in the bags
    bool equipAfterRollWon = false;   // twow-repo#341 (owner repro 25.10.): a won Need/Greed roll on a weapon, armour piece or bag runs "equip upgrades" (the core stores it without SMSG_ITEM_PUSH_RESULT)
    bool parkCellSourceStats = false;  // twow-repo#541 P2 D0: [CellSource] minute line - continent cells by source (real players / bots / active non-players)
    bool parkCellSourceKinds = false;  // twow-repo#541 P2 D5: [CellSourceKinds] minute line + [CellSourceTop] every 10 min - active non-players by kind (needs CellSourceStats)
    uint32 parkMaxPerInn = 0;   // twow-repo#551 (owner 10.10): parked bots per inn, 0 = ai::park::SpotCapacity (25) as before
    uint32 parkMaxPerCity = 0;  // twow-repo#551 (owner 10.10): parked bots per capital zone (inns + city spots), 0 = no limit
    bool parkQuiet = false;  // twow-repo#551 (owner 11.10): parked bots drop greet/emote/say/ai chat, answer whispers only
    uint32 parkQuietIdleEmoteSeconds = 600;  // twow-repo#551: one idle emote per this many seconds while quiet (0 = none)
    bool parkPersist = false;  // twow-repo#551 (owner 11.10): park state in the bot event store, restored after a restart
    bool parkSeats = true;  // twow-repo#551 (owner 11.10): parked bots sit on inn chairs, dismount, keep 3 yd around the innkeeper
    bool parkPlayerCommand = false;  // twow-repo#561: friend-list owner parks/wakes a roster bot by whisper (park, park here, unpark)
    bool worldBotsTrace = false;  // twow-repo#541: [WorldBots] per-minute world-thread cost line
    bool activityTrace = false;  // twow-repo#601 R01 L1: AiPlayerbot.ActivityTrace - [BotActivity] per roster bot and hour, [BotActivityMin]
    bool activityTraceDeathContext = false;  // P2 review 282711fa section 3 (OB-10 e8ed76b9): AiPlayerbot.ActivityTrace.DeathContext - one [DeathContext] line per bot death (log only, default 0)
    bool activityTraceStuckDetail = false;  // twow-repo#601: AiPlayerbot.ActivityTrace.StuckDetail - [StuckDetail] per stuck episode
    bool activityTraceStuckReason = false;  // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.): AiPlayerbot.ActivityTrace.StuckReason - [StuckReason] after each [StuckDetail] (log only, default 0)
    bool activityTraceIdleDetail = false;  // twow-repo#601: AiPlayerbot.ActivityTrace.IdleDetail - [IdleDetail] per idle episode (start, end)
    bool activityTraceGrindIdleDetail = false;  // twow-repo#601: AiPlayerbot.ActivityTrace.GrindIdleDetail - [GrindIdleDetail] per grind_idle episode (start with cause, end)
    bool activityTraceTurnIn = false;  // twow-repo#601 (OB-00 04.12.2026): AiPlayerbot.ActivityTrace.TurnIn - [QuestTurnIn] per turn-in (TurnInTracePolicy.h; log only, default 0)
    bool telemetryEnable = false;  // twow-repo#640 TELE-01 Stage B: AiPlayerbot.Telemetry.Enable - [BotHour] per roster bot and hour (TeleHourPolicy.h; log only, default 0)
    bool botUpdateTrace = false;  // twow-repo#541: [BotUpdate] per-minute distribution of PlayerbotAI::UpdateAI wall time
    bool botUpdateTraceTick = false;  // twow-repo#597 (TICK-01): [BotUpdateSlow] ends with " tick=<world loop> region=<map>.<inst>"
    bool botUpdateTraceCohort = false;  // A3 step 0 (e), twow-repo#601: with BotUpdateTrace, two [BotUpdateCohort] lines (A, B) per minute
    bool botCostTrace = false;  // BOT-COST-01 (twow-repo#808): AiPlayerbot.BotCostTrace - [BotCostTop]/[BotCostSplit]/[BotCostLoop] per minute (needs BotUpdateTrace; log only, default 0)
    uint32 botCostTraceSampleMod = 8;  // BOT-COST-01: AiPlayerbot.BotCostTrace.SampleMod - the per-action name work for 1 in N bots per minute (0/1 = all)
    uint32 botCostTraceLoopPerMinute = 30;  // BOT-COST-01: AiPlayerbot.BotCostTrace.LoopPerMinute - K, the loop flag at >= K executions of one action a minute
    bool worldBotsHookTrace = false;  // twow-repo#597 (TICK-01): [WorldBots] ends with hook_ms= remote_ms= ahbot_ms= dungeonclear_ms=
    bool botUpdateTraceTriggers = false;  // twow-repo#596 D: with BotUpdateTrace, the TIME entry names the 3 slowest trigger checks of a pass >= 20 ms
    bool perfBindAreaFromHomebind = false;  // twow-repo#596 D: home-bind area from the core stored bind area, no terrain lookup at a far position
    bool gatherFishingSkillCheck = false;  // twow-repo#596 / P3-b review: fishing destinations need the zone's fishing skill (shadowed variable fixed)
    uint32 aiDelayJitterPct = 0;  // twow-repo#541: +-pct spread of the AI delays out of combat, start offset, parked spread (0 = off)
    bool checkValuesSkipSearches = false;  // twow-repo#541: "check values" without its six forced value searches
    bool initPetCache = false;  // twow-repo#541: "initialize pet" with a static tameable list, cached pet DB answer, cooldown
    bool shimIdSets = false;  // twow-repo#510: creature/GO scans walk the template id sets instead of the fixed caps (boot-time mode)
    bool shimFactionIdSet = false;  // twow-repo#510 A2: the two faction loops walk the reputation list instead of ids below 100
    bool x3cInboxWrites = false;  // twow-repo#563 (X3c): value writes into other bots go through their inbox
    bool perfSkipBotUpdatePackets = false;  // twow-repo#541 (owner 11.10.): core builds no SMSG_UPDATE_OBJECT/DESTROY for bot sessions
    bool warnUnknownNames = false;  // twow-repo#568 (c): once-per-name [UnknownName] line for trigger/action/strategy names without a creator
    bool packetTrace = false;  // twow-repo#541 (owner 11.10.): [BotPackets] packets per receiver / map / class, measurement only
    bool nearestSkipHiddenBots = false;  // twow-repo#541 (owner 11.10. "1b"): nearest*/possible-targets values skip parked bots hidden from bots
    uint32 botSaveIntervalSeconds = 0;  // twow-repo#541 A47: bots save themselves every N s (0 = core autosave as before)
    uint32 botSaveMaxPerTick = 1;       // A47: own bot saves per map thread and world tick (0 = no limit)
    bool perfFleeMemo = false;  // twow-repo#541 (audit A01): FleeManager reuses a candidate angle's result within one search (0 = off)
    bool findCorpseLazySpot = false;  // twow-repo#541 (audit A02): find corpse skips the safe revive spot in the two branches that never use it (0 = off)
    bool nearestUnitsAcceptFirst = false;  // twow-repo#541 (audit A03): nearest npcs / friendly players / stealthed units run their pure filter before the LOS raycast; friendly players visit the world container only (0 = off)
    bool perfGatherLootFastPath = false;  // twow-repo#541 (audit A04+A05): "add gathering loot" skill reject before the LOS raycast, corpse list only with skinning (0 = off)
    uint32 perfAttackersLazyChecks = 0;  // twow-repo#541 (audit A06): AttackersValue::IsValid level 1 = area lookup only where read (enemy players, pets), 2 = plus the bot's own not-fighting candidates rejected first (0 = off)
    bool perfActionNodeOwnerCache = false;  // twow-repo#541 (audit A08): Engine::CreateActionNode on the bot's own AI tick asks only the strategy that answered a base action name first (0 = off)
    bool perfBgMasterCacheRef = false;  // twow-repo#541 (audit A09): "rpg bg type" / "bg masters" read the battlemaster cache by const reference with find(), no deep copy (0 = off)
    bool perfTravelInfoReuse = false;  // twow-repo#541 (audit A10): a travel choice builds one PlayerTravelInfo, reuses a known IsActive answer and checks the cheap hub conditions first; GetDestinations looks one asked entry up by key (0 = off)
    bool perfLogActionFastPath = false;  // twow-repo#541 (audit A11): no action-log lookup while no file can be written, PerfMon action/trigger keys only with PerfMon on (0 = off)
    uint32 perfActionBudget = 0;  // twow-repo#541 (owner 11.10.): expensive actions per map thread and tick, 0 off / 1 max 3 / 2 max 1 / 3 spread (ActionBudgetPolicy.h)
    std::vector<std::string> perfActionBudgetActions;  // the expensive actions (empty config = ai::action_budget::DefaultExpensiveActions)
    bool perfActionBudgetStartExempt = false;  // twow-repo#591: bots without a travel target choose one without budget
    uint32 perfActionBudgetLimit = 0;          // twow-repo#591: per-window limit, 0 = the mode's (3 / 1)
    bool botUpdateTraceTailFix = false;  // twow-repo#541 (audit A11): engine last-action trail keeps the newest 512 characters, cut at an entry (0 = off)
    bool perfTrainableSpellsPrecheck = false;  // twow-repo#541 (audit A12): "trainable spells" skips a spell that fails the core's own skill RED check before the trainer state walk, roster state read once per call (0 = off)
    bool perfRacialsSkipUnbuildable = false;  // twow-repo#541 (audit A13): racials strategy does not register gift of the naaru / mana tap / arcane torrent (no action in this vanilla build); NOT strictly neutral, engine queue path in rare ticks (0 = off)
    bool chaseSkipHazardPathWhenNoHazards = false;  // twow-repo#541 (audit A14): ChaseTo skips the hazard path / LOS checks while the bot's hazards list is empty; same chase decisions, only the detail log line differs (0 = off)
    bool perfGiveItemGroupOnlyScan = false;  // twow-repo#541 (audit A15): give water / food / item value of a bot without group skips the out-of-group classification and list scan; same result, disclosed: no GetPet()/eventCache side effects on foreign players (0 = off)
    bool perfStaticSpellLists = false;  // twow-repo#541 (audit A16): CanCastSpell / CheckSpellTargetAlignment take the neutral and out-of-control spell ids from constant arrays instead of a per-call std::list; same ids, same answers (0 = off)
    bool petDeadNoWorldPetFalse = false;  // twow-repo#541 (audit A07): hunter without a world pet never counts as having a dead pet (no character_pet SELECT, no doomed Revive Pet)
    bool canCastSpellChecksPower = false;  // twow-repo#541 (audit A33): CanCastSpell (unit target, spellbook) also checks the mana/rage/energy/health cost (0 = off)
    bool castSpellRefreshOnLearn = false;  // twow-repo#541 (audit A27): spell actions re-read spell id/range when the bot learned spells, levelled, spent talent points or (pet spell actions) got another pet (0 = off)
    bool rotationCastTrace = false;  // twow-repo#602 ROT-01 D0: [RotCast]/[RotCastTotal]/[RotCastUnknown]/[RotRole]/[RotPull] cast diagnostics, measurement only (0 = off)
    uint32 rotationSpecFromPath = 0;  // twow-repo#602 ROT-01 R06a: spec tab from the premade path from level 10, cohort mode 0 off / 1 all / 2 cohort B
    uint32 rotationSpecMage = 0;      // twow-repo#602 ROT-01 P1: mage spec rotations M1 (G7) / M2 / M4, 0 off / 1 on (SpecRotationPolicy.h)
    uint32 rotationSpecWarlock = 0;   // twow-repo#602 ROT-01 P1: warlock spec rotations W2 / W3, 0 off / 1 on (SpecRotationPolicy.h)
    uint32 rotationTankKitFromLevel = 0;  // twow-repo#602 (tank count 28.10., OB-00, BEHAVIOUR CHANGE, A/B with 2): the tank kit only from the level of the tank spells - warrior below L10 arms kit, protection paladin below L16 retribution kit (TankKitPolicy.h); 0 off, 1 all, 2 cohort B, 3 cohort A (crossover)
    uint32 rotationTankRoguePoison = 1;  // twow-repo#654 (poison ping-pong 29.10., OB-00 / owner: code default 1, 0 = rollback): the rogue tank keeps every main-hand poison but its threat poison off, told by the action (hand + threat poison), in and out of combat (TankRoguePoisonPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationEmergencyLadder = 0;  // twow-repo#602 ROT-01 X3: emergency ladder for solo free bots below critical health, cohort mode 0 off / 1 all / 2 cohort B
    uint32 rotationEmergencyLadderFightTargetHp = 20;  // twow-repo#602 X3 (F2): fight on instead of fleeing when the single target is at or below this HP %
    std::vector<std::string> rotationEmergencyLadderSoloCcSpells;  // twow-repo#602 X3 (F3): spells allowed for solo CC on an add (lower case)
    uint32 rotationRestGate = 0;  // twow-repo#602 ROT-01 X1: rest before the next pull for solo free bots, cohort mode 0 off / 1 all / 2 cohort B
    uint32 rotationRestGateStartHp = 70;  // twow-repo#602 X1 (E2/E4): a rest episode starts below this HP % ...
    uint32 rotationRestGateStartMana = 40;  // ... or below this mana % (mana pool only)
    uint32 rotationRestGateTargetHp = 90;  // ... and ends at or above this HP %
    uint32 rotationRestGateTargetMana = 85;  // ... and this mana %
    uint32 rotationRestGateMaxRestSeconds = 120;  // ... or after this many seconds (then no new episode for a minute)
    uint32 rotationRestGateStaleGiveBack = 1;  // RG-B1 (bug fix, OB-10 e20a5abf / OB-00 Q5 (a) 23.11.2026; default 1 since the RGA-L1 PASS 88cc96f4, OB-10 f3f03e8f + owner 24.11.2026): a stale rested / low rest episode gives the travel target the time to the late read back (ai::rest_gate::GiveBackMs), not about 0; 0 off (old give-back, rollback), 1 on
    uint32 rotationCastStopFirst = 1;  // twow-repo#602 (cast-abort loop 27.10., OB-00: code default 1, 0 = rollback): a moving bot without a real player master casts a cast-time or channelled spell after StopMoving instead of cancelling it (CastWhileMovingPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationDuelRule = 1;  // twow-repo#602 (W24 duel hang 06.11., OB-00: HARM per R4, code default 1, 0 = rollback): no rpg duel against a group member, accept only as the challenged player, a running duel picks the opponent, a bot-vs-bot duel without a fight is cancelled (DuelRulePolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationDuelRuleCancelSeconds = 60;  // ... a bot-vs-bot duel (requested or running) without a fight is cancelled after this many seconds; 0 = never
    uint32 rotationInvalidTargetQuiet = 1;  // twow-repo#602 (failure census 28.10., OB-00: code default 1, 0 = rollback): "invalid target" stays quiet for an empty current target while nothing attacks the bot (InvalidTargetPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationReleaseStaleTarget = 0;  // A3-HARM-UPSTREAM H6 (T40) (BEHAVIOUR CHANGE, default 0 = the old rule): a bot out of combat that keeps a valid current target and stands still drops only that current target, so "no target" -> "attack anything" re-picks (StaleTargetPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationReleaseStaleTargetShadow = 0;  // ... 1 = the control cohort (mode on, the bot not in it) counts "would release" episodes, never acts; 0 off
    uint32 rotationReleaseStaleTargetStillSeconds = 60;  // ... seconds without a move of MoveYards (5 yd) before the release; 0 = this clause off
    uint32 rotationReleaseStaleTargetStoppedSeconds = 5;  // ... seconds standing (not moving) before the release; 0 = this clause off
    uint32 rotationLosCacheMs = 500;  // twow-repo#602 (REF-next v2 tick 29.10., OB-00: code default 500, 0 = rollback): a bot keeps one line-of-sight verdict per target for this many ms (LosCachePolicy.h): the CastLosGate cast checks and the reach prerequisite reuse it
    uint32 rotationRetargetEmptyTrace = 0;  // twow-repo#602 (W24 pattern B, OB-00 06.11.2026 decision (A), log only): one [RetargetEmpty] line per bot at most every 10 s when the dps/tank assist picks nothing while "has attackers" is true - the first attacker that is not a possible attack target and the first filter it fails (RetargetEmptyPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationRogueTankStance = 0;  // twow-repo#654 (owner 29.10., BEHAVIOUR CHANGE, A/B with 2): a rogue on the tank path learns the Shadow Dance stance from 20 when the core switch covers bots, keeps it up while it tanks and drops it otherwise, no Stealth / Vanish in it (RogueTankStancePolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationRestoShamanOffdps = 0;  // twow-repo#653 side finding (OB-00 31.10.2026, BEHAVIOUR CHANGE, crossover A/B): a restoration shaman gets the offdps placeholder (it had none - the engine dropped it), so with attackers it may fight back; it lifts only the attack gate of a healer, no heal priority changes; 0 off, 1 all, 2 cohort B, 3 cohort A
    uint32 rotationCastLosGate = 0;  // twow-repo#602 (hunter LoS 25.10.): a LINE_OF_SIGHT verdict of CheckCast makes the cast IMPOSSIBLE, 8.2-unreachable targets are dropped and skipped (CastLosGatePolicy.h); with Rotation.ReachLosClose; 0 off, 1 all, 2 cohort B
    bool perfCombatIdleYield = false;  // twow-repo#541 (audit A17): a combat AI pass without an action while the bot auto-attacks its current target waits 3x ReactDelay (0 = off)
    uint32 castWaitPreparing = 1;  // twow-repo#602 (L1-b): hold the internal AI until the real end of the bot's own PREPARING cast; 0 off, 1 all, 2 cohort B
    uint32 rotationHunterMeleeStart = 0;  // twow-repo#602 (hunter deaths 25.10.): the hunter's switch to melee/ranged really starts/stops the swing (Player::MeleeAttackStart is a stub), close mode attacks in melee (HunterMeleeStartPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationMeleeFleeBreak = 0;  // twow-repo#602 (death analysis 21.10.): "outnumbered" stays quiet for a melee bot while its flee loop holds; 0 off, 1 all, 2 cohort B
    uint32 rotationOomBackoff = 0;  // twow-repo#602 ROT-01 3c-B (priest Farathil loop, 24.10.): an out-of-mana priest/mage/warlock without a wand fights in melee, an idle out-of-mana combat pass waits DelayMs (OomBackoffPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationOomBackoffDelayMs = 1000;  // ... the wait after such a pass (ends early when the mana is back or the health low)
    uint32 rotationPriestOomMelee = 0;  // twow-repo#602 ROT-01 I-1 (owner via OB-00 25.11.): an out-of-mana priest without a wand fights in melee (OomBackoff's fallback alone, no backoff wait, priests only; OomBackoffPolicy.h); 0 off, 1 all, 2 cohort B, 3 cohort A (crossover)
    uint32 rotationMeleeSkipAttacking = 1;  // twow-repo#602 (failure census 27.10., OB-00: code default 1, 0 = rollback): the default "melee" action is USELESS while the bot already attacks its current target, faces it and its pet is on it (MeleeSkipPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationNeverPossibleSkip = 1;  // twow-repo#602 (failure census v3 28.10., OB-00: code default 1, 0 = rollback): a spell action whose spell the bot does not know is IMPOSSIBLE at once and pushes no reach prerequisite (NeverPossiblePolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationKnownSpellNodes = 1;  // twow-repo#602 (owner 04.11.2026, OB-00 plan OK; default 1 since owner 08.11.2026 after the A/B): the engine does not check a trigger node whose every handler is a spell the bot does not know, without alternatives (KnownSpellNodesPolicy.h); 0 off (rollback), 1 all (default), 2 cohort B, 3 cohort A
    bool rotationMeleeFleeBreakRanged = false;  // twow-repo#602 (step 2, 21.10.): the same hold for ranged bots (cohort from Rotation.MeleeFleeBreak); kite triggers untouched
    uint32 rotationFleeAway = 0;  // twow-repo#602 (c) (hunter + adds analysis 25.10.): flee chase angle relative to the enemy's facing, a kept chase (1 s), hunter flee only in the dead zone while the pet holds the enemy (FleeAwayPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationFleeAwayScope = 0;  // twow-repo#602 (c) scope (hunter restart 26.10.): which bots of Rotation.FleeAway's cohort get it; 0 every bot (as before), 1 hunters, 2 hunters + bots with a living pet out
    uint32 fleeRingDistance = 0;  // twow-repo#784 (bug fix, OB-10 27.11.2026): the flee search places each candidate on its distance ring instead of always at the maximum (FleeRingPolicy.h); 0 off (default until acceptance), 1 all, 2 cohort B, 3 cohort A
    uint32 rotationDarkRuneGate = 0;  // twow-repo#602 ROT-01 3c (priest Farathil loop, 24.10.): "dark rune" is pushed only while it or "mana potion" is usable, a failed check waits (DarkRuneGatePolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationDarkRuneGateRecheckSeconds = 10;  // ... the wait after a failed check
    uint32 rotationReachLosClose = 0;  // twow-repo#594 (Linalella, 23.10.): a hostile reach target out of sight is chased to half the distance until in sight, never inside the floor (ReachLosPolicy.h); 0 off, 1 all, 2 cohort B (odd guid)
    uint32 rotationReachPlayerMaster = 1;  // twow-repo#630 GRP-REACH-01: the reach progress check (hotfix 8.2) also for a bot with a real player as master, own target only, 30 s ignore; 0 off, 1 all, 2 cohort B (odd guid)
    uint32 rotationReachDropEngagement = 0;  // twow-repo#630 follow-up (owner repro 25.10.): that drop also clears attack/pull/old target, selection and swing (combat ends, follow resumes; ReachDropPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationFeralStealthIdleDrop = 0;  // CLI-Deep 05911ee7 (OB-10 go 05.12.2026): a stealthed feral out of combat drops Prowl unless attacked, near enemy players, in a BG/dungeon or with a stealthed master (its non-combat engine had no unstealth trigger and "stealthed" blocks every move); 0 off, 1 all, 2 cohort B, 3 cohort A, > 3 = 1, < 0 = 0
    uint32 rotationArcanePowerManaGuard = 0;  // twow-repo#602 ROT-01 (HARM-UPSTREAM bug fix, design v0.4 after the OB-10 review 05.12.2026): the Turtle Arcane Power kills its caster below 10 % mana; a mage bot starts it only with mana for floor + all ticks + margin + reserve + what its mana shields can still drain and casts nothing during it that would go below the floor + remaining ticks, no new mana shield during it (ArcanePowerGuardPolicy.h); 0 off (default until the acceptance unit), 1 on, other values 0 + error line
    uint32 rotationArcanePowerReservePct = 20;  // ... the reserve at the start in % of max mana (a value choice; gate 2 is the safety), clamped 0..60
    uint32 rotationMageWarlockTriggerFix = 0;  // twow-repo#602 ROT-01 (HARM-UPSTREAM bug fix, design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 §4): B1 the frost Cold Snap trigger used TBC ids (tried Cold Snap only while it was on cooldown), B2 the demonology "soul link" trigger was never registered; 0 off (default until the acceptance unit), 1 on, other values 0 + error line (MageWarlockTriggerFixPolicy.h)
    uint32 rotationArcanePowerTrace = 0;  // twow-repo#602 ROT-01 f1 (OB-10 07.12.2026, log only): "[APTrace]" check / cast / tick / death lines of a mage with Arcane Power up and a minute summary; 0 off (default), 1 on, other values 0 + error line
    uint32 rotationCastFunnel = 0;  // twow-repo#602 ROT-01 U2 retest (OB-10 07.12.2026, log only): "[CastFunnel]" per-spell funnel of Cold Snap and Soul Link and the Soul Link condition counts; needs Rotation.CastTrace = 1; 0 off (default), 1 on, other values or 1 without the trace 0 + error line (CastFunnelPolicy.h)
    uint32 rotationFollowUnstealth = 0;  // twow-repo#630 follow-up: a rogue following a real player out of combat, dungeons and BGs drops stealth while the master moves or it catches up, above follow (ReachDropPolicy.h); 0 off, 1 all, 2 cohort B
    uint32 rotationUnreachableGiveUp = 1;  // twow-repo#703 item 4: cohort mode (0 off = rollback, 1 all = default since the UGL-C ADOPT 06.12.2026, 2 cohort B, 3 cohort A; other -> 1): a roster bot on its own (no group or not its leader) gives up a target after 3 [Unreachable] on its guid within 30 min - engagement dropped, 1800 s ignore, quest camp marked 1800 s (UnreachableGiveUpPolicy.h)
    uint32 rotationUnreachableLock = 1;  // twow-repo#703 item 4b: cohort mode (0 off = rollback, 1 all = default since the UGL-C ADOPT 06.12.2026, 2 cohort B, 3 cohort A; other -> 1): after that give-up a bot on its own (no group) does not pick the guid, nor its entry within 100 yd of the spot, for 1800 s, self-defence excepted; needs Rotation.UnreachableGiveUp (UnreachableGiveUpPolicy.h)
    bool perfTravelRequestGate = false;  // twow-repo#541 (audit A18): travel request triggers skip their condition while the travel target is prepared or active (0 = off)
    bool perfPartyBuffKnownSpellGate = false;  // twow-repo#541 (audit A22): five party buff/cure triggers skip their party scan while the bot knows no rank of the action's spell (0 = off)
    bool perfLazyEngineInit = false;  // twow-repo#541 (audit A21): a strategy change rebuilds an engine that is not running (idle combat/non-combat, dead) only when it is activated (0 = off)
    bool perfAttackersSingleList = false;  // twow-repo#541 (audit A23): "has attackers" and "possible attack targets::1" use the full "attackers" list, no second attackers::1 pass (0 = off)
    bool perfPartyTargetMemo = false;  // twow-repo#541 (audit A25): party-target values reuse their result inside one DoNextAction pass until the next Execute (0 = off)
    bool possibleTargetsSharedSearch = false;  // twow-repo#541 (audit A32): unqualified "possible targets" variants of a bot without a group filter its own sight-range snapshot again instead of a second grid search (0 = off)
    bool x3bPublishedTargets = false;  // twow-repo#563 (X3b): other bots read published targets, not our values
    bool x3bPublishedConditions = false;  // twow-repo#563 (X3b site 2): group conditions answered by each member itself
    bool perfEventTriggerSkip = false;  // twow-repo#568 (D63): ProcessTriggers skips the Check() of chat-command / world-packet triggers whose event flag is unset; a set flag is handled on the same pass as before (0 = off)
    bool perfPartialPathReuse = false;  // twow-repo#541 (L1): MoveTo uses the path last built for an unchanged destination again, without a rebuild, for up to perfPartialPathReuseMs while its end is not reached (0 = off)
    uint32 perfPartialPathReuseMs = 10000;  // twow-repo#541 (L1): age limit of such a path in ms, clamped to 1000..60000
    uint32 perfRouteFailCooldownSeconds = 0;  // twow-repo#541 (L1b): a node route search without a route blocks the same bot and target cell for that many seconds, clamped to 0..300 (0 = off)
    bool perfRouteTimeTrace = false;  // twow-repo#592 (PATH-02): phase times of every node route build, [RouteTime] once a minute, appended to M:route / [RouteFailDetail]; dispatch_* times the MovePoint path search in DispatchMovement (0 = off, no clock read)
    bool perfDispatchPrecomputedPath = false;  // twow-repo#592 (PATH-02 A20): DispatchMovement hands the built path to MovePoint instead of MovePoint(MOVE_PATHFINDING) + MovePath (0 = as before)
    uint32 perfRoutePrecheck = 0;  // twow-repo#592 (PATH-02): end point pre-check of node route searches, 0 off, 1 shadow (count only), 2 skip the pair loop when no polygon lies within reach of the target, 3 + start check, 4 + direct attempt; clamped 0..4
    uint32 perfRouteFailEarlySkip = 0;  // twow-repo#592 (PATH-02): with perfRouteFailCooldownSeconds, a search that repeats a stored route failure (start and exact target within 1 yd, direct attempt far from its goal) is left out before the direct attempt; 0 off, 1 shadow (count, early_wrong), 2 active; clamped 0..2
    bool perfPathGenUnitless = false;  // twow-repo#592 (PATH-02): in-server node generator and the GetFishLocations route part with unitless pathfinding, only with PathFinder.Unitless = 1, Terrain.Preload.Continents = 1 and complete tiles (0 = a generation that builds node paths is skipped, [PathGen] skipped; one without runs as before)
    bool ahBotRequireConfig = false;  // twow-repo#597 (TICK-01): AhBot::Update returns at once (no thread, no mail query, no line) unless ahbot.conf was loaded and AhBot.Enabled is on (0 = as before: schedules on every tick without a config)
    bool shamanImbueBySpec = false;  // twow-repo#541: shaman weapon imbue per spec/level (ShamanImbuePolicy.h)
    // V1 administrative Apply is accepted only during this explicit
    // no-admission maintenance state and always returns RESTART_REQUIRED.
    bool persistentActiveRosterMaintenanceMode = false;
    // #391: roster login waves after an L1 reset (0 = everyone at once).
    uint32 persistentActiveRosterLoginWaveSize = 0;
    uint32 persistentActiveRosterLoginWaveIntervalSeconds = 300;
    // Disabled by default. When enabled, only the GUIDs admitted by the
    // persistent roster use the quest-first progression policy.
    bool questFirstProgressionEnabled = false;
    // Hotfix 8.9 (twow-repo#474): bot Say/Yell/Party/Guild chat. A queued chat packet was never
    // processed, so bots were silent; on, they speak through the player's chat handler.
    // Off by default - whether bots chat is the owner's decision.
    bool botChatDirect = false;
    bool botLogoutNonInstantFix = false;  // twow-repo#477
    uint32 questFirstProgressionAutonomousLogSoftLimit = 16;
    uint32 questFirstProgressionRejectBelowLevelDelta = 4;
    uint32 questFirstProgressionRetireBelowLevelDelta = 6;
    // Autonomous roster offers stay close to the character's actual level.
    // This deliberately does not apply to an explicit player catch-up quest.
    uint32 questFirstProgressionMaxAboveLevelDelta = 1;
    // #335: quest giver/objective locations may lie up to this many levels
    // above the bot (negative = old grind gate).
    int32 questFirstProgressionQuestAreaLevelMargin = 5;
    // #307: any travel destination a roster bot died at this often is skipped
    // for this bot for the cooldown (0 = off).
    uint32 destinationDeathsMax = 2;
    uint32 destinationDeathsCooldownSeconds = 3600;
    // Re-deaths at camps (CLI-ROT adds analysis 25.10.2026, CampBlockPolicy.h): a roster bot remembers its last deaths with at least
    // MinAttackers living attackers (adds + target) and skips destinations within Radius of one for Seconds; quest destinations only
    // rank lower (taken when nothing else is chosen). Mode 0 off (default), 1 all, 2 cohort B.
    uint32 destinationDeathsCampBlock = 0;
    uint32 destinationDeathsCampBlockSeconds = 1800;
    float destinationDeathsCampBlockRadius = 60.0f;
    uint32 destinationDeathsCampBlockMinAttackers = 2;
    uint32 questTurnInDeferCount = 0;   // twow-repo#726 W4: counting only
    // #405: quest objectives whose work phase ran out Max times are skipped.
    uint32 questWorkTimeoutsMax = 0;
    uint32 questWorkTimeoutsCooldownSeconds = 3600;
    // twow-repo#601 (CLI-Deep 26.10.2026, cr2-C GO diagnosis): a game object objective the bot works at counts only while a spawned,
    // lootable object of its entry is in sight - else destination_inactive. Mode 0 off (default), 1 all, 2 cohort B.
    uint32 questLoopGameObjectPresence = 0;
    uint32 questLoopMaxFailures = 0;             // twow-repo#581 QL-1: failures per bot x quest that skip its objectives (0 = off)
    uint32 questLoopWindowSeconds = 1800;
    uint32 questLoopCooldownSeconds = 1800;
    uint32 questLoopInactiveCooldownSeconds = 0; // twow-repo#581 QL-2: minimum cooldown after an inactive objective (0 = off)
    // twow-repo#601 (CLI-Deep 26.10.2026, cr2-C gap analysis): a quest giver / taker trip that went inactive because its quest was
    // taken / turned in ends at once instead of a 60 s COOLDOWN at the NPC. Mode 0 off (default), 1 all, 2 cohort B.
    uint32 questLoopGiverTakerDone = 0;
    // twow-repo#601 turn_in hold (CLI-Deep 28.10.2026, OB-00 go): at a quest giver / taker whose turn-in / accept is still open,
    // RelationWorkNoGrind skips grind targets without quest need in WORK, RelationArriveRpgTarget sets the NPC as rpg target on
    // arrival, TurnInWorkDeathNotRoute books a death in WORK at the taker as a turn-in failure instead of a route death.
    // Mode 0 off (default), 1 all, 2 cohort B; RelationWorkNoGrind also 3 = cohort A (crossover arm, OB-00 31.10.2026).
    uint32 questLoopRelationWorkNoGrind = 0;
    uint32 questLoopRelationArriveRpgTarget = 0;
    uint32 questLoopTurnInWorkDeathNotRoute = 0;
    // AiPlayerbot.QuestScriptCredit (bug fix, default 0; 1 only after the acceptance unit and OB-10; restart-only): script-credit quests
    // (QuestScriptCreditPolicy.h, 40003) get their GO as travel objective, "rpg use" on arrival and the use of a GO_STATE_ACTIVE
    // spawn. 1 = on; any other value is off and logged at load (fail closed).
    uint32 questScriptCredit = 0;
    uint32 travelTargetLeaderWaitClockFix = 0;   // twow-repo#726 W10: the leader wait gives a clock-less quest trip no expiry (cohort mode)
    // twow-repo#716 BOT-16 (bug fix; 1 after the acceptance unit, 0 = rollback): "can turn in quest npc" also while the bot holds a
    // complete repeatable auto-complete quest of that taker (RepeatableTurnInPolicy.h). Cohort mode 0 off (default), 1 all,
    // 2 cohort B, 3 cohort A; other values act like 0.
    uint32 questTurnInRepeatableAutoComplete = 0;
    uint32 questTurnInBagSpaceGuard = 0;   // twow-repo#786: no reward without bag space; the turn-in waits (cohort mode)
    // twow-repo#601 (CLI-Deep 25.10.2026): an inactive objective whose count grew since the target was set is progress, not an
    // emptied camp - no QL-1, no QL-2, a 1 s cooldown. Mode 0 off (default), 1 all, 2 cohort B.
    uint32 questLoopInactiveAfterProgress = 0;
    // twow-repo#601 (CLI-Deep 25.10.2026, cr2-C gap analysis): an inactive objective without new credit (an emptied camp) is
    // remembered for its QL-2 cooldown and the bot searches at once without it, instead of standing in COOLDOWN. Mode 0 off
    // (default), 1 all, 2 cohort B.
    uint32 questLoopInactiveReselect = 0;
    // twow-repo#601 (CLI-Deep 26.10.2026, cand3-C: B went back to the same emptied camp 561 times after the 180 s mark, 83 %
    // empty again): an emptied camp stays marked for the respawn of its spawn point, at most 900 s (needs InactiveReselect).
    // Mode 0 off (default), 1 all, 2 cohort B.
    uint32 questLoopEmptyCampHold = 0;
    // twow-repo#485: game-object quest givers and takers spawned only by a script
    // (gameobject.spawntimesecsmin < 0, e.g. GO 270 of quest 310) are no travel targets.
    // false = old behaviour.
    bool questFirstProgressionSkipScriptOnlyQuestTakers = false;
    // G4: evacuate a bot that died DeathLoop.MaxDeaths times within WindowSeconds
    // and Radius yards (0 = off); not reset by XP like "death count".
    uint32 deathLoopMaxDeaths = 0;
    // #357 O-12: route B talent auras for shamans on premade path 7.1 / 7.3.
    bool specAuraEnabled = false;
    // #367 / twow-repo#409 stage 2: classes whose SpecAura talents are real Talent.dbc talents
    // now (same spell IDs). Their auras are neither granted nor removed and cost no reserve.
    std::vector<uint32> specAuraTalentClasses;
    uint32 deathLoopWindowSeconds = 900;
    float deathLoopRadius = 150.0f;
    bool deathLoopEscape = false;   // twow-repo#541 A39 (owner 10.10.): hostile-area death = loop; never evacuate to a hostile homebind
    bool deathLoopHostileAreaOutsideDungeons = false;   // twow-repo#629 G1 (owner go 26.10.): no hostile-area loop in dungeons
    // twow-repo#601/#602 G2 (OB-00 go 26.10.2026): short life after a revive is a loop; an evacuation point at the loop
    // is replaced by the race's safe start (0 off, 1 all, 2 cohort B).
    uint32 deathLoopFarEscape = 0;
    // Upstream idea a2ae599e (U1, OB-00 05.12.2026): an offered resurrection wins the dead bot's tick. Cohort mode 0 off
    // (default), 1 all, 2 cohort B, 3 cohort A.
    uint32 deathAcceptResurrectFirst = 0;
    // Upstream idea 00131ee2 (U1, OB-00 05.12.2026): "low health" ends at the critical threshold; on, a bot below it eats too.
    // Cohort mode 0 off (default), 1 all, 2 cohort B, 3 cohort A.
    uint32 foodEatAtCritical = 0;
    // twow-repo#791 (static finding): an alt bot moved to its master's holder is not entered into RandomPlayerbotMgr::players,
    // whose entry its own logout never removes. false (default) = as before.
    bool altBotPlayerListFix = false;
    // Owner order 27.10.2026 (via OB-00, code default 1, 0 = rollback): a bot revived by a spirit healer comes back at full
    // health and mana without Resurrection Sickness (SpiritHealerRevivePolicy.h); 0 off, 1 all, 2 cohort B.
    uint32 reviveSpiritHealerFull = 1;
    // #307: a roster bot on its own leaves a zone clearly above its level.
    bool zoneEscapeEnabled = false;
    uint32 zoneEscapeCooldownSeconds = 600;
    uint32 zoneEscapeRetrySeconds = 600;
    // #307: area id -> level for areas missing in ai_playerbot_zone_level.
    std::map<uint32, int32> areaLevelOverrides;
    std::map<uint32, uint32> areaTeamOverrides;  // twow-repo#575 (PATH-01 wave 2): area id -> AreaTable team (2 alliance, 4 horde), empty = off
    // #307: shared danger map. Deaths of all bots (never real players) pooled
    // per cell; roster bots skip destinations and routes through cells where
    // several bots died to mobs clearly above their own level.
    bool dangerMapEnabled = false;
    float dangerMapCellSize = 100.0f;
    uint32 dangerMapWindowSeconds = 7200;
    uint32 dangerMapMinDeaths = 3;
    uint32 dangerMapLevelMargin = 3;
    uint32 dangerMapLineSamples = 20;
    bool dangerMapCountEnvironmentDeaths = false;  // hotfix 8.35 (#544)
    // Re-deaths at camps: for the querying bot a death with >= AddDeathMinAttackers living attackers counts whatever the killer's
    // level. Mode 0 off (default), 1 all, 2 cohort B (the map is shared, the cohort is applied per query).
    uint32 dangerMapCountAddDeaths = 0;
    uint32 dangerMapAddDeathMinAttackers = 3;
    // twow-repo#575 A3 step 4 S4-4 (AiPlayerbot.Danger.Memory, DangerMemoryPolicy.h): cohort mode 0 off / 1 all / 2 B / 3 A;
    // DangerAt (own deaths + shared cells by the real killer) for the travel target, the far-move arrival point and grind targets.
    uint32 dangerMemory = 0;
    // #307: grind cap for low-level roster bots and per-bot avoidance of killers.
    uint32 grindCapLowLevelBelow = 0;     // 0 = off
    int32 grindCapLowLevelMargin = 2;
    // #421: rescue teleport after this many minutes without quest progress.
    uint32 questRescueIdleMinutes = 30;
    bool questRescueKeepRequestWhenFull = false;  // twow-repo#587: a pending rescue request stays with the bot while the global limit is used up
    uint32 questRescueNoTargetFreeSlot = 1;  // twow-repo#703 item 1: 1 = the rescue targets before the global limiter, a no_target takes no slot (QuestRescueSlotPolicy.h), 0 = as before
    uint32 questRescueHomeHubsL5OwnHub = 0;  // twow-repo#703 item 2: the L5-10 own-hub rows of the HomeHubs table (cohort modes, 0 = off = today's table)
    uint32 questRescueHomeHubsLevelFloor = 0;  // twow-repo#575 RescueHub LevelFloor: undead L5-9 at the own hub (Brill), the Sepulcher from L10 (cohort modes, 0 = off = today's table)
    uint32 questRescueStartValleyFix = 1;  // twow-repo#575 R2: a roster rescue up to L10 never takes another race's start valley; own start point, deduplicated, beyond the rescue distance, not the last target without progress; goblin pushes get the distance (cohort modes; 1 = default since the R2 PASS, owner 27.11.2026; 0 = rollback = legacy)
    uint32 questRescueHomeHubs = 1;  // twow-repo#575 RG-a: the quest rescue's anchor table (own start-zone hub < L5, next zone L5-10; cohort modes); 1 = default (SZM adoption 10.11.2026), 0 = rollback
    uint32 grindAvoidMaxDeaths = 0;       // 0 = off
    uint32 grindAvoidWindowSeconds = 3600;
    uint32 grindAvoidSeconds = 3600;
    uint32 grindAvoidLever = 0;           // lever 2: 0 off (default), 1 all, 2 cohort B, 3 cohort A, 4 shadow (GrindCapPolicy.h)
    uint32 grindAvoidLeverMaxDeaths = 1;  // lever 2 threshold (deaths to one entry within WindowSeconds); 0 = lever off
    // Radius around the bot within which an active quest destination is a
    // local hub candidate. It is spatial, not a hard-coded zone allowlist.
    float questFirstProgressionLocalHubRadius = 1200.0f;
    // Low-volume route-decision diagnostics for persistent quest-first bots.
    // Disabled by default and emitted only by the quest travel request path.
    bool questFirstProgressionTraceTravelDecisions = false;
    // #303: follow-state snapshot for bots of a real-player master ([FollowDiag]),
    // rate-limited per bot. Diagnostic gate before the far-follow fix.
    bool followDiagnostics = false;
    // #365: bot-bot groups (design: twow-repo docs/design/bot-groups.md).
    // Step 1 only reports: Enabled changes no behaviour yet, and MaxBots and
    // LevelWindow are what the [BotGroup] diagnostic classifies a group against.
    bool botGroupsEnabled = false;
    uint32 botGroupsMaxBots = 3;
    uint32 botGroupsLevelWindow = 3;
    bool botGroupsDiagnostics = false;
    // twow-repo#627/#628 (s7r 26.10.2026, OB-00 go 27.10.): the world-thread managers' accept and leave keep only the core
    // group change on the world thread; the accept tail (logs, chat, formation, hello, reset raids, update gear) and the
    // event and membership log lines run on the bot's own thread (GroupAiRefresh JoinTail, DeferredLog.h).
    bool botGroupsWorldThreadDefer = false;
    // #365 step 2: ad-hoc quest groups.
    uint32 botGroupsAdhocScanIntervalSeconds = 10;
    float botGroupsAdhocRadius = 50.0f;
    uint32 botGroupsAdhocPairCooldownSeconds = 600;
    // twow-repo#776 P3-AB2 (OB-00 01.12.2026): 0 = no filter, 2 = ad-hoc invites only within one GUID parity (AdhocGroupPolicy.h).
    uint32 botGroupsAdhocSameCohort = 0;
    // twow-repo#628: ad-hoc groups form and leave in the world-thread manager (AdhocGroupWorld.h).
    bool botGroupsAdhocWorldThread = false;
    // twow-repo#628: the manager pass spread over this many updates (0/1 = the whole pass in one update).
    uint32 botGroupsAdhocScanSlices = 0;
    uint32 botGroupsAdhocScanBudgetUs = 0;   // s7r: a slice ends once it took this many us (at least one bot; 0 = by count only)
    bool botGroupsAdhocHelpUntilDone = false;  // twow-repo#365 (owner 25.10.): whoever is done follows a member with the objective open until the group is done
    // BOT-12 (twow-repo#677, #628 third finding; OB-00 04.11.2026): a leader on another map is the ad-hoc leave reason
    // leader_other_map after LeaderOtherMapSeconds, and follow is not useful for a target on another map that is no real player.
    // The leave itself really happens only with OpQueue on for the bot (world thread). 0 off, 1 all, 2 cohort B, 3 cohort A.
    uint32 botGroupsLeaderOtherMap = 0;
    uint32 botGroupsLeaderOtherMapSeconds = 120;   // 30..900
    // BOT-12 (twow-repo#677, #628; OB-00 04.11.2026): the ad-hoc leaves and joins of a free bot are queued and run on the world
    // thread (GroupOps.cpp; ObjectMgr::m_GroupMap is not locked). 0 off (rollback), 1 all (default, owner 08.11.2026),
    // 2 cohort B, 3 cohort A; other = 1 + error line.
    uint32 botGroupsOpQueue = 1;
    uint32 botGroupsOpQueueOpsPerTick = 1;          // ops per world tick, 1..16 (none in a tick with a manager group step)
    uint32 botGroupsOpQueueMaxDepth = 2048;         // 16..65536; a full queue refuses new ops (dropped_full)
    uint32 botGroupsOpQueueAlertAgeSeconds = 60;    // 5..3600; "[GroupOps] ALERT" when the oldest op is older
    // A3 step 6 (ADR-0041, OB-00 06.11.2026): the group manager of roster bots on the world thread (GroupManagerPolicy.h,
    // GroupManager.cpp). Scaffold: no decision yet. 0 off, 1 all, 2 cohort B, 3 cohort A; other = 0 + error line.
    uint32 botGroupsManager = 0;
    // A3-GERUEST-L60 7.2.11 (measurement only): a bot in the manager's cohort posts its status snapshot to the manager inbox
    // every StatusSeconds (ManagerInboxPolicy.h). 0 = no posts (default), 1..3600; above = 3600 + error line.
    uint32 botGroupsManagerStatusSeconds = 0;
    // A3 step 6 T30-1f (R9 V3): the manager's Enter/Exit ack deadline in seconds; 10 (default, the old fixed value) .. 20,
    // outside = the nearest bound + error line (GroupManagerPolicy.h ClampAckTimeoutSeconds).
    uint32 botGroupsManagerAckTimeoutSeconds = 10;
    // A3 step 6 T30-1 (design T30 v1.1 5.1): the group types the manager forms and holds for the bots of its cohort (bit 1
    // ADHOC, bit 2 QUEST; 0 = none, default). Needs StatusSeconds > 0 (else 0 + error line, F9); other bits are masked.
    uint32 botGroupsManagerTypes = 0;
    // A3 step 6 T33-0 (design T33 v1.1 5.1, measurement only): the meeting shadow - members in a group post their place
    // (GatherPlace) and the manager judges every manager QUEST group's meeting next to the T30 rule. 0 = off (default),
    // 1/2/3 = on (the cohort labels the arm). Needs Types != 0 (else 0 + error line); another value = 0 + error line.
    uint32 botGroupsManagerGather = 0;
    // A3 step 6 T33-1 (OB-00 13.11.2026 (a)): the meeting lever. 0 = off (default: Gather is the shadow alone), 1 = the QUEST
    // groups of the Gather arm (by the leader's guid) get the meeting. Needs Gather != 0 (else 0 + error line); another value
    // = 0 + error line.
    uint32 botGroupsManagerGatherLever = 0;
    // L1 (owner 07.11.2026, owner-ordered: code default 1, 0 = rollback, any other value = 1): a bot resets its raid lockouts
    // ("reset raids" in the accept tail) only on a real player's invite, and keeps out of another copy of a raid it is
    // perm-bound to (LockoutPolicy.h, LockoutGuard.cpp). 0 = the old behaviour: reset raids on every accepted invite.
    bool botGroupsResetRaidsRealInviterOnly = true;
    // A3 lever 2 (ADR-0041 amendment 4.2, OB-00 07.11.2026): the group write path - the membership changes (leave, accept,
    // invite, leader) of in-scope bots run as world-thread ops (GroupOps.cpp). 0 off, 1 all, 2 cohort B, 3 cohort A; other = 0
    // + error line.
    uint32 botGroupsWritePath = 0;
    // A3 step 3 (ADR-0041, OB-00 06.11.2026): the per-bot supervisor (SupervisorPolicy.h, Supervisor.cpp). It counts its engine
    // passes and decides nothing. 0 off, 1 all, 2 cohort B, 3 cohort A; other = 0 + error line.
    uint32 supervisor = 0;
    // A3 step 3 behaviour pair 1: the arbiter shadow (SupervisorShadow.cpp), only where the supervisor runs. 0 off, 1 shadow
    // (watch and log, no write), 2 enforce (A3 step 3 T02-a: the shadow plus the arbiter gate on the travel target,
    // SupervisorEnforce.cpp); default 2 (C-unit ADOPT, OB-00 12.11.2026), 0 = rollback; other = 0 (off) + error line.
    uint32 supervisorArbiter = 2;
    // A3 step 3 T02-a (AiPlayerbot.Supervisor.ArbiterProbe, default 0): the arbiter probe on the probe bots (cohort B, every 25th
    // guid pair; ArbiterLanePolicy.h IsProbeBot). 0 off, 1 probe (at arbiter 2 three refused writes every 10 minutes, at 1 only
    // the paired count); other = 0 + error line.
    uint32 supervisorArbiterProbe = 0;
    // twow-repo#726 (AiPlayerbot.Supervisor.ArmLate, default 0; bug fix, default 1 after acceptance + OB-10): a bot the arming
    // edge left Passive (parked, battleground, out of the quest book scope) is armed later, once eligible. 0 off (the edge only,
    // as before), 1 on (retry at most every 5 s while enforcing; Supervisor::ArmLateTick); other = 0 + error line.
    uint32 supervisorArmLate = 0;
    // twow-repo#561 (AiPlayerbot.Supervisor.KeepPlayerMaster, default 0; bug fix, default 1 after acceptance + OB-10): the group
    // handler's UndoFollow keeps a real player's master and the strategies of that join (SupervisorGroupPolicy.h PlanUndoFollow).
    // 0 off (as before: master cleared, leave reset), 1 on; other = 0 + error line.
    uint32 supervisorKeepPlayerMaster = 0;
    // twow-repo#561 yield (AiPlayerbot.Supervisor.YieldPlayerMaster, default 0; hot fix 0.1.x, OB-10 07.12., RESULT d5a498b7): a
    // bot that follows a real player (a real player master, or a real player leads its group) gets no plan, no lane owner and
    // no gate (Supervisor::YieldTick). 0 off (as before), 1 on; other = 0 + error line.
    uint32 supervisorYieldPlayerMaster = 0;
    // A3 step 3 planner P-1 (AiPlayerbot.Planner.BandTable, default ""): path of the planner's band table (BandTable.cpp). Read
    // once at boot, fail closed; "" = no file I/O, no line, no table (the planner then has no zone term).
    std::string plannerBandTable;
    // A3 step 3 planner P-2b (A3-S3-PLANER-ENTWURF.md v0.3 section 8, frozen d6e51878; AiPlayerbot.Planner, default 0): 0 off,
    // 1 shadow (the planner plans and counts, writes nothing), 2 the plan pick acts (P-3a, for plannerWriteCohort). Above 2 is
    // off. The parameters below are the PREREG's; the defaults are the draft's proposals.
    uint32 planner = 0;
    float plannerMargin = 15.0f;
    uint32 plannerMinBindSec = 120;
    uint32 plannerMaxIdleSec = 300;
    uint32 plannerMinDwellSec = 120;   // P-3a: the QUEST -> GRIND dwell of Decide(..., Requester::Planner) (writing bots)
    // twow-repo#776 (AiPlayerbot.Planner.ModeGuard, default 15 = bits 1/2/4/8 since the P3-AB2 ADOPT; MODESWITCH-CODEREAD 9401b61f,
    // OB-10 02a595ac): the mode guard of writing bots, one bit per part (PlannerShadowPolicy.h). Bit 1: an over-budget plan
    // asks for no QUEST -> GRIND. A value with a bit not built yet is 0 (off) with one error line.
    uint32 plannerModeGuard = 15;
    // BH-1 #1(a) (OB-10 / OB-00 04.12.; AiPlayerbot.Planner.NoGrindTripDeny, default 0): 1 denies the expire of the live target for a
    // grind pick of a bot without grind trips (PlayerbotAI::IsQuestNoGrindTrip), counted as expire_denied_no_grind.
    uint32 plannerNoGrindTripDeny = 0;
    uint32 plannerMaxCandidates = 32;
    uint32 plannerBudgetMs = 2;
    uint32 plannerDeadWaitMaxSec = 600;
    // twow-repo#776 (CLI-ROT review 282711fa #2; AiPlayerbot.Planner.DeadWaitReset, default 0): 1 = the W8 wait counts only for its
    // own objective pick, a pick switch / back_to_band clears it, a close outside the plan zone does not hold tier A back.
    uint32 plannerDeadWaitReset = 0;
    // twow-repo#776 FixCohort (OB-10 04.12. (a); AiPlayerbot.Planner.FixCohort, default 1): the cohort the three planner fix keys reach
    // (DeadWaitReset, MaxHoldQuality, NoGrindTripDeny; PlannerShadowPolicy.h FixValue). 1 all, 2 B, 3 A, 0 none.
    uint32 plannerFixCohort = 1;
    float plannerDeadProbeYards = 40.0f;
    float plannerRouteFactor = 1.3f;
    uint32 plannerDangerCells = 8;
    uint32 plannerDangerTopN = 6;
    float plannerDangerPenalty = 0.0f;
    float plannerSwitchCost = 0.0f;
    float plannerBrainBonusMax = 0.0f;
    float plannerTurnInWorkSec = 0.0f;
    float plannerGrindKillsPerMin = 2.0f;
    uint32 plannerMaxHoldSec = 1800;
    // twow-repo#776 max-hold quality pair (OB-10 938aa77b; AiPlayerbot.Planner.MaxHoldQuality, default 0): which due turn-in max_hold
    // may force (PlannerShadowPolicy.h kMaxHold*). 0 = the old rule (the first due turn-in in value order).
    uint32 plannerMaxHoldQuality = 0;
    uint32 plannerRepeatableRetakeSec = 1800;
    uint32 plannerRepeatableMaxPerHour = 1;
    float plannerRelocMinYards = 60.0f;
    float plannerRelocSlack = 1.5f;
    // A3 step 3 planner S5 (twow-repo#726, S5-FIX-ENTWURF-v0.1; AiPlayerbot.Planner.TimeTrace, default 0): 1 = one [PlanTime] line per
    // plan (microseconds per stage, thread CPU time; PlannerTimePolicy.h); any other value is 0 with one error line. Reads only.
    uint32 plannerTimeTrace = 0;
    // A3 step 3 planner S5 F1 (twow-repo#726, F1-ENTWURF-v0.2; AiPlayerbot.Planner.GiverPrefilter, default 0): the planner's giver
    // fetch skips givers whose distance bound is out of range before computing it - the same fetch list in the same order; with
    // BudgetMs > 0 plans can differ (a cheaper fetch is cut less often). Cohort rule: 0 off, 1 all, 2 cohort B, 3 cohort A; above 3
    // is 0 with an error line. GiverPrefilterVerify N (default 0): every N-th prefiltered giver fetch also runs the original list
    // after the plan's time is read and writes one [PlanPrefilter] verify line (a second fetch: never in a measured run).
    uint32 plannerGiverPrefilter = 0;
    uint32 plannerGiverPrefilterVerify = 0;
    // A3 step 3 planner S5 F1-IX (twow-repo#726, IX-ENTWURF-v0.2; AiPlayerbot.Planner.GiverIndex, default 0): the planner's giver
    // fetch takes the candidates of a giver index (built once at boot, only when this is not 0 at load) through the original checks,
    // with the F1 bound - the same fetch list in the same order; with BudgetMs > 0 plans can differ (a cheaper fetch is cut less
    // often). Cohort rule: 0 off, 1 all, 2 cohort B, 3 cohort A; above 3 is 0 with an error line. Read at boot only: a config reload
    // builds nothing (the fetch then walks, give_ixmiss=1). GiverIndexVerify N (default 0): every N-th index fetch also runs the
    // original walk after the plan's time is read and writes one [PlanIndex] verify line (a second fetch: never in a measured run).
    uint32 plannerGiverIndex = 0;
    uint32 plannerGiverIndexVerify = 0;
    // A3 step 3 planner PLAN-COST-01 C1 (twow-repo#776; AiPlayerbot.Planner.QuestFetchByKey, default 0): the planner's turn-in and
    // objective fetches look each asked quest up by key in walk-rank order instead of walking every key - the same list in the same
    // order (QuestFetchKeyPolicy.h). Cohort rule 0 off, 1 all, 2 cohort B, 3 cohort A; above 3 is 0 with an error line.
    // QuestFetchByKeyVerify N (default 0): every N-th fetch by key also runs the walk after the plan's time is read and writes one
    // [PlanFetchKey] verify line (a second fetch: never in a measured run).
    uint32 plannerQuestFetchByKey = 0;
    uint32 plannerQuestFetchByKeyVerify = 0;
    // A3 step 3 planner P-3a (P3-ENTWURF-v0.2 section 8, OB-00 F2 (a); AiPlayerbot.Planner.WriteCohort, default 0): which bots
    // write at Planner = 2 (the shared cohort parity rule: 0 none, 1 all, 2 cohort B, 3 cohort A; above 3 is 0 with an error
    // line). Planner = 2 alone writes nothing; a bot that does not write behaves as at Planner = 1.
    uint32 plannerWriteCohort = 0;
    // A3 R9 / R2 wiring pair R9-2 (twow-repo#575, R9-REPLAN-INTERFACE v5, R9-PREREG C2; default 0): the progress meter in the
    // planner tick (needs AiPlayerbot.Supervisor and AiPlayerbot.Planner >= 1). Replan is a cohort mode: 0 off, 1 all, 2 cohort
    // B, 3 cohort A (the active arm, shadow=0); above 3 is off. Replan.Shadow 0/1: 1 runs the meter in shadow for every other
    // bot; above 1 is off. Lines and counters only until P-3 applies a verdict.
    uint32 replan = 0;
    uint32 replanShadow = 0;
    // A3 step 5 (ADR-0041, OB-00 07.11.2026): the combat rule (CombatRulePolicy.h, CombatRule.cpp), one switch per part.
    // HealerStart: a holy paladin / restoration druid may attack like a healer with "offdps" (their contexts have no offdps
    // creator, so the healer gate refused every attack). 0 off (default, the old rule), 1 all, 2 cohort B, 3 cohort A; other = 0.
    uint32 combatRuleHealerStart = 0;
    // PriestOverlay: a discipline / holy priest gets the RandomBotCombatStrategies overlay without "+dps" (which swaps its tree for
    // the shadow placeholder). 0 off (default, overlay unchanged), 1 all, 2 cohort B, 3 cohort A; other = 0.
    uint32 combatRulePriestOverlay = 0;
    // TankOverlay (twow-repo#602 T3): a tank kit (combat engine with "tank assist") gets the RandomBotCombatStrategies overlay without
    // "+dps assist". 0 off (default, overlay unchanged), 1 all, 2 cohort B, 3 cohort A; other = 0.
    uint32 combatRuleTankOverlay = 0;
    // TankTargetTrace (twow-repo#602 T3, PREREG-T3-OVERLAY §3, log only): one "[CombatRule] part=TankTarget" line per group fight of
    // free bots with a tank kit or a healer priest, plus the minute line part=TankTargetSum. 1 on; 0 and every other value off.
    uint32 combatRuleTankTargetTrace = 0;
    // RestBeforePull: a solo free bot does not pull below RestStartHp (or RestStartMana with a mana pool) and eats / drinks first through
    // the rule's rest node (strategy "combat rule", added only where the part applies). 0 off (default), 1 all, 2 cohort B, 3 cohort A.
    uint32 combatRuleRestBeforePull = 0;
    uint32 combatRuleRestStartHp = 60;     // 1..99
    uint32 combatRuleRestStartMana = 40;   // 0..99, 0 = no mana rest
    // ProgressGuard (A3 R8): in combat, progress is only damage to the target or a shrinking distance to it, per combat episode.
    // Without progress for ProgressDeadlineSeconds the next pass waits ProgressBackoffMs; after ProgressBreakSeconds (and again every
    // ProgressBreakSeconds) the target goes on the ignore list for ProgressIgnoreSeconds and is dropped. The counters run for both
    // cohorts while the switch is on. 0 off (default), 1 all, 2 cohort B, 3 cohort A; other = 0.
    uint32 combatRuleProgressGuard = 0;
    uint32 combatRuleProgressDeadlineSeconds = 15;   // 5..300
    uint32 combatRuleProgressBreakSeconds = 45;      // deadline..600
    uint32 combatRuleProgressBackoffMs = 1000;       // 0..5000, 0 = no cadence backoff
    uint32 combatRuleProgressIgnoreSeconds = 120;    // 10..600
    // A3 step 5 P5 (CombatRule.TargetRule, OB-00 08.11.2026 (a)): the "select new target" backoff. After an empty pick of the dps/tank
    // assist while the bot has attackers, the "invalid target" trigger stays quiet (empty current target) until the attacker set changes,
    // the bot takes damage or TargetBackoffMs pass. The TargetRule / TargetValues lines run for both cohorts while the switch is on.
    // 0 off (default), 1 all, 2 cohort B, 3 cohort A; other = 0.
    uint32 combatRuleTargetRule = 0;
    uint32 combatRuleTargetBackoffMs = 2000;   // 250..10000
    // A3 step 2 (ADR-0041, OB-00 07.11.2026): the quest book core QB-K (QuestBookPolicy.h, QuestBook.cpp). 0 off, 1 all, 2 cohort B,
    // 3 cohort A; other = 0 + error line. Shadow: the other roster bots keep a book that only writes the KPI lines.
    uint32 questBook = 0;
    bool questBookShadow = false;
    uint32 questBookAboveLevels = 1;              // the one level window: a quest at most this above the bot
    uint32 questBookStaleCompleteSeconds = 1800;  // QB4 KPI: complete, not turned in for this long
    std::set<uint32> questBookExclude;            // QB5 permanent list (OB-00 07.11. D1 (a)); read only after the load
    // A3 step 2 QB-S (QuestSourcePolicy.h): source choice and quest order where the quest book is active. 0 off, 1 all, 2 cohort B,
    // 3 cohort A; other = 0 + error line.
    uint32 questBookSourceChoice = 0;
    float questBookKillSeconds = 12.0f;           // one kill incl. loot, for the expected work at a source
    float questBookSingleSpawnMargin = 1.5f;      // a named / single source must be this much cheaper than a common one
    // A3 step 2 QB-B (QuestBundlePolicy.h): giver sites by quests per second where the quest book is active. 0 off, 1 all, 2 cohort B,
    // 3 cohort A; other = 0 + error line. BundleRadius 30..300 yd: the area that counts as one bundle.
    uint32 questBookBundle = 0;
    uint32 questBookBundleRadius = 100;
    // A3 step 2 H5 (QuestNeedPolicy.h, OB-00 09.11./10.11.2026): the need set per open objective (a) and quest item use by need with a cap
    // (b), only at bot level >= 10 and only for a roster bot on its own (InQuestBookScope). 0 off, 1 all, 2 cohort B, 3 cohort A; other = 0
    // + error line. ItemUse 0/1 acts only where NeedPerObjective applies. Log 0/1: the [QuestNeed] / [QuestItemUse] hour lines, both cohorts.
    uint32 questBookNeedPerObjective = 0;
    bool questBookNeedPerObjectiveItemUse = false;
    bool questBookNeedPerObjectiveLog = false;
    // twow-repo#627 S7 help groups (QuestGroupPolicy.h, QuestGroupWorld.cpp); Enable: 0 off, 1 all, 2 cohort B, 3 cohort A.
    uint32 questGroupsEnable = 0;
    // twow-repo#738 L03 (AiPlayerbot.QuestGiver.MaxLevelZeroFix, OB-10 decision 085028ec; default 1 after the K-2 ADOPT, owner
    // 22.11.2026): the quest giver trip check reads a quest template MaxLevel of 0 as "no upper limit", as the core
    // (Player::CanTakeQuest) and our quest search check (ChooseTravelTargetAction.cpp) do. 0 = the old unsigned compare, which
    // refuses every MaxLevel 0 quest (rollback); 1 all (default), 2 cohort B (odd low guid), 3 cohort A (even low guid).
    uint32 questGiverMaxLevelZeroFix = 1;
    uint32 questGroupsScanSeconds = 60;
    // twow-repo#628: the S7 scan spread over this many updates (0/1 = the whole scan in one update).
    uint32 questGroupsScanSlices = 0;
    uint32 questGroupsScanBudgetUs = 0;   // s7r: a slice ends once it took this many us (at least one bot; 0 = by count only)
    // s7r: one heavy step per manager update - at most one dissolution; no group operation and no scan slice in its update,
    // no scan slice in an update that ran a group operation (the s7r slow minutes summed parts of one update).
    bool questGroupsOneHeavyStep = false;
    bool questGroupsStagedOps = false;  // twow-repo#627 S7 (S7-A 25.10.): at most one group operation per manager update, forced travel on the bot thread
    uint32 questGroupsMaxSize = 5;
    uint32 questGroupsMaxSizeDrop = 3;
    uint32 questGroupsLevelWindow = 3;
    float questGroupsRecruitRadius = 800.0f;
    uint32 questGroupsRendezvousMinutes = 10;
    uint32 questGroupsNoProgressMinutes = 15;
    uint32 questGroupsTurnInWaitMinutes = 5;
    uint32 questGroupsMaxQuestMinutes = 60;
    uint32 questGroupsMaxAttempts = 3;
    uint32 questGroupsRetryCooldownMinutes = 30;
    bool questGroupsSuggestedPlayers = true;
    // twow-repo#627 GRP2030 dose levers (default 0, only bots of the group manager's cohort; OB-00 (A) 27.11.2026):
    // 1 WishScope: a normal quest may be a bot's manager group wish (QuestGroupPolicy.h BetterWish).
    // 2 DeadQuestEnds: a quest whose QUEST groups end that many times in a row without any progress is dead for DeadQuestHours.
    uint32 questGroupsManagerWishScope = 0;
    uint32 questGroupsManagerDeadQuestEnds = 0;
    uint32 questGroupsManagerDeadQuestHours = 6;
    // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1; default 0): 1 = the wish skips a quest the manager blocks for the bot
    // (retry cooldown, attempts used up, its own end reasons); an exhausted quest stays blocked for DeadQuestHours.
    uint32 questGroupsManagerWishSkipBlocked = 0;
    // twow-repo#627 H-NP0 lead check (OB-10 37a3bd1e; default 0): 1 = a bot of the manager's cohort probes its wish with its own
    // travel filter (the objective destinations' IsPossible in the group state of c) and the manager forms a QUEST group only
    // around a member that can lead it (the highest level of those); a leader without a goal target after 600 s leaves (no_lead).
    uint32 questGroupsManagerLeadCheck = 0;
    // twow-repo#627 H-NP1 lead reach (OB-10 a4981514; default 0; LeadProbePolicy.h ReachRule): 0 off, 100-5000 yd (only with
    // LeadCheck 1) = a lead-probe destination counts only with a creature target on the bot's map within N yd, not orange / red.
    uint32 questGroupsManagerLeadReach = 0;
    // twow-repo#627 keep-together lever (OB-10 7b38e913; default 0; KeepTogetherPolicy.h): 0 off, 1 all, 2 cohort B, 3 cohort A of
    // the manager's bots. K-a: a member whose objectives of the group quest are complete stays as a helper while another member is
    // open (not timed / escort quests); K-b: the QUEST leader starts no attack while a living member is > 74 yd (max 20 s per wait).
    uint32 questGroupsManagerKeepTogether = 0;
    // V2 guild observation (#548 design note G3; default 0): 1 = log only - the manager's QUEST formed line appends form_size=
    // form_same_guild= leader_guild= and minute2 appends the gform_* sums (GroupDirectivePolicy.h); no behaviour change.
    uint32 questGroupsManagerGuildForm = 0;
    // WS30-ELITE-QUEST-01 (OB-20 rule f6ab4497, EliteQuestPolicy.h): AiPlayerbot.QuestElite.Defer - elite quests only with a group of
    // >= MinGroup in the zone at >= the effective quest level (1a) or a bot >= that level + SoloLevelsAbove (1b), else deferred
    // (kept, not abandoned); 0 off, 1 all, 2 cohort B (odd low guid), 3 cohort A (even low guid)
    uint32 questEliteDefer = 0;
    uint32 questEliteMinGroup = 3;          // AiPlayerbot.QuestElite.MinGroup, clamp 2..5
    uint32 questEliteSoloLevelsAbove = 5;   // AiPlayerbot.QuestElite.SoloLevelsAbove, clamp 0..99 (99 = rule 1b off)
    // #303 part 2: a bot does not walk more than this far to a real-player
    // master (0 = no limit); beyond it the bot waits and asks to be summoned.
    float farFollowMaxWalkDistance = 400.0f;
    // twow-repo#779: a following bot within TaxiStartReach of its real master's start node takes the master's flight.
    bool followTaxiEnable = true;
    // #389 formations v2: slot spacing and caps (owner 2026-09-27).
    float formationSpacing = 2.0f;
    float formationCircleMaxRadius = 15.0f;
    float formationMaxExtent = 30.0f;
    // A completed persistent-roster turn-in is progress-observed rather than
    // bounded by the generic distance-derived travel wall clock.
    uint32 questFirstProgressionTurnInStallSeconds = 300;
    uint32 questFirstProgressionTurnInRouteCooldownSeconds = 120;
    // #329: roster quest objectives use observed progress instead of the
    // generic travel budget while travelling.
    bool questFirstProgressionProgressAwareObjectives = true;
    uint32 questFirstProgressionTurnInMaxDeathsOnRoute = 2;
    uint32 questFirstProgressionGrindFallbackFailures = 0;  // hotfix 8.32 (#544), 0 = off
    // twow-repo#601 S1 "latch semantics" (OB-10 17.10.2026), all false = today's behaviour, restart-only
    // (aiplayerbot.conf.dist.in): failure classes + taker pre-validation + grind yield + pre-loop filters.
    bool questFirstProgressionFailureClasses = false;
    // twow-repo#627 S7 hook (OB-10 24.10.2026, own key: FailureClasses = 1 is in the v46.6 bundle): with FailureClasses, an empty
    // offer while every open quest waits for S7 help is group_needed - no grind-fallback count, no park. Default off.
    bool questFirstProgressionFailureClassesGroupNeeded = false;
    // reset of the grind-fallback counter, the route backoff and the search stage on rescue teleport, level-up,
    // login and battleground return; XP alone no longer resets the stage.
    bool questFirstProgressionResetOnProgressEvents = false;
    // "parked twice -> abandon" for a structural reason that cannot heal by itself (no destination, other continent).
    bool questFirstProgressionAbandonStructuralParked = false;
    // S1 review (OB-10 to decide): 0 = a transient rejection never counts toward the grind fallback; N = the N-th
    // transient rejection in a row counts once (acts only with FailureClasses).
    uint32 questFirstProgressionTransientCountsAfter = 0;
    // twow-repo#601 S3b (OB-10 rev. 2, Q-B2; restart-only): the local quest hub pre-loop of SetBestTarget also asks the
    // main loop's post-IsActive deferrals (battleground quest, enemy home zone, route danger, danger map); acts only with
    // FailureClasses. false = the pre-loop as before.
    bool questFirstProgressionHubPreloopSameFilters = false;
    // twow-repo#601 GrindMode (owner 17.10.2026, restart-only): 0 = today's behaviour; 1 = reserved for the S2/S4 gap
    // filler, acts like 0 until then; 2 = no grind as a substitute activity for quest-first roster bots on their own
    // below the max level, they stand idle and log [QuestIdle] (QuestGrindModePolicy.h). Other values act like 0.
    uint32 questFirstProgressionGrindMode = 0;
    // twow-repo#601 R01 v4 cohort mode (rule in ai::r01_cohort): for which bots the S1 / S3 key groups act - 0 or 1 = all
    // (default), 2 = only cohort B (odd low guid), 3 = only cohort A (even); other values = none. Restart-only.
    uint32 questFirstProgressionS1Cohort = 0;
    uint32 questFirstProgressionS3Cohort = 0;
    // out of line in PlayerbotAIConfig.cpp: the cohort headers stay out of the botpch chain (rot_cast_trace contract)
    bool S1For(uint32 guidLow) const;
    bool S3For(uint32 guidLow) const;
    // QFEAS-C (OB-10 05.12.2026): QuestFeasibility.Cohort, for which bots the feasibility rule acts, on top of S3For
    bool FeasibilityFor(uint32 guidLow) const;
    // twow-repo#601 S5a (OB-00 D9 19.10.2026, restart-only for the ladder): band step to the next quest hub of
    // hub-ladder.tsv. 0 = off (default), 1 = all bots, 2 = only odd low guids (cohort B), 3 = only even low guids
    // (cohort A); any other value acts like 0. QuestBandPolicy.h.
    uint32 questFirstProgressionBandLadder = 0;
    // Path of hub-ladder.tsv; "" = ladder off. Read once at boot behind the switch, fail closed (QuestBand.cpp).
    std::string questFirstProgressionBandLadderFile;
    // twow-repo#601 S5a F1 (OB-00 23.10.2026, candidate v46.6 root cause): the band step is also due after this many quest
    // searches in a row without a route, whatever their class; only a found route or a band step resets the streak, a park
    // never does. 0 = off (default: only the EmptyOffer rule), 1..10; other values act like 0.
    uint32 questFirstProgressionBandStepAfterEmptySearches = 0;
    // twow-repo#601 S5a F2: when every rung of the bot's band lies in the zone it stands in, the next band is a candidate
    // from this many levels below its min on (instead of 2). 0 = off (default), 1..10; other values act like 0.
    uint32 questFirstProgressionBandLadderSameZoneNext = 0;
    // twow-repo#601 quest acceptance lever (iv) (OB-00 28.10.2026): the radius quest giver fetch asks for every giver in range ({}),
    // not for entry 0, under which no giver is filed. Mode 0 off (default), 1 all, 2 cohort B.
    uint32 questFirstProgressionGiverFetchAnyQuest = 0;
    // twow-repo#601 (CLI-Deep 26.10.2026, cr2-C GO diagnosis): a game object quest objective whose lock opens only with a profession
    // skill the bot lacks (skill, value or tool) is no quest target. Mode 0 off (default), 1 all, 2 cohort B.
    uint32 questFirstProgressionSkipSkillLockedObjectives = 0;
    // twow-repo#601 cand4 (i) (CLI-Deep 29.10.2026, OB-00 after CLI-PATH as-1-why; StaleObjectivePolicy.h): an objective with Failures
    // failures from at least Bots distinct roster bots within WindowSeconds and no credit of its quest since is skipped for Seconds;
    // any credit of the quest clears it. Mode 0 off (default), 1 all, 2 cohort B, 3 cohort A (crossover arm, OB-00 31.10.2026) - the skip
    // only; failures of every bot count.
    uint32 questFirstProgressionStaleObjectiveFilter = 1;  // default 1 since the owner adoption 04.11.2026 (twow-repo#601); 0 = rollback
    uint32 questFirstProgressionStaleObjectiveFailures = 4;       // 1..8
    uint32 questFirstProgressionStaleObjectiveBots = 3;           // 1..8
    uint32 questFirstProgressionStaleObjectiveWindowSeconds = 3600;
    uint32 questFirstProgressionStaleObjectiveSeconds = 3600;
    // A3-GERUEST-L60 8.4 lever 3 (CLI-Deep 08.11.2026): how the stale query reads the store. 0 = a per-thread snapshot rebuilt under the
    // store mutex after every store change (default, the rollback), 1 = one snapshot published by the writer when the marked set
    // changed, read without the mutex. Same answers; [StaleObjectiveMin] counts both paths once per minute.
    uint32 questFirstProgressionStaleObjectiveFilterLockFree = 0;
    // twow-repo#601 owner rule R1 (04.11.2026, CLI-Deep; ZoneKeepPolicy.h): a stale objective is no reason to change zone. A quest search
    // that came back empty while it skipped stale objectives neither widens nor counts toward a band step, and for Seconds the bot takes
    // no quest target outside its zone (turn-ins exempt). Mode 0 off (default), 1 all, 2 cohort B, 3 cohort A.
    uint32 questFirstProgressionStaleKeepZone = 0;
    uint32 questFirstProgressionStaleKeepZoneSeconds = 900;      // 60..3600
    // twow-repo#601 owner rule R1: below this level a roster bot on its own takes no travel target outside its start zone, no band step
    // and no rescue out of it. 5 = default (the owner value, SZM adoption 10.11.2026), 0 = rollback. .Cohort picks the bots for an in-realm
    // A/B: 0 none, 1 all (default), 2 cohort B, 3 cohort A.
    uint32 questFirstProgressionStartZoneMinLevel = 5;
    uint32 questFirstProgressionStartZoneMinLevelCohort = 1;
    // twow-repo#601 owner rule R1, package "start-zone rule complete" (OB-00 08.11.2026, ZoneKeepPolicy.h): 1 = a held bot (below
    // StartZoneMinLevel, .Cohort) does not follow a bot leader outside its start zone (G1), logs a refused group copy (G2), leaves its
    // group after FollowLeaveSeconds of refused follow (G3), and at the release (level StartZoneMinLevel .. +2, still in its start zone)
    // its first empty offer counts as the band step (V2-a). 1 = default (SZM adoption 10.11.2026), 0 = rollback.
    uint32 questFirstProgressionStartZoneComplete = 1;
    // twow-repo#575 SZF-Q (BOT-14 #703, ZoneKeepPolicy.h): for a bot StartZoneMinLevel holds, the objective check of a quest in its log
    // that is not complete accepts up to L + .AboveLevels instead of L + 1 (no new accept, no giver change). Mode 0 off (default,
    // rollback), 1 all, 2 cohort B, 3 cohort A (the shared guid parity); .AboveLevels 1..3, default 2.
    uint32 questFirstProgressionStartZoneObjectiveWindow = 0;
    uint32 questFirstProgressionStartZoneObjectiveWindowAbove = 2;
    // twow-repo#601 Q233 (OB-10 05.12.2026, ZoneKeepPolicy.h): the taker pre-check counts a taker the start-zone gate holds as "not now"
    // (not routable, never parked), so the request keeps its giver / objective fetches and the grind. Mode 0 off (default), 1 all,
    // 2 cohort B, 3 cohort A.
    uint32 questFirstProgressionStartZoneTakerCheck = 0;
    // twow-repo#601 S5a F4 (OB-00 24.10.2026, owner D1 "rumstehen ist keine Option"): from this many quest searches in a row
    // without a route on (the F1 streak), a search that does not step walks toward the rung the step would take until the
    // route backoff ends. 0 = off (default), 1..10; other values act like 0.
    uint32 questFirstProgressionBandWalkAfterEmptySearches = 0;
    // twow-repo#601 F5b: a work timeout at a contested quest objective (>= MinBots other roster bots within 40 yd) is held back for
    // Seconds instead of counting toward QuestWorkTimeouts / QuestLoop. Mode 0 off (default), 1 all, 2 cohort B; GO objectives, kill
    // objectives only with Kill and outside a bot-only group.
    uint32 questFirstProgressionContestedObjectiveWait = 0;
    bool questFirstProgressionContestedObjectiveWaitKill = false;
    uint32 questFirstProgressionContestedObjectiveWaitMinBots = 2;
    uint32 questFirstProgressionContestedObjectiveWaitSeconds = 300;
    // The band streak is counted when F1 or F4 reads it.
    bool BandStreakOn() const { return questFirstProgressionBandStepAfterEmptySearches || questFirstProgressionBandWalkAfterEmptySearches; }
    // twow-repo#627 S7 hook (OB-10 24.10.2026): a held group quest the bot has waited on for help this many minutes (S7 queue age)
    // counts as a free slot for the band step's log gate; the quest stays in the log. 0 = off (default), 1..240.
    uint32 questFirstProgressionBandQueuedFreeMinutes = 0;
    // twow-repo#601 S3a (feasibility at accept time, OB-10 / OB-00 18.10.2026; QuestFeasibilityPolicy.h), all off = today's
    // behaviour, restart-only: master switch, the two quest id lists (parsed, max 512 ids each) and the solo group rule.
    bool questFeasibilityEnable = false;
    // QFEAS-C (OB-10 Nachtrag 2, 05.12.2026): which bots the Enable group (the two lists and the solo rules) acts for, ANDed
    // with S3Cohort, so a cohort unit leaves the other S3 levers on for every bot. r01 rule: 0 or 1 = all (default), 2 = only
    // cohort B, 3 = only cohort A, other values = no bot (an error line). CraftOnlySkip is not gated. Restart-only.
    uint32 questFeasibilityCohort = 0;
    // twow-repo#750 (QuestCraftOnlyPolicy.h; OB-10 840bcbdf / be58c794): its own key, outside Enable / S3Cohort. 0 off, 1 all,
    // 2 cohort B, 3 cohort A; > 3 = 0 with an error line. Restart-only (the craft-only data is built at start only with it on).
    uint32 questFeasibilityCraftOnlySkip = 1;
    std::set<uint32> questFeasibilityBlocklist;
    std::set<uint32> questFeasibilityBlocklistWhileNoCustomStarts;  // only while customRaceStartZones = false
    bool questFeasibilitySoloSkipGroupQuests = false;  // Type 1 / 81 / 62 or SuggestedPlayers >= 2, bot not in a group
    uint32 questFeasibilitySoloSkipEscortTimed = 0;  // DEEP7 item 5: listed escort / short timed quests, bot not in a group;
                                                     // cohort mode 0 off, 1 all, 2 cohort B, 3 cohort A
    std::set<uint32> questFeasibilitySoloSkipEscortIds;     // the escort ids of SoloSkipEscortTimed
    uint32 questFeasibilitySoloSkipTimedMaxSeconds = 900;  // LimitTime 1..this = a short timed quest; 0 = no timed skip
    // twow-repo#594 / P3 (owner 15.10., direct travel targets): master switch, P3-0 trace, fresh bots (level <= FreshMaxLevel)
    bool directTargetsEnabled = false;
    bool directTargetsTraceInactive = false;
    uint32 directTargetsFreshMaxLevel = 5;
    uint32 directTargetsFreshBackoffSeconds = 0;  // 0 = the 8.1 backoff
    // twow-repo#594 / P3-b (direct targets, all default 0, built at boot only, each behind directTargetsEnabled): anvil /
    // forge, cooking fire, fishing-hole shore points, dungeon and raid entrances (DirectTargetPolicy.h)
    bool directTargetsStation = false;
    bool directTargetsCooking = false;
    bool directTargetsFishing = false;
    bool directTargetsDungeon = false;
    bool directTargetsRaid = false;
    bool rosterFarMove = false;  // hotfix 8.33 (#544): cheap movement without a player nearby, 0 = off
    float rosterFarMoveArriveBackYards = 60.0f;  // hotfix 8.36 (#544): end the far move this far before the target, 0 = at it
    bool rosterFarMoveWatchRoute = true;  // hotfix 8.36: walk when a real player is near the route
    uint32 rosterFarMoveArriveSafe = 0;  // twow-repo#601 cand4-B: check the far-move arrival for aggro right before the teleport; 0 off, 1 all, 2 cohort B
    uint32 rosterFarMoveLevelGuard = 1;  // twow-repo#601 cand4 lever (ii) (default 1 since LGX ADOPT 19.11.2026): defer a destination with a higher-level hostile spawn near it; 0 off, 1 all, 2 cohort B, 3 cohort A
    // twow-repo#601 A3 step 1 (owner 04.11.2026, CLI-Deep): the hand-in at a quest giver is never pushed down by the RPG sequencing
    // (RpgActionMultiplier x0.1, the weighted random sub-action pick, the 10 % / 30 % "rpg cancel" after each RPG action).
    // 0 off (default), 1 all, 2 cohort B, 3 cohort A.
    uint32 rpgTurnInFirst = 0;
    uint32 rosterFarMoveLevelGuardMargin = 3;    // spawn level_max >= bot level + Margin (LevelGuardPolicy.h, 1..10)
    float rosterFarMoveLevelGuardRadius = 50.0f; // yd around the chosen point, 2D (10..100)
    // twow-repo#575 / #703 item 5 (LevelGuardPolicy.h): both 0 = the rule above unchanged.
    uint32 rosterFarMoveLevelGuardZWindow = 20;     // a spawn counts only within ZWindow yd of the travel point's z; 0 off, 5..100
    uint32 rosterFarMoveLevelGuardSkipHarmless = 1; // 1: no-aggro / trigger spawns out, event-only spawns only while their event runs
    // twow-repo#595 P4 S0 + B1 (shortcuts by player proximity): all 0 = today's behaviour (ShortcutPolicy.h)
    uint32 shortcutNearScope = 0;  // 0 = off (ShortcutNear answers Unknown), 1 = radius, 2 = same zone or radius
    float shortcutNearRadius = 0.0f;  // yards, 0 = map visibility + ReactDistance
    std::vector<uint32> shortcutTestWatcherGuids;  // TEST ONLY: these bot guids count as real players in the snapshot
    bool shortcutTrace = false;  // [Shortcut] counter lines once a minute, measurement only
    bool shortcutGroupLoopFix = false;  // B1: the legacy random-teleport group loop skips real members, uses the member AI
    bool pathRouteFailDetail = false;  // twow-repo#575 (PATH-01 #1): [RouteFailDetail] line per failed node route (rate-limited), 0 = off
    uint32 pathRouteFailDetailLinesPerMinute = 10;  // PATH-01 #1: detail lines per minute (all failures are counted), clamped 0..600
    bool pathHonestRouteFail = false;  // twow-repo#575 (PATH-01 #3): an empty node route makes MoveTo2 fail instead of reporting a collapsed path, 0 = off
    bool pathPartialNoop = false;  // twow-repo#575 (QFO 41747): a partial path whose end the bot already stands at makes MoveTo2 fail, 0 = off
    float pathPartialNoopReach = 2.0f;  // yards bot -> path end that count as "already there", clamped 0.5..10
    float pathPartialNoopGap = 5.0f;  // yards path end -> target above which the path counts as partial, clamped 1..100
    bool pathHearthFromBotNode = false;  // twow-repo#575 F4-2 (upstream d5fd5877): the hearthstone fallback routes from the bot node, gated (walk > 10 min, progress, goal map), 0 = off
    bool pathStartZoneExactBounds = false;  // twow-repo#575 (PATH-01 #4): Blackstone / Thalassian exclusion uses the zone boxes, 0 = old boxes
    bool pathRpgTargetSnap = false;  // twow-repo#575 (PATH-01 #5): rpg moves go to the navmesh-snapped point around the target, 0 = off
    bool pathPosStuck = false;  // twow-repo#594 (OB-00 23.10.): position guard - a travel target the bot gets no closer to parks, then local unstuck, then home bind, 0 = off
    uint32 pathPosStuckMinutes = 10;  // minutes without net progress to the travel target (fights count in), clamped 2..120
    float pathPosStuckProgress = 5.0f;  // yards closer that count as progress and restart the window, clamped 1..50
    uint32 pathPosStuckEpisodeMinutes = 30;  // an episode within this many minutes of the previous one escalates the series, clamped 5..240
    uint32 pathPosStuckRateMinutes = 30;  // at most one unstuck / home bind per bot in this many minutes, clamped 5..240
    uint32 pathMoveFailSuppressMax = 0;  // twow-repo#575 F4-3: move-retry cooldowns of one destination before it is suppressed for this roster bot, clamped 0..10, 0 = off
    uint32 pathMoveFailSuppressSeconds = 1800;  // how long such a destination is suppressed (seconds), clamped 60..86400
    uint32 pathSharedUnreach = 0;  // twow-repo#703 CoA pick 1: shared "no way" memory of quest taker points (SharedUnreachPolicy.h); 0 off (default), 1 all, 2 cohort B, 3 cohort A; other -> 0
    uint32 pathSharedUnreachBots = 3;  // distinct roster bots with a near_stall give-up at one taker point within Minutes that mark it, clamped 2..8
    uint32 pathSharedUnreachMinutes = 30;  // the give-up window and the mark (skip) time in minutes, clamped 5..240
    // twow-repo#575 / #601 (OB-00 04.11.2026): "combat stuck" / "combat long stuck" count the fight with the current target
    // (from the combat start, restarted on a target change; CombatStuckClockPolicy.h) instead of the stale "time since last change"
    // of "combat::self target". 0 off (default), 1 all, 2 cohort B, 3 cohort A; any other value acts like 0.
    uint32 unstuckCombatFightClock = 0;
    bool pathTaxiTrace = false;  // twow-repo#575 (PATH-01 b): [TaxiUse] / [TransportWait] lines and a minute summary of bot flights and ship waits, 0 = off
    bool pathTransportEdgeTrace = false;  // twow-repo#342 (S1): [TransportWait] state= lines per transport edge episode (attempt / board / arrive / fail) + summary, 0 = off
    bool pathTransportTeleportTrace = false;  // twow-repo#790 (S3b-2 step 3): [TransportTeleport] ack / felloff lines for a bot passenger across a transport map change, 0 = off
    bool pathTransportAckReplace = true;   // twow-repo#790 (S3b-2 step 4): a bot passenger is put on its vessel right after the far ack of the vessel's map change; default 1 since the MODELFIX ADOPT, 0 = rollback
    bool pathTransportDeckDiag = false;  // twow-repo#790 (rework diagnosis): [TransportDeckDiag] lines for every fell-off test in the first 5 s after a vessel far ack, 0 = off
    bool pathTransportDeckProbe = false;  // twow-repo#342 (S3b-0): once per dock wait 8 fixed vessel deck probes, one [TransportDeck] line (30/min) + [TransportBoard] summary, 0 = off
    uint32 pathTransportWaitTimeoutMin = 15;  // twow-repo#342 (S3b-0): minutes at a dock / aboard before the S1 wait_timeout / overrun, 1-240 (<= 0 -> 15)
    bool pathTransportBoardFix = true;  // twow-repo#342 (S3b-1): bots board ships / zeppelins (deck hit, stop gate, dock-hop entry, ride record, exit at the arrival dock, lost-ride recovery), 0 = off
    bool pathTransportSameMapGuard = true;  // twow-repo#575 H4 (bug fix; default 1 since its acceptance unit passed, 10.11.2026; 0 = rollback): UseTransport scans a dock's vessels only on the bot's map (no read of another map's transports from this thread), 0 = as before
    bool pathTaxiCancelForm = false;  // twow-repo#575 (PATH-01 b): cancel a disallowed mount form (travel form, Ghost Wolf) before a flight, 0 = off
    bool pathRescueSkipCustomStarts = false;  // twow-repo#575 (PATH-01 E6): the quest rescue sends only goblins / high elves to their start zones, 0 = off
    // twow-repo#575 A3 step 4 M-c (OB-00 06.11.2026, IslandGuardPolicy.h): no far-move arrival on a navmesh micro-island (the
    // arrival point moves to the nearest main ground), and a bot already on one steps off it. 0 off (rollback), 1 all (default
    // since the IslandGuard A/B, ACCEPT 09.11.2026), 2 cohort B, 3 cohort A; any other value acts like 0. The other three keys:
    // island threshold (polys), vertical window of the arrival snap (yd), step-off reach (yd, 0 = no step-off).
    uint32 pathIslandGuard = 1;
    uint32 pathIslandMaxPolys = 200;
    float pathIslandSnapDz = 10.0f;
    float pathIslandStepOffYards = 7.0f;
    bool customRaceStartZones = false;  // twow-repo#575 (PATH-01 wave 0): goblins / high elves quest in their real start zones (StartZonePolicy.h), 0 = off
    bool revivePreferCorpseRun = false;  // hotfix 8.34 (#544): corpse run before the spirit-healer shortcuts
    // twow-repo#575 A3 step 4 S4-1 (AiPlayerbot.Revive.CorpseRunFirst, CorpseRunFirstPolicy.h): cohort mode 0 off / 1 all / 2 B / 3 A;
    // the reclaim at the corpse runs, the spirit healer only with a reason (no corpse, sickness, durability, loop, timeout).
    uint32 reviveCorpseRunFirst = 0;
    uint32 reviveCorpseRunFirstMaxSeconds = 600;
    uint32 reviveDelayResurrectRequest = 0;  // twow-repo#575 H3 (bug fix; code default 0 until its acceptance unit, then the flip pair): a resurrect request is kept for the next packet pass while the trigger holds one (no drop); mode 0 off / 1 all / 2 guid bit 1 set / 3 guid bit 1 clear (ResurrectDelayPolicy.h, not the CohortPolicy parity)
    // twow-repo#575 A3 step 4 S4-2 (AiPlayerbot.Rescue.RepopDeadOnly, RepopDeadOnlyPolicy.h): cohort mode 0 off / 1 all / 2 B / 3 A;
    // repop only for a dead bot; an alive bot without a usable hearthstone gets QuestRescue, else a reset.
    uint32 rescueRepopDeadOnly = 0;
    // twow-repo#752 fix A (AiPlayerbot.Rescue.StayInInstance, InstanceStayPolicy.h): cohort mode 0 off / 1 all / 2 B / 3 A;
    // an alive bot on a dungeon/raid map without a real player master gets only a reset for "move/combat long stuck".
    uint32 rescueStayInInstance = 0;
    uint32 questFirstProgressionTurnInDeathRouteCooldownSeconds = 3600;
    // twow-repo#485: a finished quest whose turn-in failed TurnInParkFailures times
    // within TurnInParkWindowSeconds is parked for TurnInParkSeconds (0 = off, the
    // old behaviour; at most 255). On, it also changes every bot's travel retries and
    // finished-quest count (aiplayerbot.conf.dist.in).
    uint32 questFirstProgressionTurnInParkFailures = 0;
    uint32 questFirstProgressionTurnInParkWindowSeconds = 3600;
    uint32 questFirstProgressionTurnInParkSeconds = 3600;
    // twow-repo#485: true = a turn-in-only request whose takers a route danger deferral
    // took (cross map, zone level, death cluster) counts as no route; false = it does not
    // (critic B1.3).
    bool questFirstProgressionTurnInParkCountsRouteDanger = false;
    // #307: quest targets on another continent wait until this level (0 = off).
    uint32 questFirstProgressionMinLevelForCrossMapQuestRoute = 10;
    bool zoneExitTurnInStallCounts = false;  // twow-repo#587 Z4: stage-1 turn-in recoveries count as turn-in failures
    // twow-repo#601 S3c: a TRAVEL stall inside TurnInNearRadius yards of the taker parks the turn-in, and a second work
    // timeout of the same turn-in does too (OB-10 rev. 2). The radius only acts with the switch; 0 = no near zone.
    bool zoneExitTurnInTravelStall = false;
    float zoneExitTurnInNearRadius = 60.0f;
    bool zoneExitTurnInTravelStallCountsCombat = false;  // twow-repo#601 3a: with TurnInTravelStall a fight no longer restarts the turn-in stall window
    // twow-repo#587 (ZONE-01): quest rescue on the right continent, stranded bots ask for it, no BG quests as targets.
    bool zoneExitRescueHomeContinent = false;
    uint32 zoneExitStrandedRescueAfter = 0;
    bool zoneExitSkipBattlegroundQuests = false;
    // twow-repo#485: true = only a route to the other continent counts for the
    // rule above; the Deeprun Tram counts as the Eastern Kingdoms and an instance
    // as the continent of its entrance. false = any other map counts (old behaviour).
    bool questFirstProgressionCrossMapContinentsOnly = false;
    uint32 freeRoomForNonSpareBots;
    uint32 loginBotsNearPlayerRange;
    std::vector<std::string> defaultLoginCriteria;
    std::vector<std::vector<std::string>> loginCriteria;

    bool jumpInBg;
    bool jumpWithPlayer;
    bool jumpFollow;
    bool jumpChase;
    bool useKnockback;
    float jumpNoCombatChance;
    float jumpMeleeInCombatChance;
    float jumpRandomChance;
    float jumpInPlaceChance;
    float jumpBackwardChance;
    float jumpHeightLimit;
    float jumpVSpeed;
    float jumpHSpeed;

    std::mutex m_logMtx;

    std::list<std::string> allowedLogFiles;
    std::list<std::string> debugFilter;

    std::unordered_map <std::string, std::pair<FILE*, bool>> logFiles;

    uint32 botCheatMask = 0;
    uint32 rndBotCheatMask = 0;
    bool cheatItemTrace = false;   // twow-repo#333 M2 shadow counter: [CheatItem] lines, log only (AiPlayerbot.CheatItem.Trace)

    std::vector<std::string> BotCheatMaskName = { "taxi", "gold", "health", "mana", "power", "item", "cooldown", "repair", "movespeed", "attackspeed", "breath", "glyph", "quest", "maxMask" };

    struct worldBuff{
        uint32 spellId;
        uint32 factionId = 0;
        uint32 classId = 0;
        uint32 specId = 0;
        uint32 minLevel = 0;
        uint32 maxLevel = 0;
        uint32 eventId = 0;
    };

    std::vector<worldBuff> worldBuffs;

    int commandServerPort;
    bool perfMonEnabled;
    bool bExplicitDbStoreSave = false;

    //LM BEGIN
    std::string llmApiEndpoint, llmApiKey, llmApiJson, llmPrePrompt, llmPreRpgPrompt, llmPrompt, llmPostPrompt, llmResponseStartPattern, llmResponseEndPattern, llmResponseDeletePattern, llmResponseSplitPattern;
    uint32 llmEnabled, llmContextLength, llmBotToBotChatChance, llmGenerationTimeout, llmMaxSimultaniousGenerations, llmRpgAIChatChance;
    uint32 llmDialogueMsPerCharacter, llmDialogueMaxDelayMs;
    bool llmGlobalContext;
    ParsedUrl llmEndPointUrl;
    std::set<uint32> llmBlockedReplyChannels;
    //LM END

    uint32 EatDrinkMinDistance = 5;
    uint32 EatDrinkMaxDistance = 1000;

    std::string GetValue(std::string name);
    void SetValue(std::string name, std::string value);

    void loadFreeAltBotAccounts();

    std::string GetTimestampStr();

    bool hasLog(std::string fileName) { return std::find(allowedLogFiles.begin(), allowedLogFiles.end(), fileName) != allowedLogFiles.end(); };
    bool openLog(std::string fileName, char const* mode = "a", bool haslog = false);
    bool isLogOpen(std::string fileName) { auto it = logFiles.find(fileName); return it != logFiles.end() && it->second.second;}
    // Writes the line verbatim. Nearly every caller here hands over text it has
    // already assembled, and a percent sign anywhere in it - a bot name, a mob
    // name, an item name - used to be read as a conversion specifier. glibc
    // printed nonsense; the Microsoft runtime aborted the server.
    void log(std::string fileName, const char* line);

    // The formatting variant, for the callers that actually pass arguments.
#if defined(__GNUC__) || defined(__clang__)
    void logf(std::string fileName, const char* format, ...)
        __attribute__((format(printf, 3, 4)));
#else
    void logf(std::string fileName, const char* format, ...);
#endif

    void logEvent(PlayerbotAI* ai, std::string eventName, std::string info1 = "", std::string info2 = "");
    void logEvent(PlayerbotAI* ai, std::string eventName, ObjectGuid guid, std::string info2);

    bool CanLogAction(PlayerbotAI* ai, std::string actionName, bool isExecute, std::string lastActionName);

private:
    void LoadTalentSpecs();
    void LoadLLMDefaultPrompts(const std::string& fileName);

    Config config;
};

#define sPlayerbotAIConfig MaNGOS::Singleton<PlayerbotAIConfig>::Instance()

