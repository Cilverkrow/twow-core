
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/playerbot.h"
#include "playerbot/PathFailPolicy.h"
#include "playerbot/StrangerReplyPolicy.h"   // twow-repo#778: StrangerReply.Seconds loader clamp
#include "playerbot/IslandGuardPolicy.h"   // twow-repo#575 A3 step 4 M-c: Path.IslandGuard loader clamps
#include "playerbot/MoveFailSuppressPolicy.h"   // twow-repo#575 F4-3: Path.MoveFailSuppress loader clamps
#include "playerbot/SharedUnreachPolicy.h"   // twow-repo#703 CoA pick 1: Path.SharedUnreach loader clamps
#include "playerbot/CorpseRunFirstPolicy.h"   // twow-repo#575 A3 step 4 S4-1: Revive.CorpseRunFirst loader clamps
#include "playerbot/LootHoldPolicy.h"   // twow-repo#575 H1: Loot.HoldTravelWhileLootable.MaxSeconds clamp
#include "playerbot/GroupDeadQuestPolicy.h"   // twow-repo#627 GRP2030: QuestGroups.Manager.DeadQuestHours clamp
#include "playerbot/KeepTogetherPolicy.h"     // twow-repo#627 keep-together: QuestGroups.Manager.KeepTogether mode check
#include "playerbot/LeadProbePolicy.h"      // twow-repo#627 H-NP1: QuestGroups.Manager.LeadReach range check
#include "playerbot/RepopDeadOnlyPolicy.h"    // twow-repo#575 A3 step 4 S4-2: Rescue.RepopDeadOnly loader clamp
#include "playerbot/InstanceStayPolicy.h"     // twow-repo#752 fix A: Rescue.StayInInstance loader clamp
#include "playerbot/DangerMemoryPolicy.h"     // twow-repo#575 A3 step 4 S4-4: Danger.Memory loader clamp
#include "playerbot/PosStuckPolicy.h"
#include "playerbot/CombatRulePolicy.h"   // A3 step 5: CombatRule.RestStartHp / RestStartMana loader clamps
#include "playerbot/TankTargetTracePolicy.h"   // twow-repo#602 T3 (CombatRule.TankTargetTrace): 1 = on, every other value = off
#include "playerbot/RoutePrecheckPolicy.h"
#include "playerbot/AreaTeamPolicy.h"
#include "playerbot/BgFillPolicy.h"
#include "playerbot/PlannerTimePolicy.h"   // A3 step 3 planner S5 (twow-repo#726): Planner.TimeTrace loader check
#include "playerbot/ShortcutPolicy.h"
#include "playerbot/ActionLogSamplePolicy.h"
#include "playerbot/DamageLogPolicy.h"   // twow-repo#653: AiPlayerbot.ActionLog.DamageSampleEvery
#include "playerbot/QuestFeasibilityPolicy.h"
#include "playerbot/LowLevelWindowPolicy.h"   // OB-10 22.11.: Grind.LowLevelWindow mode
#include "playerbot/EliteQuestPolicy.h"   // WS30-ELITE-QUEST-01: QuestElite.Defer mode and clamps
#include "playerbot/SpecPathPolicy.h"
#include "playerbot/EmergencyLadderPolicy.h"
#include "playerbot/RestGatePolicy.h"
#include "playerbot/GroupOpPolicy.h"   // BOT-12: BotGroups.OpQueue clamps
#include "playerbot/AdhocGroupPolicy.h"   // twow-repo#776 P3-AB2: BotGroups.AdHoc.SameCohort
#include "playerbot/GroupManagerPolicy.h"   // A3 step 6: BotGroups.Manager mode
#include "playerbot/GroupGatherPolicy.h"   // A3 step 6 T33-0: BotGroups.Manager.Gather
#include "playerbot/ManagerInboxPolicy.h"   // A3-GERUEST-L60 7.2.11: BotGroups.Manager.StatusSeconds clamp
#include "playerbot/SupervisorPolicy.h"   // A3 step 3: Supervisor mode
#include "playerbot/SupervisorShadow.h"   // A3 step 3 planner P-3a: SetArbiterPlanField
#include "playerbot/PlannerShadow.h"      // A3 step 3 planner P-3a: kWriteCohortMax, WriteCohortOf (the pure rules' one door)
#include "playerbot/QuestBookPolicy.h"   // A3 step 2: QuestBook mode
#include "playerbot/QuestBundlePolicy.h"   // A3 step 2 QB-B: QuestBook.BundleRadius clamp
#include "playerbot/QuestNeedPolicy.h"   // A3 step 2 H5: QuestBook.NeedPerObjective mode
#include "playerbot/ZoneKeepPolicy.h"   // twow-repo#601 R1: StartZoneMinLevel.Complete parse
#include "playerbot/LockoutPolicy.h"   // L1: BotGroups.ResetRaidsRealInviterOnly parse
#include "playerbot/LootChancePolicy.h"   // OB-00 08.11.: LootChance.GameObjectEntryFix / QuestRelation.GameObjectChanceDrops
#include "playerbot/PullSelfPolicy.h"   // twow-repo#726 PULL-SELF: Grind.PullToSelf.Radius / StepBack clamps
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include "BotLog.h"
#include "RandomPlayerbotFactory.h"
#include "AccountMgr.h"
#include "playerbot/PlayerbotFactory.h"
#include "RandomItemMgr.h"
#include "World/WorldState.h"
#include "playerbot/PlayerbotHelpMgr.h"
#include "playerbot/ActionBudgetPolicy.h"
#include "playerbot/GatheringPacePolicy.h"   // twow-repo#333 T28b: Gathering.PaceReachYards clamp
#include "playerbot/strategy/actions/CheatAction.h"

#include "playerbot/TravelMgr.h"
#include "playerbot/BotGroupPolicy.h"
#include "playerbot/PathReusePolicy.h"
#include "playerbot/StallGuardPolicy.h"
#include "playerbot/DirectTargetPolicy.h"
#include "playerbot/ProfessionTravelPolicy.h"   // P1-n ClampNearRadius
#include "playerbot/TransportBoardPolicy.h"
#include "playerbot/ConfigEchoPolicy.h"
#include "playerbot/LevelGuardPolicy.h"   // twow-repo#601 cand4 lever (ii): config clamps + the startup grid
#include "playerbot/R01CohortPolicy.h"
#include "playerbot/LosCachePolicy.h"   // twow-repo#602 (Rotation.LosCacheMs): the read's bounds
#include "playerbot/SpecRotationPolicy.h"   // twow-repo#602 ROT-01 P1 (Rotation.SpecMage / Rotation.SpecWarlock): the 0/1 clamp
#include "playerbot/RescueHubPolicy.h"   // twow-repo#575 RG-a (QuestRescue.HomeHubs): the mode clamp
#include "playerbot/QuestRescueSlotPolicy.h"   // twow-repo#703 item 1 (QuestRescue.NoTargetFreeSlot): the mode clamp
#include "playerbot/ResurrectDelayPolicy.h"   // twow-repo#575 H3 (Revive.DelayResurrectRequest): the mode clamp
#include "playerbot/RepeatableTurnInPolicy.h"   // twow-repo#716 BOT-16 (QuestTurnIn.RepeatableAutoComplete): the mode clamp
#include "playerbot/TeleHourPolicy.h"   // twow-repo#640 TELE-01 Stage B (Telemetry.Enable): 1 = on, every other value = off
#include "playerbot/DeathContextPolicy.h"   // P2 review (ActivityTrace.DeathContext): 1 = on, every other value = off
#include "playerbot/FeralStealthIdlePolicy.h"   // CLI-Deep 05911ee7 (Rotation.FeralStealthIdleDrop): the mode clamp
#include "playerbot/ArcanePowerGuardPolicy.h"   // twow-repo#602 ROT-01 (Rotation.ArcanePowerManaGuard): the 0/1 clamp, the reserve clamp
#include "playerbot/MageWarlockTriggerFixPolicy.h"   // twow-repo#602 ROT-01 (Rotation.MageWarlockTriggerFix): the 0/1 clamp
#include "playerbot/CastFunnelPolicy.h"   // twow-repo#602 ROT-01 U2 retest (Rotation.CastFunnel): the 0/1 clamp with the trace
#include "playerbot/BotCostPolicy.h"    // BOT-COST-01 (twow-repo#808, BotCostTrace): 1 = on, every other value = off

#include <iostream>
#include <numeric>
#include <iomanip>
#include <boost/algorithm/string.hpp>
#include <regex>
#include <fstream>
#include <sstream>
#include "PlayerbotLoginMgr.h"
#include "playerbot/DeferredLog.h"   // s7r: lines of a world-thread manager scope go to the bot
#include "playerbot/SupervisorShadow.h"   // twow-repo#726: SetArbiterArmLateField

std::vector<std::string> ConfigAccess::GetValues(const std::string& name) const
{
    // The original cmangos implementation iterates m_entries
    // (unordered_map populated by cmangos's own Config parser). Penqle's Config (which
    // ConfigAccess is reinterpret_cast'd onto) has a totally different layout — that
    // map doesn't exist at this offset, and iterating it segfaults.
    //
    // Bot uses GetValues for multi-value keys: LoginCriteria, WorldBuff. Both
    // downstream call sites handle an empty result by skipping the optional feature.
    // Returning empty here is safe; full multi-value parsing against Penqle's Config
    // is a future enhancement (would need to iterate the underlying ACE_Configuration_Heap
    // and pattern-match on the key prefix).
    (void)name;
    return {};
}

INSTANTIATE_SINGLETON_1(PlayerbotAIConfig);

PlayerbotAIConfig::PlayerbotAIConfig()
: enabled(false)
{
}

template <class T>
void LoadList(std::string value, T &list)
{
    list.clear();
    std::vector<std::string> ids = split(value, ',');
    for (std::vector<std::string>::iterator i = ids.begin(); i != ids.end(); i++)
    {
        std::string string = *i;
        if (string.empty())
            continue;

        uint32 id = atoi(string.c_str());

        list.push_back(id);
    }
}

template <class T>
void LoadListString(std::string value, T& list)
{
    list.clear();
    std::vector<std::string> strings = split(value, ',');
    for (std::vector<std::string>::iterator i = strings.begin(); i != strings.end(); i++)
    {
        std::string string = *i;
        if (string.empty())
            continue;

        list.push_back(string);
    }
}

inline ParsedUrl parseUrl(const std::string& url) {
    std::regex urlRegex(R"((http|https)://([^:/]+)(:([0-9]+))?(/.*)?)");
    std::smatch match;
    if (!std::regex_match(url, match, urlRegex)) {
        throw std::invalid_argument("Invalid URL format");
    }

    ParsedUrl parsed;
    parsed.hostname = match[2];
    parsed.https = match[1] == "https";
    parsed.port = parsed.https ? 443 : (match[4].length() ? std::stoi(match[4]) : 80);
    parsed.path = match[5].length() ? match[5] : std::string("/");
    return parsed;
}

// twow-repo#601 R01 v4 (S1Cohort / S3Cohort): does the S1 / S3 key group act for this bot (R01CohortPolicy.h)?
bool PlayerbotAIConfig::S1For(uint32 guidLow) const
{
    return ai::r01_cohort::Applies(questFirstProgressionS1Cohort, guidLow);
}

bool PlayerbotAIConfig::S3For(uint32 guidLow) const
{
    return ai::r01_cohort::Applies(questFirstProgressionS3Cohort, guidLow);
}

// QFEAS-C (OB-10 05.12.2026): QuestFeasibility.Cohort, the same r01 rule (other values: no bot).
bool PlayerbotAIConfig::FeasibilityFor(uint32 guidLow) const
{
    return ai::r01_cohort::Applies(questFeasibilityCohort, guidLow);
}

bool PlayerbotAIConfig::Initialize()
{
    // twow-repo#594 / P3-b: the direct targets are built on the first call only (the boot); a reload calls this again.
    ai::direct_targets::NoteInitialize();

    sLog.outString("Initializing AI Playerbot by ike3, based on the original Playerbot by blueboy");

    // The path used to be fixed at build time - SYSCONFDIR "aiplayerbot.conf" -
    // so a server run from anywhere other than the prefix it was configured with
    // could not find its bot settings, and the module switched itself off with a
    // message that names a file but not where it looked for it. Three places are
    // tried now, most explicit first: a path given in mangosd.conf, then next to
    // whichever mangosd.conf is actually in use, then the compiled-in default.
    std::string botConfigFile = sConfig.GetStringDefault("AiPlayerbot.ConfigFile", "");

    if (botConfigFile.empty())
    {
        std::string const mainConfig = sConfig.GetFilename();
        size_t const slash = mainConfig.find_last_of("/\\");
        if (slash != std::string::npos)
            botConfigFile = mainConfig.substr(0, slash + 1) + "aiplayerbot.conf";
    }

    if (botConfigFile.empty() || !config.SetSource(botConfigFile, "PlayerBots_"))
    {
        if (!config.SetSource(_D_AIPLAYERBOT_CONFIG, "PlayerBots_"))
        {
            sLog.outString("AI Playerbot is Disabled. No configuration file at %s%s%s.",
                botConfigFile.empty() ? "" : botConfigFile.c_str(),
                botConfigFile.empty() ? "" : " or ",
                _D_AIPLAYERBOT_CONFIG.c_str());
            return false;
        }
    }

    sLog.outString("Bot configuration read from %s.", config.GetFilename().c_str());

    enabled = config.GetBoolDefault("AiPlayerbot.Enabled", false);
    if (!enabled)
    {
        sLog.outString("AI Playerbot is Disabled in aiplayerbot.conf");
        return false;
    }

    // The bots path through mmaps unconditionally: WorldPosition::ClosestCorrectPoint
    // asserts on the navmesh query rather than falling back the way the core does
    // (GridMap.cpp gates its navmesh use, which is why mmap.enabled = 0 works for
    // everything else). With mmap.enabled = 0 the worldserver therefore gets all the
    // way through DBC, template and vendor loading and then dies at world load on
    // "query && query->getAttachedNavMesh()" - an abort that names neither mmaps nor
    // the setting that caused it. Refuse here instead, where the operator can still
    // read which two keys disagree. Config is safe to read at this point:
    // World::SetInitialWorldSettings() runs LoadConfigSettings() (which sets
    // CONFIG_BOOL_MMAP_ENABLED from mmap.enabled) long before it calls
    // InitPlayerbotsAtStartup(), our only caller.
    if (!sWorld.getConfig(CONFIG_BOOL_MMAP_ENABLED))
    {
        sLog.outError("AiPlayerbot.Enabled = 1 requires mmap.enabled = 1, but mmap.enabled is 0.");
        sLog.outError("The bots need movement maps to path; with them off the world aborts later");
        sLog.outError("in startup on 'query && query->getAttachedNavMesh()' instead of running.");
        sLog.outError("Set mmap.enabled = 1 in mangosd.conf and install the generated mmaps into");
        sLog.outError("DataDir, or set AiPlayerbot.Enabled = 0 in aiplayerbot.conf to run without bots.");
        Log::WaitBeforeContinueIfNeed();
        exit(1);
    }

    ConfigAccess* configA = reinterpret_cast<ConfigAccess*>(&config);

    BarGoLink::SetOutputState(config.GetBoolDefault("AiPlayerbot.ShowProgressBars", true));
    globalCoolDown = (uint32) config.GetIntDefault("AiPlayerbot.GlobalCooldown", 500);
    maxWaitForMove = config.GetIntDefault("AiPlayerbot.MaxWaitForMove", 3000);
    expireActionTime = config.GetIntDefault("AiPlayerbot.ExpireActionTime", 5000);
    dispelAuraDuration = config.GetIntDefault("AiPlayerbot.DispelAuraDuration", 2000);
    reactDelay = (uint32) config.GetIntDefault("AiPlayerbot.ReactDelay", 100);
    passiveDelay = (uint32) config.GetIntDefault("AiPlayerbot.PassiveDelay", 4000);
    repeatDelay = (uint32) config.GetIntDefault("AiPlayerbot.RepeatDelay", 5000);
    errorDelay = (uint32) config.GetIntDefault("AiPlayerbot.ErrorDelay", 5000);
    rpgDelay = (uint32) config.GetIntDefault("AiPlayerbot.RpgDelay", 3000);
    sitDelay = (uint32) config.GetIntDefault("AiPlayerbot.SitDelay", 30000);
    returnDelay = (uint32) config.GetIntDefault("AiPlayerbot.ReturnDelay", 7000);
    lootDelay = (uint32)config.GetIntDefault("AiPlayerbot.LootDelayDelay", 750);

    farDistance = config.GetFloatDefault("AiPlayerbot.FarDistance", 20.0f);
    sightDistance = config.GetFloatDefault("AiPlayerbot.SightDistance", 75.0f);
    spellDistance = config.GetFloatDefault("AiPlayerbot.SpellDistance", 25.0f);
    shootDistance = config.GetFloatDefault("AiPlayerbot.ShootDistance", 25.0f);
    // 125 was three times the reach of any heal in this expansion, and it fed
    // target selection, the out-of-range trigger and the approach action alike -
    // so a healer sixty yards away believed it was in position, never closed the
    // gap, and every cast failed.
    healDistance = config.GetFloatDefault("AiPlayerbot.HealDistance", 30.0f);
    healDistanceBg = config.GetFloatDefault("AiPlayerbot.HealDistanceBg", 25.0f);
    reactDistance = config.GetFloatDefault("AiPlayerbot.ReactDistance", 150.0f);
    maxAlternateGraveyardDistance = std::max(0.0f, config.GetFloatDefault("AiPlayerbot.MaxAlternateGraveyardDistance", 2500.0f));
    grindDistance = config.GetFloatDefault("AiPlayerbot.GrindDistance", 75.0f);
    aggroDistance = config.GetFloatDefault("AiPlayerbot.AggroDistance", 22.0f);
    lootDistance = config.GetFloatDefault("AiPlayerbot.LootDistance", 25.0f);
    groupMemberLootDistance = config.GetFloatDefault("AiPlayerbot.GroupMemberLootDistance", 15.0f);
    groupMemberLootDistanceWithActiveMaster = config.GetFloatDefault("AiPlayerbot.GroupMemberLootDistanceWithActiveMaster", 10.0f);
    professionUseClearCorpseForSkinning = config.GetBoolDefault("AiPlayerbot.ProfessionUse.ClearCorpseForSkinning", false);
    gatheringDistance = config.GetFloatDefault("AiPlayerbot.GatheringDistance", 15.0f);
    groupMemberGatheringDistance = config.GetFloatDefault("AiPlayerbot.GroupMemberGatheringDistance", 10.0f);
    groupMemberGatheringDistanceWithActiveMaster = config.GetFloatDefault("AiPlayerbot.GroupMemberGatheringDistanceWithActiveMaster", 5.0f);
    fleeDistance = config.GetFloatDefault("AiPlayerbot.FleeDistance", 8.0f);
    tooCloseDistance = config.GetFloatDefault("AiPlayerbot.TooCloseDistance", 5.0f);
    meleeDistance = config.GetFloatDefault("AiPlayerbot.MeleeDistance", 1.5f);
    followDistance = config.GetFloatDefault("AiPlayerbot.FollowDistance", 1.5f);
    raidFollowDistance = config.GetFloatDefault("AiPlayerbot.RaidFollowDistance", 5.0f);
    wanderMinDistance = config.GetFloatDefault("AiPlayerbot.WanderMinDistance", 5.0f);
    wanderMaxDistance = config.GetFloatDefault("AiPlayerbot.WanderMaxDistance", 50.0f);
    whisperDistance = config.GetFloatDefault("AiPlayerbot.WhisperDistance", 6000.0f);
    contactDistance = config.GetFloatDefault("AiPlayerbot.ContactDistance", 0.5f);
    aoeRadius = config.GetFloatDefault("AiPlayerbot.AoeRadius", 5.0f);
    rpgDistance = config.GetFloatDefault("AiPlayerbot.RpgDistance", 80.0f);
    proximityDistance = config.GetFloatDefault("AiPlayerbot.ProximityDistance", 20.0f);
    walkDistance = config.GetFloatDefault("AiPlayerbot.WalkDistance", 5.0f);

    criticalHealth = config.GetIntDefault("AiPlayerbot.CriticalHealth", 20);
    lowHealth = config.GetIntDefault("AiPlayerbot.LowHealth", 50);
    mediumHealth = config.GetIntDefault("AiPlayerbot.MediumHealth", 70);
    almostFullHealth = config.GetIntDefault("AiPlayerbot.AlmostFullHealth", 90);
    lowMana = config.GetIntDefault("AiPlayerbot.LowMana", 15);
    mediumMana = config.GetIntDefault("AiPlayerbot.MediumMana", 40);

    randomGearMaxLevel = config.GetIntDefault("AiPlayerbot.RandomGearMaxLevel", 500);
    randomGearMaxDiff = config.GetIntDefault("AiPlayerbot.RandomGearMaxDiff", 9);
    randomGearUpgradeEnabled = config.GetBoolDefault("AiPlayerbot.RandomGearUpgradeEnabled", true);
    randomGearTabards = config.GetBoolDefault("AiPlayerbot.RandomGearTabards", false);
    randomGearTabardsChance = config.GetFloatDefault("AiPlayerbot.RandomGearTabardsChance", 0.1f);
    randomGearTabardsReplaceGuild = config.GetBoolDefault("AiPlayerbot.RandomGearTabardsReplaceGuild", false);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.RandomGearBlacklist", ""), randomGearBlacklist);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.RandomGearWhitelist", ""), randomGearWhitelist);
    randomGearProgression = config.GetBoolDefault("AiPlayerbot.RandomGearProgression", true);
    randomGearLoweringChance = config.GetFloatDefault("AiPlayerbot.RandomGearLoweringChance", 0.15f);
    randomBotMaxLevelChance = config.GetFloatDefault("AiPlayerbot.RandomBotMaxLevelChance", 0.15f);
    randomBotRaceVariantChance = config.GetFloatDefault("AiPlayerbot.RandomBotRaceVariantChance", 0.10f);
    rollBadItemsWithPlayer = config.GetBoolDefault("AiPlayerbot.RollBadItemsWithPlayer", false);
    lootRollRoleAware = config.GetBoolDefault("AiPlayerbot.LootRoll.RoleAware", false);
    lootRollTrace = config.GetBoolDefault("AiPlayerbot.LootRoll.Trace", false);
    vendorGearEnabled = config.GetBoolDefault("AiPlayerbot.VendorGear.Enabled", false);
    vendorGearMaxLevel = (uint32)config.GetIntDefault("AiPlayerbot.VendorGear.MaxLevel", 30);
    vendorGearMaxSpendPercent = (uint32)config.GetIntDefault("AiPlayerbot.VendorGear.MaxSpendPercent", 50);
    vendorGearReserveCopper = (uint32)config.GetIntDefault("AiPlayerbot.VendorGear.ReserveCopper", 0);
    vendorGearCooldownSeconds = (uint32)config.GetIntDefault("AiPlayerbot.VendorGear.CooldownSeconds", 600);
    vendorGearTrace = config.GetBoolDefault("AiPlayerbot.VendorGear.Trace", false);
    hunterAmmoTiers = ai::ammo_stock::ParseTiers(config.GetStringDefault("AiPlayerbot.HunterAmmoTiers", ""));
    hunterAmmoFillQuiver = config.GetBoolDefault("AiPlayerbot.HunterAmmoFillQuiver", false);
    thrownMaxCount = (uint32)config.GetIntDefault("AiPlayerbot.ThrownMaxCount", 0);
    thrownUsageFix = config.GetIntDefault("AiPlayerbot.ThrownUsageFix", 1);
    if (thrownUsageFix > 2)
        thrownUsageFix = 1;
    randomBotRpgChance = config.GetFloatDefault("AiPlayerbot.RandomBotRpgChance", 0.35f);
    usePotionChance = config.GetFloatDefault("AiPlayerbot.UsePotionChance", 1.0f);
    potionFindBySpell = config.GetIntDefault("AiPlayerbot.PotionFind.BySpell", 1);
    if (potionFindBySpell > 3)
        potionFindBySpell = 0;
    attackEmoteChance = config.GetFloatDefault("AiPlayerbot.AttackEmoteChance", 0.0f);

    jumpNoCombatChance = config.GetFloatDefault("AiPlayerbot.JumpNoCombatChance", 0.5f);
    jumpMeleeInCombatChance = config.GetFloatDefault("AiPlayerbot.JumpMeleeInCombatChance", 0.5f);
    jumpRandomChance = config.GetFloatDefault("AiPlayerbot.JumpRandomChance", 0.20f);
    jumpInPlaceChance = config.GetFloatDefault("AiPlayerbot.JumpInPlaceChance", 0.50f);
    jumpBackwardChance = config.GetFloatDefault("AiPlayerbot.JumpBackwardChance", 0.10f);
    jumpHeightLimit = config.GetFloatDefault("AiPlayerbot.JumpHeightLimit", 60.f);
    jumpVSpeed = config.GetFloatDefault("AiPlayerbot.JumpVSpeed", 7.96f);
    jumpHSpeed = config.GetFloatDefault("AiPlayerbot.JumpHSpeed", 7.0f);
    jumpInBg = config.GetBoolDefault("AiPlayerbot.JumpInBg", false);
    jumpWithPlayer = config.GetBoolDefault("AiPlayerbot.JumpWithPlayer", false);
    jumpFollow = config.GetBoolDefault("AiPlayerbot.JumpFollow", true);
    jumpChase = config.GetBoolDefault("AiPlayerbot.JumpChase", true);
    useKnockback = config.GetBoolDefault("AiPlayerbot.UseKnockback", true);

    iterationsPerTick = config.GetIntDefault("AiPlayerbot.IterationsPerTick", 100);

    allowGuildBots = config.GetBoolDefault("AiPlayerbot.AllowGuildBots", true);
    allowMultiAccountAltBots = config.GetBoolDefault("AiPlayerbot.AllowMultiAccountAltBots", true);

    randomBotMapsAsString = config.GetStringDefault("AiPlayerbot.RandomBotMaps", "0,1,530,571");
    LoadList<std::vector<uint32> >(randomBotMapsAsString, randomBotMaps);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.RandomBotQuestItems", "6948,5175,5176,5177,5178,16309,12382,13704,11000,22754"), randomBotQuestItems);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.RandomBotSpellIds", "54197"), randomBotSpellIds);
	LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.PvpProhibitedZoneIds", "2255,656,2361,2362,2363,976,35,2268,3425,392,541,1446,3828,3712,3738,3565,3539,3623,4152,3988,4658,4284,4418,4436,4275,4323"), pvpProhibitedZoneIds);

#ifndef MANGOSBOT_ZERO
    // disable pvp near dark portal if event is active
    if (sWorldState.GetExpansion() == EXPANSION_NONE)
        pvpProhibitedZoneIds.insert(pvpProhibitedZoneIds.begin(), 72);
#endif

    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.RandomBotQuestIds", "7848,3802,5505,6502,7761,9378"), randomBotQuestIds);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.ImmuneSpellIds", ""), immuneSpellIds);

    botAutologin = BotAutoLogin(config.GetIntDefault("AiPlayerbot.BotAutologin", 0));
    randomBotAutologin = config.GetBoolDefault("AiPlayerbot.RandomBotAutologin", true);
    randomBotAutoCreate = config.GetBoolDefault("AiPlayerbot.RandomBotAutoCreate", true);
    minRandomBots = config.GetIntDefault("AiPlayerbot.MinRandomBots", 50);
    maxRandomBots = config.GetIntDefault("AiPlayerbot.MaxRandomBots", 200);
    randomBotUpdateInterval = config.GetIntDefault("AiPlayerbot.RandomBotUpdateInterval", 1 * 1000);
    randomBotCountChangeMinInterval = config.GetIntDefault("AiPlayerbot.RandomBotCountChangeMinInterval", 1 * 1800);
    randomBotCountChangeMaxInterval = config.GetIntDefault("AiPlayerbot.RandomBotCountChangeMaxInterval", 2 * 3600);
    randomBotTimedLogout = config.GetBoolDefault("AiPlayerbot.RandomBotTimedLogout", true);
    randomBotTimedOffline = config.GetBoolDefault("AiPlayerbot.RandomBotTimedOffline", false);
    minRandomBotInWorldTime = config.GetIntDefault("AiPlayerbot.MinRandomBotInWorldTime", 1 * 1800);
    maxRandomBotInWorldTime = config.GetIntDefault("AiPlayerbot.MaxRandomBotInWorldTime", 6 * 3600);
    minRandomBotRandomizeTime = config.GetIntDefault("AiPlayerbot.MinRandomBotRandomizeTime", 6 * 3600);
    maxRandomBotRandomizeTime = config.GetIntDefault("AiPlayerbot.MaxRandomRandomizeTime", 24 * 3600);
    minRandomBotChangeStrategyTime = config.GetIntDefault("AiPlayerbot.MinRandomBotChangeStrategyTime", 1800);
    maxRandomBotChangeStrategyTime = config.GetIntDefault("AiPlayerbot.MaxRandomBotChangeStrategyTime", 2 * 3600);
    minRandomBotReviveTime = config.GetIntDefault("AiPlayerbot.MinRandomBotReviveTime", 60);
    maxRandomBotReviveTime = config.GetIntDefault("AiPlayerbot.MaxRandomReviveTime", 300);
    enableRandomTeleports = config.GetBoolDefault("AiPlayerbot.EnableRandomTeleports", true);

    // While nobody real is waiting, bots keep at most this many instances of one
    // battleground type and bracket running. Was hardcoded to 1.
    bgMaxInstancesPerBracket = config.GetIntDefault("AiPlayerbot.BgMaxInstancesPerBracket", 1);

    // "bgTypeId:botsPerTeam", comma separated. 1 Alterac, 2 Warsong, 3 Arathi,
    // 4 arena, 5 Sunnyglade on this realm - check battleground_template before
    // copying these numbers anywhere else.
    {
        std::string caps = config.GetStringDefault("AiPlayerbot.BgBotTeamCap", "");
        std::stringstream ss(caps);
        std::string pair;
        while (std::getline(ss, pair, ','))
        {
            const size_t colon = pair.find(':');
            if (colon == std::string::npos)
                continue;

            try
            {
                bgBotTeamCap[std::stoul(pair.substr(0, colon))] = std::stoul(pair.substr(colon + 1));
            }
            catch (const std::exception&)
            {
                sLog.outError("AiPlayerbot.BgBotTeamCap: cannot read '%s'", pair.c_str());
            }
        }
    }

    // Comma separated character names. A pinned bot is kept logged in and is
    // exempt from the random relocation the manager applies to everyone else,
    // so its run can be followed from one level to the next.
    {
        std::string names = config.GetStringDefault("AiPlayerbot.PinnedBots", "");
        std::stringstream ss(names);
        std::string name;
        while (std::getline(ss, name, ','))
        {
            size_t b = name.find_first_not_of(" 	");
            size_t e = name.find_last_not_of(" 	");
            if (b != std::string::npos)
                pinnedBotNames.push_back(name.substr(b, e - b + 1));
        }
    }
    enableMinimalMove = config.GetBoolDefault("AiPlayerbot.EnableMinimalMove", true);
    
    randomBotTeleportDistance = config.GetIntDefault("AiPlayerbot.RandomBotTeleportDistance", 1000);
    transportTeleportType = config.GetIntDefault("AiPlayerbot.TransportTeleportType", 2);
    randomBotTeleportNearPlayer = config.GetBoolDefault("AiPlayerbot.RandomBotTeleportNearPlayer", false);
    randomBotTeleportNearPlayerMaxAmount = config.GetIntDefault("AiPlayerbot.RandomBotTeleportNearPlayerMaxAmount", 0);
    randomBotTeleportNearPlayerMaxAmountRadius = config.GetFloatDefault("AiPlayerbot.RandomBotTeleportNearPlayerMaxAmountRadius", 0.0f);
    randomBotTeleportMinInterval = config.GetIntDefault("AiPlayerbot.RandomBotTeleportTeleportMinInterval", 2 * 3600);
    randomBotTeleportMaxInterval = config.GetIntDefault("AiPlayerbot.RandomBotTeleportTeleportMaxInterval", 48 * 3600);
    randomBotsMaxLoginsPerInterval = config.GetIntDefault("AiPlayerbot.RandomBotsMaxLoginsPerInterval", 10);
    randomBotsPerInterval = config.GetIntDefault("AiPlayerbot.RandomBotsPerInterval", 0);
    minRandomBotsPriceChangeInterval = config.GetIntDefault("AiPlayerbot.MinRandomBotsPriceChangeInterval", 2 * 3600);
    maxRandomBotsPriceChangeInterval = config.GetIntDefault("AiPlayerbot.MaxRandomBotsPriceChangeInterval", 48 * 3600);
    //Auction house settings
    shouldQueryAHListingsOutsideOfAH = config.GetBoolDefault("AiPlayerbot.ShouldQueryAHListingsOutsideOfAH", true);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.AhOverVendorItemIds", ""), ahOverVendorItemIds);
    LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.VendorOverAHItemIds", ""), vendorOverAHItemIds);
    botCheckAllAuctionListings = config.GetBoolDefault("AiPlayerbot.BotCheckAllAuctionListings", false);
    botsSaveEpics = config.GetBoolDefault("AiPlayerbot.BotsSaveEpics", true);
    //
    randomBotJoinLfg = config.GetBoolDefault("AiPlayerbot.RandomBotJoinLfg", true);
    logRandomBotJoinLfg = config.GetBoolDefault("AiPlayerbot.LogRandomBotJoinLfg", false);
    randomBotJoinBG = config.GetBoolDefault("AiPlayerbot.RandomBotJoinBG", true);
    randomBotAutoJoinBG = config.GetBoolDefault("AiPlayerbot.RandomBotAutoJoinBG", false);
    // twow-repo#517 stage a: roster bots fill a battleground a real player queues for. Restart-only.
    bgEnable = config.GetBoolDefault("AiPlayerbot.BG.Enable", false);
    bgPlayerFill = config.GetBoolDefault("AiPlayerbot.BG.PlayerFill", false);
    // Negative values read as 0: MaxConcurrent -1 must not wrap to "no cap" (fail closed), CheckIntervalSeconds -1 is the default.
    bgMaxConcurrent = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.MaxConcurrent", 0)));
    bgCheckIntervalSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.CheckIntervalSeconds", 0)));
    bgTrace = config.GetBoolDefault("AiPlayerbot.BG.Trace", false);
    // twow-repo#517 stage b. Restart-only; negative seconds read as 0 (the default).
    bgSlotRelease = config.GetBoolDefault("AiPlayerbot.BG.SlotRelease", false);
    bgSlotReleaseWaitSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.SlotReleaseWaitSeconds", 0)));
    bgBotOnlyGraceSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.BotOnlyGraceSeconds", 0)));
    // Default on (OB-20); only "1", "true" or "yes" switch it on when set, anything else (also negative) is off.
    bgBotOnlyCleanup = config.GetBoolDefault("AiPlayerbot.BG.BotOnlyCleanup", true);
    // twow-repo#517 stage c. Restart-only; negative numbers read as 0 (the default, or off).
    bgAnnounce = config.GetBoolDefault("AiPlayerbot.BG.Announce", false);
    bgAnnounceIntervalMinutes = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.Announce.IntervalMinutes", 0)));
    bgMaxBotBGPerBracket = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.MaxBotBGPerBracket", 0)));
    bgBotOnlyHonorRate = config.GetFloatDefault("AiPlayerbot.BG.BotOnlyHonorRate", 1.0f);
    bgAnnounceMode = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.Announce.Mode", 0)));
    bgAnnounceDelaySeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.Announce.DelaySeconds", 0)));
    bgAnnounceBotCooldownMinutes = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.Announce.BotCooldownMinutes", 0)));
    bgAnnounceMaxPerHour = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BG.Announce.MaxPerHour", 0)));
    // Review c4: below 2 (one line per faction) no announcement fits, so 1 counts as 0 - no line, no bot-own battleground.
    if (bgAnnounceMaxPerHour && !ai::bgfill::AnnounceMaxPerHour(bgAnnounceMaxPerHour))
        sLog.outError("[BGAnnounceCfg] state=maxperhour_clamp value=%u used=0 (an announcement needs room for %u lines, one per faction)",
            bgAnnounceMaxPerHour, ai::bgfill::AnnounceMinLines);
    bgAnnounceMaxPerHour = ai::bgfill::AnnounceMaxPerHour(bgAnnounceMaxPerHour);
    // Owner Q2 (17.10.): every announcement line names the bracket's level range; a %lvl in a line always gets it.
    bgAnnounceShowLevelRange = config.GetBoolDefault("AiPlayerbot.BG.Announce.ShowLevelRange", false);
    // The text pools (D3): per faction a generic key and one per battleground (index = the queue type), each empty = its
    // built-in pool. A line outside printable ASCII or too long is dropped here, with a warning; a set key left with no
    // line at all falls back to its built-in pool (review c2: no faction pool may end up empty, which would make an
    // announcement one-sided). The warning has its own prefix, so [BGAnnounce] counts announcements only.
    {
        char const* const teamKeys[2] = { "Alliance", "Horde" };
        char const* const typeKeys[4] = { "", ".AV", ".WSG", ".AB" };
        for (uint32 team = 0; team < 2; ++team)
        {
            for (uint32 type = 0; type < 4; ++type)
            {
                std::string const key = std::string("AiPlayerbot.BG.Announce.Text.") + teamKeys[team] + typeKeys[type];
                std::string text = config.GetStringDefault(key, "");
                if (text.empty())
                    text = ai::bgfill::BuiltInAnnouncePool(team, type);
                uint32 dropped = 0;
                bgAnnounceText[team][type] = ai::bgfill::ParseAnnouncePool(text, dropped);
                bool const fallback = bgAnnounceText[team][type].empty();
                if (fallback)
                {
                    uint32 builtInDropped = 0;
                    bgAnnounceText[team][type] = ai::bgfill::ParseAnnouncePool(ai::bgfill::BuiltInAnnouncePool(team, type), builtInDropped);
                }
                if (dropped || fallback)
                    sLog.outError("[BGAnnounceCfg] state=pool_drop key=%s dropped=%u fallback=%s (printable ASCII only, at most %u bytes with the battleground name and the level range, at most %u lines)",
                        key.c_str(), dropped, fallback ? "builtin" : "none", ai::bgfill::MaxAnnounceLineBytes, ai::bgfill::MaxAnnouncePoolLines);
            }
        }
    }
    logInGroupOnly = config.GetBoolDefault("AiPlayerbot.LogInGroupOnly", true);
    logValuesPerTick = config.GetBoolDefault("AiPlayerbot.LogValuesPerTick", false);
    fleeingEnabled = config.GetBoolDefault("AiPlayerbot.FleeingEnabled", true);
    summonAtInnkeepersEnabled = config.GetBoolDefault("AiPlayerbot.SummonAtInnkeepersEnabled", true);
    randomBotMinLevel = config.GetIntDefault("AiPlayerbot.RandomBotMinLevel", 1);
    randomBotMaxLevel = config.GetIntDefault("AiPlayerbot.RandomBotMaxLevel", 255);
    randomBotTeleLevel = config.GetIntDefault("AiPlayerbot.RandomBotTeleLevel", 5);
    openGoSpell = config.GetIntDefault("AiPlayerbot.OpenGoSpell", 6477);

    randomChangeMultiplier = config.GetFloatDefault("AiPlayerbot.RandomChangeMultiplier", 1.0);

    randomBotCombatStrategies = config.GetStringDefault("AiPlayerbot.RandomBotCombatStrategies", "-threat,+custom::say");
    randomBotNonCombatStrategies = config.GetStringDefault("AiPlayerbot.RandomBotNonCombatStrategies", "+custom::say");
    randomBotReactStrategies = config.GetStringDefault("AiPlayerbot.RandomBotReactStrategies", "");
    randomBotDeadStrategies = config.GetStringDefault("AiPlayerbot.RandomBotDeadStrategies", "");
    combatStrategies = config.GetStringDefault("AiPlayerbot.CombatStrategies", "");
    nonCombatStrategies = config.GetStringDefault("AiPlayerbot.NonCombatStrategies", "+return,+delayed roll");
    reactStrategies = config.GetStringDefault("AiPlayerbot.ReactStrategies", "");
    deadStrategies = config.GetStringDefault("AiPlayerbot.DeadStrategies", "");

    commandPrefix = config.GetStringDefault("AiPlayerbot.CommandPrefix", "");
    commandSeparator = config.GetStringDefault("AiPlayerbot.CommandSeparator", "\\\\");

    commandServerPort = config.GetIntDefault("AiPlayerbot.CommandServerPort", 0);
    perfMonEnabled = config.GetBoolDefault("AiPlayerbot.PerfMonEnabled", false);
    bExplicitDbStoreSave = config.GetBoolDefault("AiPlayerbot.ExplicitDbStoreSave", false);

    randomBotLoginWithPlayer = config.GetBoolDefault("AiPlayerbot.RandomBotLoginWithPlayer", false);
    asyncBotLogin = config.GetBoolDefault("AiPlayerbot.AsyncBotLogin", false);
    persistentActiveRosterEnabled = config.GetBoolDefault("AiPlayerbot.PersistentActiveRoster.Enabled", false);
    parkHideFromBots = config.GetBoolDefault("AiPlayerbot.Park.HideFromBots", false);
    buffRealPlayerStyle = config.GetBoolDefault("AiPlayerbot.Buff.RealPlayerStyle", false);
    buffStrangerCooldownSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Buff.StrangerCooldownSeconds", 900)));
    lootGroupQuestLoot = config.GetBoolDefault("AiPlayerbot.Loot.GroupQuestLoot", false);   // twow-repo#780
    lootGroupQuestLootBotLeader = config.GetBoolDefault("AiPlayerbot.Loot.GroupQuestLoot.BotLeader", false);   // twow-repo#627 GRP2030
    lootHoldTravelWhileLootable = config.GetBoolDefault("AiPlayerbot.Loot.HoldTravelWhileLootable", false);   // twow-repo#575 H1
    lootHoldTravelWhileLootableMaxSeconds = ai::loot_hold::ClampMaxSeconds(config.GetIntDefault("AiPlayerbot.Loot.HoldTravelWhileLootable.MaxSeconds", int(ai::loot_hold::DefaultMaxSeconds)));   // twow-repo#575 H1
    lootMoveGiveUp = config.GetIntDefault("AiPlayerbot.Loot.MoveGiveUp", 1);   // twow-repo#703 item 3 (default 1 since 703H u3 ADOPT; 0 = rollback)
    if (lootMoveGiveUp > 3)
    {
        sLog.outError("[LootGiveUp] config key=Loot.MoveGiveUp value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", lootMoveGiveUp);
        lootMoveGiveUp = 0;
    }
    lootRoleWeights = std::min<uint32>(2, uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Loot.RoleWeights", 0))));
    lootFeralFixedSpec = config.GetBoolDefault("AiPlayerbot.Loot.FeralFixedSpec", true);
    // OB-00 08.11.2026 (bug fix: code default 1, 0 = rollback, an unknown value = 1): "loot chance" of a game object
    // (LootChancePolicy.h). The lever QuestRelation.GameObjectChanceDrops keeps the quest relation rule (default 0, an unknown
    // value = 0).
    lootChanceGameObjectEntryFix = ai::loot_chance::FixOn(config.GetIntDefault("AiPlayerbot.LootChance.GameObjectEntryFix", 1)) ? 1 : 0;
    questRelationGameObjectChanceDrops = ai::loot_chance::ChanceDropsOn(config.GetIntDefault("AiPlayerbot.QuestRelation.GameObjectChanceDrops", 0)) ? 1 : 0;
    equipKeepWeaponsUnlessUpgrade = config.GetBoolDefault("AiPlayerbot.Equip.KeepWeaponsUnlessUpgrade", false);
    equipAfterRollWon = config.GetBoolDefault("AiPlayerbot.Equip.AfterRollWon", false);   // twow-repo#341 (owner repro 25.10.)
    parkCellSourceStats = config.GetBoolDefault("AiPlayerbot.Park.CellSourceStats", false);
    parkCellSourceKinds = config.GetBoolDefault("AiPlayerbot.Park.CellSourceKinds", false);
    parkMaxPerInn = config.GetIntDefault("AiPlayerbot.Park.MaxPerInn", 0);
    parkMaxPerCity = config.GetIntDefault("AiPlayerbot.Park.MaxPerCity", 0);
    parkQuiet = config.GetBoolDefault("AiPlayerbot.Park.Quiet", false);
    parkQuietIdleEmoteSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Park.QuietIdleEmoteSeconds", 600)));
    parkPersist = config.GetBoolDefault("AiPlayerbot.Park.Persist", false);
    parkSeats = config.GetBoolDefault("AiPlayerbot.Park.Seats", true);
    parkPlayerCommand = config.GetBoolDefault("AiPlayerbot.Park.PlayerCommand.Enable", false);
    worldBotsTrace = config.GetBoolDefault("AiPlayerbot.WorldBotsTrace", false);
    activityTrace = config.GetBoolDefault("AiPlayerbot.ActivityTrace", false);   // twow-repo#601 R01 L1
    // P2 review 282711fa section 3 (OB-10 e8ed76b9; log only, default 0): fail closed, 1 = on, every other value = off.
    activityTraceDeathContext = ai::death_context::Enabled(config.GetIntDefault("AiPlayerbot.ActivityTrace.DeathContext", 0));
    if (int32 const deathContext = config.GetIntDefault("AiPlayerbot.ActivityTrace.DeathContext", 0); deathContext != 0 && !activityTraceDeathContext)
        sLog.outError("[DeathContext] config key=ActivityTrace.DeathContext value=%d result=0 (0 off, 1 on)", deathContext);
    activityTraceStuckDetail = config.GetBoolDefault("AiPlayerbot.ActivityTrace.StuckDetail", false);   // twow-repo#601 (OB-00 26.10.2026)
    activityTraceStuckReason = config.GetBoolDefault("AiPlayerbot.ActivityTrace.StuckReason", false);   // A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; log only, default 0)
    activityTraceIdleDetail = config.GetBoolDefault("AiPlayerbot.ActivityTrace.IdleDetail", false);   // twow-repo#601 (OB-00 28.10.2026)
    activityTraceGrindIdleDetail = config.GetBoolDefault("AiPlayerbot.ActivityTrace.GrindIdleDetail", false);   // twow-repo#601 (OB-00 20.11.2026)
    activityTraceTurnIn = config.GetBoolDefault("AiPlayerbot.ActivityTrace.TurnIn", false);   // twow-repo#601 (OB-00 04.12.2026; log only)
    // twow-repo#640 TELE-01 Stage B (OB-00 28.11.2026): 1 = on; 0 and every other value = off (TeleHourPolicy.h Enabled)
    telemetryEnable = ai::tele_hour::Enabled(config.GetIntDefault("AiPlayerbot.Telemetry.Enable", 0));
    botUpdateTrace = config.GetBoolDefault("AiPlayerbot.BotUpdateTrace", false);
    // twow-repo#597 (TICK-01): log-only extensions of [BotUpdateSlow] and [WorldBots], default 0.
    botUpdateTraceTick = config.GetBoolDefault("AiPlayerbot.BotUpdateTraceTick", false);
    botUpdateTraceCohort = config.GetBoolDefault("AiPlayerbot.BotUpdateTraceCohort", false);   // A3 step 0 (e), twow-repo#601
    // BOT-COST-01 (twow-repo#808, log only, default 0): fail closed (1 = on, every other value off). It reuses the BotUpdateTrace
    // clock, so without BotUpdateTrace = 1 it is inert: off, logged here, echoed as 0.
    botCostTrace = ai::bot_cost::Enabled(config.GetIntDefault("AiPlayerbot.BotCostTrace", 0));
    if (int32 const costTrace = config.GetIntDefault("AiPlayerbot.BotCostTrace", 0); costTrace != 0 && !botCostTrace)
        sLog.outError("[BotCost] config key=BotCostTrace value=%d result=0 (0 off, 1 on)", costTrace);
    else if (botCostTrace && !botUpdateTrace)
    {
        sLog.outError("[BotCost] config key=BotCostTrace value=1 result=0 (inert: needs AiPlayerbot.BotUpdateTrace = 1)");
        botCostTrace = false;
    }
    botCostTraceSampleMod = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BotCostTrace.SampleMod", 8)));
    botCostTraceLoopPerMinute = uint32(std::max<int32>(1, config.GetIntDefault("AiPlayerbot.BotCostTrace.LoopPerMinute", 30)));
    worldBotsHookTrace = config.GetBoolDefault("AiPlayerbot.WorldBotsHookTrace", false);
    botUpdateTraceTriggers = config.GetBoolDefault("AiPlayerbot.BotUpdateTraceTriggers", false);
    perfBindAreaFromHomebind = config.GetBoolDefault("AiPlayerbot.Perf.BindAreaFromHomebind", false);
    gatherFishingSkillCheck = config.GetBoolDefault("AiPlayerbot.Gather.FishingSkillCheck", false);
    aiDelayJitterPct = std::min<uint32>(config.GetIntDefault("AiPlayerbot.AiDelayJitterPct", 0), 50);
    checkValuesSkipSearches = config.GetBoolDefault("AiPlayerbot.CheckValues.SkipSearches", false);
    initPetCache = config.GetBoolDefault("AiPlayerbot.InitPet.Cache", false);
    // twow-repo#510: the id-set mode is fixed at boot by cmangos_shim::WarmIdSets below; a reload changes the member only.
    shimIdSets = config.GetBoolDefault("AiPlayerbot.Shim.IdSets", false);
    shimFactionIdSet = config.GetBoolDefault("AiPlayerbot.Shim.FactionIdSet", false);
    // twow-repo#563 (X3a/X3c): per-context lock on the value maps; cross-bot value writes via the inbox.
    ai::context_lock::Enabled().store(config.GetBoolDefault("AiPlayerbot.X3a.ContextLock", false), std::memory_order_relaxed);
    x3cInboxWrites = config.GetBoolDefault("AiPlayerbot.X3c.InboxWrites", false);
    perfSkipBotUpdatePackets = config.GetBoolDefault("AiPlayerbot.Perf.SkipBotUpdatePackets", false);
    warnUnknownNames = config.GetBoolDefault("AiPlayerbot.WarnUnknownNames", false);
    packetTrace = config.GetBoolDefault("AiPlayerbot.PacketTrace", false);
    nearestSkipHiddenBots = config.GetBoolDefault("AiPlayerbot.Perf.NearestSkipHiddenBots", false);
    botSaveIntervalSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BotSave.IntervalSeconds", 0)));
    botSaveMaxPerTick = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.BotSave.MaxPerTick", 1)));
    perfFleeMemo = config.GetBoolDefault("AiPlayerbot.Perf.FleeMemo", false);
    findCorpseLazySpot = config.GetBoolDefault("AiPlayerbot.FindCorpseLazySpot", false);
    nearestUnitsAcceptFirst = config.GetBoolDefault("AiPlayerbot.Perf.NearestUnitsAcceptFirst", false);
    perfGatherLootFastPath = config.GetBoolDefault("AiPlayerbot.Perf.GatherLootFastPath", false);
    perfAttackersLazyChecks = uint32(std::min<int32>(2, std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Perf.AttackersLazyChecks", 0))));
    perfActionNodeOwnerCache = config.GetBoolDefault("AiPlayerbot.Perf.ActionNodeOwnerCache", false);
    perfBgMasterCacheRef = config.GetBoolDefault("AiPlayerbot.Perf.BgMasterCacheRef", false);
    perfTravelInfoReuse = config.GetBoolDefault("AiPlayerbot.Perf.TravelInfoReuse", false);
    perfLogActionFastPath = config.GetBoolDefault("AiPlayerbot.Perf.LogActionFastPath", false);
    perfActionBudget = std::min<uint32>(3, uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Perf.ActionBudget", 0))));
    LoadListString<std::vector<std::string> >(config.GetStringDefault("AiPlayerbot.Perf.ActionBudgetActions", ""), perfActionBudgetActions);
    perfActionBudgetStartExempt = config.GetBoolDefault("AiPlayerbot.Perf.ActionBudgetStartExempt", false);
    perfActionBudgetLimit = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Perf.ActionBudgetLimit", 0)));
    if (perfActionBudgetActions.empty())
        perfActionBudgetActions = ai::action_budget::DefaultExpensiveActions();
    botUpdateTraceTailFix = config.GetBoolDefault("AiPlayerbot.BotUpdateTraceTailFix", false);
    perfTrainableSpellsPrecheck = config.GetBoolDefault("AiPlayerbot.Perf.TrainableSpellsPrecheck", false);
    perfRacialsSkipUnbuildable = config.GetBoolDefault("AiPlayerbot.Perf.RacialsSkipUnbuildable", false);
    chaseSkipHazardPathWhenNoHazards = config.GetBoolDefault("AiPlayerbot.Movement.ChaseSkipHazardPathWhenNoHazards", false);
    perfGiveItemGroupOnlyScan = config.GetBoolDefault("AiPlayerbot.Perf.GiveItemGroupOnlyScan", false);
    perfStaticSpellLists = config.GetBoolDefault("AiPlayerbot.Perf.StaticSpellLists", false);
    petDeadNoWorldPetFalse = config.GetBoolDefault("AiPlayerbot.PetDeadNoWorldPetFalse", false);
    canCastSpellChecksPower = config.GetBoolDefault("AiPlayerbot.CanCastSpell.CheckPower", false);
    castSpellRefreshOnLearn = config.GetBoolDefault("AiPlayerbot.CastSpell.RefreshOnLearn", false);
    rotationCastTrace = config.GetBoolDefault("AiPlayerbot.Rotation.CastTrace", false);
    rotationSpecFromPath = config.GetIntDefault("AiPlayerbot.Rotation.SpecFromPath", 0);
    if (rotationSpecFromPath > 2)
        rotationSpecFromPath = 0;   // twow-repo#601 (CohortPolicy mode 3, CLI-Deep audit 31.10.): an unknown mode is off, as before
    {
        // twow-repo#602 ROT-01 P1 spec rotations mage/warlock: only 0 or 1; any other value leaves the rules off with an error line.
        bool specMageBad = false;
        rotationSpecMage = ai::spec_rotation::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.SpecMage", 0), specMageBad);
        if (specMageBad)
            sLog.outError("[SpecRotation] AiPlayerbot.Rotation.SpecMage takes only 0 or 1; the mage rules stay off (0)");
        bool specWarlockBad = false;
        rotationSpecWarlock = ai::spec_rotation::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.SpecWarlock", 0), specWarlockBad);
        if (specWarlockBad)
            sLog.outError("[SpecRotation] AiPlayerbot.Rotation.SpecWarlock takes only 0 or 1; the warlock rules stay off (0)");
    }
    rotationTankKitFromLevel = config.GetIntDefault("AiPlayerbot.Rotation.TankKitFromLevel", 0);   // twow-repo#602 tank count
    // twow-repo#602 tank3 crossover (OB-00 31.10.2026): 3 = only cohort A (CohortPolicy ModeOnlyA; unit 1 = 2, unit 2 = 3).
    if (rotationTankKitFromLevel > 3)
        rotationTankKitFromLevel = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B, 3 cohort A)
    rotationTankRoguePoison = config.GetIntDefault("AiPlayerbot.Rotation.TankRoguePoison", 1);   // twow-repo#654 poison ping-pong
    if (rotationTankRoguePoison > 2)
        rotationTankRoguePoison = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    rotationEmergencyLadder = config.GetIntDefault("AiPlayerbot.Rotation.EmergencyLadder", 0);
    if (rotationEmergencyLadder > 2)
        rotationEmergencyLadder = 0;   // twow-repo#602 X3: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B)
    rotationEmergencyLadderFightTargetHp = config.GetIntDefault("AiPlayerbot.Rotation.EmergencyLadder.FightTargetHp", 20);
    if (rotationEmergencyLadderFightTargetHp > 100)
        rotationEmergencyLadderFightTargetHp = 20;   // twow-repo#602 X3: out of range (also a negative value) = the default
    rotationEmergencyLadderSoloCcSpells = ai::emergency_ladder::ParseSpellList(config.GetStringDefault("AiPlayerbot.Rotation.EmergencyLadder.SoloCcSpells", "polymorph,banish,fear"));
    rotationRestGate = config.GetIntDefault("AiPlayerbot.Rotation.RestGate", 0);
    if (rotationRestGate > 2)
        rotationRestGate = 0;   // twow-repo#602 X1: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B)
    rotationRestGateStartHp = config.GetIntDefault("AiPlayerbot.Rotation.RestGate.StartHp", 70);
    rotationRestGateStartMana = config.GetIntDefault("AiPlayerbot.Rotation.RestGate.StartMana", 40);
    rotationRestGateTargetHp = config.GetIntDefault("AiPlayerbot.Rotation.RestGate.TargetHp", 90);
    rotationRestGateTargetMana = config.GetIntDefault("AiPlayerbot.Rotation.RestGate.TargetMana", 85);
    rotationRestGateMaxRestSeconds = config.GetIntDefault("AiPlayerbot.Rotation.RestGate.MaxRestSeconds", 120);
    {
        // twow-repo#602 X1: out-of-range values (also negative ones) fall back to the defaults, a target below its start is raised to it.
        ai::rest_gate::Thresholds t;
        t.startHp = rotationRestGateStartHp;
        t.startMana = rotationRestGateStartMana;
        t.targetHp = rotationRestGateTargetHp;
        t.targetMana = rotationRestGateTargetMana;
        t.maxRestSeconds = rotationRestGateMaxRestSeconds;
        t = ai::rest_gate::Clamp(t);
        rotationRestGateStartHp = t.startHp;
        rotationRestGateStartMana = t.startMana;
        rotationRestGateTargetHp = t.targetHp;
        rotationRestGateTargetMana = t.targetMana;
        rotationRestGateMaxRestSeconds = t.maxRestSeconds;
    }
    // RG-B1 Rotation.RestGate.StaleGiveBack (default 1 since the RGA-L1 PASS, OB-10 f3f03e8f + owner 24.11.2026): an unknown value is
    // the default 1 (0 off = rollback, 1 on).
    rotationRestGateStaleGiveBack = config.GetIntDefault("AiPlayerbot.Rotation.RestGate.StaleGiveBack", 1);
    if (rotationRestGateStaleGiveBack > 1)
    {
        sLog.outError("[StaleGiveBack] config key=Rotation.RestGate.StaleGiveBack value=%u result=default 1 (0 off = rollback, 1 on)", rotationRestGateStaleGiveBack);
        rotationRestGateStaleGiveBack = 1;
    }
    rotationCastLosGate = config.GetIntDefault("AiPlayerbot.Rotation.CastLosGate", 0);   // twow-repo#602 hunter LoS
    if (rotationCastLosGate > 2)
        rotationCastLosGate = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationLosCacheMs = config.GetIntDefault("AiPlayerbot.Rotation.LosCacheMs", 500);   // twow-repo#602 REF-next v2 tick
    if (rotationLosCacheMs > ai::los_cache::MaxMs)
        rotationLosCacheMs = ai::los_cache::DefaultMs;   // no cache any more: the default (0 = off = rollback)
    rotationRogueTankStance = config.GetIntDefault("AiPlayerbot.Rotation.RogueTankStance", 0);   // twow-repo#654 Shadow Dance stance
    if (rotationRogueTankStance > 2)
        rotationRogueTankStance = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationRestoShamanOffdps = config.GetIntDefault("AiPlayerbot.Rotation.RestoShamanOffdps", 0);   // twow-repo#653 resto shaman offdps
    if (rotationRestoShamanOffdps > 3)
        rotationRestoShamanOffdps = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B, 3 cohort A)
    rotationCastStopFirst = config.GetIntDefault("AiPlayerbot.Rotation.CastStopFirst", 1);   // twow-repo#602 cast-abort loop
    if (rotationCastStopFirst > 2)
        rotationCastStopFirst = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    rotationRetargetEmptyTrace = config.GetIntDefault("AiPlayerbot.Rotation.RetargetEmptyTrace", 0);   // twow-repo#602 W24 pattern B trace
    if (rotationRetargetEmptyTrace > 2)
        rotationRetargetEmptyTrace = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationDuelRule = config.GetIntDefault("AiPlayerbot.Rotation.DuelRule", 1);   // twow-repo#602 W24 duel hang
    if (rotationDuelRule > 2)
        rotationDuelRule = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    rotationDuelRuleCancelSeconds = config.GetIntDefault("AiPlayerbot.Rotation.DuelRule.CancelSeconds", 60);
    rotationInvalidTargetQuiet = config.GetIntDefault("AiPlayerbot.Rotation.InvalidTargetQuiet", 1);   // twow-repo#602 failure census
    if (rotationInvalidTargetQuiet > 2)
        rotationInvalidTargetQuiet = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    rotationReleaseStaleTarget = config.GetIntDefault("AiPlayerbot.Rotation.ReleaseStaleTarget", 0);   // A3-HARM-UPSTREAM H6 (T40)
    if (rotationReleaseStaleTarget > 2)
        rotationReleaseStaleTarget = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationReleaseStaleTargetShadow = config.GetIntDefault("AiPlayerbot.Rotation.ReleaseStaleTarget.Shadow", 0);
    if (rotationReleaseStaleTargetShadow > 1)
        rotationReleaseStaleTargetShadow = 0;   // an unknown value is off
    rotationReleaseStaleTargetStillSeconds = config.GetIntDefault("AiPlayerbot.Rotation.ReleaseStaleTarget.StillSeconds", 60);
    rotationReleaseStaleTargetStoppedSeconds = config.GetIntDefault("AiPlayerbot.Rotation.ReleaseStaleTarget.StoppedSeconds", 5);
    perfCombatIdleYield = config.GetBoolDefault("AiPlayerbot.Perf.CombatIdleYield", false);
    castWaitPreparing = config.GetIntDefault("AiPlayerbot.CastWait.Preparing", 1);
    if (castWaitPreparing > 2)
        castWaitPreparing = 1;   // twow-repo#602: an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B; DS6 bundle B, owner 21.11.2026)
    rotationHunterMeleeStart = config.GetIntDefault("AiPlayerbot.Rotation.HunterMeleeStart", 0);   // twow-repo#602 hunter deaths
    if (rotationHunterMeleeStart > 2)
        rotationHunterMeleeStart = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationMeleeFleeBreak = config.GetIntDefault("AiPlayerbot.Rotation.MeleeFleeBreak", 0);
    if (rotationMeleeFleeBreak > 2)
        rotationMeleeFleeBreak = 0;   // twow-repo#602: an unknown mode is off
    rotationMeleeFleeBreakRanged = config.GetBoolDefault("AiPlayerbot.Rotation.MeleeFleeBreak.Ranged", false);
    rotationMeleeSkipAttacking = config.GetIntDefault("AiPlayerbot.Rotation.MeleeSkipAttacking", 1);   // twow-repo#602 failure census
    if (rotationMeleeSkipAttacking > 2)
        rotationMeleeSkipAttacking = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    rotationNeverPossibleSkip = config.GetIntDefault("AiPlayerbot.Rotation.NeverPossibleSkip", 1);   // twow-repo#602 failure census v3
    if (rotationNeverPossibleSkip > 2)
        rotationNeverPossibleSkip = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    rotationKnownSpellNodes = config.GetIntDefault("AiPlayerbot.Rotation.KnownSpellNodes", 1);   // twow-repo#602 known-spell nodes
    if (rotationKnownSpellNodes > 3)
        rotationKnownSpellNodes = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B, 3 cohort A)
    fleeRingDistance = config.GetIntDefault("AiPlayerbot.Flee.RingDistance", 0);   // twow-repo#784
    if (fleeRingDistance > 3)
        fleeRingDistance = 0;   // an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A)
    rotationFleeAway = config.GetIntDefault("AiPlayerbot.Rotation.FleeAway", 0);   // twow-repo#602 (c)
    if (rotationFleeAway > 2)
        rotationFleeAway = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationFleeAwayScope = config.GetIntDefault("AiPlayerbot.Rotation.FleeAway.Scope", 0);   // twow-repo#602 (c) scope
    if (rotationFleeAwayScope > 2)
        rotationFleeAwayScope = 0;   // an unknown scope is every bot, as before (0 all, 1 hunters, 2 hunters + pet out)
    rotationOomBackoff = config.GetIntDefault("AiPlayerbot.Rotation.OomBackoff", 0);   // twow-repo#602 ROT-01 3c-B
    if (rotationOomBackoff > 2)
        rotationOomBackoff = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationOomBackoffDelayMs = config.GetIntDefault("AiPlayerbot.Rotation.OomBackoff.DelayMs", 1000);
    rotationPriestOomMelee = config.GetIntDefault("AiPlayerbot.Rotation.PriestOomMelee", 0);   // twow-repo#602 ROT-01 I-1
    if (rotationPriestOomMelee > 3)
        rotationPriestOomMelee = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B, 3 cohort A: crossover, CohortPolicy.h)
    rotationReachLosClose = config.GetIntDefault("AiPlayerbot.Rotation.ReachLosClose", 0);   // twow-repo#594
    if (rotationReachLosClose > 2)
        rotationReachLosClose = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationReachPlayerMaster = config.GetIntDefault("AiPlayerbot.Rotation.ReachPlayerMaster", 1);   // twow-repo#630
    if (rotationReachPlayerMaster > 2)
        rotationReachPlayerMaster = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B; DS6 bundle B, owner 21.11.2026)
    rotationReachDropEngagement = config.GetIntDefault("AiPlayerbot.Rotation.ReachDropEngagement", 0);   // twow-repo#630 follow-up
    if (rotationReachDropEngagement > 2)
        rotationReachDropEngagement = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationFollowUnstealth = config.GetIntDefault("AiPlayerbot.Rotation.FollowUnstealth", 0);   // twow-repo#630 follow-up
    if (rotationFollowUnstealth > 2)
        rotationFollowUnstealth = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationFeralStealthIdleDrop = ai::feral_stealth::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.FeralStealthIdleDrop", 0));   // CLI-Deep 05911ee7
    {
        // twow-repo#602 ROT-01 (OB-10 05.12. (6)): only 0 or 1; any other value leaves the guard off with an error line.
        bool apGuardBad = false;
        rotationArcanePowerManaGuard = ai::ap_guard::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.ArcanePowerManaGuard", 0), apGuardBad);
        if (apGuardBad)
            sLog.outError("[ArcanePowerGuard] AiPlayerbot.Rotation.ArcanePowerManaGuard takes only 0 or 1; the guard stays off (0)");
    }
    rotationArcanePowerReservePct = ai::ap_guard::ClampReservePct(config.GetIntDefault("AiPlayerbot.Rotation.ArcanePowerReservePct", 20));
    {
        // twow-repo#602 ROT-01 B1/B2: only 0 or 1; any other value leaves the fixes off with an error line.
        bool mwFixBad = false;
        rotationMageWarlockTriggerFix = ai::mw_fix::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.MageWarlockTriggerFix", 0), mwFixBad);
        if (mwFixBad)
            sLog.outError("[MageWarlockTriggerFix] AiPlayerbot.Rotation.MageWarlockTriggerFix takes only 0 or 1; the fixes stay off (0)");
    }
    {
        // twow-repo#602 ROT-01 f1 / U2 retest (OB-10 07.12.2026, log only): only 0 or 1; the funnel also needs the cast trace (loaded
        // above). Any other value leaves the key off with an error line.
        bool apTraceBad = false;
        rotationArcanePowerTrace = ai::ap_guard::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.ArcanePowerTrace", 0), apTraceBad);
        if (apTraceBad)
            sLog.outError("[APTrace] AiPlayerbot.Rotation.ArcanePowerTrace takes only 0 or 1; the trace stays off (0)");
        bool funnelBad = false;
        rotationCastFunnel = ai::cast_funnel::ClampMode(config.GetIntDefault("AiPlayerbot.Rotation.CastFunnel", 0), rotationCastTrace, funnelBad);
        if (funnelBad)
            sLog.outError("[CastFunnel] AiPlayerbot.Rotation.CastFunnel takes only 0 or 1 and needs the cast trace on (AiPlayerbot.Rotation.CastTrace); the funnel stays off (0)");
    }
    rotationUnreachableGiveUp = config.GetIntDefault("AiPlayerbot.Rotation.UnreachableGiveUp", 1);   // twow-repo#703 item 4 (default 1 since the UGL-C ADOPT 06.12.2026)
    if (rotationUnreachableGiveUp > 3)
    {
        sLog.outError("[UnreachableGiveUp] config key=Rotation.UnreachableGiveUp value=%u result=default 1 (0 off, 1 all, 2 cohort B, 3 cohort A)", rotationUnreachableGiveUp);
        rotationUnreachableGiveUp = 1;
    }
    rotationUnreachableLock = config.GetIntDefault("AiPlayerbot.Rotation.UnreachableLock", 1);   // twow-repo#703 item 4b (default 1 since the UGL-C ADOPT 06.12.2026)
    if (rotationUnreachableLock > 3)
    {
        sLog.outError("[UnreachableLock] config key=Rotation.UnreachableLock value=%u result=default 1 (0 off, 1 all, 2 cohort B, 3 cohort A)", rotationUnreachableLock);
        rotationUnreachableLock = 1;
    }
    if (rotationUnreachableLock && !rotationUnreachableGiveUp)
        sLog.outError("[UnreachableLock] config key=Rotation.UnreachableLock value=%u giveup=0 result=inert (only Rotation.UnreachableGiveUp arms it)", rotationUnreachableLock);
    else if (rotationUnreachableLock >= 2 && rotationUnreachableGiveUp >= 2 && rotationUnreachableLock != rotationUnreachableGiveUp)
        sLog.outError("[UnreachableLock] config key=Rotation.UnreachableLock value=%u giveup=%u result=inert (the two cohorts do not overlap)", rotationUnreachableLock, rotationUnreachableGiveUp);
    rotationDarkRuneGate = config.GetIntDefault("AiPlayerbot.Rotation.DarkRuneGate", 0);   // twow-repo#602 ROT-01 3c
    if (rotationDarkRuneGate > 2)
        rotationDarkRuneGate = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B)
    rotationDarkRuneGateRecheckSeconds = config.GetIntDefault("AiPlayerbot.Rotation.DarkRuneGate.RecheckSeconds", 10);
    perfTravelRequestGate = config.GetBoolDefault("AiPlayerbot.Perf.TravelRequestGate", false);
    perfPartyBuffKnownSpellGate = config.GetBoolDefault("AiPlayerbot.Perf.PartyBuffKnownSpellGate", false);
    perfLazyEngineInit = config.GetBoolDefault("AiPlayerbot.Perf.LazyEngineInit", false);
    perfAttackersSingleList = config.GetBoolDefault("AiPlayerbot.Perf.AttackersSingleList", false);
    perfPartyTargetMemo = config.GetBoolDefault("AiPlayerbot.Perf.PartyTargetMemo", false);
    possibleTargetsSharedSearch = config.GetBoolDefault("AiPlayerbot.PossibleTargetsSharedSearch", false);
    x3bPublishedTargets = config.GetBoolDefault("AiPlayerbot.X3b.PublishedTargets", false);
    x3bPublishedConditions = config.GetBoolDefault("AiPlayerbot.X3b.PublishedConditions", false);
    perfEventTriggerSkip = config.GetBoolDefault("AiPlayerbot.Perf.EventTriggerSkip", false);
    perfPartialPathReuse = config.GetBoolDefault("AiPlayerbot.Perf.PartialPathReuse", false);
    perfPartialPathReuseMs = ai::path_reuse::ClampMs(config.GetIntDefault("AiPlayerbot.Perf.PartialPathReuseMs", int32(ai::path_reuse::DefaultMs)));
    perfRouteFailCooldownSeconds = ai::stall_guard::ClampRouteFailCooldownSeconds(config.GetIntDefault("AiPlayerbot.Perf.RouteFailCooldownSeconds", 0));
    perfRouteTimeTrace = config.GetBoolDefault("AiPlayerbot.Perf.RouteTimeTrace", false);
    perfDispatchPrecomputedPath = config.GetBoolDefault("AiPlayerbot.Perf.DispatchPrecomputedPath", false);
    perfRoutePrecheck = ai::route_precheck::ClampLevel(config.GetIntDefault("AiPlayerbot.Perf.RoutePrecheck", 0));
    perfRouteFailEarlySkip = ai::stall_guard::ClampRouteFailEarlySkip(config.GetIntDefault("AiPlayerbot.Perf.RouteFailEarlySkip", 0));
    perfPathGenUnitless = config.GetBoolDefault("AiPlayerbot.Perf.PathGenUnitless", false);
    ahBotRequireConfig = config.GetBoolDefault("AiPlayerbot.AhBot.RequireConfig", false);
    shamanImbueBySpec = config.GetBoolDefault("AiPlayerbot.Shaman.ImbueBySpec", false);
    persistentActiveRosterMaintenanceMode = config.GetBoolDefault("AiPlayerbot.PersistentActiveRoster.MaintenanceMode", false);
    persistentActiveRosterLoginWaveSize = config.GetIntDefault("AiPlayerbot.PersistentActiveRoster.LoginWaveSize", 0);
    persistentActiveRosterLoginWaveIntervalSeconds = std::max<uint32>(30, config.GetIntDefault("AiPlayerbot.PersistentActiveRoster.LoginWaveIntervalSeconds", 300));
    questFirstProgressionEnabled = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.Enabled", false);
    botChatDirect = config.GetBoolDefault("AiPlayerbot.BotChat.Direct", false);
    botLogoutNonInstantFix = config.GetBoolDefault("AiPlayerbot.BotLogout.NonInstantFix", false);  // twow-repo#477
    questFirstProgressionAutonomousLogSoftLimit = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.AutonomousLogSoftLimit", 16);
    questFirstProgressionRejectBelowLevelDelta = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.RejectBelowLevelDelta", 4);
    questFirstProgressionRetireBelowLevelDelta = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.RetireBelowLevelDelta", 6);
    questFirstProgressionMaxAboveLevelDelta = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.MaxAboveLevelDelta", 1);
    questFirstProgressionQuestAreaLevelMargin = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.QuestAreaLevelMargin", 5);
    destinationDeathsMax = config.GetIntDefault("AiPlayerbot.DestinationDeaths.Max", 2);
    destinationDeathsCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.DestinationDeaths.CooldownSeconds", 3600));
    // twow-repo#726 W4 (QuestTurnIn.DeferCount): counting only; an unknown value is off.
    questTurnInDeferCount = uint32(config.GetIntDefault("AiPlayerbot.QuestTurnIn.DeferCount", 0));
    if (questTurnInDeferCount > 1)
    {
        sLog.outError("[TurnInDefer] config key=QuestTurnIn.DeferCount value=%u result=off (0 off, 1 on)", questTurnInDeferCount);
        questTurnInDeferCount = 0;
    }
    // Re-deaths at camps (CampBlock): an unknown mode is off (CampBlockPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow).
    destinationDeathsCampBlock = config.GetIntDefault("AiPlayerbot.DestinationDeaths.CampBlock", 0);
    if (destinationDeathsCampBlock > 4)
    {
        sLog.outError("[CampBlock] config key=CampBlock value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow)", destinationDeathsCampBlock);
        destinationDeathsCampBlock = 0;
    }
    destinationDeathsCampBlockSeconds = std::min<uint32>(7200, std::max<uint32>(60, config.GetIntDefault("AiPlayerbot.DestinationDeaths.CampBlock.Seconds", 1800)));
    destinationDeathsCampBlockRadius = std::min(300.0f, std::max(10.0f, config.GetFloatDefault("AiPlayerbot.DestinationDeaths.CampBlock.Radius", 60.0f)));
    destinationDeathsCampBlockMinAttackers = std::min<uint32>(16, std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.DestinationDeaths.CampBlock.MinAttackers", 2)));
    questWorkTimeoutsMax = (uint32)config.GetIntDefault("AiPlayerbot.QuestWorkTimeouts.Max", 0);
    questWorkTimeoutsCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestWorkTimeouts.CooldownSeconds", 3600));
    // twow-repo#601 GameObjectPresence: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questLoopGameObjectPresence = config.GetIntDefault("AiPlayerbot.QuestLoop.GameObjectPresence", 0);
    if (questLoopGameObjectPresence > 2)
    {
        sLog.outError("[QuestLoop] config key=GameObjectPresence value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopGameObjectPresence);
        questLoopGameObjectPresence = 0;
    }
    questLoopMaxFailures = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestLoop.MaxFailures", 0)));
    questLoopWindowSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestLoop.WindowSeconds", 1800));
    questLoopCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestLoop.CooldownSeconds", 1800));
    questLoopInactiveCooldownSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestLoop.InactiveCooldownSeconds", 0)));
    // twow-repo#601 GiverTakerDone: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questLoopGiverTakerDone = config.GetIntDefault("AiPlayerbot.QuestLoop.GiverTakerDone", 0);
    if (questLoopGiverTakerDone > 2)
    {
        sLog.outError("[QuestLoop] config key=GiverTakerDone value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopGiverTakerDone);
        questLoopGiverTakerDone = 0;
    }
    // twow-repo#601 turn_in hold (CLI-Deep 28.10.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questLoopRelationWorkNoGrind = config.GetIntDefault("AiPlayerbot.QuestLoop.RelationWorkNoGrind", 0);
    // twow-repo#601 crossover (OB-00 31.10.2026): RelationWorkNoGrind also takes 3 = only cohort A (CohortPolicy ModeOnlyA).
    if (questLoopRelationWorkNoGrind > 3)
    {
        sLog.outError("[QuestLoop] config key=RelationWorkNoGrind value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questLoopRelationWorkNoGrind);
        questLoopRelationWorkNoGrind = 0;
    }
    questLoopRelationArriveRpgTarget = config.GetIntDefault("AiPlayerbot.QuestLoop.RelationArriveRpgTarget", 0);
    if (questLoopRelationArriveRpgTarget > 2)
    {
        sLog.outError("[QuestLoop] config key=RelationArriveRpgTarget value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopRelationArriveRpgTarget);
        questLoopRelationArriveRpgTarget = 0;
    }
    questLoopTurnInWorkDeathNotRoute = config.GetIntDefault("AiPlayerbot.QuestLoop.TurnInWorkDeathNotRoute", 0);
    if (questLoopTurnInWorkDeathNotRoute > 2)
    {
        sLog.outError("[QuestLoop] config key=TurnInWorkDeathNotRoute value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopTurnInWorkDeathNotRoute);
        questLoopTurnInWorkDeathNotRoute = 0;
    }
    questScriptCredit = config.GetIntDefault("AiPlayerbot.QuestScriptCredit", 0);
    if (questScriptCredit > 1)
    {
        sLog.outError("[QuestScriptCredit] config key=QuestScriptCredit value=%u result=off (0 off, 1 on)", questScriptCredit);
        questScriptCredit = 0;
    }
    travelTargetLeaderWaitClockFix = config.GetIntDefault("AiPlayerbot.TravelTarget.LeaderWaitClockFix", 0);
    if (travelTargetLeaderWaitClockFix > 3)
    {
        sLog.outError("[LeaderWait] config key=LeaderWaitClockFix value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", travelTargetLeaderWaitClockFix);
        travelTargetLeaderWaitClockFix = 0;
    }
    // twow-repo#716 BOT-16 (QuestTurnIn.RepeatableAutoComplete): an unknown mode is off (RepeatableTurnInPolicy.h: 0 off, 1 all,
    // 2 cohort B, 3 cohort A).
    questTurnInRepeatableAutoComplete = uint32(config.GetIntDefault("AiPlayerbot.QuestTurnIn.RepeatableAutoComplete", 0));
    if (!ai::repeatable_turnin::ValidMode(questTurnInRepeatableAutoComplete))
    {
        sLog.outError("[QuestTurnIn] config key=RepeatableAutoComplete value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questTurnInRepeatableAutoComplete);
        questTurnInRepeatableAutoComplete = 0;
    }
    questTurnInBagSpaceGuard = config.GetIntDefault("AiPlayerbot.QuestTurnIn.BagSpaceGuard", 0);
    if (questTurnInBagSpaceGuard > 3)
    {
        sLog.outError("[QuestTurnIn] config key=BagSpaceGuard value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questTurnInBagSpaceGuard);
        questTurnInBagSpaceGuard = 0;
    }
    // twow-repo#601 InactiveAfterProgress: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questLoopInactiveAfterProgress = config.GetIntDefault("AiPlayerbot.QuestLoop.InactiveAfterProgress", 0);
    if (questLoopInactiveAfterProgress > 2)
    {
        sLog.outError("[QuestLoop] config key=InactiveAfterProgress value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopInactiveAfterProgress);
        questLoopInactiveAfterProgress = 0;
    }
    // twow-repo#601 InactiveReselect: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questLoopInactiveReselect = config.GetIntDefault("AiPlayerbot.QuestLoop.InactiveReselect", 0);
    if (questLoopInactiveReselect > 2)
    {
        sLog.outError("[QuestLoop] config key=InactiveReselect value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopInactiveReselect);
        questLoopInactiveReselect = 0;
    }
    // twow-repo#601 EmptyCampHold: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questLoopEmptyCampHold = config.GetIntDefault("AiPlayerbot.QuestLoop.EmptyCampHold", 0);
    if (questLoopEmptyCampHold > 2)
    {
        sLog.outError("[QuestLoop] config key=EmptyCampHold value=%u result=off (0 off, 1 all, 2 cohort B)", questLoopEmptyCampHold);
        questLoopEmptyCampHold = 0;
    }
    questFirstProgressionSkipScriptOnlyQuestTakers = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.SkipScriptOnlyQuestTakers", false);
    deathLoopMaxDeaths = (uint32)config.GetIntDefault("AiPlayerbot.DeathLoop.MaxDeaths", 0);
    specAuraEnabled = config.GetBoolDefault("AiPlayerbot.SpecAura.Enabled", false);
    LoadList<std::vector<uint32> >(config.GetStringDefault("AiPlayerbot.SpecAura.TalentClasses", ""), specAuraTalentClasses);
    deathLoopWindowSeconds = std::max<uint32>(60, config.GetIntDefault("AiPlayerbot.DeathLoop.WindowSeconds", 900));
    deathLoopRadius = std::max(10.0f, config.GetFloatDefault("AiPlayerbot.DeathLoop.Radius", 150.0f));
    deathLoopEscape = config.GetBoolDefault("AiPlayerbot.DeathLoop.Escape", false);
    deathLoopHostileAreaOutsideDungeons = config.GetBoolDefault("AiPlayerbot.DeathLoop.HostileAreaOutsideDungeons", false);
    // twow-repo#601/#602 G2: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    // U1 (upstream idea a2ae599e): an unknown mode is off (CohortPolicy.h).
    deathAcceptResurrectFirst = config.GetIntDefault("AiPlayerbot.Death.AcceptResurrectFirst", 0);
    if (deathAcceptResurrectFirst > 3)
    {
        sLog.outError("[ResOffer] config key=Death.AcceptResurrectFirst value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", deathAcceptResurrectFirst);
        deathAcceptResurrectFirst = 0;
    }
    // U1 (upstream idea 00131ee2): an unknown mode is off (CohortPolicy.h).
    foodEatAtCritical = config.GetIntDefault("AiPlayerbot.Food.EatAtCritical", 0);
    if (foodEatAtCritical > 3)
    {
        sLog.outError("[EatAtCritical] config key=Food.EatAtCritical value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", foodEatAtCritical);
        foodEatAtCritical = 0;
    }
    altBotPlayerListFix = config.GetBoolDefault("AiPlayerbot.AltBot.PlayerListFix", false);
    deathLoopFarEscape = config.GetIntDefault("AiPlayerbot.DeathLoop.FarEscape", 0);
    if (deathLoopFarEscape > 2)
    {
        sLog.outError("[DeathLoop] config key=FarEscape value=%u result=off (0 off, 1 all, 2 cohort B)", deathLoopFarEscape);
        deathLoopFarEscape = 0;
    }
    reviveSpiritHealerFull = config.GetIntDefault("AiPlayerbot.Revive.SpiritHealerFull", 1);   // owner order 27.10.2026
    if (reviveSpiritHealerFull > 2)
        reviveSpiritHealerFull = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    zoneEscapeEnabled = config.GetBoolDefault("AiPlayerbot.ZoneEscape.Enabled", false);
    zoneEscapeCooldownSeconds = std::max<uint32>(60, config.GetIntDefault("AiPlayerbot.ZoneEscape.CooldownSeconds", 600));
    zoneEscapeRetrySeconds = std::max<uint32>(15, config.GetIntDefault("AiPlayerbot.ZoneEscape.RetrySeconds", 600));
    areaLevelOverrides.clear();
    {
        std::vector<std::string> pairs = split(config.GetStringDefault("AiPlayerbot.AreaLevelOverrides", ""), ',');
        for (std::string const& pair : pairs)
        {
            std::vector<std::string> parts = split(pair, ':');
            if (parts.size() == 2 && !parts[0].empty() && !parts[1].empty())
                areaLevelOverrides[uint32(std::strtoul(parts[0].c_str(), nullptr, 10))] = int32(std::strtol(parts[1].c_str(), nullptr, 10));
        }
    }
    // twow-repo#575 (PATH-01 wave 2): areas whose AreaTable team is wrong here, e.g. 5576:horde (Stormbreaker Point).
    areaTeamOverrides.clear();
    {
        std::vector<std::string> pairs = split(config.GetStringDefault("AiPlayerbot.AreaTeamOverrides", ""), ',');
        for (std::string const& pair : pairs)
        {
            std::vector<std::string> parts = split(pair, ':');
            int const team = parts.size() == 2 && !parts[0].empty() ? ai::area_team::ParseTeam(parts[1]) : -1;
            if (team >= 0)
                areaTeamOverrides[uint32(std::strtoul(parts[0].c_str(), nullptr, 10))] = uint32(team);
        }
    }
    dangerMapEnabled = config.GetBoolDefault("AiPlayerbot.DangerMap.Enabled", false);
    dangerMapCellSize = std::max(10.0f, config.GetFloatDefault("AiPlayerbot.DangerMap.CellSize", 100.0f));
    dangerMapWindowSeconds = std::max<uint32>(60, config.GetIntDefault("AiPlayerbot.DangerMap.WindowSeconds", 7200));
    dangerMapMinDeaths = config.GetIntDefault("AiPlayerbot.DangerMap.MinDeaths", 3);
    dangerMapLevelMargin = config.GetIntDefault("AiPlayerbot.DangerMap.LevelMargin", 3);
    dangerMapLineSamples = std::min<uint32>(100, config.GetIntDefault("AiPlayerbot.DangerMap.LineSamples", 20));
    dangerMapCountEnvironmentDeaths = config.GetBoolDefault("AiPlayerbot.DangerMap.CountEnvironmentDeaths", false);
    // Re-deaths at camps (CountAddDeaths): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    dangerMapCountAddDeaths = config.GetIntDefault("AiPlayerbot.DangerMap.CountAddDeaths", 0);
    if (dangerMapCountAddDeaths > 3)
    {
        sLog.outError("[DangerMap] config key=CountAddDeaths value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", dangerMapCountAddDeaths);
        dangerMapCountAddDeaths = 0;
    }
    dangerMapAddDeathMinAttackers = std::min<uint32>(16, std::max<uint32>(2, config.GetIntDefault("AiPlayerbot.DangerMap.AddDeathMinAttackers", 3)));
    // twow-repo#575 A3 step 4 S4-4 (Danger.Memory): an unknown mode is off (DangerMemoryPolicy.h).
    dangerMemory = ai::danger_memory::ClampMode(config.GetIntDefault("AiPlayerbot.Danger.Memory", 0));
    grindCapLowLevelBelow = config.GetIntDefault("AiPlayerbot.GrindCap.LowLevelBelow", 0);
    grindCapLowLevelMargin = config.GetIntDefault("AiPlayerbot.GrindCap.LowLevelMargin", 2);
    questRescueIdleMinutes = config.GetIntDefault("AiPlayerbot.QuestRescue.IdleMinutes", 30);
    questRescueKeepRequestWhenFull = config.GetBoolDefault("AiPlayerbot.QuestRescue.KeepRequestWhenFull", false);
    // twow-repo#703 item 1 (QuestRescue.NoTargetFreeSlot): 0 off (rollback), 1 on (default since the 703G acceptance unit); any other value is off (logged).
    questRescueNoTargetFreeSlot = config.GetIntDefault("AiPlayerbot.QuestRescue.NoTargetFreeSlot", 1);
    if (!ai::rescue_slot::ModeValid(int32(questRescueNoTargetFreeSlot)))
    {
        sLog.outError("[QuestRescue] config key=NoTargetFreeSlot value=%d result=off (0 off, 1 on)", int32(questRescueNoTargetFreeSlot));
        questRescueNoTargetFreeSlot = 0;
    }
    questRescueHomeHubs = ai::rescue_hub::ClampMode(config.GetIntDefault("AiPlayerbot.QuestRescue.HomeHubs", 1));   // default 1 since the SZM adoption (10.11.2026), 0 = rollback
    // twow-repo#703 item 2 (design szf/DESIGN-703-2-VALLEY-L5-20261111.md): the L5-10 own-hub rows, only where HomeHubs applies.
    questRescueHomeHubsL5OwnHub = config.GetIntDefault("AiPlayerbot.QuestRescue.HomeHubs.L5OwnHub", 0);
    if (questRescueHomeHubsL5OwnHub > 3)
    {
        sLog.outError("[RescueHub] config key=HomeHubs.L5OwnHub value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questRescueHomeHubsL5OwnHub);
        questRescueHomeHubsL5OwnHub = 0;
    }
    // twow-repo#575 RescueHub LevelFloor (OB-00 19.11.2026): undead L5-9 at the own hub, the Sepulcher from L10, only where HomeHubs applies.
    questRescueHomeHubsLevelFloor = config.GetIntDefault("AiPlayerbot.QuestRescue.HomeHubs.LevelFloor", 0);
    if (questRescueHomeHubsLevelFloor > 3)
    {
        sLog.outError("[RescueHub] config key=HomeHubs.LevelFloor value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questRescueHomeHubsLevelFloor);
        questRescueHomeHubsLevelFloor = 0;
    }
    // twow-repo#575 R2 (OB-10 build OK 22.11.2026): the rescue's start-valley branch and goblin pushes for roster bots (RescueValleyPolicy.h).
    // Default 1 since the R2 PASS (owner 27.11.2026); 0 = rollback to the legacy branch.
    questRescueStartValleyFix = config.GetIntDefault("AiPlayerbot.QuestRescue.StartValleyFix", 1);
    if (questRescueStartValleyFix > 3)
    {
        sLog.outError("[QuestRescue] config key=StartValleyFix value=%u result=default 1 (0 off = rollback, 1 all, 2 cohort B, 3 cohort A)", questRescueStartValleyFix);
        questRescueStartValleyFix = 1;
    }
    grindAvoidMaxDeaths = config.GetIntDefault("AiPlayerbot.GrindAvoid.MaxDeaths", 0);
    grindAvoidWindowSeconds = std::max<uint32>(60, config.GetIntDefault("AiPlayerbot.GrindAvoid.WindowSeconds", 3600));
    grindAvoidSeconds = std::max<uint32>(60, config.GetIntDefault("AiPlayerbot.GrindAvoid.AvoidSeconds", 3600));
    // Lever 2 (CLI-ROT 22.11.2026): a second GrindAvoid threshold for the bots the lever reaches; the base rule above is unchanged.
    // Mode as CampBlock (GrindCapPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow); an unknown mode is off.
    grindAvoidLever = config.GetIntDefault("AiPlayerbot.GrindAvoid.Lever", 0);
    if (grindAvoidLever > 4)
    {
        sLog.outError("[GrindAvoid] config key=Lever value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow)", grindAvoidLever);
        grindAvoidLever = 0;
    }
    grindAvoidLeverMaxDeaths = std::min<uint32>(10, uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.GrindAvoid.Lever.MaxDeaths", 1))));
    questFirstProgressionLocalHubRadius = config.GetFloatDefault("AiPlayerbot.QuestFirstProgression.LocalHubRadius", 1200.0f);
    questFirstProgressionTraceTravelDecisions = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.TraceTravelDecisions", false);
    followDiagnostics = config.GetBoolDefault("AiPlayerbot.FollowDiagnostics", false);
    botGroupsEnabled = config.GetBoolDefault("AiPlayerbot.BotGroups.Enabled", false);
    botGroupsMaxBots = ai::bot_group::ClampMaxBots(config.GetIntDefault("AiPlayerbot.BotGroups.MaxBots", 3));
    botGroupsLevelWindow = config.GetIntDefault("AiPlayerbot.BotGroups.LevelWindow", 3);
    botGroupsDiagnostics = config.GetBoolDefault("AiPlayerbot.BotGroups.Diagnostics", false);
    botGroupsWorldThreadDefer = config.GetBoolDefault("AiPlayerbot.BotGroups.WorldThreadDefer", false);   // s7r
    botGroupsAdhocScanIntervalSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.BotGroups.AdHoc.ScanIntervalSeconds", 10));
    botGroupsAdhocRadius = std::max(5.0f, config.GetFloatDefault("AiPlayerbot.BotGroups.AdHoc.Radius", 50.0f));
    botGroupsAdhocPairCooldownSeconds = (uint32)config.GetIntDefault("AiPlayerbot.BotGroups.AdHoc.PairCooldownSeconds", 600);
    botGroupsAdhocWorldThread = config.GetBoolDefault("AiPlayerbot.BotGroups.AdHoc.WorldThread", false);
    botGroupsAdhocScanSlices = std::min<uint32>(64, (uint32)config.GetIntDefault("AiPlayerbot.BotGroups.AdHoc.ScanSlices", 0));
    botGroupsAdhocScanBudgetUs = std::min<uint32>(20000, (uint32)config.GetIntDefault("AiPlayerbot.BotGroups.AdHoc.ScanBudgetUs", 0));
    botGroupsAdhocHelpUntilDone = config.GetBoolDefault("AiPlayerbot.BotGroups.AdHoc.HelpUntilDone", false);   // twow-repo#365
    // twow-repo#776 P3-AB2 (OB-00 01.12.2026): 0 = no filter, 2 = ad-hoc invites only within one GUID parity; any other value
    // is 0 with one error line (fail closed).
    botGroupsAdhocSameCohort = (uint32)config.GetIntDefault("AiPlayerbot.BotGroups.AdHoc.SameCohort", 0);
    if (!ai::adhoc_group::ValidSameCohort(botGroupsAdhocSameCohort))
    {
        sLog.outError("[BotGroup] config key=AdHoc.SameCohort value=%u result=0 (0 off, 2 same guid parity)", botGroupsAdhocSameCohort);
        botGroupsAdhocSameCohort = 0;
    }
    // BOT-12 (twow-repo#677, #628): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    botGroupsLeaderOtherMap = config.GetIntDefault("AiPlayerbot.BotGroups.LeaderOtherMap", 0);
    if (botGroupsLeaderOtherMap > 3)
    {
        sLog.outError("[BotGroup] config key=LeaderOtherMap value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", botGroupsLeaderOtherMap);
        botGroupsLeaderOtherMap = 0;
    }
    botGroupsLeaderOtherMapSeconds = std::min<uint32>(900, uint32(std::max<int32>(30, config.GetIntDefault("AiPlayerbot.BotGroups.LeaderOtherMapSeconds", 120))));
    // BOT-12 (twow-repo#677, #628): the world-thread group queue (GroupOpPolicy.h). Owner 08.11.2026: ON by default (BOT-12 v2
    // RESULT 24b75ea3), 0 = rollback; an unknown mode is the default (1).
    botGroupsOpQueue = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.OpQueue", 1));
    if (!ai::group_ops::ValidMode(botGroupsOpQueue))
    {
        sLog.outError("[GroupOps] config key=OpQueue value=%u result=1 (0 off = rollback, 1 all, 2 cohort B, 3 cohort A)", botGroupsOpQueue);
        botGroupsOpQueue = 1;
    }
    botGroupsOpQueueOpsPerTick = ai::group_ops::ClampOpsPerTick(config.GetIntDefault("AiPlayerbot.BotGroups.OpQueueOpsPerTick", 1));
    botGroupsOpQueueMaxDepth = ai::group_ops::ClampMaxDepth(config.GetIntDefault("AiPlayerbot.BotGroups.OpQueueMaxDepth", 2048));
    botGroupsOpQueueAlertAgeSeconds = ai::group_ops::ClampAlertAgeSeconds(config.GetIntDefault("AiPlayerbot.BotGroups.OpQueueAlertAgeSeconds", 60));
    // A3 step 6 (ADR-0041): the group manager (GroupManagerPolicy.h); an unknown mode is off.
    botGroupsManager = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.Manager", 0));
    if (!ai::group_mgr::ValidMode(botGroupsManager))
    {
        sLog.outError("[GroupMgr] config key=Manager value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", botGroupsManager);
        botGroupsManager = 0;
    }
    // A3-GERUEST-L60 7.2.11: status posts to the manager inbox; 0 = none, a negative value = 0, above the max = the max.
    botGroupsManagerStatusSeconds = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.Manager.StatusSeconds", 0));
    if (botGroupsManagerStatusSeconds > ai::manager_inbox::kStatusSecondsMax)
    {
        uint32 const clamped = ai::manager_inbox::ClampStatusSeconds(int32(botGroupsManagerStatusSeconds));
        sLog.outError("[GroupMgr] config key=Manager.StatusSeconds value=%d result=%u (0 off, 1..%u s)",
            int32(botGroupsManagerStatusSeconds), clamped, ai::manager_inbox::kStatusSecondsMax);
        botGroupsManagerStatusSeconds = clamped;
    }
    // A3 step 6 T30-1 (design T30 v1.1 5.1): the manager's group types (bit 1 ADHOC, bit 2 QUEST). Reserved bits are masked; a
    // type without status posts would form blind, so StatusSeconds 0 turns them off (F9 (a)). One error line each.
    botGroupsManagerTypes = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.Manager.Types", 0));
    int32 const typesRaw = int32(botGroupsManagerTypes);   // the configured value, sign included (a negative one is off)
    if (typesRaw < 0 || !ai::group_mgr::TypesValid(botGroupsManagerTypes))
    {
        uint32 const masked = typesRaw < 0 ? 0u : ai::group_mgr::SanitizeTypes(botGroupsManagerTypes);
        sLog.outError("[GroupMgr] config key=Manager.Types value=%d result=%u (bit 1 ADHOC, bit 2 QUEST, bit 4 DUNGEON)", typesRaw, masked);
        botGroupsManagerTypes = masked;
    }
    if (botGroupsManagerTypes && !botGroupsManagerStatusSeconds)
    {
        sLog.outError("[GroupMgr] config key=Manager.Types value=%u result=0 (needs Manager.StatusSeconds > 0)", botGroupsManagerTypes);
        botGroupsManagerTypes = ai::group_mgr::EffectiveTypes(botGroupsManagerTypes, botGroupsManagerStatusSeconds);
    }
    // A3 step 6 T30-1f (R9 V3, OB-10 12.11.2026): the Enter/Exit ack deadline, 10..20 s (GroupManagerPolicy.h); outside = the
    // nearest bound + one error line.
    botGroupsManagerAckTimeoutSeconds = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.Manager.AckTimeoutSeconds",
        int32(ai::group_mgr::kAckTimeoutSecondsDefault)));
    int32 const ackTimeoutRaw = int32(botGroupsManagerAckTimeoutSeconds);   // the configured value, sign included
    botGroupsManagerAckTimeoutSeconds = ai::group_mgr::ClampAckTimeoutSeconds(ackTimeoutRaw);
    if (int64(ackTimeoutRaw) != int64(botGroupsManagerAckTimeoutSeconds))
        sLog.outError("[GroupMgr] config key=Manager.AckTimeoutSeconds value=%d result=%u (%u..%u s)", ackTimeoutRaw,
            botGroupsManagerAckTimeoutSeconds, ai::group_mgr::kAckTimeoutSecondsMin, ai::group_mgr::kAckTimeoutSecondsMax);
    // A3 step 6 T33-0 (design T33 v1.1 5.1, measurement only): the meeting shadow. An unknown or negative value is off; without
    // a manager group type there is nothing to measure, so Types 0 turns it off too. One error line each.
    botGroupsManagerGather = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.Manager.Gather", 0));
    if (!ai::group_mgr::GatherValid(botGroupsManagerGather))
    {
        sLog.outError("[GroupMgr] config key=Manager.Gather value=%d result=off (0 off, 1 all, 2 cohort B, 3 cohort A)",
            int32(botGroupsManagerGather));
        botGroupsManagerGather = 0;
    }
    if (botGroupsManagerGather && !botGroupsManagerTypes)
    {
        sLog.outError("[GroupMgr] config key=Manager.Gather value=%u result=0 (needs Manager.Types > 0)", botGroupsManagerGather);
        botGroupsManagerGather = ai::group_mgr::EffectiveGather(botGroupsManagerGather, botGroupsManagerTypes);
    }
    // A3 step 6 T33-1 (OB-00 13.11.2026 (a)): the meeting lever, its own key. It acts only with 1, and only on the QUEST groups
    // of the Gather arm; it needs Gather != 0 (read after Gather). An unknown or negative value is 0. One error line each.
    botGroupsManagerGatherLever = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.Manager.Gather.Lever", 0));
    if (!ai::group_mgr::GatherLeverValid(botGroupsManagerGatherLever))
    {
        sLog.outError("[GroupMgr] config key=Manager.Gather.Lever value=%d result=0 (0 off, 1 on)", int32(botGroupsManagerGatherLever));
        botGroupsManagerGatherLever = 0;
    }
    if (botGroupsManagerGatherLever && !botGroupsManagerGather)
    {
        sLog.outError("[GroupMgr] config key=Manager.Gather.Lever value=%u result=0 (needs Manager.Gather > 0)",
            botGroupsManagerGatherLever);
        botGroupsManagerGatherLever = ai::group_mgr::EffectiveGatherLever(botGroupsManagerGatherLever, botGroupsManagerGather);
    }
    // L1 (owner 07.11.2026): code default 1; only "0" is off, any other value is 1. Read as a string: GetIntDefault is atoi,
    // which would turn a non-numeric value such as "on" into 0 (rollback).
    botGroupsResetRaidsRealInviterOnly = ai::lockout::SwitchOn(config.GetStringDefault("AiPlayerbot.BotGroups.ResetRaidsRealInviterOnly", "1"));
    // A3 lever 2 (ADR-0041): the group write path (GroupOpPolicy.h WritePathApplies); an unknown mode is off.
    botGroupsWritePath = uint32(config.GetIntDefault("AiPlayerbot.BotGroups.WritePath", 0));
    if (!ai::group_ops::ValidMode(botGroupsWritePath))
    {
        sLog.outError("[GroupWrite] config key=WritePath value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", botGroupsWritePath);
        botGroupsWritePath = 0;
    }
    // A3 step 3 (ADR-0041): the per-bot supervisor (SupervisorPolicy.h, Supervisor.cpp); an unknown mode is off.
    supervisor = uint32(config.GetIntDefault("AiPlayerbot.Supervisor", 0));
    if (!ai::supervisor::ValidMode(supervisor))
    {
        sLog.outError("[Supervisor] config key=Supervisor value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", supervisor);
        supervisor = 0;
    }
    // A3 step 3 behaviour pair 1 (SupervisorShadow.cpp): the arbiter shadow; A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2,
    // default 2 since the C-unit ADOPT, OB-00 12.11.2026; 0 = rollback): 2 = enforcement on the travel target
    // (SupervisorEnforce.cpp, the shadow stays on). Only where AiPlayerbot.Supervisor runs (default 0). Above 2 is off.
    supervisorArbiter = uint32(config.GetIntDefault("AiPlayerbot.Supervisor.Arbiter", 2));
    if (!ai::supervisor::ValidArbiter(supervisorArbiter))
    {
        sLog.outError("[Supervisor] config key=Supervisor.Arbiter value=%u result=off (0 off, 1 shadow, 2 enforce; default 2)", supervisorArbiter);
        supervisorArbiter = 0;
    }
    // A3 step 3 T02-a: the arbiter probe (Supervisor::ProbeTick, SupervisorEnforce.cpp) on the probe bots; above 1 is off.
    supervisorArbiterProbe = uint32(config.GetIntDefault("AiPlayerbot.Supervisor.ArbiterProbe", 0));
    if (supervisorArbiterProbe > 1)
    {
        sLog.outError("[Supervisor] config key=Supervisor.ArbiterProbe value=%u result=off (0 off, 1 probe)", supervisorArbiterProbe);
        supervisorArbiterProbe = 0;
    }
    // twow-repo#726: the late arm (Supervisor::ArmLateTick, SupervisorEnforce.cpp); above 1 is off.
    supervisorArmLate = uint32(config.GetIntDefault("AiPlayerbot.Supervisor.ArmLate", 0));
    if (supervisorArmLate > 1)
    {
        sLog.outError("[Supervisor] config key=Supervisor.ArmLate value=%u result=off (0 off, 1 late arm)", supervisorArmLate);
        supervisorArmLate = 0;
    }
    ai::supervisor::SetArbiterArmLateField(supervisorArmLate != 0);
    // twow-repo#561: UndoFollow keeps a real player's master (SupervisorGroup.cpp, SupervisorGroupPolicy.h PlanUndoFollow); above 1 is off.
    supervisorKeepPlayerMaster = uint32(config.GetIntDefault("AiPlayerbot.Supervisor.KeepPlayerMaster", 0));
    if (supervisorKeepPlayerMaster > 1)
    {
        sLog.outError("[Supervisor] config key=Supervisor.KeepPlayerMaster value=%u result=off (0 off, 1 keep)", supervisorKeepPlayerMaster);
        supervisorKeepPlayerMaster = 0;
    }
    // twow-repo#561 yield: a bot that follows a real player yields plan, lane and gate (Supervisor.cpp YieldTick); above 1 is off.
    supervisorYieldPlayerMaster = uint32(config.GetIntDefault("AiPlayerbot.Supervisor.YieldPlayerMaster", 0));
    if (supervisorYieldPlayerMaster > 1)
    {
        sLog.outError("[Supervisor] config key=Supervisor.YieldPlayerMaster value=%u result=off (0 off, 1 yield)", supervisorYieldPlayerMaster);
        supervisorYieldPlayerMaster = 0;
    }
    // T33-1 silent trap (OB-00 20.11.2026, R3 logging only): the lever is on but can never act (GroupGatherPolicy.h
    // LeverInertReasons). One note line, no clamp, no ERROR prefix (kits read "ERROR:[GroupMgr] config key=" as a clamp line);
    // the arbiter alone can be lifted later by the console: then the soft tag (LeverInertHard false; OB-60 R3 20.11.).
    if (std::uint32_t const leverInert = ai::group_mgr::LeverInertReasons(botGroupsManagerGatherLever, botGroupsManagerGather,
            botGroupsManager, botGroupsManagerTypes, supervisor, supervisorArbiter))
    {
        std::string names;
        for (std::uint32_t bit = 1u; bit <= ai::group_mgr::kLeverInertCohorts; bit <<= 1)
            if ((leverInert & bit) && ai::group_mgr::LeverInertName(bit))
                names += (names.empty() ? "" : ",") + std::string(ai::group_mgr::LeverInertName(bit));
        sLog.outBasic("[GroupMgr] %s reasons=%s lever=%u gather=%u manager=%u types=%u supervisor=%u arbiter=%u",
            ai::group_mgr::LeverInertHard(leverInert) ? "lever_inert" : "lever_pending", names.c_str(), botGroupsManagerGatherLever,
            botGroupsManagerGather, botGroupsManager, botGroupsManagerTypes, supervisor, supervisorArbiter);
    }
    // A3 step 3 planner P-1: the band table path (BandTable.cpp); "" = off.
    plannerBandTable = config.GetStringDefault("AiPlayerbot.Planner.BandTable", "");
    // A3 step 3 planner P-2b (A3-S3-PLANER-ENTWURF.md v0.3 section 8): the planner in the supervisor tick (PlannerShadow.cpp).
    planner = uint32(config.GetIntDefault("AiPlayerbot.Planner", 0));
    if (planner > 2)
    {
        sLog.outError("[Planner] config key=Planner value=%u result=off (0 off, 1 shadow, 2 plan pick acts)", planner);
        planner = 0;
    }
    // twow-repo#726 F4 (OB-60 review 9f5669b7, OB-10 5a445aa4 + Nachtrag 1): the P-2b seconds keys are read signed and clamped to
    // the nearest bound with one error line (a negative value no longer wraps at * 1000u, MinBindSec 0 no longer turns the feed
    // and rule 5 off). 0 stays valid where the conf.dist documents it (MaxIdleSec 0 = never, MaxHoldSec 0 = off). The echo shows
    // the clamped value.
    auto const plannerSec = [this](char const* key, int32 def, int32 lo, int32 hi) -> uint32
    {
        int32 const raw = config.GetIntDefault(key, def);
        int32 const v = raw < lo ? lo : (raw > hi ? hi : raw);
        if (v != raw)
            sLog.outError("[Planner] config key=%s value=%d result=%d (%d..%d)", key + 12, raw, v, lo, hi);
        return uint32(v);
    };
    plannerMargin = config.GetFloatDefault("AiPlayerbot.Planner.Margin", 15.0f);
    plannerMinBindSec = plannerSec("AiPlayerbot.Planner.MinBindSec", 120, 1, 3600);
    plannerMaxIdleSec = plannerSec("AiPlayerbot.Planner.MaxIdleSec", 300, 0, 3600);
    plannerMinDwellSec = plannerSec("AiPlayerbot.Planner.MinDwellSec", 120, 0, 3600);
    // twow-repo#776: the mode guard bits (PlannerShadowPolicy.h ValidModeGuard); an unknown bit, or bit 8 without bit 4, makes it 0
    // (fail closed).
    plannerModeGuard = uint32(config.GetIntDefault("AiPlayerbot.Planner.ModeGuard", 15));
    if (!ai::planner::ValidModeGuard(plannerModeGuard))
    {
        sLog.outError("[Planner] config key=Planner.ModeGuard value=%u result=0 (bits 1 budget cut, 2 reward, 4 two tier-C plans, "
            "8 dwell; 8 needs 4)", plannerModeGuard);
        plannerModeGuard = 0;
    }
    // BH-1 #1(a) (PlannerShadowPolicy.h ExpireStep::DeniedNoGrind): 0 off, 1 deny the grind-pick expire of a bot without grind
    // trips; any other value is 0 (off) with one error line.
    plannerNoGrindTripDeny = uint32(config.GetIntDefault("AiPlayerbot.Planner.NoGrindTripDeny", 0));
    if (!ai::planner::ValidNoGrindTripDeny(plannerNoGrindTripDeny))
    {
        sLog.outError("[Planner] config key=Planner.NoGrindTripDeny value=%u result=0 (0 off, 1 on)", plannerNoGrindTripDeny);
        plannerNoGrindTripDeny = 0;
    }
    plannerMaxCandidates = uint32(config.GetIntDefault("AiPlayerbot.Planner.MaxCandidates", 32));
    plannerBudgetMs = uint32(config.GetIntDefault("AiPlayerbot.Planner.BudgetMs", 2));
    plannerDeadWaitMaxSec = plannerSec("AiPlayerbot.Planner.DeadWaitMaxSec", 600, 0, 3600);
    // twow-repo#776 (review 282711fa #2): the W8 wait belongs to one objective pick (PlannerShadowPolicy.h DeadWaitCounts); 0 or 1,
    // anything else is 0 (off) with one error line.
    plannerDeadWaitReset = uint32(config.GetIntDefault("AiPlayerbot.Planner.DeadWaitReset", 0));
    if (!ai::planner::ValidDeadWaitReset(plannerDeadWaitReset))
    {
        sLog.outError("[Planner] config key=Planner.DeadWaitReset value=%u result=0 (0 off, 1 on)", plannerDeadWaitReset);
        plannerDeadWaitReset = 0;
    }
    // twow-repo#776 FixCohort (PlannerShadowPolicy.h FixValue): which bots DeadWaitReset, MaxHoldQuality and NoGrindTripDeny reach;
    // 1 all (default), 2 cohort B, 3 cohort A, 0 none; any other value reaches no bot (0) with one error line.
    plannerFixCohort = uint32(config.GetIntDefault("AiPlayerbot.Planner.FixCohort", 1));
    if (!ai::planner::ValidFixCohort(plannerFixCohort))
    {
        sLog.outError("[Planner] config key=Planner.FixCohort value=%u result=0 (no bot; 0 none, 1 all, 2 cohort B, 3 cohort A)",
            plannerFixCohort);
        plannerFixCohort = 0;
    }
    plannerDeadProbeYards = config.GetFloatDefault("AiPlayerbot.Planner.DeadProbeYards", 40.0f);
    plannerRouteFactor = config.GetFloatDefault("AiPlayerbot.Planner.RouteFactor", 1.3f);
    plannerDangerCells = uint32(config.GetIntDefault("AiPlayerbot.Planner.DangerCells", 8));
    plannerDangerTopN = uint32(config.GetIntDefault("AiPlayerbot.Planner.DangerTopN", 6));
    plannerDangerPenalty = config.GetFloatDefault("AiPlayerbot.Planner.DangerPenalty", 0.0f);
    plannerSwitchCost = config.GetFloatDefault("AiPlayerbot.Planner.SwitchCost", 0.0f);
    plannerBrainBonusMax = config.GetFloatDefault("AiPlayerbot.Planner.BrainBonusMax", 0.0f);
    plannerTurnInWorkSec = config.GetFloatDefault("AiPlayerbot.Planner.TurnInWorkSec", 0.0f);
    plannerGrindKillsPerMin = config.GetFloatDefault("AiPlayerbot.Planner.GrindKillsPerMin", 2.0f);
    plannerMaxHoldSec = plannerSec("AiPlayerbot.Planner.MaxHoldSec", 1800, 0, 86400);
    // twow-repo#776 max-hold quality (PlannerShadowPolicy.h kMaxHold*): bits 1 reachable, 2 not parked, 4 value > 0, 8 due incumbent;
    // an unknown bit makes it 0 (off) with one error line.
    plannerMaxHoldQuality = uint32(config.GetIntDefault("AiPlayerbot.Planner.MaxHoldQuality", 0));
    if (!ai::planner::ValidMaxHoldQuality(plannerMaxHoldQuality))
    {
        sLog.outError("[Planner] config key=Planner.MaxHoldQuality value=%u result=0 (bits 1 reachable, 2 not parked, 4 value, "
            "8 incumbent)", plannerMaxHoldQuality);
        plannerMaxHoldQuality = 0;
    }
    plannerRepeatableRetakeSec = plannerSec("AiPlayerbot.Planner.RepeatableRetakeSec", 1800, 0, 86400);
    plannerRepeatableMaxPerHour = uint32(config.GetIntDefault("AiPlayerbot.Planner.RepeatableMaxPerHour", 1));
    plannerRelocMinYards = config.GetFloatDefault("AiPlayerbot.Planner.RelocMinYards", 60.0f);
    plannerRelocSlack = config.GetFloatDefault("AiPlayerbot.Planner.RelocSlack", 1.5f);
    if (plannerMaxCandidates > 64)
        plannerMaxCandidates = 64;   // the candidate array of the tick (PlannerShadow.cpp kMaxCandidates)
    // A3 step 3 planner S5 (twow-repo#726): the [PlanTime] line per plan; any value but 0 / 1 is off (fail closed).
    plannerTimeTrace = uint32(config.GetIntDefault("AiPlayerbot.Planner.TimeTrace", 0));
    if (!ai::planner::ValidTimeTrace(plannerTimeTrace))
    {
        sLog.outError("[Planner] config key=Planner.TimeTrace value=%u result=0 (0 off, 1 on)", plannerTimeTrace);
        plannerTimeTrace = 0;
    }
    // A3 step 3 planner S5 F1 (twow-repo#726, F1-ENTWURF-v0.2): the giver prefilter (cohort rule 0-3; above 3 is 0, fail closed) and
    // its verify (every N-th prefiltered giver fetch also runs the original list; 0 = never).
    plannerGiverPrefilter = uint32(config.GetIntDefault("AiPlayerbot.Planner.GiverPrefilter", 0));
    if (plannerGiverPrefilter > 3)
    {
        sLog.outError("[Planner] config key=Planner.GiverPrefilter value=%u result=0 (0 off, 1 all, 2 cohort B, 3 cohort A)",
            plannerGiverPrefilter);
        plannerGiverPrefilter = 0;
    }
    plannerGiverPrefilterVerify = uint32(config.GetIntDefault("AiPlayerbot.Planner.GiverPrefilterVerify", 0));
    // A3 step 3 planner S5 F1-IX (twow-repo#726, IX-ENTWURF-v0.2): the giver index (cohort rule 0-3; above 3 is 0, fail closed; read
    // before LoadQuestTravelTable, which builds the index only when this is not 0) and its verify (every N-th index fetch also runs
    // the original walk; 0 = never).
    plannerGiverIndex = uint32(config.GetIntDefault("AiPlayerbot.Planner.GiverIndex", 0));
    if (plannerGiverIndex > 3)
    {
        sLog.outError("[Planner] config key=Planner.GiverIndex value=%u result=0 (0 off, 1 all, 2 cohort B, 3 cohort A)",
            plannerGiverIndex);
        plannerGiverIndex = 0;
    }
    plannerGiverIndexVerify = uint32(config.GetIntDefault("AiPlayerbot.Planner.GiverIndexVerify", 0));
    // A3 step 3 planner PLAN-COST-01 C1 (twow-repo#776, DESIGN-PLAN-COST-01 section 3 (b)): the fetch by key of the planner's turn-in
    // and objective fetches (cohort rule 0-3; above 3 is 0, fail closed; read before LoadQuestTravelTable, which builds the walk rank
    // only when this is not 0) and its verify (every N-th fetch by key also runs the walk; 0 = never).
    plannerQuestFetchByKey = uint32(config.GetIntDefault("AiPlayerbot.Planner.QuestFetchByKey", 0));
    if (plannerQuestFetchByKey > 3)
    {
        sLog.outError("[Planner] config key=Planner.QuestFetchByKey value=%u result=0 (0 off, 1 all, 2 cohort B, 3 cohort A)",
            plannerQuestFetchByKey);
        plannerQuestFetchByKey = 0;
    }
    plannerQuestFetchByKeyVerify = uint32(config.GetIntDefault("AiPlayerbot.Planner.QuestFetchByKeyVerify", 0));
    // A3 step 3 planner P-3a (P3-ENTWURF-v0.2 section 8, OB-00 F2 (a)): the write cohort of Planner = 2; above 3 is 0 (fail closed,
    // never "all"). [ArbiterMin] gets plan= only at Planner = 2.
    plannerWriteCohort = uint32(config.GetIntDefault("AiPlayerbot.Planner.WriteCohort", 0));
    if (plannerWriteCohort > ai::planner::kWriteCohortMax)
    {
        sLog.outError("[Planner] config key=Planner.WriteCohort value=%u result=0 (0 none, 1 all, 2 cohort B, 3 cohort A)",
            plannerWriteCohort);
        plannerWriteCohort = ai::planner::WriteCohortOf(plannerWriteCohort);
    }
    ai::supervisor::SetArbiterPlanField(planner == 2);
    // A3 R9 / R2 wiring pair R9-2 (twow-repo#575, R9-PREREG C2): the progress meter's switch (a cohort mode) and its shadow key.
    replan = uint32(config.GetIntDefault("AiPlayerbot.Replan", 0));
    if (replan > 3)
    {
        sLog.outError("[Replan] config key=Replan value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", replan);
        replan = 0;
    }
    replanShadow = uint32(config.GetIntDefault("AiPlayerbot.Replan.Shadow", 0));
    if (replanShadow > 1)
    {
        sLog.outError("[Replan] config key=Replan.Shadow value=%u result=off (0 off, 1 shadow)", replanShadow);
        replanShadow = 0;
    }
    // A3 step 5 (ADR-0041): the combat rule, parts HealerStart, PriestOverlay, RestBeforePull and ProgressGuard (CombatRulePolicy.h); an unknown
    // mode is off.
    combatRuleHealerStart = uint32(config.GetIntDefault("AiPlayerbot.CombatRule.HealerStart", 0));
    if (combatRuleHealerStart > 3)
        combatRuleHealerStart = 0;
    combatRulePriestOverlay = uint32(config.GetIntDefault("AiPlayerbot.CombatRule.PriestOverlay", 0));
    if (combatRulePriestOverlay > 3)
        combatRulePriestOverlay = 0;
    combatRuleTankOverlay = uint32(config.GetIntDefault("AiPlayerbot.CombatRule.TankOverlay", 0));
    if (combatRuleTankOverlay > 3)
        combatRuleTankOverlay = 0;
    combatRuleTankTargetTrace = ai::tank_target::ClampMode(config.GetIntDefault("AiPlayerbot.CombatRule.TankTargetTrace", 0));
    combatRuleRestBeforePull = uint32(config.GetIntDefault("AiPlayerbot.CombatRule.RestBeforePull", 0));
    if (combatRuleRestBeforePull > 3)
        combatRuleRestBeforePull = 0;
    combatRuleRestStartHp = ai::combat_rule::ClampStartHp(config.GetIntDefault("AiPlayerbot.CombatRule.RestStartHp", 60));
    combatRuleRestStartMana = ai::combat_rule::ClampStartMana(config.GetIntDefault("AiPlayerbot.CombatRule.RestStartMana", 40));
    combatRuleProgressGuard = uint32(config.GetIntDefault("AiPlayerbot.CombatRule.ProgressGuard", 0));
    if (combatRuleProgressGuard > 3)
        combatRuleProgressGuard = 0;
    combatRuleProgressDeadlineSeconds = ai::combat_rule::ClampProgressDeadline(config.GetIntDefault("AiPlayerbot.CombatRule.ProgressDeadlineSeconds", 15));
    combatRuleProgressBreakSeconds = ai::combat_rule::ClampProgressBreak(config.GetIntDefault("AiPlayerbot.CombatRule.ProgressBreakSeconds", 45),
        combatRuleProgressDeadlineSeconds);
    combatRuleProgressBackoffMs = ai::combat_rule::ClampProgressBackoffMs(config.GetIntDefault("AiPlayerbot.CombatRule.ProgressBackoffMs", 1000));
    combatRuleProgressIgnoreSeconds = ai::combat_rule::ClampProgressIgnore(config.GetIntDefault("AiPlayerbot.CombatRule.ProgressIgnoreSeconds", 120));
    combatRuleTargetRule = uint32(config.GetIntDefault("AiPlayerbot.CombatRule.TargetRule", 0));
    if (combatRuleTargetRule > 3)
        combatRuleTargetRule = 0;
    combatRuleTargetBackoffMs = ai::combat_rule::ClampTargetBackoffMs(config.GetIntDefault("AiPlayerbot.CombatRule.TargetBackoffMs", 2000));
    // A3 step 2 (ADR-0041): the quest book core QB-K (QuestBookPolicy.h, QuestBook.cpp); an unknown mode is off.
    questBook = uint32(config.GetIntDefault("AiPlayerbot.QuestBook", 0));
    if (!ai::questbook::ValidMode(questBook))
    {
        sLog.outError("[QuestBook] config key=QuestBook value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questBook);
        questBook = 0;
    }
    questBookShadow = config.GetIntDefault("AiPlayerbot.QuestBook.Shadow", 0) != 0;
    questBookAboveLevels = std::min<uint32>(10, uint32(std::max(0, config.GetIntDefault("AiPlayerbot.QuestBook.AboveLevels", 1))));
    questBookStaleCompleteSeconds = std::clamp<uint32>(uint32(std::max(0, config.GetIntDefault("AiPlayerbot.QuestBook.StaleCompleteSeconds", 1800))), 60, 86400);
    questBookExclude = ai::quest_feasibility::ParseQuestIdList(config.GetStringDefault("AiPlayerbot.QuestBook.Exclude", ""));
    // A3 step 2 QB-S (QuestSourcePolicy.h): source choice and quest order; acts only where the quest book is active.
    questBookSourceChoice = uint32(config.GetIntDefault("AiPlayerbot.QuestBook.SourceChoice", 0));
    if (!ai::questbook::ValidMode(questBookSourceChoice))
    {
        sLog.outError("[QuestBook] config key=QuestBook.SourceChoice value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questBookSourceChoice);
        questBookSourceChoice = 0;
    }
    questBookKillSeconds = std::clamp(config.GetFloatDefault("AiPlayerbot.QuestBook.KillSeconds", 12.0f), 1.0f, 120.0f);
    questBookSingleSpawnMargin = std::clamp(config.GetFloatDefault("AiPlayerbot.QuestBook.SingleSpawnMargin", 1.5f), 1.0f, 10.0f);
    // A3 step 2 QB-B (QuestBundlePolicy.h): giver sites by quests per second; acts only where the quest book is active.
    questBookBundle = uint32(config.GetIntDefault("AiPlayerbot.QuestBook.Bundle", 0));
    if (!ai::questbook::ValidMode(questBookBundle))
    {
        sLog.outError("[QuestBook] config key=QuestBook.Bundle value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questBookBundle);
        questBookBundle = 0;
    }
    questBookBundleRadius = ai::questbundle::ClampRadius(config.GetIntDefault("AiPlayerbot.QuestBook.BundleRadius", 100));
    // A3 step 2 H5 (QuestNeedPolicy.h): need per open objective + quest item use by need; an unknown mode is off.
    questBookNeedPerObjective = uint32(config.GetIntDefault("AiPlayerbot.QuestBook.NeedPerObjective", 0));
    if (!ai::quest_need::ValidMode(questBookNeedPerObjective))
    {
        sLog.outError("[QuestNeed] config key=QuestBook.NeedPerObjective value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questBookNeedPerObjective);
        questBookNeedPerObjective = 0;
    }
    questBookNeedPerObjectiveItemUse = config.GetIntDefault("AiPlayerbot.QuestBook.NeedPerObjective.ItemUse", 0) != 0;
    questBookNeedPerObjectiveLog = config.GetIntDefault("AiPlayerbot.QuestBook.NeedPerObjective.Log", 0) != 0;
    questGroupsEnable = (uint32)config.GetIntDefault("AiPlayerbot.QuestGroups.Enable", 0);
    questGroupsScanSeconds = std::max<uint32>(10, config.GetIntDefault("AiPlayerbot.QuestGroups.ScanSeconds", 60));
    questGroupsScanSlices = std::min<uint32>(64, (uint32)config.GetIntDefault("AiPlayerbot.QuestGroups.ScanSlices", 0));
    questGroupsScanBudgetUs = std::min<uint32>(20000, (uint32)config.GetIntDefault("AiPlayerbot.QuestGroups.ScanBudgetUs", 0));
    questGroupsOneHeavyStep = config.GetBoolDefault("AiPlayerbot.QuestGroups.OneHeavyStep", false);   // s7r
    questGroupsStagedOps = config.GetBoolDefault("AiPlayerbot.QuestGroups.StagedOps", false);   // twow-repo#627
    questGroupsMaxSize = std::min<uint32>(5, std::max<uint32>(2, config.GetIntDefault("AiPlayerbot.QuestGroups.MaxSize", 5)));
    questGroupsMaxSizeDrop = std::min<uint32>(5, std::max<uint32>(2, config.GetIntDefault("AiPlayerbot.QuestGroups.MaxSizeDrop", 3)));
    questGroupsLevelWindow = (uint32)config.GetIntDefault("AiPlayerbot.QuestGroups.LevelWindow", 3);
    questGroupsRecruitRadius = std::max(20.0f, config.GetFloatDefault("AiPlayerbot.QuestGroups.RecruitRadius", 800.0f));
    questGroupsRendezvousMinutes = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestGroups.RendezvousMinutes", 10));
    questGroupsNoProgressMinutes = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestGroups.NoProgressMinutes", 15));
    questGroupsTurnInWaitMinutes = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestGroups.TurnInWaitMinutes", 5));
    questGroupsMaxQuestMinutes = std::max<uint32>(5, config.GetIntDefault("AiPlayerbot.QuestGroups.MaxQuestMinutes", 60));
    questGroupsMaxAttempts = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestGroups.MaxAttempts", 3));
    questGroupsRetryCooldownMinutes = (uint32)config.GetIntDefault("AiPlayerbot.QuestGroups.RetryCooldownMinutes", 30);
    questGroupsSuggestedPlayers = config.GetBoolDefault("AiPlayerbot.QuestGroups.SuggestedPlayers", true);
    // twow-repo#627 GRP2030 dose levers 1 and 2 (default 0): WishScope 0/1 (other = 0 + error line); DeadQuestEnds 0 = off,
    // negative = 0 + error line; DeadQuestHours 1..48 (0 / negative = 6, above = 48, one error line).
    questGroupsManagerWishScope = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.WishScope", 0));
    if (questGroupsManagerWishScope > 1)
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.WishScope value=%d result=0 (0 or 1)", int32(questGroupsManagerWishScope));
        questGroupsManagerWishScope = 0;
    }
    questGroupsManagerDeadQuestEnds = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.DeadQuestEnds", 0));
    if (int32(questGroupsManagerDeadQuestEnds) < 0)
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.DeadQuestEnds value=%d result=0 (off)", int32(questGroupsManagerDeadQuestEnds));
        questGroupsManagerDeadQuestEnds = 0;
    }
    questGroupsManagerDeadQuestHours = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.DeadQuestHours", int32(ai::dead_quest::kHoursDefault)));
    {
        int32 const hoursRaw = int32(questGroupsManagerDeadQuestHours);
        questGroupsManagerDeadQuestHours = ai::dead_quest::ClampHours(hoursRaw);
        if (int64(hoursRaw) != int64(questGroupsManagerDeadQuestHours))
            sLog.outError("[GroupMgr] config key=QuestGroups.Manager.DeadQuestHours value=%d result=%u (1..%u)", hoursRaw,
                questGroupsManagerDeadQuestHours, ai::dead_quest::kHoursMax);
    }
    // twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1; default 0): WishSkipBlocked 0/1 (other = 0 + error line).
    questGroupsManagerWishSkipBlocked = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.WishSkipBlocked", 0));
    if (questGroupsManagerWishSkipBlocked > 1)
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.WishSkipBlocked value=%d result=0 (0 or 1)", int32(questGroupsManagerWishSkipBlocked));
        questGroupsManagerWishSkipBlocked = 0;
    }
    // twow-repo#627 H-NP0 lead check (OB-10 37a3bd1e; default 0): LeadCheck 0/1 (other = 0 + error line).
    questGroupsManagerLeadCheck = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.LeadCheck", 0));
    if (questGroupsManagerLeadCheck > 1)
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.LeadCheck value=%d result=0 (0 or 1)", int32(questGroupsManagerLeadCheck));
        questGroupsManagerLeadCheck = 0;
    }
    // twow-repo#627 H-NP1 (OB-10 a4981514; default 0): LeadReach 0 or 100-5000 yd (other = 0 + error line, OB-10 (5)); it narrows
    // the lead probe, so without LeadCheck 1 it has no effect (one note line, the value kept for the echo).
    questGroupsManagerLeadReach = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.LeadReach", 0));
    if (!ai::lead_probe::ReachValid(int32(questGroupsManagerLeadReach)))
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.LeadReach value=%d result=0 (0 or 100-5000)", int32(questGroupsManagerLeadReach));
        questGroupsManagerLeadReach = 0;
    }
    else if (questGroupsManagerLeadReach && !questGroupsManagerLeadCheck)
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.LeadReach value=%u note=no_effect (needs LeadCheck 1)",
            questGroupsManagerLeadReach);
    // twow-repo#627 keep-together lever (OB-10 7b38e913; default 0): 0 off, 1 all, 2 cohort B, 3 cohort A (other = 0 + error line).
    questGroupsManagerKeepTogether = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.KeepTogether", 0));
    if (!ai::keep_together::ModeValid(int32(questGroupsManagerKeepTogether)))
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.KeepTogether value=%d result=0 (0 off, 1 all, 2 cohort B, 3 cohort A)",
            int32(questGroupsManagerKeepTogether));
        questGroupsManagerKeepTogether = 0;
    }
    // V2 guild observation (#548 design note G3; default 0): GuildForm 0/1 (other = 0 + error line). Log only, no [ConfigEcho]
    // entry: the formed / minute2 fields show the key is on.
    questGroupsManagerGuildForm = uint32(config.GetIntDefault("AiPlayerbot.QuestGroups.Manager.GuildForm", 0));
    if (questGroupsManagerGuildForm > 1)
    {
        sLog.outError("[GroupMgr] config key=QuestGroups.Manager.GuildForm value=%d result=0 (0 or 1)", int32(questGroupsManagerGuildForm));
        questGroupsManagerGuildForm = 0;
    }
    // WS30-ELITE-QUEST-01 (OB-20 rule f6ab4497): a cohort mode (EliteQuestPolicy.h); an unknown mode is off. MinGroup / SoloLevelsAbove
    // outside their range: one error line, the default (never the nearest bound - ultracode review 28.11.). A negative value wraps
    // to a large uint32 (invalid too) and prints as the raw %d.
    questEliteDefer = uint32(config.GetIntDefault("AiPlayerbot.QuestElite.Defer", 0));
    if (!ai::elite_quest::ValidMode(questEliteDefer))
    {
        sLog.outError("[QuestElite] config key=QuestElite.Defer value=%d result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", int32(questEliteDefer));
        questEliteDefer = 0;
    }
    questEliteMinGroup = uint32(config.GetIntDefault("AiPlayerbot.QuestElite.MinGroup", int32(ai::elite_quest::DefaultMinGroup)));
    if (!ai::elite_quest::ValidMinGroup(int32(questEliteMinGroup)))
    {
        sLog.outError("[QuestElite] config key=QuestElite.MinGroup value=%d result=%u (valid 2..5)", int32(questEliteMinGroup),
            ai::elite_quest::DefaultMinGroup);
        questEliteMinGroup = ai::elite_quest::DefaultMinGroup;
    }
    questEliteSoloLevelsAbove = uint32(config.GetIntDefault("AiPlayerbot.QuestElite.SoloLevelsAbove", int32(ai::elite_quest::DefaultSoloLevelsAbove)));
    if (!ai::elite_quest::ValidSoloLevelsAbove(int32(questEliteSoloLevelsAbove)))
    {
        sLog.outError("[QuestElite] config key=QuestElite.SoloLevelsAbove value=%d result=%u (valid 0..99, 99 = rule 1b off)",
            int32(questEliteSoloLevelsAbove), ai::elite_quest::DefaultSoloLevelsAbove);
        questEliteSoloLevelsAbove = ai::elite_quest::DefaultSoloLevelsAbove;
    }
    farFollowMaxWalkDistance = config.GetFloatDefault("AiPlayerbot.FarFollowMaxWalkDistance", 400.0f);
    followTaxiEnable = config.GetBoolDefault("AiPlayerbot.FollowTaxi.Enable", true);
    formationSpacing = config.GetFloatDefault("AiPlayerbot.Formation.Spacing", 2.0f);
    formationCircleMaxRadius = config.GetFloatDefault("AiPlayerbot.Formation.CircleMaxRadius", 15.0f);
    formationMaxExtent = config.GetFloatDefault("AiPlayerbot.Formation.MaxExtent", 30.0f);
    questFirstProgressionTurnInStallSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInStallSeconds", 300));
    questFirstProgressionTurnInRouteCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInRouteCooldownSeconds", 120));
    questFirstProgressionProgressAwareObjectives = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.ProgressAwareObjectives", true);
    questFirstProgressionTurnInMaxDeathsOnRoute = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInMaxDeathsOnRoute", 2);
    questFirstProgressionGrindFallbackFailures = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.GrindFallbackFailures", 0)));
    questFirstProgressionFailureClasses = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.FailureClasses", false);
    questFirstProgressionFailureClassesGroupNeeded = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.FailureClasses.GroupNeeded", false);   // twow-repo#627 S7 hook
    questFirstProgressionResetOnProgressEvents = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.ResetOnProgressEvents", false);
    questFirstProgressionAbandonStructuralParked = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.AbandonStructuralParked", false);
    questFirstProgressionTransientCountsAfter = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TransientCountsAfter", 0)));
    // twow-repo#601 S3b: the hub pre-loop also asks the main loop's post-IsActive deferrals (acts only with FailureClasses).
    questFirstProgressionHubPreloopSameFilters = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.HubPreloopSameFilters", false);
    questFirstProgressionGrindMode = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.GrindMode", 0);
    // twow-repo#601 R01 v4: cohort mode of the S1 / S3 key groups (R01CohortPolicy.h), 0 = all bots.
    questFirstProgressionS1Cohort = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.S1Cohort", 0);
    questFirstProgressionS3Cohort = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.S3Cohort", 0);
    // twow-repo#601 S5a: the band step (QuestBandPolicy.h); the ladder file is read once at boot behind the switch (QuestBand.cpp).
    questFirstProgressionBandLadder = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.BandLadder", 0);
    if (questFirstProgressionBandLadder > 3)
    {
        sLog.outError("[QuestBand] config key=BandLadder value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questFirstProgressionBandLadder);
        questFirstProgressionBandLadder = 0;
    }
    questFirstProgressionBandLadderFile = config.GetStringDefault("AiPlayerbot.QuestFirstProgression.BandLadderFile", "");
    // twow-repo#601 S5a F1 / F2 (OB-00 23.10.2026): the band streak trigger and the same-zone lead, 0 = off, 1..10.
    questFirstProgressionBandStepAfterEmptySearches = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.BandStepAfterEmptySearches", 0);
    if (questFirstProgressionBandStepAfterEmptySearches > 10)
    {
        sLog.outError("[QuestBand] config key=BandStepAfterEmptySearches value=%u result=off (0 off, 1..10)", questFirstProgressionBandStepAfterEmptySearches);
        questFirstProgressionBandStepAfterEmptySearches = 0;
    }
    questFirstProgressionBandLadderSameZoneNext = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.BandLadderSameZoneNext", 0);
    if (questFirstProgressionBandLadderSameZoneNext > 10)
    {
        sLog.outError("[QuestBand] config key=BandLadderSameZoneNext value=%u result=off (0 off, 1..10)", questFirstProgressionBandLadderSameZoneNext);
        questFirstProgressionBandLadderSameZoneNext = 0;
    }
    // twow-repo#601 quest acceptance lever (iv) GiverFetchAnyQuest: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questFirstProgressionGiverFetchAnyQuest = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.GiverFetchAnyQuest", 0);
    if (questFirstProgressionGiverFetchAnyQuest > 2)
    {
        sLog.outError("[QuestFirstRoute] config key=GiverFetchAnyQuest value=%u result=off (0 off, 1 all, 2 cohort B)", questFirstProgressionGiverFetchAnyQuest);
        questFirstProgressionGiverFetchAnyQuest = 0;
    }
    // twow-repo#738 L03 QuestGiver.MaxLevelZeroFix (default 1 after K-2 ADOPT, owner 22.11.2026): an unknown mode is the default
    // (CohortPolicy.h: 0 off = rollback, 1 all, 2 cohort B, 3 cohort A).
    questGiverMaxLevelZeroFix = config.GetIntDefault("AiPlayerbot.QuestGiver.MaxLevelZeroFix", 1);
    if (questGiverMaxLevelZeroFix > 3)
    {
        sLog.outError("[QuestFirstRoute] config key=QuestGiver.MaxLevelZeroFix value=%u result=default 1 (0 off = rollback, 1 all, 2 cohort B, 3 cohort A)", questGiverMaxLevelZeroFix);
        questGiverMaxLevelZeroFix = 1;
    }
    // twow-repo#601 SkipSkillLockedObjectives: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questFirstProgressionSkipSkillLockedObjectives = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.SkipSkillLockedObjectives", 0);
    if (questFirstProgressionSkipSkillLockedObjectives > 2)
    {
        sLog.outError("[QuestFirstRoute] config key=SkipSkillLockedObjectives value=%u result=off (0 off, 1 all, 2 cohort B)", questFirstProgressionSkipSkillLockedObjectives);
        questFirstProgressionSkipSkillLockedObjectives = 0;
    }
    // twow-repo#601 cand4 (i) StaleObjectiveFilter: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B); the parameters
    // are clamped (failures and bots fit the 8 failures kept per objective; window and mark 60 s .. 1 day).
    // Default 1 since the owner adoption "ja bringen" 04.11.2026 (cand4G RESULT ADOPT fad2d62a, twow-repo#601); 0 = rollback.
    questFirstProgressionStaleObjectiveFilter = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleObjectiveFilter", 1);
    // twow-repo#601 crossover (OB-00 31.10.2026): 3 = only cohort A (CohortPolicy ModeOnlyA).
    if (questFirstProgressionStaleObjectiveFilter > 3)
    {
        sLog.outError("[StaleObjective] config key=StaleObjectiveFilter value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questFirstProgressionStaleObjectiveFilter);
        questFirstProgressionStaleObjectiveFilter = 0;
    }
    questFirstProgressionStaleObjectiveFailures = std::min<uint32>(8, uint32(std::max<int32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleObjectiveFilter.Failures", 4))));
    questFirstProgressionStaleObjectiveBots = std::min<uint32>(8, uint32(std::max<int32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleObjectiveFilter.Bots", 3))));
    questFirstProgressionStaleObjectiveWindowSeconds = std::min<uint32>(86400, uint32(std::max<int32>(60, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleObjectiveFilter.WindowSeconds", 3600))));
    questFirstProgressionStaleObjectiveSeconds = std::min<uint32>(86400, uint32(std::max<int32>(60, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleObjectiveFilter.Seconds", 3600))));
    // A3-GERUEST-L60 8.4 lever 3: 0 per-thread rebuild (default, rollback), 1 published snapshot; another value is 0.
    questFirstProgressionStaleObjectiveFilterLockFree = uint32(config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleObjectiveFilter.LockFree", 0));
    if (questFirstProgressionStaleObjectiveFilterLockFree > 1)
    {
        sLog.outError("[StaleObjective] config key=StaleObjectiveFilter.LockFree value=%u result=0 (0 per-thread rebuild, 1 published snapshot)",
            questFirstProgressionStaleObjectiveFilterLockFree);
        questFirstProgressionStaleObjectiveFilterLockFree = 0;
    }
    // twow-repo#601 owner rule R1: StaleKeepZone, an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A); the
    // keep time 60 s .. 1 h. StartZoneMinLevel: 0 off (rollback), 2..60 (1 would gate nothing), default 5 since the SZM adoption
    // (10.11.2026).
    questFirstProgressionStaleKeepZone = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleKeepZone", 0);
    if (questFirstProgressionStaleKeepZone > 3)
    {
        sLog.outError("[ZoneKeep] config key=StaleKeepZone value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questFirstProgressionStaleKeepZone);
        questFirstProgressionStaleKeepZone = 0;
    }
    questFirstProgressionStaleKeepZoneSeconds = std::min<uint32>(3600, uint32(std::max<int32>(60, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StaleKeepZone.Seconds", 900))));
    questFirstProgressionStartZoneMinLevel = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StartZoneMinLevel", 5)));
    if (questFirstProgressionStartZoneMinLevel == 1 || questFirstProgressionStartZoneMinLevel > 60)
    {
        sLog.outError("[ZoneKeep] config key=StartZoneMinLevel value=%u result=off (0 off, 2..60)", questFirstProgressionStartZoneMinLevel);
        questFirstProgressionStartZoneMinLevel = 0;
    }
    // .Cohort (CohortPolicy.h): 0 nobody, 1 all (default), 2 cohort B, 3 cohort A; an unknown value acts like 1 (the level key alone
    // switches the gate).
    questFirstProgressionStartZoneMinLevelCohort = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.Cohort", 1);
    if (questFirstProgressionStartZoneMinLevelCohort > 3)
    {
        sLog.outError("[ZoneKeep] config key=StartZoneMinLevel.Cohort value=%u result=1 (1 all, 2 cohort B, 3 cohort A)", questFirstProgressionStartZoneMinLevelCohort);
        questFirstProgressionStartZoneMinLevelCohort = 1;
    }
    // twow-repo#601 owner rule R1, package "start-zone rule complete" (OB-00 08.11.2026, ZoneKeepPolicy.h): 0 off (rollback),
    // 1 on (default since the SZM adoption, 10.11.2026); any other value acts like 0. It acts only where StartZoneMinLevel holds the bot
    // (.Cohort selection).
    questFirstProgressionStartZoneComplete = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.Complete", 1);
    if (questFirstProgressionStartZoneComplete != 0 && !ai::zone_keep::CompleteOn(int32(questFirstProgressionStartZoneComplete)))
    {
        sLog.outError("[ZoneKeep] config key=StartZoneMinLevel.Complete value=%u result=off (0 off, 1 on)", questFirstProgressionStartZoneComplete);
        questFirstProgressionStartZoneComplete = 0;
    }
    // twow-repo#575 SZF-Q (BOT-14 #703, ZoneKeepPolicy.h): the objective window of a held bot. Mode: 0 off (default, rollback),
    // 1 all, 2 cohort B, 3 cohort A; any other value acts like 0 (logged). .AboveLevels clamped to 1..3 (logged), default 2.
    questFirstProgressionStartZoneObjectiveWindow = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.ObjectiveWindow", 0);
    int32 const objectiveWindowRaw = int32(questFirstProgressionStartZoneObjectiveWindow);
    questFirstProgressionStartZoneObjectiveWindow = ai::zone_keep::ClampObjectiveWindowMode(objectiveWindowRaw);
    if (int32(questFirstProgressionStartZoneObjectiveWindow) != objectiveWindowRaw)
        sLog.outError("[ZoneKeep] config key=StartZoneMinLevel.ObjectiveWindow value=%d result=off (0 off, 1 all, 2 cohort B, 3 cohort A)",
            objectiveWindowRaw);
    questFirstProgressionStartZoneObjectiveWindowAbove = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.ObjectiveWindow.AboveLevels",
        int32(ai::zone_keep::ObjectiveWindowAboveDefault));
    int32 const objectiveWindowAboveRaw = int32(questFirstProgressionStartZoneObjectiveWindowAbove);
    questFirstProgressionStartZoneObjectiveWindowAbove = ai::zone_keep::ClampAboveLevels(objectiveWindowAboveRaw);
    if (int32(questFirstProgressionStartZoneObjectiveWindowAbove) != objectiveWindowAboveRaw)
        sLog.outError("[ZoneKeep] config key=StartZoneMinLevel.ObjectiveWindow.AboveLevels value=%d result=%u (1..3)", objectiveWindowAboveRaw,
            questFirstProgressionStartZoneObjectiveWindowAbove);
    // twow-repo#601 Q233 (OB-10 05.12.2026, ZoneKeepPolicy.h): the taker pre-check's start-zone answer. Mode: 0 off (default, bug fix
    // behind a switch), 1 all, 2 cohort B, 3 cohort A; any other value acts like 0 (logged).
    questFirstProgressionStartZoneTakerCheck = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.TakerCheck", 0);
    int32 const takerCheckRaw = int32(questFirstProgressionStartZoneTakerCheck);
    questFirstProgressionStartZoneTakerCheck = ai::zone_keep::ClampTakerCheckMode(takerCheckRaw);
    if (int32(questFirstProgressionStartZoneTakerCheck) != takerCheckRaw)
        sLog.outError("[ZoneKeep] config key=StartZoneMinLevel.TakerCheck value=%d result=off (0 off, 1 all, 2 cohort B, 3 cohort A)",
            takerCheckRaw);
    // twow-repo#601 S5a F4 (OB-00 24.10.2026): the backoff walk toward the next rung, 0 = off, 1..10.
    questFirstProgressionBandWalkAfterEmptySearches = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.BandWalkAfterEmptySearches", 0);
    if (questFirstProgressionBandWalkAfterEmptySearches > 10)
    {
        sLog.outError("[QuestBand] config key=BandWalkAfterEmptySearches value=%u result=off (0 off, 1..10)", questFirstProgressionBandWalkAfterEmptySearches);
        questFirstProgressionBandWalkAfterEmptySearches = 0;
    }
    // twow-repo#601 F5b (ContestedObjectiveWait): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    questFirstProgressionContestedObjectiveWait = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.ContestedObjectiveWait", 0);
    if (questFirstProgressionContestedObjectiveWait > 2)
    {
        sLog.outError("[ContestedObjective] config key=ContestedObjectiveWait value=%u result=off (0 off, 1 all, 2 cohort B)", questFirstProgressionContestedObjectiveWait);
        questFirstProgressionContestedObjectiveWait = 0;
    }
    questFirstProgressionContestedObjectiveWaitKill = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.ContestedObjectiveWait.Kill", false);
    questFirstProgressionContestedObjectiveWaitMinBots = std::min<uint32>(20, std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.ContestedObjectiveWait.MinBots", 2)));
    questFirstProgressionContestedObjectiveWaitSeconds = std::min<uint32>(1800, std::max<uint32>(30, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.ContestedObjectiveWait.Seconds", 300)));
    // twow-repo#627 S7 hook: queued group quests count as free slots for the band log gate, 0 = off, 1..240 minutes.
    questFirstProgressionBandQueuedFreeMinutes = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.BandQueuedFreeMinutes", 0);
    if (questFirstProgressionBandQueuedFreeMinutes > 240)
    {
        sLog.outError("[QuestBand] config key=BandQueuedFreeMinutes value=%u result=off (0 off, 1..240)", questFirstProgressionBandQueuedFreeMinutes);
        questFirstProgressionBandQueuedFreeMinutes = 0;
    }
    // twow-repo#601 S3a: feasibility at accept time (QuestFeasibilityPolicy.h), all off by default.
    questFeasibilityEnable = config.GetBoolDefault("AiPlayerbot.QuestFeasibility.Enable", false);
    // QFEAS-C: the Enable group's own cohort (r01 rule); an unknown value acts for no bot and is echoed as read.
    questFeasibilityCohort = config.GetIntDefault("AiPlayerbot.QuestFeasibility.Cohort", 0);
    if (questFeasibilityCohort > 3)
        sLog.outError("[QuestFeasibility] config key=Cohort value=%u result=none (0 or 1 all, 2 cohort B, 3 cohort A; other values act for no bot)", questFeasibilityCohort);
    // twow-repo#750: craft-only quest items (QuestCraftOnlyPolicy.h), its own key; an unknown mode is off.
    questFeasibilityCraftOnlySkip = config.GetIntDefault("AiPlayerbot.QuestFeasibility.CraftOnlySkip", 1);
    if (questFeasibilityCraftOnlySkip > 3)
    {
        sLog.outError("[QuestCraftOnly] config key=CraftOnlySkip value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", questFeasibilityCraftOnlySkip);
        questFeasibilityCraftOnlySkip = 0;
    }
    questFeasibilityBlocklist = ai::quest_feasibility::ParseQuestIdList(config.GetStringDefault("AiPlayerbot.QuestFeasibility.Blocklist", ""));
    questFeasibilityBlocklistWhileNoCustomStarts = ai::quest_feasibility::ParseQuestIdList(config.GetStringDefault("AiPlayerbot.QuestFeasibility.BlocklistWhileNoCustomStarts", ""));
    questFeasibilitySoloSkipGroupQuests = config.GetBoolDefault("AiPlayerbot.QuestFeasibility.SoloSkipGroupQuests", false);
    // OB-10 21.11. Q1 (a): a cohort mode for the in-realm A/B (QuestFeasibilityPolicy.h); an unknown mode is off.
    questFeasibilitySoloSkipEscortTimed = uint32(config.GetIntDefault("AiPlayerbot.QuestFeasibility.SoloSkipEscortTimed", 0));
    if (!ai::quest_feasibility::ValidEscortTimedMode(questFeasibilitySoloSkipEscortTimed))
    {
        sLog.outError("[QuestFeasibility] config key=SoloSkipEscortTimed value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)",
            questFeasibilitySoloSkipEscortTimed);
        questFeasibilitySoloSkipEscortTimed = 0;
    }
    questFeasibilitySoloSkipEscortIds = ai::quest_feasibility::ParseQuestIdList(config.GetStringDefault("AiPlayerbot.QuestFeasibility.SoloSkipEscortIds", "155,898,938"));
    questFeasibilitySoloSkipTimedMaxSeconds = std::min<uint32>(86400, uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestFeasibility.SoloSkipTimedMaxSeconds", 900))));
    directTargetsEnabled = config.GetBoolDefault("AiPlayerbot.DirectTargets.Enable", false);
    directTargetsTraceInactive = config.GetBoolDefault("AiPlayerbot.DirectTargets.TraceInactive", false);
    directTargetsFreshMaxLevel = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.DirectTargets.FreshMaxLevel", 5)));
    directTargetsFreshBackoffSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.DirectTargets.FreshBackoffSeconds", 0)));
    // twow-repo#594 / P3-b: read before LoadQuestTravelTable (the boot builds what is on); a reload changes only the gates and
    // names a class it switches on that was not built at boot.
    directTargetsStation = config.GetBoolDefault("AiPlayerbot.DirectTargets.Station", false);
    directTargetsCooking = config.GetBoolDefault("AiPlayerbot.DirectTargets.Cooking", false);
    directTargetsFishing = config.GetBoolDefault("AiPlayerbot.DirectTargets.Fishing", false);
    directTargetsDungeon = config.GetBoolDefault("AiPlayerbot.DirectTargets.Dungeon", false);
    directTargetsRaid = config.GetBoolDefault("AiPlayerbot.DirectTargets.Raid", false);
    if (uint32 const ignored = ai::direct_targets::NoteReloadSwitches(ai::direct_targets::SwitchMask(directTargetsEnabled,
            directTargetsStation, directTargetsCooking, directTargetsFishing, directTargetsDungeon, directTargetsRaid),
            ai::direct_targets::InitializeCalls().load(std::memory_order_relaxed)))
        for (uint32 kind = 0; kind < ai::direct_targets::KindCount; ++kind)
            if (ignored & (1u << kind))
                sLog.outBasic("[DirectTarget] state=reload_ignored class=%s", ai::direct_targets::KindName(ai::direct_targets::Kind(kind)));
    rosterFarMove = config.GetBoolDefault("AiPlayerbot.RosterFarMove", false);
    rosterFarMoveArriveBackYards = std::max(0.0f, config.GetFloatDefault("AiPlayerbot.RosterFarMove.ArriveBackYards", 60.0f));
    rosterFarMoveWatchRoute = config.GetBoolDefault("AiPlayerbot.RosterFarMove.WatchRoute", true);
    rosterFarMoveArriveSafe = config.GetIntDefault("AiPlayerbot.RosterFarMove.ArriveSafe", 0);
    if (rosterFarMoveArriveSafe > 2)
        rosterFarMoveArriveSafe = 0;   // twow-repo#601 cand4-B: an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B)
    // twow-repo#601 cand4 lever (ii) (LevelGuardPolicy.h): 0 off, 1 all, 2 cohort B, 3 cohort A (crossover, CohortPolicy mode 3);
    // an unknown mode is off; an unusable margin / radius is the default. Default 1 with ZWindow 20 + SkipHarmless 1 since the LGX
    // crossover ADOPT (19.11.2026, PREREG-LEVELGUARD-XOVER v3); 0 = rollback.
    rosterFarMoveLevelGuard = config.GetIntDefault("AiPlayerbot.RosterFarMove.LevelGuard", 1);
    if (rosterFarMoveLevelGuard > 3)
        rosterFarMoveLevelGuard = 0;
    // twow-repo#601 A3 step 1: Rpg.TurnInFirst, an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    rpgTurnInFirst = config.GetIntDefault("AiPlayerbot.Rpg.TurnInFirst", 0);
    if (rpgTurnInFirst > 3)
        rpgTurnInFirst = 0;
    rosterFarMoveLevelGuardMargin = ai::level_guard::ClampMargin(config.GetIntDefault("AiPlayerbot.RosterFarMove.LevelGuard.Margin", 3));
    rosterFarMoveLevelGuardRadius = ai::level_guard::ClampRadius(config.GetFloatDefault("AiPlayerbot.RosterFarMove.LevelGuard.Radius", 50.0f));
    // twow-repo#575 / #703 item 5 (LevelGuardPolicy.h): ZWindow 0 off or 5..100 yd, SkipHarmless 0/1; any other value is 0 (logged).
    rosterFarMoveLevelGuardZWindow = config.GetIntDefault("AiPlayerbot.RosterFarMove.LevelGuard.ZWindow", 20);
    int32 const levelGuardZWindowRaw = int32(rosterFarMoveLevelGuardZWindow);
    rosterFarMoveLevelGuardZWindow = ai::level_guard::ClampZWindow(levelGuardZWindowRaw);
    if (int32(rosterFarMoveLevelGuardZWindow) != levelGuardZWindowRaw)
        sLog.outError("[FarMoveGuard] config key=LevelGuard.ZWindow value=%d result=off (0 off, 5..100 yd)", levelGuardZWindowRaw);
    rosterFarMoveLevelGuardSkipHarmless = config.GetIntDefault("AiPlayerbot.RosterFarMove.LevelGuard.SkipHarmless", 1);
    int32 const levelGuardSkipHarmlessRaw = int32(rosterFarMoveLevelGuardSkipHarmless);
    rosterFarMoveLevelGuardSkipHarmless = ai::level_guard::ClampSkipHarmless(levelGuardSkipHarmlessRaw);
    if (int32(rosterFarMoveLevelGuardSkipHarmless) != levelGuardSkipHarmlessRaw)
        sLog.outError("[FarMoveGuard] config key=LevelGuard.SkipHarmless value=%d result=off (0 off, 1 on)", levelGuardSkipHarmlessRaw);
    shortcutNearScope = ai::shortcut::ClampScope(config.GetIntDefault("AiPlayerbot.Shortcut.NearScope", 0));
    shortcutNearRadius = std::max(0.0f, config.GetFloatDefault("AiPlayerbot.Shortcut.NearRadius", 0.0f));
    shortcutTestWatcherGuids = ai::shortcut::ParseGuidList(config.GetStringDefault("AiPlayerbot.Shortcut.TestWatcherGuids", ""));
    shortcutTrace = config.GetBoolDefault("AiPlayerbot.Shortcut.Trace", false);
    shortcutGroupLoopFix = config.GetBoolDefault("AiPlayerbot.Shortcut.GroupLoopFix", false);
    pathRouteFailDetail = config.GetBoolDefault("AiPlayerbot.Path.RouteFailDetail", false);
    pathRouteFailDetailLinesPerMinute = ai::path_fail::ClampLinesPerMinute(config.GetIntDefault("AiPlayerbot.Path.RouteFailDetail.LinesPerMinute", 10));
    pathHonestRouteFail = config.GetBoolDefault("AiPlayerbot.Path.HonestRouteFail", false);
    pathPartialNoop = config.GetBoolDefault("AiPlayerbot.Path.PartialNoop", false);
    pathHearthFromBotNode = config.GetBoolDefault("AiPlayerbot.Path.HearthFromBotNode", false);
    pathPartialNoopReach = std::min(10.0f, std::max(0.5f, config.GetFloatDefault("AiPlayerbot.Path.PartialNoop.Reach", ai::path_fail::PartialNoopDefaultReach)));
    pathPartialNoopGap = std::min(100.0f, std::max(1.0f, config.GetFloatDefault("AiPlayerbot.Path.PartialNoop.Gap", ai::path_fail::PartialNoopDefaultGap)));
    pathStartZoneExactBounds = config.GetBoolDefault("AiPlayerbot.Path.StartZoneExactBounds", false);
    pathRpgTargetSnap = config.GetBoolDefault("AiPlayerbot.Path.RpgTargetSnap", false);
    pathPosStuck = config.GetBoolDefault("AiPlayerbot.Path.PosStuck", false);
    pathPosStuckMinutes = uint32(std::min(120, std::max(2, config.GetIntDefault("AiPlayerbot.Path.PosStuck.Minutes", int(ai::pos_stuck::DefaultMinutes)))));
    pathPosStuckProgress = std::min(50.0f, std::max(1.0f, config.GetFloatDefault("AiPlayerbot.Path.PosStuck.Progress", ai::pos_stuck::DefaultProgress)));
    pathPosStuckEpisodeMinutes = uint32(std::min(240, std::max(5, config.GetIntDefault("AiPlayerbot.Path.PosStuck.EpisodeMinutes", int(ai::pos_stuck::DefaultEpisodeMinutes)))));
    pathPosStuckRateMinutes = uint32(std::min(240, std::max(5, config.GetIntDefault("AiPlayerbot.Path.PosStuck.RateMinutes", int(ai::pos_stuck::DefaultRateMinutes)))));
    pathMoveFailSuppressMax = ai::move_fail_suppress::ClampMax(config.GetIntDefault("AiPlayerbot.Path.MoveFailSuppress.Max", 0));   // twow-repo#575 F4-3
    pathMoveFailSuppressSeconds = ai::move_fail_suppress::ClampSeconds(config.GetIntDefault("AiPlayerbot.Path.MoveFailSuppress.Seconds", int(ai::move_fail_suppress::DefaultSeconds)));
    // twow-repo#703 CoA pick 1 (Path.SharedUnreach): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A); Bots
    // 2..8 (the ring keeps 8 give-ups per point), Minutes 5..240.
    pathSharedUnreach = uint32(config.GetIntDefault("AiPlayerbot.Path.SharedUnreach", 0));
    if (pathSharedUnreach > 3)
    {
        sLog.outError("[SharedUnreach] config key=Path.SharedUnreach value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", pathSharedUnreach);
        pathSharedUnreach = 0;
    }
    pathSharedUnreachBots = ai::shared_unreach::ClampBots(config.GetIntDefault("AiPlayerbot.Path.SharedUnreach.Bots", int(ai::shared_unreach::DefaultBots)));
    pathSharedUnreachMinutes = ai::shared_unreach::ClampMinutes(config.GetIntDefault("AiPlayerbot.Path.SharedUnreach.Minutes", int(ai::shared_unreach::DefaultMinutes)));
    // twow-repo#575 / #601: Unstuck.CombatFightClock, an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    unstuckCombatFightClock = config.GetIntDefault("AiPlayerbot.Unstuck.CombatFightClock", 0);
    if (unstuckCombatFightClock > 3)
        unstuckCombatFightClock = 0;
    pathTaxiTrace = config.GetBoolDefault("AiPlayerbot.Path.TaxiTrace", false);
    pathTransportEdgeTrace = config.GetBoolDefault("AiPlayerbot.Path.TransportEdgeTrace", false);
    pathTransportDeckProbe = config.GetBoolDefault("AiPlayerbot.Path.TransportDeckProbe", false);
    pathTransportWaitTimeoutMin = ai::transport_board::ClampWaitTimeoutMin(config.GetIntDefault("AiPlayerbot.Path.TransportWaitTimeoutMin", 15));
    pathTransportBoardFix = config.GetBoolDefault("AiPlayerbot.Path.TransportBoardFix", true);
    pathTransportSameMapGuard = config.GetBoolDefault("AiPlayerbot.Path.TransportSameMapGuard", true);   // twow-repo#575 H4
    pathTransportTeleportTrace = config.GetBoolDefault("AiPlayerbot.Path.TransportTeleportTrace", false);   // twow-repo#790
    pathTransportAckReplace = config.GetBoolDefault("AiPlayerbot.Path.TransportAckReplace", true);   // twow-repo#790 step 4
    pathTransportDeckDiag = config.GetBoolDefault("AiPlayerbot.Path.TransportDeckDiag", false);   // twow-repo#790 rework diagnosis
    if (pathTransportBoardFix && transportTeleportType == 0)   // twow-repo#342 (S3b-1)
        sLog.outError("AiPlayerbot.Path.TransportBoardFix is built for TransportTeleportType 1 / 2; walking onto transports (0) is not supported");
    pathTaxiCancelForm = config.GetBoolDefault("AiPlayerbot.Path.TaxiCancelForm", false);
    pathRescueSkipCustomStarts = config.GetBoolDefault("AiPlayerbot.Path.RescueSkipCustomStarts", false);
    // twow-repo#575 A3 step 4 M-c (Path.IslandGuard): an unknown mode is off (CohortPolicy.h); the others clamped (IslandGuardPolicy.h).
    pathIslandGuard = ai::island::ClampMode(config.GetIntDefault("AiPlayerbot.Path.IslandGuard", 1));   // default 1 since the IslandGuard A/B (ACCEPT 09.11.2026)
    pathIslandMaxPolys = ai::island::ClampMaxPolys(config.GetIntDefault("AiPlayerbot.Path.IslandMaxPolys", int(ai::island::DefaultMaxPolys)));
    pathIslandSnapDz = ai::island::ClampSnapDz(config.GetFloatDefault("AiPlayerbot.Path.IslandSnapDz", ai::island::DefaultSnapDz));
    pathIslandStepOffYards = ai::island::ClampStepOffYards(config.GetFloatDefault("AiPlayerbot.Path.IslandStepOffYards", ai::island::DefaultStepOffYards));
    customRaceStartZones = config.GetBoolDefault("AiPlayerbot.CustomRaceStartZones", false);
    revivePreferCorpseRun = config.GetBoolDefault("AiPlayerbot.Revive.PreferCorpseRun", false);
    // twow-repo#575 A3 step 4 S4-1 (Revive.CorpseRunFirst): an unknown mode is off; MaxSeconds clamped to 120..1800 (CorpseRunFirstPolicy.h).
    reviveCorpseRunFirst = ai::corpse_first::ClampMode(config.GetIntDefault("AiPlayerbot.Revive.CorpseRunFirst", 0));
    reviveCorpseRunFirstMaxSeconds = ai::corpse_first::ClampMaxSeconds(config.GetIntDefault("AiPlayerbot.Revive.CorpseRunFirst.MaxSeconds", int(ai::corpse_first::DefaultMaxSeconds)));
    reviveDelayResurrectRequest = ai::resurrect_delay::ClampMode(config.GetIntDefault("AiPlayerbot.Revive.DelayResurrectRequest", 0));   // twow-repo#575 H3
    // twow-repo#575 A3 step 4 S4-2 (Rescue.RepopDeadOnly): an unknown mode is off (RepopDeadOnlyPolicy.h).
    rescueRepopDeadOnly = ai::repop_dead_only::ClampMode(config.GetIntDefault("AiPlayerbot.Rescue.RepopDeadOnly", 0));
    // twow-repo#752 fix A (Rescue.StayInInstance): an unknown mode is off (InstanceStayPolicy.h).
    rescueStayInInstance = ai::instance_stay::ClampMode(config.GetIntDefault("AiPlayerbot.Rescue.StayInInstance", 0));
    questFirstProgressionTurnInDeathRouteCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInDeathRouteCooldownSeconds", 3600));
    questFirstProgressionTurnInParkFailures = std::min<uint32>(255, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInParkFailures", 0));
    questFirstProgressionTurnInParkWindowSeconds = std::min<uint32>(DAY, std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInParkWindowSeconds", 3600)));
    questFirstProgressionTurnInParkSeconds = std::min<uint32>(DAY, std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.QuestFirstProgression.TurnInParkSeconds", 3600)));
    questFirstProgressionTurnInParkCountsRouteDanger = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.TurnInParkCountsRouteDanger", false);
    questFirstProgressionMinLevelForCrossMapQuestRoute = config.GetIntDefault("AiPlayerbot.QuestFirstProgression.MinLevelForCrossMapQuestRoute", 10);
    questFirstProgressionCrossMapContinentsOnly = config.GetBoolDefault("AiPlayerbot.QuestFirstProgression.CrossMapContinentsOnly", false);
    zoneExitTurnInStallCounts = config.GetBoolDefault("AiPlayerbot.ZoneExit.TurnInStallCounts", false);
    zoneExitTurnInTravelStall = config.GetBoolDefault("AiPlayerbot.ZoneExit.TurnInTravelStall", false);
    zoneExitTurnInNearRadius = config.GetFloatDefault("AiPlayerbot.ZoneExit.TurnInNearRadius", 60.0f);
    zoneExitTurnInNearRadius = std::min(500.0f, std::max(0.0f, zoneExitTurnInNearRadius));
    zoneExitTurnInTravelStallCountsCombat = config.GetBoolDefault("AiPlayerbot.ZoneExit.TurnInTravelStallCountsCombat", false);
    zoneExitRescueHomeContinent = config.GetBoolDefault("AiPlayerbot.ZoneExit.RescueHomeContinent", false);
    zoneExitStrandedRescueAfter = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.ZoneExit.StrandedRescueAfter", 0)));
    zoneExitSkipBattlegroundQuests = config.GetBoolDefault("AiPlayerbot.ZoneExit.SkipBattlegroundQuests", false);

    // Never let configuration turn the autonomous reservation into a changed
    // core quest-log limit. The Player limit remains MAX_QUEST_LOG_SIZE (20).
    questFirstProgressionAutonomousLogSoftLimit = std::min<uint32>(questFirstProgressionAutonomousLogSoftLimit, MAX_QUEST_LOG_SIZE);

    // AsyncBotLogin = 1 swaps RandomPlayerbotMgr's own login loop for PlayerBotLoginMgr,
    // which is entirely roster-unaware: PlayerBotLoginMgr::PlayerLoginInfo::LogoutBot reaches
    // DisablePlayerBot with allowRosterLogoutCleanup at its default false - right for
    // population rotation, and safe today only because that code never runs.
    // RandomPlayerbotMgr::UpdateAIInternal takes the persistent-roster branch and returns
    // before sPlayerBotLoginMgr.Update() is ever reached. Run both and the async path tries to
    // log out roster bots it must not touch: PersistentRosterDestructiveMutationAllowed refuses
    // the logout for a roster member, the player stays in world, and LogoutBot() returns false
    // with loginState stuck at BOT_ON_LOGOUTQUEUE after EmptyLoginSpace already freed the slot
    // - logins wedge and the log floods, on every update tick.
    //
    // Two further defects sit behind the same flag and were only ever inert because
    // AsyncBotLogin = 0 selects the legacy manager: GetClassRaceBucketSize reading the
    // probability array in fixed mode, and the unsigned underflow on an explicit zero entry in
    // RandomPlayerbotFactory (both fixed in core #59).
    //
    // Refuse here, where the operator can still read which two keys disagree. Today the pair
    // fails closed later and quietly: ai::roster::Service::Start() returns
    // ASYNC_LOGIN_UNSUPPORTED, admission stays shut, and the server runs with no bots at all
    // and one line of explanation buried in the world log. Both values are read immediately
    // above, so neither is stale. MaintenanceMode is deliberately not part of the condition: it
    // only closes admission within roster-enabled operation and an operator clears it later, so
    // a config that passed in maintenance would wedge the moment maintenance ended.
    if (asyncBotLogin && persistentActiveRosterEnabled)
    {
        sLog.outError("AiPlayerbot.AsyncBotLogin = 1 and AiPlayerbot.PersistentActiveRoster.Enabled = 1");
        sLog.outError("cannot both be on. PlayerbotLoginMgr, the manager AsyncBotLogin selects, has no");
        sLog.outError("roster awareness at all, so enabling both wedges bot logins.");
        sLog.outError("Set one of the two to 0 in aiplayerbot.conf.");
        Log::WaitBeforeContinueIfNeed();
        exit(1);
    }

    preloadHolders = config.GetBoolDefault("AiPlayerbot.PreloadHolders", false);
    
    freeRoomForNonSpareBots = config.GetIntDefault("AiPlayerbot.FreeRoomForNonSpareBots", 1);

    loginBotsNearPlayerRange = config.GetIntDefault("AiPlayerbot.LoginBotsNearPlayerRange", 1000);
    
    LoadListString<std::vector<std::string> >(config.GetStringDefault("AiPlayerbot.DefaultLoginCriteria", "maxbots,spareroom,offline"), defaultLoginCriteria);

    std::vector<std::string> criteriaValues = configA->GetValues("AiPlayerbot.LoginCriteria");
    std::sort(criteriaValues.begin(), criteriaValues.end());
    loginCriteria.clear();
    for (auto& value : criteriaValues)
    {
        loginCriteria.push_back({});
        LoadListString<std::vector<std::string> >(config.GetStringDefault(value, ""), loginCriteria.back());
    }

    if (criteriaValues.empty())
    {
        loginCriteria.push_back({ "group" });
        loginCriteria.push_back({ "arena" });
        loginCriteria.push_back({ "bg" });
        loginCriteria.push_back({ "guild" });
        loginCriteria.push_back({ "logoff,classrace,level,online" });
        loginCriteria.push_back({ "logoff,classrace,level" });
        loginCriteria.push_back({ "logoff,classrace" });
    }
    

    // There is no level 0, but the array has that slot and GetLevelBucketSize
    // indexes it with whatever it is handed - so give it a defined value.
    levelProbability[0] = 0;

    for (uint32 level = 1; level <= PLAYER_STRONG_MAX_LEVEL; ++level)
    {
        levelProbability[level] = config.GetIntDefault("AiPlayerbot.LevelProbability." + std::to_string(level), 100);
    }

    sLog.outString("Loading Race/Class probabilities");

    classRaceProbabilityTotal = 0;

    useFixedClassRaceCounts = config.GetBoolDefault("AiPlayerbot.ClassRace.UseFixedClassRaceCounts", false);
    RandomPlayerbotFactory factory(0);

    for (uint32 race = 1; race < MAX_RACES; ++race)
    {
        //Set race defaults
        if (race > 0)
        {
            int rProb = config.GetIntDefault("AiPlayerbot.ClassRaceProb.0." + std::to_string(race), 100);

            for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
            {
                classRaceProbability[cls][race] = rProb;
            }
        }
    }

    //Class overrides
    for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
    {
        int cProb = config.GetIntDefault("AiPlayerbot.ClassRaceProb." + std::to_string(cls), -1);

        if (cProb >= 0)
        {
            for (uint32 race = 1; race < MAX_RACES; ++race)
            {
                classRaceProbability[cls][race] = cProb;
            }
        }
    }

    //Race Class overrides
    for (uint32 race = 1; race < MAX_RACES; ++race)
    {
        for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
        {
            int rcProb = config.GetIntDefault("AiPlayerbot.ClassRaceProb." + std::to_string(cls) + "." + std::to_string(race), -1);
            if (rcProb >= 0)
                classRaceProbability[cls][race] = rcProb;

            if (!factory.isAvailableRace(cls, race))
            {
                // Dropped without a word until now, so an entry naming a
                // combination that cannot exist looked like it had been accepted
                // and the bots simply came out as something else.
                if (rcProb > 0)
                    sLog.outError("AiPlayerbot.ClassRaceProb.%u.%u is set to %d, but that class cannot be that race. Ignoring it - those bots will be created as another race.",
                        cls, race, rcProb);

                classRaceProbability[cls][race] = 0;
            }
            else
                classRaceProbabilityTotal += classRaceProbability[cls][race];
        }
    }

    if (useFixedClassRaceCounts)
    {

        // Warn about unsupported config keys
        for (uint32 race = 1; race < MAX_RACES; ++race)
        {
            std::string raceKey = "AiPlayerbot.ClassRaceProb.0." + std::to_string(race);
            int val = config.GetIntDefault(raceKey.c_str(), -1);
            if (val >= 0)
                sLog.outError("Fixed class/race counts does not yet support '%s' (race-only). This config entry will be ignored.", raceKey.c_str());
        }

        for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
        {
            std::string classKey = "AiPlayerbot.ClassRaceProb." + std::to_string(cls);
            int val = config.GetIntDefault(classKey.c_str(), -1);
            if (val >= 0)
                sLog.outError("Fixed class/race counts does not yet support '%s' (class-only). This config entry will be ignored.", classKey.c_str());
        }

        //Parse and build fixedClassRacesCounts
        {
            for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
	    {
	        for (uint32 race = 1; race < MAX_RACES; ++race)
	        {
		    std::string key = "AiPlayerbot.ClassRaceProb." + std::to_string(cls) + "." + std::to_string(race);
		    int count = config.GetIntDefault(key, -1);

		    if (count >= 0 && !factory.isAvailableRace(cls, race))
		        sLog.outError("AiPlayerbot.ClassRaceProb.%u.%u asks for %d bots, but that class cannot be that race. Ignoring it.",
		            cls, race, count);
		    else if (count >= 0)
		    {
		        fixedClassRaceCounts[{cls, race}] = count;
		    }
	        }
	    }
        }
    }

    botCheatMask = uint32(CheatAction::GetCheatMask(config.GetStringDefault("AiPlayerbot.BotCheats", "taxi,item,breath")));

    rndBotCheatMask = uint32(CheatAction::GetCheatMask(config.GetStringDefault("AiPlayerbot.RndBotCheats", "taxi,item,breath")));    
    cheatItemTrace = config.GetBoolDefault("AiPlayerbot.CheatItem.Trace", false);   // twow-repo#333 M2 shadow counter

    LoadListString<std::list<std::string>>(config.GetStringDefault("AiPlayerbot.AllowedLogFiles", ""), allowedLogFiles);
    LoadListString<std::list<std::string>>(config.GetStringDefault("AiPlayerbot.DebugFilter", "add gathering loot,check values,emote,check mount state,jump"), debugFilter);

    worldBuffs.clear();

    //Get all config values starting with AiPlayerbot.WorldBuff
    std::vector<std::string> values = configA->GetValues("AiPlayerbot.WorldBuff");

    if (values.size())
    {
        sLog.outString("Loading WorldBuffs");
        BarGoLink wbuffBar(values.size());

        for (auto value : values)
        {
            std::vector<std::string> ids = split(value, '.');
            std::vector<uint32> params = { 0,0,0,0,0,0 };

            //Extract faction, class, spec, minlevel, maxlevel
            for (uint8 i = 0; i < 6; i++)
                if (ids.size() > i + 2)
                    params[i] = stoi(ids[i + 2]);

            //Get list of buffs for this combination.
            std::list<uint32> buffs;
            LoadList<std::list<uint32>>(config.GetStringDefault(value, ""), buffs);

            //Store buffs for later application.
            for (auto buff : buffs)
            {
                worldBuff wb = { buff, params[0], params[1], params[2], params[3], params[4], params[5] };
                worldBuffs.push_back(wb);
            }

            wbuffBar.step();
        }
    }

    randomBotAccountPrefix = config.GetStringDefault("AiPlayerbot.RandomBotAccountPrefix", "rndbot");
    eventStoreTable = config.GetStringDefault("AiPlayerbot.EventStoreTable", "ai_playerbot_random_bots");
    randomBotAccountCount = config.GetIntDefault("AiPlayerbot.RandomBotAccountCount", 50);
    deleteRandomBotAccounts = config.GetBoolDefault("AiPlayerbot.DeleteRandomBotAccounts", false);
    randomBotGuildCount = config.GetIntDefault("AiPlayerbot.RandomBotGuildCount", 20);
    deleteRandomBotGuilds = config.GetBoolDefault("AiPlayerbot.DeleteRandomBotGuilds", false);

    //arena
    randomBotArenaTeamCount = config.GetIntDefault("AiPlayerbot.RandomBotArenaTeamCount", 20);
    deleteRandomBotArenaTeams = config.GetBoolDefault("AiPlayerbot.DeleteRandomBotArenaTeams", false);

    //cosmetics (by lidocain)
    randomBotShowCloak = config.GetBoolDefault("AiPlayerbot.RandomBotShowCloak", true);
    randomBotShowHelmet = config.GetBoolDefault("AiPlayerbot.RandomBotShowHelmet", true);

	//SPP switches
    enableGreet = config.GetBoolDefault("AiPlayerbot.EnableGreet", true);
	disableRandomLevels = config.GetBoolDefault("AiPlayerbot.DisableRandomLevels", false);
    instantRandomize = config.GetBoolDefault("AiPlayerbot.InstantRandomize", true);
    randomBotRandomPassword = config.GetBoolDefault("AiPlayerbot.RandomBotRandomPassword", true);
    playerbotsXPrate = config.GetFloatDefault("AiPlayerbot.XPRate", 1.0f);
    disableActivityPriorities = config.GetBoolDefault("AiPlayerbot.DisableActivityPriorities", true);
    forceActiveWhenNearPlayer = config.GetBoolDefault("AiPlayerbot.ForceActiveWhenNearPlayer", false);
    limitCombatActivity = config.GetBoolDefault("AiPlayerbot.LimitCombatActivity", false);
    guildOrderAlwaysActive = config.GetBoolDefault("AiPlayerbot.GuildOrderAlwaysActive", true);
    botActiveAlone = config.GetIntDefault("AiPlayerbot.botActiveAlone", 10);
    diffWithPlayer = config.GetIntDefault("AiPlayerbot.DiffWithPlayer", 100);
    diffEmpty = config.GetIntDefault("AiPlayerbot.DiffEmpty", 200);
    RandombotsWalkingRPG = config.GetBoolDefault("AiPlayerbot.RandombotsWalkingRPG", false);
    minEnchantingBotLevel = config.GetIntDefault("AiPlayerbot.minEnchantingBotLevel", 60);
    randombotStartingLevel = config.GetIntDefault("AiPlayerbot.randombotStartingLevel", 5);
    gearscorecheck = config.GetBoolDefault("AiPlayerbot.GearScoreCheck", false);
    levelCheck = config.GetIntDefault("AiPlayerbot.LevelCheck", 30);
	randomBotPreQuests = config.GetBoolDefault("AiPlayerbot.PreQuests", true);
    randomBotSayWithoutMaster = config.GetBoolDefault("AiPlayerbot.RandomBotSayWithoutMaster", false);
    randomBotInvitePlayer = config.GetBoolDefault("AiPlayerbot.RandomBotInvitePlayer", true);
    randomBotGroupNearby = config.GetBoolDefault("AiPlayerbot.RandomBotGroupNearby", true);
    deadWaitForRealMasterSeconds = config.GetIntDefault("AiPlayerbot.DeadWaitForRealMasterSeconds", 180);
    deadWaitForRealMasterInstanceSeconds = config.GetIntDefault("AiPlayerbot.DeadWaitForRealMasterInstanceSeconds", 600);
    randomBotRaidNearby = config.GetBoolDefault("AiPlayerbot.RandomBotRaidNearby", true);
    randomBotGuildNearby = config.GetBoolDefault("AiPlayerbot.RandomBotGuildNearby", true);
    inviteChat = config.GetBoolDefault("AiPlayerbot.InviteChat", true);
    enableActionLog = config.GetBoolDefault("AiPlayerbot.EnableActionLog", false);
    actionLogGuids = ai::action_log::ParseSample(config.GetStringDefault("AiPlayerbot.ActionLog.Guids", ""));   // twow-repo#601 / #614
    actionLogDamageSampleEvery = ai::damage_log::Every(config.GetIntDefault("AiPlayerbot.ActionLog.DamageSampleEvery", 5));   // twow-repo#653
    grindGreyByLevel = config.GetBoolDefault("AiPlayerbot.Grind.GreyByLevel", true);   // twow-repo#601 / #614
    // OB-10 22.11.2026: a cohort mode (LowLevelWindowPolicy.h); an unknown mode is off.
    grindLowLevelWindow = uint32(config.GetIntDefault("AiPlayerbot.Grind.LowLevelWindow", 0));
    if (!ai::low_level_window::ValidMode(grindLowLevelWindow))
    {
        sLog.outError("[LowLevelWindow] config key=Grind.LowLevelWindow value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)",
            grindLowLevelWindow);
        grindLowLevelWindow = 0;
    }
    grindQuestFirstOrder = config.GetIntDefault("AiPlayerbot.Grind.QuestFirstOrder", 0);   // twow-repo#601 decision order
    if (grindQuestFirstOrder > 2)
        grindQuestFirstOrder = 0;   // an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B)
    grindCrowdPenalty = config.GetIntDefault("AiPlayerbot.Grind.CrowdPenalty", 0);   // crowded-candidate penalty added, not assigned
    if (grindCrowdPenalty > 3)
        grindCrowdPenalty = 0;   // an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A)
    grindNeighbourAware = config.GetIntDefault("AiPlayerbot.Grind.NeighbourAware", 0);   // twow-repo#602 #2
    if (grindNeighbourAware > 3)
        grindNeighbourAware = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B, 3 shadow only)
    grindSafePull = config.GetIntDefault("AiPlayerbot.Grind.SafePull", 0);   // twow-repo#656
    if (grindSafePull > 4)
        grindSafePull = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow only)
    grindSafePullReadyHp = std::min<uint32>(100, uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Grind.SafePull.ReadyHp", 80))));   // twow-repo#656
    grindSafePullReadyMana = std::min<uint32>(100, uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.Grind.SafePull.ReadyMana", 50))));   // twow-repo#656
    grindPullToSelf = config.GetIntDefault("AiPlayerbot.Grind.PullToSelf", 0);   // twow-repo#726 PULL-SELF
    if (grindPullToSelf > 4)
        grindPullToSelf = 0;   // an unknown mode is off (0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow only)
    grindPullToSelfRadius = ai::pull_self::ClampRadius(config.GetIntDefault("AiPlayerbot.Grind.PullToSelf.Radius", 8));   // twow-repo#726
    grindPullToSelfStepBack = ai::pull_self::ClampStepBack(config.GetIntDefault("AiPlayerbot.Grind.PullToSelf.StepBack", 3));   // twow-repo#726
    threadSafeTeleportAck = config.GetIntDefault("AiPlayerbot.ThreadSafeTeleportAck", 1) != 0;   // twow-repo#563 X5; default on since twow-repo#676 crash B (06.11.2026): 0 = rollback, unknown = on
    botLogFile = config.GetStringDefault("AiPlayerbot.BotLogFile", "bots.log");
    {
        std::string logsDir = sConfig.GetStringDefault("LogsDir");
        bool botLogDebug = config.GetBoolDefault("AiPlayerbot.BotLogDebug", false);
        BotLog::Instance().Initialize(botLogFile.c_str(), logsDir.c_str(), botLogDebug);
    }
    enableOffSpecStrategies = config.GetBoolDefault("AiPlayerbot.EnableOffSpecStrategies", true);
    useWanderAsDefaultFollowStrategy = config.GetBoolDefault("AiPlayerbot.UseWanderAsDefaultFollowStrategy", true);
    defaultFormation = config.GetStringDefault("AiPlayerbot.DefaultFormation", "near");

    guildMaxBotLimit = config.GetIntDefault("AiPlayerbot.GuildMaxBotLimit", 1000);

    ////////////////////////////
    enableBroadcasts = config.GetBoolDefault("AiPlayerbot.EnableBroadcasts", true);

    //broadcastChanceMaxValue is used in urand(1, broadcastChanceMaxValue) for broadcasts,
    //lowering it will increase the chance, setting it to 0 will disable broadcasts
    //for internal use, not intended to be change by the user
    broadcastChanceMaxValue = enableBroadcasts ? 30000 : 0;

    //all broadcast chances should be in range 1-broadcastChanceMaxValue, value of 0 will disable this particular broadcast
    //setting value to max does not guarantee the broadcast, as there are some internal randoms as well
    broadcastToGuildGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToGuildGlobalChance", 30000);
    broadcastToWorldGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToWorldGlobalChance", 30000);
    broadcastToGeneralGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToGeneralGlobalChance", 30000);
    broadcastToTradeGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToTradeGlobalChance", 30000);
    broadcastToLFGGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToLFGGlobalChance", 30000);
    broadcastToLocalDefenseGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToLocalDefenseGlobalChance", 30000);
    broadcastToWorldDefenseGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToWorldDefenseGlobalChance", 30000);
    broadcastToGuildRecruitmentGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToGuildRecruitmentGlobalChance", 30000);
    broadcastToSayGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToSayGlobalChance", 30000);
    broadcastToYellGlobalChance = config.GetIntDefault("AiPlayerbot.BroadcastToYellGlobalChance", 30000);

    broadcastChanceLootingItemPoor = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemPoor", 30);
    broadcastChanceLootingItemNormal = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemNormal", 300);
    broadcastChanceLootingItemUncommon = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemUncommon", 10000);
    broadcastChanceLootingItemRare = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemRare", 20000);
    broadcastChanceLootingItemEpic = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemEpic", 30000);
    broadcastChanceLootingItemLegendary = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemLegendary", 30000);
    broadcastChanceLootingItemArtifact = config.GetIntDefault("AiPlayerbot.BroadcastChanceLootingItemArtifact", 30000);

    broadcastChanceQuestAccepted = config.GetIntDefault("AiPlayerbot.BroadcastChanceQuestAccepted", 6000);
    broadcastChanceQuestUpdateObjectiveCompleted = config.GetIntDefault("AiPlayerbot.BroadcastChanceQuestUpdateObjectiveCompleted", 300);
    broadcastChanceQuestUpdateObjectiveProgress = config.GetIntDefault("AiPlayerbot.BroadcastChanceQuestUpdateObjectiveProgress", 300);
    broadcastChanceQuestUpdateFailedTimer = config.GetIntDefault("AiPlayerbot.BroadcastChanceQuestUpdateFailedTimer", 300);
    broadcastChanceQuestUpdateComplete = config.GetIntDefault("AiPlayerbot.BroadcastChanceQuestUpdateComplete", 1000);
    broadcastChanceQuestTurnedIn = config.GetIntDefault("AiPlayerbot.BroadcastChanceQuestTurnedIn", 10000);

    broadcastChanceKillNormal = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillNormal", 30);
    broadcastChanceKillElite = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillElite", 300);
    broadcastChanceKillRareelite = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillRareelite", 3000);
    broadcastChanceKillWorldboss = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillWorldboss", 20000);
    broadcastChanceKillRare = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillRare", 10000);
    broadcastChanceKillUnknown = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillUnknown", 100);
    broadcastChanceKillPet = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillPet", 10);
    broadcastChanceKillPlayer = config.GetIntDefault("AiPlayerbot.BroadcastChanceKillPlayer", 30);

    broadcastChanceLevelupGeneric = config.GetIntDefault("AiPlayerbot.BroadcastChanceLevelupGeneric", 20000);
    broadcastChanceLevelupTenX = config.GetIntDefault("AiPlayerbot.BroadcastChanceLevelupTenX", 30000);
    broadcastChanceLevelupMaxLevel = config.GetIntDefault("AiPlayerbot.BroadcastChanceLevelupMaxLevel", 30000);

    broadcastChanceSuggestInstance = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestInstance", 5000);
    broadcastChanceSuggestQuest = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestQuest", 10000);
    broadcastChanceSuggestGrindMaterials = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestGrindMaterials", 5000);
    broadcastChanceSuggestGrindReputation = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestGrindReputation", 5000);
    broadcastChanceSuggestSell = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestSell", 300);
    broadcastChanceSuggestSomething = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestSomething", 30000);

    broadcastChanceSuggestSomethingToxic = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestSomethingToxic", 0);

    broadcastChanceSuggestToxicLinks = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestToxicLinks", 0);
    toxicLinksPrefix = config.GetStringDefault("AiPlayerbot.ToxicLinksPrefix", "gnomes");

    broadcastChanceSuggestThunderfury = config.GetIntDefault("AiPlayerbot.BroadcastChanceSuggestThunderfury", 1);

    //does not depend on global chance
    broadcastChanceGuildManagement = config.GetIntDefault("AiPlayerbot.BroadcastChanceGuildManagement", 30000);
    ////////////////////////////

    toxicLinksRepliesChance = config.GetIntDefault("AiPlayerbot.ToxicLinksRepliesChance", 30); //0-100
    thunderfuryRepliesChance = config.GetIntDefault("AiPlayerbot.ThunderfuryRepliesChance", 40); //0-100
    guildRepliesRate = config.GetIntDefault("AiPlayerbot.GuildRepliesRate", 100); //0-100

    botAcceptDuelMinimumLevel = config.GetIntDefault("AiPlayerbot.BotAcceptDuelMinimumLevel", 10);

    randomBotFormGuild = config.GetBoolDefault("AiPlayerbot.RandomBotFormGuild", true);
    // twow-repo#485: roster guilds. 0 = off (stock petition path); names: comma separated lists.
    rosterGuildBotsPerGuild = config.GetIntDefault("AiPlayerbot.RosterGuild.BotsPerGuild", 0);
    // V2 guild model (twow-repo#548): per-faction guild cap, 0 = no cap; a negative value wraps to no cap.
    rosterGuildMaxGuilds = config.GetIntDefault("AiPlayerbot.RosterGuild.MaxGuilds", 0);
    rosterGuildNamesAlliance = config.GetStringDefault("AiPlayerbot.RosterGuild.NamesAlliance", "");
    rosterGuildNamesHorde = config.GetStringDefault("AiPlayerbot.RosterGuild.NamesHorde", "");
    rosterGuildSnapshotSeconds = config.GetIntDefault("AiPlayerbot.RosterGuild.SnapshotSeconds", 60);
    // V2 guild model (twow-repo#548, design G4): [RosterGuild] event=mercs, 0 = off.
    rosterGuildMercTrace = config.GetBoolDefault("AiPlayerbot.RosterGuild.MercTrace", false);
    rosterGuildNote = config.GetBoolDefault("AiPlayerbot.RosterGuild.GuildNote", true);
    rosterGuildNoteRefreshSeconds = config.GetIntDefault("AiPlayerbot.RosterGuild.NoteRefreshSeconds", 86400);
    // twow-repo#485 / #518: role fill of roster guilds. Defaults = owner rules of 04.10. (assignment v3):
    // 7/10/28, a healer of every healer class, tank mix 2-3 warriors + 1 bear/rogue/paladin/shaman, rare
    // pairs about 2.5 %. Inactive while BotsPerGuild = 0. The generic spread switches default off.
    rosterGuildTanks = config.GetIntDefault("AiPlayerbot.RosterGuild.Tanks", 7);
    rosterGuildHealers = config.GetIntDefault("AiPlayerbot.RosterGuild.Healers", 10);
    rosterGuildDps = config.GetIntDefault("AiPlayerbot.RosterGuild.Dps", 28);
    rosterGuildHealerClassMin = config.GetBoolDefault("AiPlayerbot.RosterGuild.HealerClassMin", true);
    rosterGuildTankClassSpread = config.GetBoolDefault("AiPlayerbot.RosterGuild.TankClassSpread", false);
    rosterGuildRareComboSpread = config.GetBoolDefault("AiPlayerbot.RosterGuild.RareComboSpread", false);
    rosterGuildTankClassMix = config.GetStringDefault("AiPlayerbot.RosterGuild.TankClassMix", "1:2-3,11:1,4:1,2:1,7:1");
    rosterGuildRarePairs = config.GetStringDefault("AiPlayerbot.RosterGuild.RarePairs", "3:7,3:9,5:2");
    rosterGuildRarePairMaxShare = config.GetFloatDefault("AiPlayerbot.RosterGuild.RarePairMaxShare", 0.025f);
    rosterGuildPlanFile = config.GetStringDefault("AiPlayerbot.RosterGuild.PlanFile", "");
    // Read once here (startup or config reload), never on a tick; parsed in memory by the guild plan.
    // Review 04.10 (reload): built in a local vector and published as a whole, so a map thread that
    // still parses the previous lines keeps its own reference (no clear() under a reader).
    // twow-repo#518 (fail-closed): a set PlanFile always publishes lines; an unreadable or oversized
    // file publishes none, and the guild plan rejects it (no role deal, charter or founding) instead
    // of falling back to the quotas. Only an empty PlanFile means "no plan".
    std::shared_ptr<std::vector<std::string>> planLines;
    if (!rosterGuildPlanFile.empty())
    {
        planLines = std::make_shared<std::vector<std::string>>();
        std::ifstream planFile(rosterGuildPlanFile);
        if (!planFile.is_open())
            sLog.outError("[RosterGuild] event=plan_file path=%s result=unreadable (fail-closed: plan rejected)", rosterGuildPlanFile.c_str());
        else
        {
            std::string planLine;
            while (planLines->size() < 10000 && std::getline(planFile, planLine))
                planLines->push_back(planLine);
            if (planLines->size() >= 10000 && std::getline(planFile, planLine))
            {
                planLines->clear();
                sLog.outError("[RosterGuild] event=plan_file path=%s result=too_long (over 10000 lines, fail-closed: plan rejected)", rosterGuildPlanFile.c_str());
            }
            else
                sLog.outBasic("[RosterGuild] event=plan_file path=%s lines=%u", rosterGuildPlanFile.c_str(), uint32(planLines->size()));
        }
    }
    std::atomic_store(&rosterGuildPlanLines, std::shared_ptr<const std::vector<std::string>>(planLines));
    rosterGuildAllowPoaching = config.GetBoolDefault("AiPlayerbot.RosterGuild.AllowPoaching", true);
    rosterGuildPoachCooldownSeconds = config.GetIntDefault("AiPlayerbot.RosterGuild.PoachCooldownSeconds", 86400);
    rosterGuildMinLevel = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.RosterGuild.MinLevel", 0)));
    // owner 04.11.2026: JoinMinLevel (join, sign, be offered a charter or invited by bot officers); not set (or negative) = MinLevel.
    {
        int32 const joinMinLevel = config.GetIntDefault("AiPlayerbot.RosterGuild.JoinMinLevel", -1);
        rosterGuildJoinMinLevel = joinMinLevel < 0 ? rosterGuildMinLevel : uint32(joinMinLevel);
    }
    rosterGuildFoundTravel = config.GetBoolDefault("AiPlayerbot.RosterGuild.FoundTravel", false);
    // twow-repo#485: bandages and potions of roster bots from the bags. 0 / 100 / 2 = legacy.
    rosterConsumablesUseReal = config.GetBoolDefault("AiPlayerbot.RosterConsumables.UseReal", true);
    rosterConsumablesHealingPotionPct = config.GetIntDefault("AiPlayerbot.RosterConsumables.HealingPotionPct", 100);
    rosterConsumablesManaPotionPct = config.GetIntDefault("AiPlayerbot.RosterConsumables.ManaPotionPct", 100);
    rosterConsumablesKeepStacks = config.GetIntDefault("AiPlayerbot.RosterConsumables.KeepStacks", 2);
    rosterConsumablesBuy = config.GetBoolDefault("AiPlayerbot.RosterConsumables.Buy", true);
    rosterConsumablesTrace = config.GetBoolDefault("AiPlayerbot.RosterConsumables.Trace", false);
    rosterConsumablesTraceCooldownSeconds = config.GetIntDefault("AiPlayerbot.RosterConsumables.TraceCooldownSeconds", 300);

    boostFollow = config.GetBoolDefault("AiPlayerbot.BoostFollow", false);
    turnInRpg = config.GetBoolDefault("AiPlayerbot.TurnInRpg", false);
    shareTargets = config.GetBoolDefault("AiPlayerbot.ShareTargets", true);
    soloOwnAttackersOnly = config.GetBoolDefault("AiPlayerbot.SoloOwnAttackersOnly", true);
    globalSoundEffects = config.GetBoolDefault("AiPlayerbot.GlobalSoundEffects", false);
    nonGmFreeSummon = config.GetBoolDefault("AiPlayerbot.NonGmFreeSummon", false);
    // #354: account level from which bot admin commands bypass the roster-control
    // checks. 3 = the owner's GM account; the module's SEC_GAMEMASTER is 4. 0 = nobody.
    rosterControlGmMinSecurity = config.GetIntDefault("AiPlayerbot.RosterControl.GmMinSecurity", 3);
    // #292: seconds between two player summons of the same roster bot.
    rosterSummonCooldownSeconds = config.GetIntDefault("AiPlayerbot.RosterControl.SummonCooldownSeconds", 300);
    // twow-repo#778: StrangerReply (StrangerReplyPolicy.h); Seconds 10..3600, else 60 (logged).
    strangerReplyEnable = config.GetBoolDefault("AiPlayerbot.StrangerReply.Enable", false);
    strangerReplySeconds = config.GetIntDefault("AiPlayerbot.StrangerReply.Seconds", ai::stranger_reply::DefaultSeconds);
    {
        int32 const strangerReplySecondsRaw = int32(strangerReplySeconds);
        strangerReplySeconds = ai::stranger_reply::ClampSeconds(strangerReplySecondsRaw);
        if (int32(strangerReplySeconds) != strangerReplySecondsRaw)
            sLog.outError("[BotCtl] config key=StrangerReply.Seconds value=%d result=%u (valid 10..3600)", strangerReplySecondsRaw,
                strangerReplySeconds);
    }
    dungeonRunEnable = config.GetBoolDefault("AiPlayerbot.DungeonRun.Enable", false);   // twow-repo#751
    // twow-repo#751 part A (T34 Q1 (a), OB-10 05.12.2026): Manager.Types bit 4 DUNGEON only with the part B driver and the full
    // QUEST join size (GroupManagerPolicy.h DungeonTypeAllowed); otherwise the bit is cleared (one error line, fail closed).
    if (botGroupsManagerTypes != ai::group_mgr::DungeonTypeAllowed(botGroupsManagerTypes, dungeonRunEnable, questGroupsMaxSize))
    {
        uint32 const allowed = ai::group_mgr::DungeonTypeAllowed(botGroupsManagerTypes, dungeonRunEnable, questGroupsMaxSize);
        sLog.outError("[GroupMgr] config key=Manager.Types value=%u result=%u (bit 4 DUNGEON needs DungeonRun.Enable 1 and QuestGroups.MaxSize 5)",
            botGroupsManagerTypes, allowed);
        botGroupsManagerTypes = allowed;
    }
    // V2 G3 GuildFill (spec V2-G3-SPEC-20261208; default 0): GuildFill 0/1 (other = 0 + error line). No [ConfigEcho] entry (key 0
    // keeps the echo line byte-identical): the fill_ fields of the dungeon_form line show the key is on.
    // Read into a local and clamped there: the member is assigned once (never an interim out-of-range value).
    int32 const guildFillRead = config.GetIntDefault("AiPlayerbot.DungeonRun.GuildFill", 0);
    if (guildFillRead != 0 && guildFillRead != 1)
        sLog.outError("[GroupMgr] config key=DungeonRun.GuildFill value=%d result=0 (0 or 1)", guildFillRead);
    dungeonRunGuildFill = guildFillRead == 1 ? 1 : 0;
    // twow-repo#419: `.bot roster`, the roster bot list for every account rank.
    // Off by default; the funserver profile switches it on.
    rosterListEnabled = config.GetBoolDefault("AiPlayerbot.RosterList.Enabled", false);
    rosterListMinIntervalMs = config.GetIntDefault("AiPlayerbot.RosterList.MinIntervalMs", 2000);
    rosterListPageSize = config.GetIntDefault("AiPlayerbot.RosterList.PageSize", 50);
    rosterListCacheMs = config.GetIntDefault("AiPlayerbot.RosterList.CacheMs", 1000);

    //SPP automation
    autoPickReward = config.GetStringDefault("AiPlayerbot.AutoPickReward", "no");
    autoEquipUpgradeLoot = config.GetBoolDefault("AiPlayerbot.AutoEquipUpgradeLoot", true);
    equipDiagnosticsTrace = config.GetBoolDefault("AiPlayerbot.EquipDiagnostics.Trace", false);
    auctionHouseEnabled = config.GetBoolDefault("AiPlayerbot.AuctionHouse.Enabled", true);
    syncQuestWithPlayer = config.GetBoolDefault("AiPlayerbot.SyncQuestWithPlayer", false);
    syncQuestForPlayer = config.GetBoolDefault("AiPlayerbot.SyncQuestForPlayer", false);
    autoTrainSpells = config.GetStringDefault("AiPlayerbot.AutoTrainSpells", "no");
    professionTrainingFreeForPersistentRoster = config.GetBoolDefault("AiPlayerbot.ProfessionTraining.FreeForPersistentRoster", false);
    professionTrainingStartLevel = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.ProfessionTraining.StartLevel", 1));
    // twow-repo#333 GrantOnInit: default 1 (owner 28.11.2026); an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B, 3 cohort A).
    professionTrainingGrantOnInit = config.GetIntDefault("AiPlayerbot.ProfessionTraining.GrantOnInit", 1);
    if (professionTrainingGrantOnInit > 3)
    {
        sLog.outError("[ProfessionGrant] config key=GrantOnInit value=%u result=all (0 off = rollback, 1 all, 2 cohort B, 3 cohort A)", professionTrainingGrantOnInit);
        professionTrainingGrantOnInit = 1;
    }
    // twow-repo#333 F1 GrantFollowRanks: a new lever, default 0; an unknown mode is off (0 off, 1 all, 2 cohort B, 3 cohort A).
    professionTrainingGrantFollowRanks = config.GetIntDefault("AiPlayerbot.ProfessionTraining.GrantFollowRanks", 0);
    if (professionTrainingGrantFollowRanks > 3)
    {
        sLog.outError("[ProfessionGrant] config key=GrantFollowRanks value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", professionTrainingGrantFollowRanks);
        professionTrainingGrantFollowRanks = 0;
    }
    professionTrainingLocalTrainerRadius = std::max<float>(0.0f, config.GetFloatDefault("AiPlayerbot.ProfessionTraining.LocalTrainerRadius", 120.0f));
    professionTrainingTrace = config.GetBoolDefault("AiPlayerbot.ProfessionTraining.Trace", false);
    professionTrainingTraceCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.ProfessionTraining.TraceCooldownSeconds", 300));
    // twow-repo#333 Berufe P1-a / P1-b: an unknown mode is off (0 off, 1 all, 2 cohort B).
    // T28a crossover (OB-00 09.11.2026, plan A3-PLAN-ZIEL T28a): Travel and ProfessionUse.ToolBuy also take 3 = only cohort A.
    professionTrainingTravel = config.GetIntDefault("AiPlayerbot.ProfessionTraining.Travel", 0);
    if (professionTrainingTravel > 3)
        professionTrainingTravel = 0;
    // P1-n: yards, 0 = off, at most 1000 (ProfessionTravelPolicy.h ClampNearRadius); the mode and cohort of ProfessionTraining.Travel.
    professionTrainingNearRadius = ai::profession_travel::ClampNearRadius(config.GetIntDefault("AiPlayerbot.ProfessionTraining.NearRadius", 0));
    // twow-repo#601 turn_in hold (CLI-Deep 28.10.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    professionTrainingTurnInGateSkipSuppressed = config.GetIntDefault("AiPlayerbot.ProfessionTraining.TurnInGateSkipSuppressed", 0);
    if (professionTrainingTurnInGateSkipSuppressed > 2)
    {
        sLog.outError("[ProfTravel] config key=TurnInGateSkipSuppressed value=%u result=off (0 off, 1 all, 2 cohort B)", professionTrainingTurnInGateSkipSuppressed);
        professionTrainingTurnInGateSkipSuppressed = 0;
    }
    // twow-repo#601 no-route gate (CLI-Deep 29.10.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B).
    professionTrainingTurnInGateSkipNoRoute = config.GetIntDefault("AiPlayerbot.ProfessionTraining.TurnInGateSkipNoRoute", 0);
    if (professionTrainingTurnInGateSkipNoRoute > 2)
    {
        sLog.outError("[ProfTravel] config key=TurnInGateSkipNoRoute value=%u result=off (0 off, 1 all, 2 cohort B)", professionTrainingTurnInGateSkipNoRoute);
        professionTrainingTurnInGateSkipNoRoute = 0;
    }
    // twow-repo#333 Berufe P1-aa (OB-00 04.11.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    professionTrainingTripNoGrind = config.GetIntDefault("AiPlayerbot.ProfessionTraining.TripNoGrind", 0);
    if (professionTrainingTripNoGrind > 3)
    {
        sLog.outError("[ProfTravel] config key=TripNoGrind value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", professionTrainingTripNoGrind);
        professionTrainingTripNoGrind = 0;
    }
    // twow-repo#333 Berufe P1-ab (OB-00 05.11.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    professionTrainingTripDoneAtTarget = config.GetIntDefault("AiPlayerbot.ProfessionTraining.TripDoneAtTarget", 0);
    if (professionTrainingTripDoneAtTarget > 3)
    {
        sLog.outError("[ProfTravel] config key=TripDoneAtTarget value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", professionTrainingTripDoneAtTarget);
        professionTrainingTripDoneAtTarget = 0;
    }
    // twow-repo#333 Berufe P1-ad (OB-00 06.11.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    professionTrainingTripNoGuildTrip = config.GetIntDefault("AiPlayerbot.ProfessionTraining.TripNoGuildTrip", 0);
    if (professionTrainingTripNoGuildTrip > 3)
    {
        sLog.outError("[ProfTravel] config key=TripNoGuildTrip value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", professionTrainingTripNoGuildTrip);
        professionTrainingTripNoGuildTrip = 0;
    }
    // twow-repo#333 Berufe P1-ae (OB-00 06.11.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    professionTrainingTurnInGateSkipGrindFallback = config.GetIntDefault("AiPlayerbot.ProfessionTraining.TurnInGateSkipGrindFallback", 0);
    if (professionTrainingTurnInGateSkipGrindFallback > 3)
    {
        sLog.outError("[ProfTravel] config key=TurnInGateSkipGrindFallback value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", professionTrainingTurnInGateSkipGrindFallback);
        professionTrainingTurnInGateSkipGrindFallback = 0;
    }
    // twow-repo#333 M2 Crafting.Consumables (owner list 07.11.2026, item 1): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    craftingConsumables = config.GetIntDefault("AiPlayerbot.Crafting.Consumables", 0);
    if (craftingConsumables > 3)
    {
        sLog.outError("[Crafting] config key=Consumables value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", craftingConsumables);
        craftingConsumables = 0;
    }
    // twow-repo#333 T24 CLSFIX (OB-00 16.11.2026): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    consumablesKindFromSpell = config.GetIntDefault("AiPlayerbot.Consumables.KindFromSpell", 1);
    if (consumablesKindFromSpell > 3)
    {
        sLog.outError("[Consumables] config key=KindFromSpell value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", consumablesKindFromSpell);
        consumablesKindFromSpell = 0;
    }
    // twow-repo#333 M2 Crafting.Cooking (owner list 07.11.2026, item 2): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    craftingCooking = config.GetIntDefault("AiPlayerbot.Crafting.Cooking", 0);
    if (craftingCooking > 3)
    {
        sLog.outError("[Crafting] config key=Cooking value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", craftingCooking);
        craftingCooking = 0;
    }
    // twow-repo#333 M2 Crafting.Survival (owner list 07.11.2026, item 3): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    craftingSurvival = config.GetIntDefault("AiPlayerbot.Crafting.Survival", 0);
    if (craftingSurvival > 3)
    {
        sLog.outError("[Crafting] config key=Survival value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", craftingSurvival);
        craftingSurvival = 0;
    }
    // twow-repo#333 M2 Crafting.Fishing (owner list 07.11.2026, item 4): an unknown mode is off (CohortPolicy.h: 0 off, 1 all, 2 cohort B, 3 cohort A).
    craftingFishing = config.GetIntDefault("AiPlayerbot.Crafting.Fishing", 0);
    if (craftingFishing > 3)
    {
        sLog.outError("[Crafting] config key=Fishing value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", craftingFishing);
        craftingFishing = 0;
    }
    // T28a crossover (OB-00 09.11.2026): 3 = only cohort A, as ProfessionTraining.Travel.
    professionUseToolBuy = config.GetIntDefault("AiPlayerbot.ProfessionUse.ToolBuy", 0);
    if (professionUseToolBuy > 3)
        professionUseToolBuy = 0;
    buyVendorTemplateItems = config.GetIntDefault("AiPlayerbot.Buy.VendorTemplateItems", 1);   // twow-repo#333 P1-z vendor templates
    if (buyVendorTemplateItems > 2)
        buyVendorTemplateItems = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B)
    // twow-repo#333 P1-v (OB-00 26.10.2026): the area level of an RPG target from its spawn, not from the map origin; an unknown mode is off.
    travelRpgAreaLevelFromSpawn = config.GetIntDefault("AiPlayerbot.Travel.RpgAreaLevelFromSpawn", 1);
    if (travelRpgAreaLevelFromSpawn > 2)
        travelRpgAreaLevelFromSpawn = 0;
    // BOT-12 (twow-repo#677): the elevator branch of getTransports from a per-map spawn list, built once (WorldPosition.cpp).
    travelElevatorScanCache = config.GetBoolDefault("AiPlayerbot.Travel.ElevatorScanCache", false);
    gatherQuestHerbFilter = config.GetIntDefault("AiPlayerbot.Gather.QuestHerbFilter", 1);
    if (gatherQuestHerbFilter > 2)
        gatherQuestHerbFilter = 1;   // an unknown mode is the default (0 off = rollback, 1 all, 2 cohort B; DS6 bundle B, owner 21.11.2026)
    professionUseGatherDistance = std::max(0.0f, config.GetFloatDefault("AiPlayerbot.ProfessionUse.GatherDistance", 0.0f));
    professionUseCraft = config.GetBoolDefault("AiPlayerbot.ProfessionUse.Craft", false);
    professionUseCraftIntervalSeconds = std::max<uint32>(10, config.GetIntDefault("AiPlayerbot.ProfessionUse.CraftIntervalSeconds", 300));
    professionUseTrace = config.GetBoolDefault("AiPlayerbot.ProfessionUse.Trace", false);
    professionUseTraceCooldownSeconds = std::max<uint32>(1, config.GetIntDefault("AiPlayerbot.ProfessionUse.TraceCooldownSeconds", 300));
    // twow-repo#333 T28-M (OB-00 09.11.2026): the [Gathering] event=share line; an unknown value is off.
    gatheringTrace = config.GetIntDefault("AiPlayerbot.Gathering.Trace", 0);
    if (gatheringTrace > 1)
    {
        sLog.outError("[Gathering] config key=Trace value=%u result=off (0 off, 1 on)", gatheringTrace);
        gatheringTrace = 0;
    }
    // twow-repo#333 T28b (OB-00 09.11.2026, T28 Q1 (a)): the mining / herbalism reach (GatheringPacePolicy.h); an unknown mode is
    // off, a reach outside 30-60 yd is the default 45.
    gatheringPaceReach = config.GetIntDefault("AiPlayerbot.Gathering.PaceReach", 0);
    if (gatheringPaceReach > 3)
    {
        sLog.outError("[Gathering] config key=PaceReach value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)", gatheringPaceReach);
        gatheringPaceReach = 0;
    }
    gatheringPaceReachYards = config.GetIntDefault("AiPlayerbot.Gathering.PaceReachYards", int32(ai::gathering_pace::DefaultYards));
    if (!ai::gathering_pace::YardsValid(gatheringPaceReachYards))
    {
        sLog.outError("[Gathering] config key=PaceReachYards value=%d result=%u (30 to 60 yd)", int32(gatheringPaceReachYards), ai::gathering_pace::DefaultYards);
        gatheringPaceReachYards = ai::gathering_pace::Yards(gatheringPaceReachYards);
    }
    // A reach not beyond the LootDistance makes no far pick: say so (the values stay as set).
    if (gatheringPaceReach && float(gatheringPaceReachYards) <= lootDistance)
        sLog.outError("[Gathering] config key=PaceReachYards value=%u result=no far pick (LootDistance %.1f yd)", gatheringPaceReachYards, lootDistance);
    professionUseRealReagents = config.GetBoolDefault("AiPlayerbot.ProfessionUse.RealReagents", false);
    // Clamped as int32 first: a negative value must not wrap to ~136 years.
    professionUseCraftFailBackoffSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.ProfessionUse.CraftFailBackoffSeconds", 1800)));
    professionUseKeepCraftMaterials = config.GetBoolDefault("AiPlayerbot.ProfessionUse.KeepCraftMaterials", false);
    professionUseReagentKeepStacks = uint32(std::max<int32>(1, config.GetIntDefault("AiPlayerbot.ProfessionUse.ReagentKeepStacks", 1)));
    questRotateEnabled = config.GetBoolDefault("AiPlayerbot.QuestRotate.Enabled", true);
    questRotateIdleSeconds = uint32(std::max<int32>(60, config.GetIntDefault("AiPlayerbot.QuestRotate.IdleSeconds", 2400)));
    questRotateGraceSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.QuestRotate.GraceSeconds", 1800)));
    professionUseWoolTierSkill = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.ProfessionUse.WoolTierSkill", 75)));
    professionUseFirstAidClothReserve = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.ProfessionUse.FirstAidClothReserve", 20)));
    startupTravelJitterSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.StartupTravel.JitterSeconds", 300)));
    startupTravelWindowSeconds = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.StartupTravel.WindowSeconds", 900)));
    startupTravelMaxLongMovesPerSlot = uint32(std::max<int32>(0, config.GetIntDefault("AiPlayerbot.StartupTravel.MaxLongMovesPerSlot", 4)));
    {
        // Parsed once here; the item usage only looks the item id up.
        std::list<uint32> vendorReagents;
        LoadList<std::list<uint32> >(config.GetStringDefault("AiPlayerbot.ProfessionUse.VendorReagents", ""), vendorReagents);
        professionUseVendorReagents = std::set<uint32>(vendorReagents.begin(), vendorReagents.end());
    }
    autoPickTalents = config.GetStringDefault("AiPlayerbot.AutoPickTalents", "no");
    autoLearnTrainerSpells = config.GetBoolDefault("AiPlayerbot.AutoLearnTrainerSpells", false);
    autoLearnQuestSpells = config.GetBoolDefault("AiPlayerbot.AutoLearnQuestSpells", false);
    autoLearnQuestTeachEffects = config.GetBoolDefault("AiPlayerbot.AutoLearnQuestTeachEffects", false);
    autoLearnDroppedSpells = config.GetBoolDefault("AiPlayerbot.AutoLearnDroppedSpells", false);
    autoLearnTimingTrace = config.GetBoolDefault("AiPlayerbot.AutoLearn.TimingTrace", false);
    classGrantEnabled = config.GetBoolDefault("AiPlayerbot.ClassGrant.Enabled", false);
    autoDoQuests = config.GetBoolDefault("AiPlayerbot.AutoDoQuests", true);
    syncLevelWithPlayers = config.GetBoolDefault("AiPlayerbot.SyncLevelWithPlayers", false);
    syncLevelMaxAbove = config.GetIntDefault("AiPlayerbot.SyncLevelMaxAbove", 5);
    syncLevelNoPlayer = config.GetIntDefault("AiPlayerbot.SyncLevelNoPlayer", randombotStartingLevel);
    syncAltLevelToMaster = config.GetBoolDefault("AiPlayerbot.SyncAltLevelToMaster", false);
    tweakValue = config.GetIntDefault("AiPlayerbot.TweakValue", 0);
    talentsInPublicNote = config.GetBoolDefault("AiPlayerbot.TalentsInPublicNote", false);
    respawnModNeutral = config.GetFloatDefault("AiPlayerbot.RespawnModNeutral", 10.0f);
    respawnModHostile = config.GetFloatDefault("AiPlayerbot.RespawnModHostile", 5.0f);
    respawnModThreshold = config.GetIntDefault("AiPlayerbot.RespawnModThreshold", 10);
    respawnModMax = config.GetIntDefault("AiPlayerbot.RespawnModMax", 18);
    respawnModForPlayerBots = config.GetBoolDefault("AiPlayerbot.RespawnModForPlayerBots", false);
    respawnModForInstances = config.GetBoolDefault("AiPlayerbot.RespawnModForInstances", false);

    //LLM START
    // Defaults OFF. Upstream defaults this to 1, and the shipped .conf.dist.in
    // leaves the key COMMENTED OUT -- so a server built from the raw template
    // inherits "enabled" without anyone choosing it. Only this project's own
    // overlay pins 0, which protects our deployment and nobody else's.
    //
    // The value decides whether bots make outbound HTTP requests to an inference
    // endpoint. A network feature that turns itself on because a config line was
    // left commented is the wrong way round: ADR-0024 invariant 6 is fail closed,
    // and this is exactly the shape it describes.
    //
    // Harmless today only because PlayerbotLLMInterface::Generate is a stub that
    // returns "" -- so an accidental 1 produces silence rather than traffic. That
    // stops being true the moment the network client is reinstated, which is why
    // this changes now rather than then.
    //
    // 0 = disabled, 1 = enabled with the 'ai chat' strategy, 2 = that strategy on
    // every bot by default, 3 = enabled without needing the strategy.
    llmEnabled = config.GetIntDefault("AiPlayerbot.LLMEnabled", 0);
    llmApiEndpoint = config.GetStringDefault("AiPlayerbot.LLMApiEndpoint", "http://127.0.0.1:5001/api/v1/generate");
    try {
        llmEndPointUrl = parseUrl(llmApiEndpoint);
    }
    catch (const std::invalid_argument& e) {
        sLog.outError("Unable to parse LLMApiEndpoint url: %s", e.what());
    }
    llmApiKey = config.GetStringDefault("AiPlayerbot.LLMApiKey", "");    
    llmApiJson = config.GetStringDefault("AiPlayerbot.LLMApiJson", "{ \"max_length\": 100, \"prompt\": \"[<pre prompt>]<context> <prompt> <post prompt>\"}");
    llmContextLength = config.GetIntDefault("AiPlayerbot.LLMContextLength", 4096);
    llmGenerationTimeout = config.GetIntDefault("AiPlayerbot.LLMGenerationTimeout", 600);
    llmMaxSimultaniousGenerations = config.GetIntDefault("AiPlayerbot.LLMMaxSimultaniousGenerations", 100);
    llmDialogueMsPerCharacter = config.GetIntDefault("AiPlayerbot.LLMDialogueMsPerCharacter", 40);
    llmDialogueMaxDelayMs = config.GetIntDefault("AiPlayerbot.LLMDialogueMaxDelayMs", 2000);
        
    
    llmPrePrompt = config.GetStringDefault("AiPlayerbot.LLMPrePrompt", "You are a roleplaying character in World of Warcraft: <expansion name>. Your name is <bot name>. The <other type> <other name> is speaking to you <channel name> and is an <other gender> <other race> <other class> of level <other level>. You are level <bot level> and play as a <bot gender> <bot race> <bot class> that is currently in <bot subzone> <bot zone>. Answer as a roleplaying character. Limit responses to 100 characters.");

    llmPreRpgPrompt = config.GetStringDefault("AiPlayerbot.LLMRpgPrompt", "In World of Warcraft: <expansion name> in <bot zone> <bot subzone> stands <bot type> <bot name> a level <bot level> <bot gender> <bot race> <bot class>."
        " Standing nearby is <unit type> <unit name> <unit subname> a level <unit level> <unit gender> <unit race> <unit faction> <unit class>. Answer as a roleplaying character. Limit responses to 100 characters.");



    llmPrompt = config.GetStringDefault("AiPlayerbot.LLMPrompt", "<receiver name>:<initial message>");
    llmPostPrompt = config.GetStringDefault("AiPlayerbot.LLMPostPrompt", "<sender name>:");

    llmResponseStartPattern = config.GetStringDefault("AiPlayerbot.LLMResponseStartPattern", R"(("text":\s*"))");
    llmResponseEndPattern = config.GetStringDefault("AiPlayerbot.LLMResponseEndPattern", R"(("|\b(?!<sender name>\b)(\w+):))");
    llmResponseDeletePattern = config.GetStringDefault("AiPlayerbot.LLMResponseDeletePattern", R"((\\n|<sender name>:|\\[^ ]+))");
    llmResponseSplitPattern = config.GetStringDefault("AiPlayerbot.LLMResponseSplitPattern", R"((\*.*?\*)|(\[.*?\])|(\'.*\')|([^\*\[\] ][^\*\[\]]+?[.?!]))");

    if (false) //Disable for release
    {
        sLog.outError("# AiPlayerbot.LLMResponseStartPattern = %s", llmResponseStartPattern.c_str());
        sLog.outError("# AiPlayerbot.LLMResponseEndPattern = %s", llmResponseEndPattern.c_str());
        sLog.outError("# AiPlayerbot.LLMResponseDeletePattern = %s", llmResponseDeletePattern.c_str());
        sLog.outError("# AiPlayerbot.LLMResponseSplitPattern = %s", llmResponseSplitPattern.c_str());
    }

    try {
        std::regex pattern(llmResponseStartPattern);
    }
    catch (const std::regex_error& e) {        
        sLog.outError("Regex error in %s: %s", llmResponseStartPattern.c_str(), e.what());
    }

    try {
        std::regex pattern(llmResponseEndPattern);
    }
    catch (const std::regex_error& e) {
        sLog.outError("Regex error in %s: %s", llmResponseEndPattern.c_str(), e.what());
    }

    try {
        std::regex pattern(llmResponseDeletePattern);
    }
    catch (const std::regex_error& e) {
        sLog.outError("Regex error in %s: %s", llmResponseDeletePattern.c_str(), e.what());
    }

    try {
        std::regex pattern(llmResponseSplitPattern);
    }
    catch (const std::regex_error& e) {
        sLog.outError("Regex error in %s: %s", llmResponseSplitPattern.c_str(), e.what());
    }

    llmGlobalContext = config.GetBoolDefault("AiPlayerbot.LLMGlobalContext", false);
    llmBotToBotChatChance = config.GetIntDefault("AiPlayerbot.LLMBotToBotChatChance", 0);
    llmRpgAIChatChance = config.GetIntDefault("AiPlayerbot.LLMRpgAIChatChance", 100);

    std::list<std::string> blockedChannels;
    LoadListString<std::list<std::string>>(config.GetStringDefault("AiPlayerbot.LLMBlockedReplyChannels", ""), blockedChannels);
    std::map<std::string, ChatChannelSource> sourceName;
    sourceName["guild"] = ChatChannelSource::SRC_GUILD;
    sourceName["world"] = ChatChannelSource::SRC_WORLD;
    sourceName["general"] = ChatChannelSource::SRC_GENERAL;
    sourceName["trade"] = ChatChannelSource::SRC_TRADE;
    sourceName["lfg"] = ChatChannelSource::SRC_LOOKING_FOR_GROUP;
    sourceName["ldefence"] = ChatChannelSource::SRC_LOCAL_DEFENSE;
    sourceName["wdefence"] = ChatChannelSource::SRC_WORLD_DEFENSE;
    sourceName["grecruitement"] = ChatChannelSource::SRC_GUILD_RECRUITMENT;
    sourceName["say"] = ChatChannelSource::SRC_SAY;
    sourceName["whisper"] = ChatChannelSource::SRC_WHISPER;
    sourceName["emote"] = ChatChannelSource::SRC_EMOTE;
    sourceName["temote"] = ChatChannelSource::SRC_TEXT_EMOTE;
    sourceName["yell"] = ChatChannelSource::SRC_YELL;
    sourceName["party"] = ChatChannelSource::SRC_PARTY;
    sourceName["raid"] = ChatChannelSource::SRC_RAID;

    for (auto& channelName : blockedChannels)
        llmBlockedReplyChannels.insert(sourceName[channelName]);

    {
        std::string promptsFile = config.GetStringDefault("AiPlayerbot.LLMDefaultPromptsFile", "llm_character_card");
        LoadLLMDefaultPrompts(promptsFile);
    }

    // Gear progression system
    gearProgressionSystemEnabled = config.GetBoolDefault("AiPlayerbot.GearProgressionSystem.Enable", false);

    // Gear progression phase
    for (uint8 phase = 0; phase < MAX_GEAR_PROGRESSION_LEVEL; phase++)
    {
        std::ostringstream os; os << "AiPlayerbot.GearProgressionSystem." << std::to_string(phase) << ".MinItemLevel";
        gearProgressionSystemItemLevels[phase][0] = config.GetIntDefault(os.str().c_str(), 9999999);
        os.str(""); os << "AiPlayerbot.GearProgressionSystem." << std::to_string(phase) << ".MaxItemLevel";
        gearProgressionSystemItemLevels[phase][1] = config.GetIntDefault(os.str().c_str(), 9999999);

        // Gear progression class
        for (uint8 cls = 1; cls < MAX_CLASSES; cls++)
        {
            // Gear progression spec
            for (uint8 spec = 0; spec < 4; spec++)
            {
                // Gear progression slot
                for (uint8 slot = 0; slot < SLOT_EMPTY; slot++)
                {
                    std::ostringstream os; os << "AiPlayerbot.GearProgressionSystem." << std::to_string(phase) << "." << std::to_string(cls) << "." << std::to_string(spec) << "." << std::to_string(slot);
                    gearProgressionSystemItems[phase][cls][spec][slot] = config.GetIntDefault(os.str().c_str(), -1);
                }
            }
        }
    }

    sLog.outString("Loading free bots.");
    selfBotLevel = BotSelfBotLevel(config.GetIntDefault("AiPlayerbot.SelfBotLevel", uint32(BotSelfBotLevel::GM_ONLY)));
    LoadListString<std::list<std::string>>(config.GetStringDefault("AiPlayerbot.ToggleAlwaysOnlineAccounts", ""), toggleAlwaysOnlineAccounts);
    LoadListString<std::list<std::string>>(config.GetStringDefault("AiPlayerbot.ToggleAlwaysOnlineChars", ""), toggleAlwaysOnlineChars);

    for (std::string& nm : toggleAlwaysOnlineAccounts)
        std::transform(nm.begin(), nm.end(), nm.begin(), toupper);

    for (std::string& nm : toggleAlwaysOnlineChars)
    {
        std::transform(nm.begin(), nm.end(), nm.begin(), tolower);
        nm[0] = toupper(nm[0]);
    }

    loadFreeAltBotAccounts();

    targetPosRecalcDistance = config.GetFloatDefault("AiPlayerbot.TargetPosRecalcDistance", 0.1f),

    sLog.outString("Loading area levels.");
    sTravelMgr.LoadAreaLevels();
    sLog.outString("Loading spellIds.");
    ChatHelper::PopulateSpellNameList();
    ItemUsageValue::PopulateProfessionReagentIds();
    ItemUsageValue::PopulateSoldByVendorItemIds();
    ItemUsageValue::PopulateReagentItemIdsForCraftableItemIds();

    cmangos_shim::WarmIdSets(shimIdSets);  // twow-repo#510: before the first creature/GO scan (PlayerbotFactory, RandomItemMgr)
    PlayerbotFactory::Init();
    sRandomItemMgr.Init();
    sPlayerbotTextMgr.LoadBotTexts();
    sPlayerbotTextMgr.LoadBotTextChance();
    sPlayerbotHelpMgr.LoadBotHelpTexts();

    LoadTalentSpecs();

    if (sPlayerbotAIConfig.autoDoQuests)
    {
        sLog.outString("Loading Quest Detail Data...");
        sTravelMgr.LoadQuestTravelTable();
    }

    // twow-repo#601 cand4 lever (ii): the hostile spawn grid of RosterFarMove.LevelGuard, once (world data is loaded here), only
    // with the switch on - off, nothing is built and the guard does nothing.
    if (sPlayerbotAIConfig.rosterFarMoveLevelGuard)
        ai::level_guard::BuildGrid();

    // twow-repo#750 (QuestFeasibility.CraftOnlySkip): the craft-only quest items, once, only with the key on - off, no query.
    if (sPlayerbotAIConfig.questFeasibilityCraftOnlySkip)
        PlayerbotAI::BuildCraftOnlyQuests();

    // WS30-ELITE-QUEST-01 (QuestElite.Defer): the elite scope table, once, only with the key on - off, nothing is built.
    if (sPlayerbotAIConfig.questEliteDefer)
        PlayerbotAI::BuildEliteQuestScope();

    sLog.outString("Loading named locations...");
    sRandomPlayerbotMgr.LoadNamedLocations();

    if (sPlayerbotAIConfig.randomBotJoinBG)
        sRandomPlayerbotMgr.LoadBattleMastersCache();

    // twow-repo#601 R01-A/B (owner rule 18.10., twow-repo#615): the parsed values of the A/B switches the test arms prove in
    // the running process (R01 steps, the switches the R01 arms pin, P3-a long, #342), one set of lines per Initialize
    // (start and config reload; an arm takes the lines of its own start). The lines are numbered parts of at most kMaxLine
    // characters, each entry whole in exactly one of them (OB-00 29.10.: the log path cut the single line at about 4096,
    // see ConfigEchoPolicy.h). No key, no state. A new A/B switch adds its entry here: the
    // config key without "AiPlayerbot." (FormatLine prints the full key) and the parsed member. The entries are sorted by
    // key (byte order), so a new one goes in at its alphabetical place, not at the end: two PRs then only meet when their
    // keys are neighbours. config_echo_source_contract checks the order; the feature's own contract pins its entry.
    {
        using ai::config_echo::Value;
        for (std::string const& line : ai::config_echo::FormatLines({
            {"ActionLog.DamageSampleEvery", Value(actionLogDamageSampleEvery)},
            {"ActionLog.Guids.count", Value(uint32(actionLogGuids.size()))},
            {"ActivityTrace", Value(activityTrace)},
            {"ActivityTrace.DeathContext", Value(activityTraceDeathContext)},
            {"ActivityTrace.GrindIdleDetail", Value(activityTraceGrindIdleDetail)},
            {"ActivityTrace.IdleDetail", Value(activityTraceIdleDetail)},
            {"ActivityTrace.StuckDetail", Value(activityTraceStuckDetail)},
            {"ActivityTrace.StuckReason", Value(activityTraceStuckReason)},
            {"ActivityTrace.TurnIn", Value(activityTraceTurnIn)},
            {"AltBot.PlayerListFix", Value(altBotPlayerListFix)},
            {"BotCheats", Value(botCheatMask)},
            {"BotCostTrace", Value(botCostTrace)},
            {"BotCostTrace.LoopPerMinute", Value(botCostTraceLoopPerMinute)},
            {"BotCostTrace.SampleMod", Value(botCostTraceSampleMod)},
            {"BotGroups.AdHoc.HelpUntilDone", Value(botGroupsAdhocHelpUntilDone)},
            {"BotGroups.AdHoc.SameCohort", Value(botGroupsAdhocSameCohort)},
            {"BotGroups.AdHoc.ScanBudgetUs", Value(botGroupsAdhocScanBudgetUs)},
            {"BotGroups.AdHoc.ScanSlices", Value(botGroupsAdhocScanSlices)},
            {"BotGroups.AdHoc.WorldThread", Value(botGroupsAdhocWorldThread)},
            {"BotGroups.Enabled", Value(botGroupsEnabled)},
            {"BotGroups.LeaderOtherMap", Value(botGroupsLeaderOtherMap)},
            {"BotGroups.LeaderOtherMapSeconds", Value(botGroupsLeaderOtherMapSeconds)},
            {"BotGroups.Manager", Value(botGroupsManager)},
            {"BotGroups.Manager.AckTimeoutSeconds", Value(botGroupsManagerAckTimeoutSeconds)},
            {"BotGroups.Manager.Gather", Value(botGroupsManagerGather)},
            {"BotGroups.Manager.Gather.Lever", Value(botGroupsManagerGatherLever)},
            {"BotGroups.Manager.StatusSeconds", Value(botGroupsManagerStatusSeconds)},
            {"BotGroups.Manager.Types", Value(botGroupsManagerTypes)},
            {"BotGroups.OpQueue", Value(botGroupsOpQueue)},
            {"BotGroups.OpQueueAlertAgeSeconds", Value(botGroupsOpQueueAlertAgeSeconds)},
            {"BotGroups.OpQueueMaxDepth", Value(botGroupsOpQueueMaxDepth)},
            {"BotGroups.OpQueueOpsPerTick", Value(botGroupsOpQueueOpsPerTick)},
            {"BotGroups.ResetRaidsRealInviterOnly", Value(botGroupsResetRaidsRealInviterOnly)},
            {"BotGroups.WorldThreadDefer", Value(botGroupsWorldThreadDefer)},
            {"BotGroups.WritePath", Value(botGroupsWritePath)},
            {"BotLogout.NonInstantFix", Value(botLogoutNonInstantFix)},
            {"BotUpdateTrace", Value(botUpdateTrace)},
            {"BotUpdateTraceCohort", Value(botUpdateTraceCohort)},
            {"Buy.VendorTemplateItems", Value(buyVendorTemplateItems)},
            {"CastWait.Preparing", Value(castWaitPreparing)},
            {"CheatItem.Trace", Value(cheatItemTrace)},
            {"CombatRule.HealerStart", Value(combatRuleHealerStart)},
            {"CombatRule.PriestOverlay", Value(combatRulePriestOverlay)},
            {"CombatRule.ProgressBackoffMs", Value(combatRuleProgressBackoffMs)},
            {"CombatRule.ProgressBreakSeconds", Value(combatRuleProgressBreakSeconds)},
            {"CombatRule.ProgressDeadlineSeconds", Value(combatRuleProgressDeadlineSeconds)},
            {"CombatRule.ProgressGuard", Value(combatRuleProgressGuard)},
            {"CombatRule.ProgressIgnoreSeconds", Value(combatRuleProgressIgnoreSeconds)},
            {"CombatRule.RestBeforePull", Value(combatRuleRestBeforePull)},
            {"CombatRule.RestStartHp", Value(combatRuleRestStartHp)},
            {"CombatRule.RestStartMana", Value(combatRuleRestStartMana)},
            {"CombatRule.TankOverlay", Value(combatRuleTankOverlay)},
            {"CombatRule.TankTargetTrace", Value(combatRuleTankTargetTrace)},
            {"CombatRule.TargetBackoffMs", Value(combatRuleTargetBackoffMs)},
            {"CombatRule.TargetRule", Value(combatRuleTargetRule)},
            {"Consumables.KindFromSpell", Value(consumablesKindFromSpell)},
            {"Crafting.Consumables", Value(craftingConsumables)},
            {"Crafting.Cooking", Value(craftingCooking)},
            {"Crafting.Fishing", Value(craftingFishing)},
            {"Crafting.Survival", Value(craftingSurvival)},
            {"CustomRaceStartZones", Value(customRaceStartZones)},
            {"Danger.Memory", Value(dangerMemory)},
            {"DangerMap.CountAddDeaths", Value(dangerMapCountAddDeaths)},
            {"Death.AcceptResurrectFirst", Value(deathAcceptResurrectFirst)},
            {"DeathLoop.Escape", Value(deathLoopEscape)},
            {"DeathLoop.FarEscape", Value(deathLoopFarEscape)},
            {"DeathLoop.HostileAreaOutsideDungeons", Value(deathLoopHostileAreaOutsideDungeons)},
            {"DeathLoop.MaxDeaths", Value(deathLoopMaxDeaths)},
            {"DeathLoop.Radius", Value(deathLoopRadius)},
            {"DeathLoop.WindowSeconds", Value(deathLoopWindowSeconds)},
            {"DestinationDeaths.CampBlock", Value(destinationDeathsCampBlock)},
            {"DirectTargets.Enable", Value(directTargetsEnabled)},
            {"DirectTargets.FreshBackoffSeconds", Value(directTargetsFreshBackoffSeconds)},
            {"EnableActionLog", Value(enableActionLog)},
            {"Equip.AfterRollWon", Value(equipAfterRollWon)},
            {"EquipDiagnostics.Trace", Value(equipDiagnosticsTrace)},
            {"Flee.RingDistance", Value(fleeRingDistance)},
            {"FollowTaxi.Enable", Value(followTaxiEnable)},
            {"Food.EatAtCritical", Value(foodEatAtCritical)},
            {"Gather.FishingSkillCheck", Value(gatherFishingSkillCheck)},
            {"Gather.QuestHerbFilter", Value(gatherQuestHerbFilter)},
            {"Gathering.PaceReach", Value(gatheringPaceReach)},
            {"Gathering.PaceReachYards", Value(gatheringPaceReachYards)},
            {"Gathering.Trace", Value(gatheringTrace)},
            {"Grind.CrowdPenalty", Value(grindCrowdPenalty)},
            {"Grind.GreyByLevel", Value(grindGreyByLevel)},
            {"Grind.LowLevelWindow", Value(grindLowLevelWindow)},
            {"Grind.NeighbourAware", Value(grindNeighbourAware)},
            {"Grind.PullToSelf", Value(grindPullToSelf)},
            {"Grind.PullToSelf.Radius", Value(grindPullToSelfRadius)},
            {"Grind.PullToSelf.StepBack", Value(grindPullToSelfStepBack)},
            {"Grind.QuestFirstOrder", Value(grindQuestFirstOrder)},
            {"Grind.SafePull", Value(grindSafePull)},
            {"Grind.SafePull.ReadyHp", Value(grindSafePullReadyHp)},
            {"Grind.SafePull.ReadyMana", Value(grindSafePullReadyMana)},
            {"GrindAvoid.Lever", Value(grindAvoidLever)},
            {"GrindAvoid.Lever.MaxDeaths", Value(grindAvoidLeverMaxDeaths)},
            {"LogInGroupOnly", Value(logInGroupOnly)},
            {"Loot.GroupQuestLoot", Value(lootGroupQuestLoot)},
            {"Loot.GroupQuestLoot.BotLeader", Value(lootGroupQuestLootBotLeader)},
            {"Loot.HoldTravelWhileLootable", Value(lootHoldTravelWhileLootable)},
            {"Loot.HoldTravelWhileLootable.MaxSeconds", Value(lootHoldTravelWhileLootableMaxSeconds)},
            {"Loot.MoveGiveUp", Value(lootMoveGiveUp)},
            {"Loot.RoleWeights", Value(lootRoleWeights)},
            {"LootChance.GameObjectEntryFix", Value(lootChanceGameObjectEntryFix)},
            {"Path.HearthFromBotNode", Value(pathHearthFromBotNode)},
            {"Path.IslandGuard", Value(pathIslandGuard)},
            {"Path.IslandMaxPolys", Value(pathIslandMaxPolys)},
            {"Path.IslandSnapDz", Value(pathIslandSnapDz)},
            {"Path.IslandStepOffYards", Value(pathIslandStepOffYards)},
            {"Path.MoveFailSuppress.Max", Value(pathMoveFailSuppressMax)},
            {"Path.MoveFailSuppress.Seconds", Value(pathMoveFailSuppressSeconds)},
            {"Path.PartialNoop", Value(pathPartialNoop)},
            {"Path.PosStuck", Value(pathPosStuck)},
            {"Path.PosStuck.Minutes", Value(pathPosStuckMinutes)},
            {"Path.SharedUnreach", Value(pathSharedUnreach)},
            {"Path.SharedUnreach.Bots", Value(pathSharedUnreachBots)},
            {"Path.SharedUnreach.Minutes", Value(pathSharedUnreachMinutes)},
            {"Path.TaxiCancelForm", Value(pathTaxiCancelForm)},
            {"Path.TransportAckReplace", Value(pathTransportAckReplace)},
            {"Path.TransportBoardFix", Value(pathTransportBoardFix)},
            {"Path.TransportDeckDiag", Value(pathTransportDeckDiag)},
            {"Path.TransportDeckProbe", Value(pathTransportDeckProbe)},
            {"Path.TransportEdgeTrace", Value(pathTransportEdgeTrace)},
            {"Path.TransportSameMapGuard", Value(pathTransportSameMapGuard)},
            {"Path.TransportTeleportTrace", Value(pathTransportTeleportTrace)},
            {"Path.TransportWaitTimeoutMin", Value(pathTransportWaitTimeoutMin)},
            {"Perf.BindAreaFromHomebind", Value(perfBindAreaFromHomebind)},
            {"Perf.DispatchPrecomputedPath", Value(perfDispatchPrecomputedPath)},
            {"Perf.RouteTimeTrace", Value(perfRouteTimeTrace)},
            {"Planner", Value(planner)},
            {"Planner.BrainBonusMax", Value(plannerBrainBonusMax)},
            {"Planner.BudgetMs", Value(plannerBudgetMs)},
            {"Planner.DangerCells", Value(plannerDangerCells)},
            {"Planner.DangerPenalty", Value(plannerDangerPenalty)},
            {"Planner.DangerTopN", Value(plannerDangerTopN)},
            {"Planner.DeadProbeYards", Value(plannerDeadProbeYards)},
            {"Planner.DeadWaitMaxSec", Value(plannerDeadWaitMaxSec)},
            {"Planner.DeadWaitReset", Value(plannerDeadWaitReset)},
            {"Planner.FixCohort", Value(plannerFixCohort)},
            {"Planner.GiverIndex", Value(plannerGiverIndex)},
            {"Planner.GiverIndexVerify", Value(plannerGiverIndexVerify)},
            {"Planner.GiverPrefilter", Value(plannerGiverPrefilter)},
            {"Planner.GiverPrefilterVerify", Value(plannerGiverPrefilterVerify)},
            {"Planner.GrindKillsPerMin", Value(plannerGrindKillsPerMin)},
            {"Planner.Margin", Value(plannerMargin)},
            {"Planner.MaxCandidates", Value(plannerMaxCandidates)},
            {"Planner.MaxHoldQuality", Value(plannerMaxHoldQuality)},
            {"Planner.MaxHoldSec", Value(plannerMaxHoldSec)},
            {"Planner.MaxIdleSec", Value(plannerMaxIdleSec)},
            {"Planner.MinBindSec", Value(plannerMinBindSec)},
            {"Planner.MinDwellSec", Value(plannerMinDwellSec)},
            {"Planner.ModeGuard", Value(plannerModeGuard)},
            {"Planner.NoGrindTripDeny", Value(plannerNoGrindTripDeny)},
            {"Planner.QuestFetchByKey", Value(plannerQuestFetchByKey)},
            {"Planner.QuestFetchByKeyVerify", Value(plannerQuestFetchByKeyVerify)},
            {"Planner.RelocMinYards", Value(plannerRelocMinYards)},
            {"Planner.RelocSlack", Value(plannerRelocSlack)},
            {"Planner.RepeatableMaxPerHour", Value(plannerRepeatableMaxPerHour)},
            {"Planner.RepeatableRetakeSec", Value(plannerRepeatableRetakeSec)},
            {"Planner.RouteFactor", Value(plannerRouteFactor)},
            {"Planner.SwitchCost", Value(plannerSwitchCost)},
            {"Planner.TimeTrace", Value(plannerTimeTrace)},
            {"Planner.TurnInWorkSec", Value(plannerTurnInWorkSec)},
            {"Planner.WriteCohort", Value(plannerWriteCohort)},
            {"PotionFind.BySpell", Value(potionFindBySpell)},
            {"ProfessionTraining.FreeForPersistentRoster", Value(professionTrainingFreeForPersistentRoster)},
            {"ProfessionTraining.GrantFollowRanks", Value(professionTrainingGrantFollowRanks)},
            {"ProfessionTraining.GrantOnInit", Value(professionTrainingGrantOnInit)},
            {"ProfessionTraining.LocalTrainerRadius", Value(professionTrainingLocalTrainerRadius)},
            {"ProfessionTraining.NearRadius", Value(professionTrainingNearRadius)},
            {"ProfessionTraining.StartLevel", Value(professionTrainingStartLevel)},
            {"ProfessionTraining.Trace", Value(professionTrainingTrace)},
            {"ProfessionTraining.Travel", Value(professionTrainingTravel)},
            {"ProfessionTraining.TripDoneAtTarget", Value(professionTrainingTripDoneAtTarget)},
            {"ProfessionTraining.TripNoGrind", Value(professionTrainingTripNoGrind)},
            {"ProfessionTraining.TripNoGuildTrip", Value(professionTrainingTripNoGuildTrip)},
            {"ProfessionTraining.TurnInGateSkipGrindFallback", Value(professionTrainingTurnInGateSkipGrindFallback)},
            {"ProfessionTraining.TurnInGateSkipNoRoute", Value(professionTrainingTurnInGateSkipNoRoute)},
            {"ProfessionTraining.TurnInGateSkipSuppressed", Value(professionTrainingTurnInGateSkipSuppressed)},
            {"ProfessionUse.ToolBuy", Value(professionUseToolBuy)},
            {"ProfessionUse.Trace", Value(professionUseTrace)},
            {"QuestBook", Value(questBook)},
            {"QuestBook.AboveLevels", Value(questBookAboveLevels)},
            {"QuestBook.Bundle", Value(questBookBundle)},
            {"QuestBook.BundleRadius", Value(questBookBundleRadius)},
            {"QuestBook.Exclude.count", Value(uint32(questBookExclude.size()))},
            {"QuestBook.KillSeconds", Value(questBookKillSeconds)},
            {"QuestBook.NeedPerObjective", Value(questBookNeedPerObjective)},
            {"QuestBook.NeedPerObjective.ItemUse", Value(questBookNeedPerObjectiveItemUse)},
            {"QuestBook.NeedPerObjective.Log", Value(questBookNeedPerObjectiveLog)},
            {"QuestBook.Shadow", Value(questBookShadow)},
            {"QuestBook.SingleSpawnMargin", Value(questBookSingleSpawnMargin)},
            {"QuestBook.SourceChoice", Value(questBookSourceChoice)},
            {"QuestBook.StaleCompleteSeconds", Value(questBookStaleCompleteSeconds)},
            {"QuestElite.Defer", Value(questEliteDefer)},
            {"QuestElite.MinGroup", Value(questEliteMinGroup)},
            {"QuestElite.SoloLevelsAbove", Value(questEliteSoloLevelsAbove)},
            {"QuestFeasibility.Blocklist.count", Value(uint32(questFeasibilityBlocklist.size()))},
            {"QuestFeasibility.BlocklistWhileNoCustomStarts.count", Value(uint32(questFeasibilityBlocklistWhileNoCustomStarts.size()))},
            {"QuestFeasibility.Cohort", Value(questFeasibilityCohort)},
            {"QuestFeasibility.CraftOnlySkip", Value(questFeasibilityCraftOnlySkip)},
            {"QuestFeasibility.Enable", Value(questFeasibilityEnable)},
            {"QuestFeasibility.SoloSkipEscortIds.count", Value(uint32(questFeasibilitySoloSkipEscortIds.size()))},
            {"QuestFeasibility.SoloSkipEscortTimed", Value(questFeasibilitySoloSkipEscortTimed)},
            {"QuestFeasibility.SoloSkipGroupQuests", Value(questFeasibilitySoloSkipGroupQuests)},
            {"QuestFeasibility.SoloSkipTimedMaxSeconds", Value(questFeasibilitySoloSkipTimedMaxSeconds)},
            {"QuestFirstProgression.AbandonStructuralParked", Value(questFirstProgressionAbandonStructuralParked)},
            {"QuestFirstProgression.BandLadder", Value(questFirstProgressionBandLadder)},
            {"QuestFirstProgression.BandLadderSameZoneNext", Value(questFirstProgressionBandLadderSameZoneNext)},
            {"QuestFirstProgression.BandQueuedFreeMinutes", Value(questFirstProgressionBandQueuedFreeMinutes)},
            {"QuestFirstProgression.BandStepAfterEmptySearches", Value(questFirstProgressionBandStepAfterEmptySearches)},
            {"QuestFirstProgression.BandWalkAfterEmptySearches", Value(questFirstProgressionBandWalkAfterEmptySearches)},
            {"QuestFirstProgression.ContestedObjectiveWait", Value(questFirstProgressionContestedObjectiveWait)},
            {"QuestFirstProgression.ContestedObjectiveWait.Kill", Value(questFirstProgressionContestedObjectiveWaitKill)},
            {"QuestFirstProgression.Enabled", Value(questFirstProgressionEnabled)},
            {"QuestFirstProgression.FailureClasses", Value(questFirstProgressionFailureClasses)},
            {"QuestFirstProgression.FailureClasses.GroupNeeded", Value(questFirstProgressionFailureClassesGroupNeeded)},
            {"QuestFirstProgression.GiverFetchAnyQuest", Value(questFirstProgressionGiverFetchAnyQuest)},
            {"QuestFirstProgression.GrindFallbackFailures", Value(questFirstProgressionGrindFallbackFailures)},
            {"QuestFirstProgression.GrindMode", Value(questFirstProgressionGrindMode)},
            {"QuestFirstProgression.HubPreloopSameFilters", Value(questFirstProgressionHubPreloopSameFilters)},
            {"QuestFirstProgression.MinLevelForCrossMapQuestRoute", Value(questFirstProgressionMinLevelForCrossMapQuestRoute)},
            {"QuestFirstProgression.ResetOnProgressEvents", Value(questFirstProgressionResetOnProgressEvents)},
            {"QuestFirstProgression.S1Cohort", Value(questFirstProgressionS1Cohort)},
            {"QuestFirstProgression.S3Cohort", Value(questFirstProgressionS3Cohort)},
            {"QuestFirstProgression.SkipSkillLockedObjectives", Value(questFirstProgressionSkipSkillLockedObjectives)},
            {"QuestFirstProgression.StaleKeepZone", Value(questFirstProgressionStaleKeepZone)},
            {"QuestFirstProgression.StaleKeepZone.Seconds", Value(questFirstProgressionStaleKeepZoneSeconds)},
            {"QuestFirstProgression.StaleObjectiveFilter", Value(questFirstProgressionStaleObjectiveFilter)},
            {"QuestFirstProgression.StaleObjectiveFilter.Bots", Value(questFirstProgressionStaleObjectiveBots)},
            {"QuestFirstProgression.StaleObjectiveFilter.Failures", Value(questFirstProgressionStaleObjectiveFailures)},
            {"QuestFirstProgression.StaleObjectiveFilter.LockFree", Value(questFirstProgressionStaleObjectiveFilterLockFree)},
            {"QuestFirstProgression.StaleObjectiveFilter.Seconds", Value(questFirstProgressionStaleObjectiveSeconds)},
            {"QuestFirstProgression.StaleObjectiveFilter.WindowSeconds", Value(questFirstProgressionStaleObjectiveWindowSeconds)},
            {"QuestFirstProgression.StartZoneMinLevel", Value(questFirstProgressionStartZoneMinLevel)},
            {"QuestFirstProgression.StartZoneMinLevel.Cohort", Value(questFirstProgressionStartZoneMinLevelCohort)},
            {"QuestFirstProgression.StartZoneMinLevel.Complete", Value(questFirstProgressionStartZoneComplete)},
            {"QuestFirstProgression.StartZoneMinLevel.ObjectiveWindow", Value(questFirstProgressionStartZoneObjectiveWindow)},
            {"QuestFirstProgression.StartZoneMinLevel.ObjectiveWindow.AboveLevels", Value(questFirstProgressionStartZoneObjectiveWindowAbove)},
            {"QuestFirstProgression.StartZoneMinLevel.TakerCheck", Value(questFirstProgressionStartZoneTakerCheck)},
            {"QuestFirstProgression.TransientCountsAfter", Value(questFirstProgressionTransientCountsAfter)},
            {"QuestFirstProgression.TurnInParkFailures", Value(questFirstProgressionTurnInParkFailures)},
            {"QuestGiver.MaxLevelZeroFix", Value(questGiverMaxLevelZeroFix)},
            {"QuestGroups.Enable", Value(questGroupsEnable)},
            {"QuestGroups.Manager.DeadQuestEnds", Value(questGroupsManagerDeadQuestEnds)},
            {"QuestGroups.Manager.DeadQuestHours", Value(questGroupsManagerDeadQuestHours)},
            {"QuestGroups.Manager.KeepTogether", Value(questGroupsManagerKeepTogether)},
            {"QuestGroups.Manager.LeadCheck", Value(questGroupsManagerLeadCheck)},
            {"QuestGroups.Manager.LeadReach", Value(questGroupsManagerLeadReach)},
            {"QuestGroups.Manager.WishScope", Value(questGroupsManagerWishScope)},
            {"QuestGroups.Manager.WishSkipBlocked", Value(questGroupsManagerWishSkipBlocked)},
            {"QuestGroups.OneHeavyStep", Value(questGroupsOneHeavyStep)},
            {"QuestGroups.ScanBudgetUs", Value(questGroupsScanBudgetUs)},
            {"QuestGroups.ScanSlices", Value(questGroupsScanSlices)},
            {"QuestGroups.StagedOps", Value(questGroupsStagedOps)},
            {"QuestLoop.EmptyCampHold", Value(questLoopEmptyCampHold)},
            {"QuestLoop.GameObjectPresence", Value(questLoopGameObjectPresence)},
            {"QuestLoop.GiverTakerDone", Value(questLoopGiverTakerDone)},
            {"QuestLoop.InactiveAfterProgress", Value(questLoopInactiveAfterProgress)},
            {"QuestLoop.InactiveReselect", Value(questLoopInactiveReselect)},
            {"QuestLoop.RelationArriveRpgTarget", Value(questLoopRelationArriveRpgTarget)},
            {"QuestLoop.RelationWorkNoGrind", Value(questLoopRelationWorkNoGrind)},
            {"QuestLoop.TurnInWorkDeathNotRoute", Value(questLoopTurnInWorkDeathNotRoute)},
            {"QuestRelation.GameObjectChanceDrops", Value(questRelationGameObjectChanceDrops)},
            {"QuestRescue.HomeHubs", Value(questRescueHomeHubs)},
            {"QuestRescue.HomeHubs.L5OwnHub", Value(questRescueHomeHubsL5OwnHub)},
            {"QuestRescue.HomeHubs.LevelFloor", Value(questRescueHomeHubsLevelFloor)},
            {"QuestRescue.KeepRequestWhenFull", Value(questRescueKeepRequestWhenFull)},
            {"QuestRescue.NoTargetFreeSlot", Value(questRescueNoTargetFreeSlot)},
            {"QuestRescue.StartValleyFix", Value(questRescueStartValleyFix)},
            {"QuestScriptCredit", Value(questScriptCredit)},
            {"QuestTurnIn.BagSpaceGuard", Value(questTurnInBagSpaceGuard)},
            {"QuestTurnIn.DeferCount", Value(questTurnInDeferCount)},
            {"QuestTurnIn.RepeatableAutoComplete", Value(questTurnInRepeatableAutoComplete)},
            {"Replan", Value(replan)},
            {"Replan.Shadow", Value(replanShadow)},
            {"Rescue.RepopDeadOnly", Value(rescueRepopDeadOnly)},
            {"Rescue.StayInInstance", Value(rescueStayInInstance)},
            {"Revive.CorpseRunFirst", Value(reviveCorpseRunFirst)},
            {"Revive.CorpseRunFirst.MaxSeconds", Value(reviveCorpseRunFirstMaxSeconds)},
            {"Revive.DelayResurrectRequest", Value(reviveDelayResurrectRequest)},
            {"Revive.SpiritHealerFull", Value(reviveSpiritHealerFull)},
            {"RndBotCheats", Value(rndBotCheatMask)},
            {"RosterConsumables.Buy", Value(rosterConsumablesBuy)},
            {"RosterConsumables.HealingPotionPct", Value(rosterConsumablesHealingPotionPct)},
            {"RosterConsumables.KeepStacks", Value(rosterConsumablesKeepStacks)},
            {"RosterConsumables.ManaPotionPct", Value(rosterConsumablesManaPotionPct)},
            {"RosterConsumables.Trace", Value(rosterConsumablesTrace)},
            {"RosterConsumables.TraceCooldownSeconds", Value(rosterConsumablesTraceCooldownSeconds)},
            {"RosterConsumables.UseReal", Value(rosterConsumablesUseReal)},
            {"RosterFarMove.ArriveSafe", Value(rosterFarMoveArriveSafe)},
            {"RosterFarMove.LevelGuard", Value(rosterFarMoveLevelGuard)},
            {"RosterFarMove.LevelGuard.Margin", Value(rosterFarMoveLevelGuardMargin)},
            {"RosterFarMove.LevelGuard.Radius", Value(rosterFarMoveLevelGuardRadius)},
            {"RosterFarMove.LevelGuard.SkipHarmless", Value(rosterFarMoveLevelGuardSkipHarmless)},
            {"RosterFarMove.LevelGuard.ZWindow", Value(rosterFarMoveLevelGuardZWindow)},
            {"Rotation.ArcanePowerManaGuard", Value(rotationArcanePowerManaGuard)},
            {"Rotation.ArcanePowerReservePct", Value(rotationArcanePowerReservePct)},
            {"Rotation.ArcanePowerTrace", Value(rotationArcanePowerTrace)},
            {"Rotation.CastFunnel", Value(rotationCastFunnel)},
            {"Rotation.CastLosGate", Value(rotationCastLosGate)},
            {"Rotation.CastStopFirst", Value(rotationCastStopFirst)},
            {"Rotation.DarkRuneGate", Value(rotationDarkRuneGate)},
            {"Rotation.DuelRule", Value(rotationDuelRule)},
            {"Rotation.DuelRule.CancelSeconds", Value(rotationDuelRuleCancelSeconds)},
            {"Rotation.EmergencyLadder", Value(rotationEmergencyLadder)},
            {"Rotation.FeralStealthIdleDrop", Value(rotationFeralStealthIdleDrop)},
            {"Rotation.FleeAway", Value(rotationFleeAway)},
            {"Rotation.FleeAway.Scope", Value(rotationFleeAwayScope)},
            {"Rotation.FollowUnstealth", Value(rotationFollowUnstealth)},
            {"Rotation.HunterMeleeStart", Value(rotationHunterMeleeStart)},
            {"Rotation.InvalidTargetQuiet", Value(rotationInvalidTargetQuiet)},
            {"Rotation.KnownSpellNodes", Value(rotationKnownSpellNodes)},
            {"Rotation.LosCacheMs", Value(rotationLosCacheMs)},
            {"Rotation.MageWarlockTriggerFix", Value(rotationMageWarlockTriggerFix)},
            {"Rotation.MeleeFleeBreak", Value(rotationMeleeFleeBreak)},
            {"Rotation.MeleeFleeBreak.Ranged", Value(rotationMeleeFleeBreakRanged)},
            {"Rotation.MeleeSkipAttacking", Value(rotationMeleeSkipAttacking)},
            {"Rotation.NeverPossibleSkip", Value(rotationNeverPossibleSkip)},
            {"Rotation.OomBackoff", Value(rotationOomBackoff)},
            {"Rotation.PriestOomMelee", Value(rotationPriestOomMelee)},
            {"Rotation.ReachDropEngagement", Value(rotationReachDropEngagement)},
            {"Rotation.ReachLosClose", Value(rotationReachLosClose)},
            {"Rotation.ReachPlayerMaster", Value(rotationReachPlayerMaster)},
            {"Rotation.ReleaseStaleTarget", Value(rotationReleaseStaleTarget)},
            {"Rotation.ReleaseStaleTarget.Shadow", Value(rotationReleaseStaleTargetShadow)},
            {"Rotation.ReleaseStaleTarget.StillSeconds", Value(rotationReleaseStaleTargetStillSeconds)},
            {"Rotation.ReleaseStaleTarget.StoppedSeconds", Value(rotationReleaseStaleTargetStoppedSeconds)},
            {"Rotation.RestGate", Value(rotationRestGate)},
            {"Rotation.RestGate.StaleGiveBack", Value(rotationRestGateStaleGiveBack)},
            {"Rotation.RestoShamanOffdps", Value(rotationRestoShamanOffdps)},
            {"Rotation.RetargetEmptyTrace", Value(rotationRetargetEmptyTrace)},
            {"Rotation.RogueTankStance", Value(rotationRogueTankStance)},
            {"Rotation.SpecFromPath", Value(rotationSpecFromPath)},
            {"Rotation.SpecMage", Value(rotationSpecMage)},
            {"Rotation.SpecWarlock", Value(rotationSpecWarlock)},
            {"Rotation.TankKitFromLevel", Value(rotationTankKitFromLevel)},
            {"Rotation.TankRoguePoison", Value(rotationTankRoguePoison)},
            {"Rotation.UnreachableGiveUp", Value(rotationUnreachableGiveUp)},
            {"Rotation.UnreachableLock", Value(rotationUnreachableLock)},
            {"Rpg.TurnInFirst", Value(rpgTurnInFirst)},
            {"StrangerReply.Enable", Value(strangerReplyEnable)},
            {"StrangerReply.Seconds", Value(strangerReplySeconds)},
            {"Supervisor", Value(supervisor)},
            {"Supervisor.Arbiter", Value(supervisorArbiter)},
            {"Supervisor.ArbiterProbe", Value(supervisorArbiterProbe)},
            {"Supervisor.ArmLate", Value(supervisorArmLate)},
            {"Supervisor.KeepPlayerMaster", Value(supervisorKeepPlayerMaster)},
            {"Supervisor.YieldPlayerMaster", Value(supervisorYieldPlayerMaster)},
            {"Telemetry.Enable", Value(telemetryEnable)},
            {"ThreadSafeTeleportAck", Value(threadSafeTeleportAck)},
            {"ThrownUsageFix", Value(thrownUsageFix)},
            {"Travel.ElevatorScanCache", Value(travelElevatorScanCache)},
            {"Travel.RpgAreaLevelFromSpawn", Value(travelRpgAreaLevelFromSpawn)},
            {"TravelTarget.LeaderWaitClockFix", Value(travelTargetLeaderWaitClockFix)},
            {"Unstuck.CombatFightClock", Value(unstuckCombatFightClock)},
            {"ZoneExit.TurnInNearRadius", Value(zoneExitTurnInNearRadius)},
            {"ZoneExit.TurnInStallCounts", Value(zoneExitTurnInStallCounts)},
            {"ZoneExit.TurnInTravelStall", Value(zoneExitTurnInTravelStall)},
            {"ZoneExit.TurnInTravelStallCountsCombat", Value(zoneExitTurnInTravelStallCountsCombat)},
        }))
            sLog.outString("%s", line.c_str());
    }

    sLog.outString("---------------------------------------");
    sLog.outString("        AI Playerbot initialized       ");
    sLog.outString("---------------------------------------");
    sLog.outString();

    return true;
}

bool PlayerbotAIConfig::IsInRandomAccountList(uint32 id)
{
    {
        ai::context_lock::Shared const lock(randomBotAccountsMutex, ai::context_lock::On());   // audit A31
        // Fast path: already confirmed bot account (index instead of the list scan, same answer).
        if (randomBotAccountIndex.count(id))
            return true;
        // Fast path: already confirmed non-bot account — skip the DB query.
        if (nonRandomBotAccounts.count(id))
            return false;
    }

    // Slow path: look up username and check RNDBOT prefix. Cache result either way.
    // The query runs outside the lock; a second thread with the same miss stores nothing twice.
    auto qr = LoginDatabase.PQuery("SELECT username FROM account WHERE id = %u", id);
    if (!qr)
    {
        ai::context_lock::Unique const lock(randomBotAccountsMutex, ai::context_lock::On());
        if (!randomBotAccountIndex.count(id))
            nonRandomBotAccounts.insert(id);
        return randomBotAccountIndex.count(id) != 0;
    }
    Field* fields = qr->Fetch();
    std::string username = fields[0].GetCppString();
    std::string prefix = randomBotAccountPrefix;
    bool isBot = username.size() >= prefix.size();
    for (size_t i = 0; isBot && i < prefix.size(); ++i)
        isBot = std::tolower((unsigned char)username[i]) == std::tolower((unsigned char)prefix[i]);

    ai::context_lock::Unique const lock(randomBotAccountsMutex, ai::context_lock::On());
    if (isBot)
    {
        if (randomBotAccountIndex.insert(id).second)
            randomBotAccounts.push_back(id);
    }
    else if (!randomBotAccountIndex.count(id))
        nonRandomBotAccounts.insert(id);
    return isBot || randomBotAccountIndex.count(id) != 0;
}

void PlayerbotAIConfig::AddRandomBotAccount(uint32 id)
{
    // Audit A31: appends exactly like the old push_back (duplicates included, so the order and the
    // contents of the list stay as before) and keeps the lookup index in step.
    ai::context_lock::Unique const lock(randomBotAccountsMutex, ai::context_lock::On());
    randomBotAccounts.push_back(id);
    randomBotAccountIndex.insert(id);
}

std::vector<uint32> PlayerbotAIConfig::RandomBotAccountsSnapshot() const
{
    ai::context_lock::Shared const lock(randomBotAccountsMutex, ai::context_lock::On());
    return std::vector<uint32>(randomBotAccounts.begin(), randomBotAccounts.end());
}

size_t PlayerbotAIConfig::RandomBotAccountCount() const
{
    ai::context_lock::Shared const lock(randomBotAccountsMutex, ai::context_lock::On());
    return randomBotAccounts.size();
}

bool PlayerbotAIConfig::IsFreeAltBot(uint32 guid)
{
    for (auto bot : freeAltBots)
        if (bot.second == guid)
            return true;

    return false;
}

bool PlayerbotAIConfig::IsInRandomQuestItemList(uint32 id)
{
    return find(randomBotQuestItems.begin(), randomBotQuestItems.end(), id) != randomBotQuestItems.end();
}

bool PlayerbotAIConfig::IsInPvpProhibitedZone(uint32 id)
{
	return find(pvpProhibitedZoneIds.begin(), pvpProhibitedZoneIds.end(), id) != pvpProhibitedZoneIds.end();
}

std::string PlayerbotAIConfig::GetValue(std::string name)
{
    std::ostringstream out;

    if (name == "GlobalCooldown")
        out << globalCoolDown;
    else if (name == "ReactDelay")
        out << reactDelay;

    else if (name == "SightDistance")
        out << sightDistance;
    else if (name == "SpellDistance")
        out << spellDistance;
    else if (name == "ReactDistance")
        out << reactDistance;
    else if (name == "GrindDistance")
        out << grindDistance;
    else if (name == "LootDistance")
        out << lootDistance;
    else if (name == "FleeDistance")
        out << fleeDistance;

    else if (name == "CriticalHealth")
        out << criticalHealth;
    else if (name == "LowHealth")
        out << lowHealth;
    else if (name == "MediumHealth")
        out << mediumHealth;
    else if (name == "AlmostFullHealth")
        out << almostFullHealth;
    else if (name == "LowMana")
        out << lowMana;

    else if (name == "IterationsPerTick")
        out << iterationsPerTick;

    return out.str();
}

void PlayerbotAIConfig::SetValue(std::string name, std::string value)
{
    std::istringstream out(value, std::istringstream::in);

    if (name == "GlobalCooldown")
        out >> globalCoolDown;
    else if (name == "ReactDelay")
        out >> reactDelay;

    else if (name == "SightDistance")
        out >> sightDistance;
    else if (name == "SpellDistance")
        out >> spellDistance;
    else if (name == "ReactDistance")
        out >> reactDistance;
    else if (name == "GrindDistance")
        out >> grindDistance;
    else if (name == "LootDistance")
        out >> lootDistance;
    else if (name == "FleeDistance")
        out >> fleeDistance;

    else if (name == "CriticalHealth")
        out >> criticalHealth;
    else if (name == "LowHealth")
        out >> lowHealth;
    else if (name == "MediumHealth")
        out >> mediumHealth;
    else if (name == "AlmostFullHealth")
        out >> almostFullHealth;
    else if (name == "LowMana")
        out >> lowMana;

    else if (name == "IterationsPerTick")
        out >> iterationsPerTick;
}

void PlayerbotAIConfig::loadFreeAltBotAccounts()
{
    bool allCharsOnline = (selfBotLevel == BotSelfBotLevel::ALWAYS_ACTIVE);

    freeAltBots.clear();

    auto results = LoginDatabase.PQuery("SELECT username, id FROM account where username not like '%s%%'", randomBotAccountPrefix.c_str());
    if (results)
    {
        do
        {
            bool accountToggle = false;

            Field* fields = results->Fetch();
            std::string accountName = fields[0].GetString();
            uint32 accountId = fields[1].GetUInt32();

            if (std::find(toggleAlwaysOnlineAccounts.begin(), toggleAlwaysOnlineAccounts.end(), accountName) != toggleAlwaysOnlineAccounts.end())
                accountToggle = true;

            auto result = CharacterDatabase.PQuery("SELECT name, guid FROM characters WHERE account = '%u'", accountId);
            if (!result)
                continue;

            do
            {
                bool charToggle = false;

                Field* fields = result->Fetch();
                std::string charName = fields[0].GetString();
                uint32 guid = fields[1].GetUInt32();

                BotAlwaysOnline always = BotAlwaysOnline(sRandomPlayerbotMgr.GetValue(guid, "always"));

                if (always == BotAlwaysOnline::DISABLED_BY_COMMAND)
                    continue;

                if (std::find(toggleAlwaysOnlineChars.begin(), toggleAlwaysOnlineChars.end(), charName) != toggleAlwaysOnlineChars.end())
                    charToggle = true;

                bool thisCharAlwaysOnline = allCharsOnline;

                if (accountToggle || charToggle)
                    thisCharAlwaysOnline = !thisCharAlwaysOnline;

                if ((thisCharAlwaysOnline && always != BotAlwaysOnline::DISABLED_BY_COMMAND) || always == BotAlwaysOnline::ACTIVE)
                {
                    sLog.outString("Enabling always online for %s", charName.c_str());
                    freeAltBots.push_back(std::make_pair(accountId, guid));
                }

            } while (result->NextRow());


        } while (results->NextRow());
    }
}

std::string PlayerbotAIConfig::GetTimestampStr()
{
    time_t t = time(nullptr);
    tm* aTm = localtime(&t);
    //       YYYY   year
    //       MM     month (2 digits 01-12)
    //       DD     day (2 digits 01-31)
    //       HH     hour (2 digits 00-23)
    //       MM     minutes (2 digits 00-59)
    //       SS     seconds (2 digits 00-59)
    char buf[20];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", aTm);

    return std::string(buf);
}

bool PlayerbotAIConfig::openLog(std::string fileName, char const* mode, bool haslog)
{
    if (!haslog && !hasLog(fileName))
        return false;

    auto logFileIt = logFiles.find(fileName);
    if (logFileIt == logFiles.end())
    {
        logFiles.insert(make_pair(fileName, std::make_pair(nullptr, false)));
        logFileIt = logFiles.find(fileName);
    }

    FILE* file = logFileIt->second.first;
    bool fileOpen = logFileIt->second.second;

    if (fileOpen) //close log file
        fclose(file);

    std::string m_logsDir = sConfig.GetStringDefault("LogsDir");
    if (!m_logsDir.empty())
    {
        if ((m_logsDir.at(m_logsDir.length() - 1) != '/') && (m_logsDir.at(m_logsDir.length() - 1) != '\\'))
            m_logsDir.append("/");
    }


    file = fopen((m_logsDir + fileName).c_str(), mode);

    // fopen fails whenever the logs directory does not exist yet, which on a
    // fresh install it usually does not. This used to mark the file open all the
    // same and return true, so log() fetched a null handle back out of the map
    // and handed it to fputs. That is a segfault on the very first bot event -
    // during startup, which makes it read as "the server dies on boot" rather
    // than "a log file could not be opened".
    if (!file)
    {
        sLog.outError("Could not open bot log file %s%s (%s). Logging to it is off for this run.",
            m_logsDir.c_str(), fileName.c_str(), strerror(errno));

        logFileIt->second.first = nullptr;
        logFileIt->second.second = false;

        return false;
    }

    logFileIt->second.first = file;
    logFileIt->second.second = true;

    return true;
}

void PlayerbotAIConfig::log(std::string fileName, const char* line)
{
    if (!line)
        return;

    // s7r (BotGroups.WorldThreadDefer): inside a world-thread manager's scope the line goes to the bot and is written on its
    // own thread - no wait on this mutex (shared with every bot thread) and no fflush on the world thread.
    if (PlayerbotAI* target = ai::deferred_log::Target())
    {
        target->PostDeferredLog(fileName, line);
        return;
    }

    std::lock_guard<std::mutex> guard(m_logMtx);

    if (!isLogOpen(fileName))
        if (!openLog(fileName, "a"))
            return;

    FILE* file = logFiles.find(fileName)->second.first;
    if (!file)
        return;
    if (!file)
        return;

    fputs(line, file);
    fputc('\n', file);
    fflush(file);

    fflush(stdout);
}

void PlayerbotAIConfig::logf(std::string fileName, const char* format, ...)
{
    if (!format)
        return;

    std::lock_guard<std::mutex> guard(m_logMtx);

    if (!isLogOpen(fileName))
        if (!openLog(fileName, "a"))
            return;

    FILE* file = logFiles.find(fileName)->second.first;

    va_list ap;
    va_start(ap, format);
    vfprintf(file, format, ap);
    va_end(ap);
    fputc('\n', file);
    fflush(file);

    fflush(stdout);
}

void PlayerbotAIConfig::logEvent(PlayerbotAI* ai, std::string eventName, std::string info1, std::string info2)
{
    if (hasLog("bot_events.csv"))
    {
        Player* bot = ai->GetBot();

        std::ostringstream out;
        out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
        out << bot->GetName() << ",";
        out << eventName << ",";
        out << std::fixed << std::setprecision(2);
        WorldPosition(bot).printWKT(out);

        out << std::to_string(bot->getRace()) << ",";
        out << std::to_string(bot->getClass()) << ",";
        float subLevel = ai->GetLevelFloat();

        out << subLevel << ",";

        out << "\"" << info1 << "\",";
        out << "\"" << info2 << "\"";

        log("bot_events.csv", out.str().c_str());
    }
};

void PlayerbotAIConfig::logEvent(PlayerbotAI* ai, std::string eventName, ObjectGuid guid, std::string info2)
{
    std::string info1 = "";

    Unit* victim;
    if (guid)
    {
        victim = ai->GetUnit(guid);
        if (victim)
            info1 = victim->GetName();
    }

    logEvent(ai, eventName, info1, info2);
};

bool PlayerbotAIConfig::CanLogAction(PlayerbotAI* ai, std::string actionName, bool isExecute, std::string lastActionName)
{
    bool forRpg = (actionName.find("rpg") == 0) && ai->HasStrategy("debug rpg", BotState::BOT_STATE_NON_COMBAT);

    if (!forRpg)
    {
        if (isExecute && !ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
            return false;

        if (!isExecute && !ai->HasStrategy("debug action", BotState::BOT_STATE_NON_COMBAT))
            return false;

        if ((lastActionName == actionName) && (actionName == "melee"))
        {
            return false;
        }
    }

    return std::find(debugFilter.begin(), debugFilter.end(), actionName) == debugFilter.end();
}

void PlayerbotAIConfig::LoadTalentSpecs()
{
    sLog.outString("Loading TalentSpecs");

    uint32 maxSpecLevel = 0;
    uint32 specPathCount = 0, specPathWithTab = 0, specPathMismatches = 0;   // twow-repo#602 R06a ([SpecPath])

    for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
    {
        classSpecs[cls] = ClassSpecs(1 << (cls - 1));
        for (uint32 spec = 0; spec < MAX_LEVEL; ++spec)
        {
            std::ostringstream os; os << "AiPlayerbot.PremadeSpecName." << cls << "." << spec;
            std::string specName = config.GetStringDefault(os.str().c_str(), "");
            if (!specName.empty())
            {
                std::ostringstream os; os << "AiPlayerbot.PremadeSpecProb." << cls << "." << spec;
                int probability = config.GetIntDefault(os.str().c_str(), 100);

                TalentPath talentPath(spec, specName, probability);
                {
                    // twow-repo#602 R06a: the tab of the path's named tree, written by tools/build_premade_specs.py.
                    std::ostringstream tabKey; tabKey << "AiPlayerbot.PremadeSpecTab." << cls << "." << spec;
                    talentPath.tab = ai::spec_path::ValidTab(config.GetIntDefault(tabKey.str().c_str(), -1));
                }

                for (uint32 level = 10; level <= 100; level++)
                {
                    std::ostringstream os; os << "AiPlayerbot.PremadeSpecLink." << cls << "." << spec << "." << level;
                    std::string specLink = config.GetStringDefault(os.str().c_str(), "");
                    specLink = specLink.substr(0, specLink.find("#", 0));
                    specLink = specLink.substr(0, specLink.find(" ", 0));

                    if (!specLink.empty())
                    {
                        if (maxSpecLevel < level)
                            maxSpecLevel = level;

                        std::ostringstream out;

                        //Ignore bad specs.
                        if (!classSpecs[cls].baseSpec.CheckTalentLink(specLink, &out))
                        {
                            sLog.outErrorDb("Error with premade spec link: %s", specLink.c_str());
                            sLog.outErrorDb("%s", out.str().c_str());
                            continue;
                        }

                        TalentSpec linkSpec(&classSpecs[cls].baseSpec, specLink);

                        if (!linkSpec.CheckTalents(TalentSpec::LeveltoPoints(level), &out))
                        {
                            sLog.outErrorDb("Error with premade spec: %s", specLink.c_str());
                            sLog.outErrorDb("%s", out.str().c_str());
                            continue;
                        }


                        talentPath.talentSpec.push_back(linkSpec);
                    }

                    {
                        //Glyphs

                        using GlyphPriority = std::pair<std::string, uint32>;
                        using GlyphPriorityList = std::vector<GlyphPriority>;
                        using GlyphPriorityLevelMap = std::unordered_map<uint32, GlyphPriorityList>;
                        using GlyphPrioritySpecMap = std::unordered_map<uint32, GlyphPriorityLevelMap>;

                        std::ostringstream os; os << "AiPlayerbot.PremadeSpecGlyp." << cls << "." << spec << "." << level;

                        std::string glyphList = config.GetStringDefault(os.str().c_str(), "");
                        glyphList = glyphList.substr(0, glyphList.find("#", 0));
                        boost::trim_right(glyphList);

                        if (!glyphList.empty())
                        {
                            Tokens premadeSpecGlyphs = Qualified::getMultiQualifiers(glyphList, ",");

                            for (auto& glyph : premadeSpecGlyphs)
                            {
                                Tokens tokens = Qualified::getMultiQualifiers(glyph, "|");
                                std::string glyphName = "Glyph of " + tokens[0];
                                uint32 talentId = tokens.size() > 1 ? stoi(tokens[1]) : 0;

                                bool glyphFound = false;
                                for (auto& itemId : sRandomItemMgr.GetGlyphs(1 << (cls - 1)))
                                {
                                    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);

                                    if (!proto)
                                        continue;

                                    if (proto->Name1 == glyphName)
                                    {
                                        glyphPriorityMap[cls][spec][level].push_back(std::make_pair(itemId, talentId));
                                        glyphFound = true;
                                        break;
                                    }
                                }

                                if (!glyphFound)
                                {
                                    sLog.outError("%s is not found for class %d (spec %d level %d)", glyphName.c_str(), cls, spec, level);
                                }

                            }
                        }
                    }
                }

                //Only add paths that have atleast 1 spec.
                if (talentPath.talentSpec.size() > 0)
                {
                    // twow-repo#602 tank-kit path default: the main tree of the first link stands for the path when it has no tab key
                    talentPath.firstLinkTree = talentPath.talentSpec.front().highestTree();
                    // twow-repo#602 R06a: the tab key and the main tree of the first (level 10) link must agree.
                    ++specPathCount;
                    if (talentPath.tab >= 0)
                    {
                        ++specPathWithTab;
                        int const firstLinkTree = talentPath.talentSpec.front().highestTree();
                        if (!ai::spec_path::TabAgreesWithFirstLink(talentPath.tab, firstLinkTree))
                        {
                            ++specPathMismatches;
                            sLog.outError("%s", ai::spec_path::FormatMismatchLine(cls, talentPath.name, talentPath.tab, firstLinkTree).c_str());
                        }
                    }
                    classSpecs[cls].talentPath.push_back(talentPath);
                }
            }
        }
    }

    sLog.outString("%s", ai::spec_path::FormatLoadedLine(specPathCount, specPathWithTab, specPathMismatches).c_str());

    if (classSpecs[1].talentPath.empty())
        sLog.outErrorDb("No premade specs found!!");
    else
    {
        if (maxSpecLevel < DEFAULT_MAX_LEVEL && randomBotMaxLevel < DEFAULT_MAX_LEVEL)
            sLog.outErrorDb("!!!!!!!!!!! randomBotMaxLevel and the talentspec levels are below this expansions max level. Please check if you have the correct config file!!!!!!");

    }
}

void PlayerbotAIConfig::LoadLLMDefaultPrompts(const std::string& fileName)
{
    std::ifstream file(fileName);
    if (!file.is_open())
    {
        sLog.outString("LLM default prompts file '%s' not found or unreadable.", fileName.c_str());
        return;
    }

    std::string line;
    uint32 loaded = 0;

    std::string likePattern = std::string("manual saved string::llmdefaultprompt>%");
    CharacterDatabase.escape_string(likePattern);

    while (std::getline(file, line))
    {
        boost::trim(line);
        if (line.empty() || line.front() == '#')
            continue;

        size_t delim = line.find("::");
        if (delim == std::string::npos)
        {
            sLog.outError("LLM prompts file '%s' contains invalid line (missing '::'): %s", fileName.c_str(), line.c_str());
            continue;
        }

        std::string name = line.substr(0, delim);
        std::string text = line.substr(delim + 2);
        boost::trim(name);
        boost::trim(text);

        if (name.empty())
        {
            sLog.outError("LLM prompts file '%s' contains empty name: %s", fileName.c_str(), line.c_str());
            continue;
        }

        auto result = CharacterDatabase.PQuery("SELECT guid FROM characters WHERE name = '%s' LIMIT 1", name.c_str());
        if (!result)
        {
            sLog.outError("Character '%s' not found in characters DB while loading '%s'.", name.c_str(), fileName.c_str());
            continue;
        }

        Field* fields = result->Fetch();
        uint32 guid = fields[0].GetUInt32();

        CharacterDatabase.PExecute(
            "DELETE FROM `ai_playerbot_db_store` WHERE `guid` = '%u' AND `key` = '%s' AND `value` LIKE '%s'",
            guid, "value", likePattern.c_str());

        std::string dbValue = std::string("manual saved string::llmdefaultprompt>") + text;
        CharacterDatabase.escape_string(dbValue);

        CharacterDatabase.PExecute(
            "INSERT INTO `ai_playerbot_db_store` (`guid`, `preset`, `key`, `value`) VALUES ('%u', '%s', '%s', '%s')",
            guid, "", "value", dbValue.c_str());

        ++loaded;
    }

    sLog.outString("Loaded %u LLM character personalities from %s", loaded, fileName.c_str());
}
