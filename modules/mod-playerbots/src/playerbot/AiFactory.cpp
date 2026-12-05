#include "playerbot/playerbot.h"
#include "playerbot/AiFactory.h"
#include "strategy/AiObjectContext.h"
#include "strategy/ReactionEngine.h"

#include "strategy/priest/PriestAiObjectContext.h"
#include "strategy/mage/MageAiObjectContext.h"
#include "strategy/warlock/WarlockAiObjectContext.h"
#include "strategy/warrior/WarriorAiObjectContext.h"
#include "strategy/shaman/ShamanAiObjectContext.h"
#include "strategy/paladin/PaladinAiObjectContext.h"
#include "strategy/druid/DruidAiObjectContext.h"
#include "strategy/hunter/HunterAiObjectContext.h"
#include "strategy/rogue/RogueAiObjectContext.h"
#include "strategy/deathknight/DKAiObjectContext.h"
#include "Objects/Player.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "Battlegrounds/BattleGroundMgr.h"
#include "playerbot/TankPathPolicy.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/CombatRule.h"   // A3 step 5: CombatRule.PriestOverlay
#include "playerbot/strategy/triggers/ProfessionUseTriggers.h"
#include "playerbot/SpecPathPolicy.h"
#include "playerbot/TankKitPolicy.h"

namespace
{
// #308: bear (tank) or cat is decided by the premade path the bot was given
// ("bear", druid 11.3), not by Primal Fury: in Turtle that talent is
// 45719/45720, so the classic IDs 16958/16961 below never matched and every
// free-roaming feral played cat. The spell check stays as a fallback.
bool IsBearSpec(Player const* player)
{
    if (!player || player->getClass() != CLASS_DRUID)
        return false;

    uint32 const specNo = sRandomPlayerbotMgr.GetValue(player->GetGUIDLow(), "specNo");
    if (!specNo)
        return false;

    for (TalentPath const& path : sPlayerbotAIConfig.classSpecs[CLASS_DRUID].talentPath)
        if (path.id >= 0 && uint32(path.id) + 1 == specNo)
            return path.name == "bear";

    return false;
}

// #357 / #367: the premade path the bot was given ("" = none).
std::string PremadePathName(Player const* player)
{
    if (!player)
        return "";

    uint32 const specNo = sRandomPlayerbotMgr.GetValue(player->GetGUIDLow(), "specNo");
    if (!specNo)
        return "";

    for (TalentPath const& path : sPlayerbotAIConfig.classSpecs[player->getClass()].talentPath)
        if (path.id >= 0 && uint32(path.id) + 1 == specNo)
            return path.name;

    return "";
}

// #357 / #367: "tank shaman" / "tank rogue" for a shaman or rogue on its tank
// premade path, else nullptr. Off until the owner gives the paths a weight.
char const* TankPathStrategy(Player const* player)
{
    return player ? ai::tank_path::StrategyFor(player->getClass(), PremadePathName(player)) : nullptr;
}

// twow-repo#602 R06a: the tab of the premade path the bot was given (AiPlayerbot.PremadeSpecTab), -1 = none.
int PremadePathTab(Player const* player)
{
    if (!player)
        return -1;

    uint32 const specNo = sRandomPlayerbotMgr.GetValue(player->GetGUIDLow(), "specNo");
    if (!specNo)
        return -1;

    for (TalentPath const& path : sPlayerbotAIConfig.classSpecs[player->getClass()].talentPath)
        if (path.id >= 0 && uint32(path.id) + 1 == specNo)
            return path.tab;

    return -1;
}

// twow-repo#602 tank-kit path default (Rotation.TankKitFromLevel, OB-00 29.10.2026): the tab of the bot's premade path for the kit -
// its PremadeSpecTab key, else the main tree of its first link (TankKitPolicy.h PathKitTab); -1 = no path.
int PremadePathKitTab(Player const* player)
{
    if (!player)
        return -1;

    uint32 const specNo = sRandomPlayerbotMgr.GetValue(player->GetGUIDLow(), "specNo");
    if (!specNo)
        return -1;

    for (TalentPath const& path : sPlayerbotAIConfig.classSpecs[player->getClass()].talentPath)
        if (path.id >= 0 && uint32(path.id) + 1 == specNo)
            return ai::tank_kit::PathKitTab(path.tab, path.firstLinkTree);

    return -1;
}
}

AiObjectContext* AiFactory::createAiObjectContext(Player* player, PlayerbotAI* ai)
{
    switch (player->getClass())
    {
        case CLASS_PRIEST:
        {
            return new PriestAiObjectContext(ai);
            break;
        }

        case CLASS_MAGE:
        {
            return new MageAiObjectContext(ai);
            break;
        }

        case CLASS_WARLOCK:
        {
            return new WarlockAiObjectContext(ai);
            break;
        }

        case CLASS_WARRIOR:
        {
            return new WarriorAiObjectContext(ai);
            break;
        }

        case CLASS_SHAMAN:
        {
            return new ShamanAiObjectContext(ai);
            break;
        }

        case CLASS_PALADIN:
        {
            return new PaladinAiObjectContext(ai);
            break;
        }

        case CLASS_DRUID:
        {
            return new DruidAiObjectContext(ai);
            break;
        }

        case CLASS_HUNTER:
        {
            return new HunterAiObjectContext(ai);
            break;
        }

        case CLASS_ROGUE:
        {
            return new RogueAiObjectContext(ai);
            break;
        }

#ifdef MANGOSBOT_TWO
        case CLASS_DEATH_KNIGHT:
        {
            return new DKAiObjectContext(ai);
            break;
        }
#endif
    }
    return new AiObjectContext(ai);
}

int AiFactory::GetPlayerKitTab(const Player* player)
{
    int const tab = GetPlayerSpecTab(player);
    if (!sPlayerbotAIConfig.rotationTankKitFromLevel || !player)
        return tab;

    uint32 const cls = player->getClass();
    PlayerbotAI* const botAi = GetBotAI(player);
    if (!botAi || !sRandomPlayerbotMgr.IsRandomBot(const_cast<Player*>(player)) || (botAi->GetForcedRole() & BOT_ROLE_TANK))
        return tab;

    // twow-repo#602 tank-kit path default (OB-00 29.10.2026): a warrior without talent points starts from its path's tab
    int const base = GetPlayerKitBaseTab(player);
    bool const tankTab = ai::tank_kit::IsTankTab(cls, base);
    if (!tankTab)
        return base;

    if (!ai::tank_kit::TooEarly(ai::tank_kit::Applies(sPlayerbotAIConfig.rotationTankKitFromLevel, player->GetGUIDLow()), cls, player->GetLevel()))
        return base;

    return ai::tank_kit::DpsTab(cls);
}

// twow-repo#602 tank-kit path default (Rotation.TankKitFromLevel, OB-00 29.10.2026, TankKitPolicy.h BaseTab): the tab the kit decision
// starts from. A warrior without talent points (below 10, or none spent yet) has the default tab 2 (Protection) from
// GetPlayerMajorityTab; with the switch it takes its premade path's tab instead, so an arms or fury warrior reaching 10 keeps its DPS
// kit (tank-B 28.10.). Warriors only; no path = the spec tab as before. The callers gate on random bots.
int AiFactory::GetPlayerKitBaseTab(const Player* player)
{
    int const tab = GetPlayerSpecTab(player);
    if (!sPlayerbotAIConfig.rotationTankKitFromLevel || !player || player->getClass() != CLASS_WARRIOR)
        return tab;

    std::map<uint32, int32> tabs = GetPlayerSpecTabs(player);
    bool const noTalentPoints = player->GetLevel() < 10 || (tabs[0] + tabs[1] + tabs[2]) == 0;
    return ai::tank_kit::BaseTab(ai::tank_kit::Applies(sPlayerbotAIConfig.rotationTankKitFromLevel, player->GetGUIDLow()),
        player->getClass(), tab, noTalentPoints, PremadePathKitTab(player));
}

int AiFactory::GetPlayerSpecTab(const Player* bot)
{
    // twow-repo#602 R06a (AiPlayerbot.Rotation.SpecFromPath, owner decision 18.10.2026): from level 10 a bot on a
    // premade path is the spec its path names, not its talent point majority (shadow 49/4/49 stays shadow at 60).
    // Real players, bots a player owns (their spec is the owner's), bots without a path and paths without a tab key
    // keep the majority.
    if (sPlayerbotAIConfig.rotationSpecFromPath && bot && GetBotAI(bot) &&
        ai::cohort::Applies(sPlayerbotAIConfig.rotationSpecFromPath, bot->GetGUIDLow()) &&
        sRandomPlayerbotMgr.IsRandomBot(const_cast<Player*>(bot)))
    {
        int const pathTab = ai::spec_path::PathTabFor(true, bot->GetLevel(), PremadePathTab(bot));
        if (pathTab >= 0)
            return pathTab;
    }

    return GetPlayerMajorityTab(bot);
}

int AiFactory::GetPlayerMajorityTab(const Player* bot)
{
    std::map<uint32, int32> tabs = GetPlayerSpecTabs(bot);

    if (bot->GetLevel() >= 10 && ((tabs[0] + tabs[1] + tabs[2]) > 0))
    {
        int tab = -1, max = 0;
        for (uint32 i = 0; i < uint32(3); i++)
        {
            if (tab == -1 || max < tabs[i])
            {
                tab = i;
                max = tabs[i];
            }
        }
        return tab;
    }
    else
    {
        int tab = 0;

        switch (bot->getClass())
        {
        case CLASS_MAGE:
            tab = 1;
            break;
        case CLASS_PALADIN:
            tab = 2;
            break;
        case CLASS_PRIEST:
            tab = 1;
            break;
        case CLASS_WARRIOR:
            tab = 2;
            break;
        case CLASS_SHAMAN:
            tab = 1;
            break;
        }
        return tab;
    }
}

std::map<uint32, int32> AiFactory::GetPlayerSpecTabs(const Player* bot)
{
    std::map<uint32, int32> tabs;
    for (uint32 i = 0; i < uint32(3); i++)
        tabs[i] = 0;

    uint32 classMask = bot->getClassMask();
    for (uint32 i = 0; i < sTalentStore.GetNumRows(); ++i)
    {
        TalentEntry const *talentInfo = sTalentStore.LookupEntry(i);
        if (!talentInfo)
            continue;

        TalentTabEntry const *talentTabInfo = sTalentTabStore.LookupEntry(talentInfo->TalentTab);
        if (!talentTabInfo)
            continue;

        if ((classMask & talentTabInfo->ClassMask) == 0)
            continue;

        int maxRank = 0;
        for (int rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
        {
            if (!talentInfo->RankID[rank])
                continue;

            uint32 spellid = talentInfo->RankID[rank];
            if (spellid && bot->HasSpell(spellid))
                maxRank = rank + 1;

        }
        tabs[talentTabInfo->tabpage] += maxRank;
    }

    return tabs;
}

BotRoles AiFactory::GetPlayerRoles(uint8 cls, uint8 tab)
{
    BotRoles role = BOT_ROLE_NONE;
    switch (cls)
    {
        case CLASS_PRIEST: {
            if (tab == 2)
            {
                role = BOT_ROLE_DPS;
            }
            else
            {
                role = BOT_ROLE_HEALER;
            }

            break;
        }

        case CLASS_SHAMAN: {
            if (tab == 2)
            {
                role = BOT_ROLE_HEALER;
            }
            else
            {
                role = BOT_ROLE_DPS;
            }

            break;
        }

        case CLASS_WARRIOR: {
            if (tab == 2)
            {
                role = BOT_ROLE_TANK;
            }
            else
            {
                role = BOT_ROLE_DPS;
            }

            break;
        }

        case CLASS_PALADIN: {
            if (tab == 1)
            {
                role = BOT_ROLE_TANK;
            }
            else if (tab == 0)
            {
                role = BOT_ROLE_HEALER;
            }
            else if (tab == 2)
            {
                role = BOT_ROLE_DPS;
            }

            break;
        }

        case CLASS_DRUID: {
            if (tab == 0)
            {
                role = BOT_ROLE_DPS;
            }
            else if (tab == 1)
            {
                // Feral counts as tank here. The dungeon finder can put a druid
                // on the tank slot, and this mapping decides which premade
                // talent build it gets - with DPS it would be handed a balance
                // build and try to tank in caster form.
                role = BOT_ROLE_TANK;
            }
            else if (tab == 2)
            {
                role = BOT_ROLE_HEALER;
            }

            break;
        }

#ifdef MANGOSBOT_TWO
        case CLASS_DEATH_KNIGHT: {
            if (tab == 0)
            {
                role = BOT_ROLE_TANK;
            }
            else if (tab == 1)
            {
                role = (BotRoles)(BOT_ROLE_TANK | BOT_ROLE_DPS);
            }
            else if (tab == 2)
            {
                role = BOT_ROLE_DPS;
            }

            break;
        }
#endif
        default: {
            role = BOT_ROLE_DPS;
            break;
        }
    }

    return role;
}

std::string AiFactory::GetPremadePathName(const Player* player)
{
    return PremadePathName(player);
}

int AiFactory::GetPremadePathTab(const Player* player)
{
    return PremadePathTab(player);
}

BotRoles AiFactory::GetPlayerRoles(const Player* player)
{
    // #357 / #367: a shaman or rogue on its tank path tanks, whatever the tree.
    if (TankPathStrategy(player))
        return BOT_ROLE_TANK;

    // This used to work out a role from what the character was doing right then
    // - defensive stance, righteous fury, bear form - and then return the talent
    // based answer anyway, throwing that work away. Restoring it would have made
    // things worse, not better: the switch only ever set the tank bit, so a fury
    // warrior who happened to stand in defensive stance would have been handed
    // the tank slot with a fury build, while a feral druid was already
    // recognised through its talents. The aura check is gone. The tree decides.
    return GetPlayerRoles(player->getClass(), GetPlayerKitTab(player));   // twow-repo#602 (Rotation.TankKitFromLevel): the kit tab
}

void AiFactory::AddDefaultCombatStrategies(Player* player, PlayerbotAI* const facade, Engine* combatEngine)
{
    // twow-repo#602 (Rotation.TankKitFromLevel): the kit follows the kit tab (DPS below the level of the tank spells)
    int tab = GetPlayerKitTab(player);
    if (tab != GetPlayerSpecTab(player))
        ai::tank_kit::demoted.fetch_add(1, std::memory_order_relaxed);
    // twow-repo#602 tank-kit path default: the kit follows the warrior's path instead of the default tab (a subset of demoted)
    if (tab != GetPlayerSpecTab(player) && tab == GetPlayerKitBaseTab(player))
        ai::tank_kit::pathed.fetch_add(1, std::memory_order_relaxed);

    combatEngine->addStrategies("mount", NULL);
    combatEngine->addStrategy("avoid mobs");

    // A battleground is precisely where "pvp" is needed: it is the strategy
    // whose "enemy player near" trigger lets the bot take an enemy player as a
    // target at all, and ChooseTargetAction asks for it by name. Excluding it
    // here left bots standing on their spawn with no way to acquire anyone, and
    // took "default" - the baseline combat behaviour - with it. Measured before
    // this change: ten bots held identical coordinates for six minutes inside a
    // running match, and no [BATTLEGROUND] honor had been recorded since 08-10.
    // "duel" is the one that genuinely has no business in a battleground.
    if (player->InBattleGround())
    {
        combatEngine->addStrategies("racials", "default", "pvp", NULL);
    }
    else
    {
        combatEngine->addStrategies("racials", "default", "duel", "pvp", NULL);
    }

    switch (player->getClass())
    {
        case CLASS_PRIEST:
        {
            if (tab == 0)
            {
                combatEngine->addStrategy("discipline");
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offheal");
            }
            else if (tab == 1)
            {
                combatEngine->addStrategy("holy");
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offdps");
            }
            else
            {
                combatEngine->addStrategy("shadow");
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offheal");
            }

            combatEngine->addStrategies("dps assist", "flee", "cure", "ranged", "cc", "buff", "aoe", "boost", NULL);
            break;
        }

        case CLASS_MAGE:
        {
            if (tab == 0)
            {
                combatEngine->addStrategy("arcane");
            }
            else if (tab == 1)
            {
                combatEngine->addStrategy("fire");
            }
            else
            {
                combatEngine->addStrategy("frost");
            }

            combatEngine->addStrategies("dps assist", "flee", "cure", "ranged", "cc", "buff", "aoe", "boost", NULL);
            break;
        }

        case CLASS_WARRIOR:
        {
            if (tab == 2)
            {
                combatEngine->addStrategies("protection", "tank assist", "pull", "pull back", "close", NULL);
            }
            else if (player->GetLevel() < 30 || tab == 0)
            {
                combatEngine->addStrategies("arms", "dps assist", "behind", NULL);
            }
            else
            {
                combatEngine->addStrategies("fury", "dps assist", "behind", NULL);
            }

            combatEngine->addStrategies("aoe", "cc", "buff", "boost", NULL);
            break;
        }

        case CLASS_SHAMAN:
        {
            if (tab == 0)
            {
                combatEngine->addStrategies("elemental", "aoe", "cc", "flee", "ranged", NULL);
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offheal");
            }
            else if (tab == 2)
            {
                combatEngine->addStrategies("restoration", "flee", "ranged", NULL);
                // twow-repo#653 (Rotation.RestoShamanOffdps, default 0): the offdps placeholder only for the switch's cohort (before, it was
                // added and dropped - no creator - so 0 keeps that behaviour). It lifts the healer's attack gate, nothing else.
                if (sPlayerbotAIConfig.enableOffSpecStrategies && ai::cohort::Applies(sPlayerbotAIConfig.rotationRestoShamanOffdps, player->GetGUIDLow()))
                    combatEngine->addStrategy("offdps");
            }
            else
            {
                combatEngine->addStrategies("enhancement", "aoe", "cc", "close", NULL);
                if (sPlayerbotAIConfig.enableOffSpecStrategies && !TankPathStrategy(player))
                    combatEngine->addStrategy("offheal");
            }

            combatEngine->addStrategies("dps assist", "cure", "totems", "buff", "boost", NULL);

            // #357: shaman tank path (7.3) on top of the enhancement kit.
            if (tab == 1)
            {
                if (char const* tank = TankPathStrategy(player))
                {
                    combatEngine->addStrategies(tank, "tank assist", "pull", NULL);
                    combatEngine->removeStrategy("dps assist");
                }
            }
            break;
        }

        case CLASS_PALADIN:
        {
            if (tab == 1)
            {
                combatEngine->addStrategies("protection", "tank assist", "pull", "pull back", "close", NULL);
			}
            else if(tab == 0)
            {
                combatEngine->addStrategies("holy", "dps assist", "flee", "ranged", NULL);
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offdps");
            }
            else
            {
                combatEngine->addStrategies("retribution", "dps assist", "close", NULL);
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offheal");
            }

            combatEngine->addStrategies("cure", "aoe", "cc", "buff", "boost", "aura", "blessing", NULL);
            break;
        }

        case CLASS_DRUID:
        {
            // Below level 10, no shapeshift forms exist yet (Bear at 10, Cat at 20), so
            // neither Feral spec is usable. Dedicated leveling kit instead: burst Wrath/
            // Moonfire at range, melee once the mob closes, self-heal as needed. Deliberately
            // no "flee"/"ranged" here - see the CLASS_DRUID guard in OutNumberedTrigger.
            if (player->GetLevel() < 10)
            {
                combatEngine->addStrategies("leveling", "dps assist", "cure", NULL);
                break;
            }

            if (tab == 1)
            {
                // Bear or cat. An assigned role decides it outright: a druid the
                // dungeon finder put on the tank slot should be a bear whether or
                // not it has reached Primal Fury, and one sent as dps should stay
                // a cat even if it has.
                //
                // Primal Fury - 16958 and 16961 - remains the fallback for bots
                // nobody assigned anything to, which is every druid simply
                // wandering the world. It is only a proxy for having gone down
                // the bear side of the tree, and a poor one below the level that
                // reaches it.
                uint8 const role = facade->GetForcedRole();

                bool const tanking = role ? (role & BOT_ROLE_TANK) != 0
                                          : (IsBearSpec(player) || player->HasSpell(16961) || player->HasSpell(16958));

                if (tanking)
                {
                    combatEngine->addStrategies("tank feral", "tank assist", "pull", "pull back", "close", NULL);
                }
                else
                {
                    combatEngine->addStrategies("dps feral", "dps assist", "close", "behind", NULL);
                    if (sPlayerbotAIConfig.enableOffSpecStrategies)
                        combatEngine->addStrategy("offheal");
                }
            }
            else if (tab == 2)
            {
                combatEngine->addStrategies("restoration", "dps assist", "flee", "ranged", NULL);
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offdps");
            }
            else
            {
                combatEngine->addStrategies("balance", "dps assist", "flee", "ranged", NULL);
                if (sPlayerbotAIConfig.enableOffSpecStrategies)
                    combatEngine->addStrategy("offheal");
            }

            combatEngine->addStrategies("cure", "aoe", "cc", "buff", "boost", NULL);
            break;
        }

        case CLASS_HUNTER:
        {
            if (tab == 0)
            {
                combatEngine->addStrategy("beast mastery");
            }
            else if (tab == 2)
            {
                combatEngine->addStrategy("survival");
            }
            else
            {
                combatEngine->addStrategy("marksmanship");
            }

            combatEngine->addStrategies("dps assist", "ranged", "cc", "aoe", "buff", "boost", "aspect", "sting", "pet", NULL);
            break;
        }

        case CLASS_ROGUE:
        {
            if (tab == 0)
            {
                combatEngine->addStrategy("assassination");
            }
            else if (tab == 2)
            {
                combatEngine->addStrategy("subtlety");
            }
            else
            {
                combatEngine->addStrategy("combat");
            }

            combatEngine->addStrategies("dps assist", "aoe", "close", "cc", "behind", "stealth", "poisons", "buff", "boost", NULL);

            // #367: rogue tank path (4.3) on top of the combat kit; a tank
            // faces its target and does not open from stealth.
            if (tab == 1)
            {
                if (char const* tank = TankPathStrategy(player))
                {
                    combatEngine->addStrategies(tank, "tank assist", NULL);
                    combatEngine->removeStrategy("dps assist");
                    combatEngine->removeStrategy("behind");
                    combatEngine->removeStrategy("stealth");
                }
            }
            break;
        }

        case CLASS_WARLOCK:
        {
            if (tab == 0)
            {
                combatEngine->addStrategy("affliction");
            }
            else if (tab == 1)
            {
                combatEngine->addStrategy("demonology");
            }
            else
            {
                combatEngine->addStrategy("destruction");
            }

            combatEngine->addStrategies("dps assist", "flee", "ranged", "cc", "pet", "aoe", "buff", "boost", "curse", NULL);
            break;
        }

#ifdef MANGOSBOT_TWO
        case CLASS_DEATH_KNIGHT:
        {
            if (tab == 0)
            {
                combatEngine->addStrategies("blood", "tank assist", "pull", "pull back", NULL);
            }
            else if (tab == 1)
            {
                combatEngine->addStrategies("frost", "frost aoe", "dps assist", NULL);
            }
            else
            {
                combatEngine->addStrategies("unholy", "unholy aoe", "dps assist", NULL);
            }

            combatEngine->addStrategies("dksquest", "dps assist", "flee", "close", "cc", NULL);
            break;
        }
#endif
    }

    if (facade->IsRealPlayer() || sRandomPlayerbotMgr.IsFreeBot(player))
	{
        combatEngine->addStrategy("roll");

        if (!player->GetGroup())
        {
            combatEngine->addStrategy("flee");
            combatEngine->addStrategy("boost");
            
            if (player->getClass() == CLASS_DRUID && tab == 2)
            {
                combatEngine->addStrategies("balance", "ranged", NULL);
                combatEngine->removeStrategy("close");
            }

            if (player->getClass() == CLASS_DRUID && tab == 1 && urand(0, 100) > 50 && player->GetLevel() >= 20)
            {
                if (IsBearSpec(player) || player->HasSpell(16961) || player->HasSpell(16958))
                {
                    combatEngine->addStrategies("dps feral", "close", "stealth", "behind", NULL);
                    combatEngine->removeStrategy("tank feral");
                    combatEngine->removeStrategy("tank assist");
                }
                else
                {
                    combatEngine->addStrategies("tank feral", "tank assist", "close", NULL);
                    combatEngine->removeStrategy("dps feral");
                    combatEngine->removeStrategy("dps assist");
                    combatEngine->removeStrategy("behind");
                }
            }

            if (player->getClass() == CLASS_PRIEST && tab < 2)
            {
                combatEngine->addStrategy("offdps");
            }

            if (player->getClass() == CLASS_SHAMAN && tab == 2)
            {
                combatEngine->addStrategies("elemental", "aoe", "cc", NULL);
            }

            if (player->getClass() == CLASS_PALADIN && tab == 0)
            {
                combatEngine->addStrategies("retribution", "close", NULL);
                combatEngine->removeStrategy("ranged");
            }
        }

        if ((facade->HasRealPlayerMaster() && sPlayerbotAIConfig.jumpWithPlayer) ||
            (player->InBattleGround() && sPlayerbotAIConfig.jumpInBg) ||
            (!player->InBattleGround() && !facade->HasRealPlayerMaster()))
        {
            if (combatEngine->HasStrategy("close") && frand(0.0f, 1.0f) < sPlayerbotAIConfig.jumpMeleeInCombatChance)
            {
                combatEngine->addStrategy("rpg jump");
            }
        }

        if (sPlayerbotAIConfig.jumpChase)
            combatEngine->addStrategy("chase jump");

        // remove threat for now
        //engine->removeStrategy("threat");

        // A3 step 5 (CombatRule.PriestOverlay, default 0 = the overlay unchanged): a discipline / holy priest gets it without "+dps".
        // twow-repo#602 T3 (CombatRule.TankOverlay, default 0 = the overlay unchanged): a tank kit gets it without "+dps assist".
        combatEngine->ChangeStrategy(ai::combat_rule::TankOverlay(player, combatEngine->HasStrategy("tank assist"),
            ai::combat_rule::CombatOverlay(player, tab, sPlayerbotAIConfig.randomBotCombatStrategies)));
    }
    else
    {
        combatEngine->ChangeStrategy(sPlayerbotAIConfig.combatStrategies);
    }

    // Battleground switch
    if (player->InBattleGround())
    {
        BattleGroundTypeId bgType = player->GetBattleGroundTypeId();

#ifdef MANGOSBOT_TWO
        if (bgType == BATTLEGROUND_RB)
        {
            bgType = player->GetBattleGround()->GetTypeId(true);
        }

        if (bgType == BATTLEGROUND_IC)
        {
            combatEngine->addStrategy("isle");
        }
#endif

        if (bgType == BATTLEGROUND_WS)
        {
            combatEngine->addStrategy("warsong");
        }

        if (bgType == BATTLEGROUND_AB)
        {
            combatEngine->addStrategy("arathi");
        }

        if(bgType == BATTLEGROUND_AV)
        {
            combatEngine->addStrategy("alterac");
        }

#ifndef MANGOSBOT_ZERO
        if (bgType == BATTLEGROUND_EY)
        {
            combatEngine->addStrategy("eye");
        }
#endif

#ifndef MANGOSBOT_ZERO
        if (!player->IsBeingTeleported() && player->InArena())
        {
            combatEngine->addStrategy("arena");
        }
#endif
        combatEngine->addStrategies("boost", "racials", "default", "aoe", "dps assist", "pvp", NULL);
        combatEngine->removeStrategy("custom::say");
        combatEngine->removeStrategy("flee");
        combatEngine->removeStrategy("threat");
        combatEngine->removeStrategy("follow");
        combatEngine->removeStrategy("wander");
        combatEngine->removeStrategy("conserve mana");
        combatEngine->removeStrategy("cast time");

        if (player->getClass() == CLASS_SHAMAN && tab == 2)
        {
            combatEngine->addStrategies("elemental", "aoe", "cc", NULL);
        }

        if (player->getClass() == CLASS_DRUID && tab == 2)
        {
            combatEngine->addStrategies("balance", NULL);
        }

        if (player->getClass() == CLASS_DRUID && tab == 1)
        {
            if (IsBearSpec(player) || player->HasSpell(16961) || player->HasSpell(16958))
            {
                combatEngine->addStrategies("tank feral", "close", NULL);
            }
            else
            {
                combatEngine->addStrategies("behind", "dps feral", "stealth", NULL);
            }
        }
        
        if (player->getClass() == CLASS_ROGUE)
        {
            combatEngine->addStrategies("behind", "stealth", "poisons", "buff", NULL);
        }
    }

}

Engine* AiFactory::createCombatEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* AiObjectContext)
{
	Engine* engine = new Engine(facade, AiObjectContext, BotState::BOT_STATE_COMBAT);
    AddDefaultCombatStrategies(player, facade, engine);
    return engine;
}

void AiFactory::AddDefaultNonCombatStrategies(Player* player, PlayerbotAI* const facade, Engine* nonCombatEngine)
{
    const int tab = GetPlayerKitTab(player);   // twow-repo#602 (Rotation.TankKitFromLevel): the same kit tab in every engine
    switch (player->getClass())
    {
        case CLASS_PRIEST:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategy("discipline");
            }
            else if (tab == 1)
            {
                nonCombatEngine->addStrategy("holy");
            }
            else
            {
                nonCombatEngine->addStrategy("shadow");
            }

            nonCombatEngine->addStrategies("dps assist", "cure", "buff", "boost", NULL);
            break;
        }

        case CLASS_PALADIN:
        {
            if (tab == 1)
            {
                nonCombatEngine->addStrategies("protection", "tank assist", NULL);
            }
            else if (tab == 0)
            {
                nonCombatEngine->addStrategies("holy", "dps assist", NULL);
            }
            else
            {
                nonCombatEngine->addStrategies("retribution", "dps assist", NULL);
            }

            nonCombatEngine->addStrategies("cure", "buff", "boost", "blessing", "aura", NULL);
            break;
        }

        case CLASS_HUNTER:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategy("beast mastery");
            }
            else if (tab == 2)
            {
                nonCombatEngine->addStrategy("survival");
            }
            else
            {
                nonCombatEngine->addStrategy("marksmanship");
            }

            nonCombatEngine->addStrategies("dps assist", "cc", "aoe", "buff", "boost", "aspect", "pet", NULL);
            break;
        }

        case CLASS_SHAMAN:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategies("elemental", "aoe", "cc", NULL);
            }
            else if (tab == 2)
            {
                nonCombatEngine->addStrategies("restoration", NULL);
            }
            else
            {
                nonCombatEngine->addStrategies("enhancement", "aoe", "cc", NULL);
            }

            nonCombatEngine->addStrategies("dps assist", "cure", "totems", "buff", "boost", NULL);

            // #357: the tank path keeps its tank strategy (Rockbiter) out of combat.
            if (tab == 1)
            {
                if (char const* tank = TankPathStrategy(player))
                {
                    nonCombatEngine->addStrategies(tank, "tank assist", NULL);
                    nonCombatEngine->removeStrategy("dps assist");
                }
            }
            break;
        }

        case CLASS_ROGUE:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategy("assassination");
            }
            else if (tab == 2)
            {
                nonCombatEngine->addStrategy("subtlety");
            }
            else
            {
                nonCombatEngine->addStrategy("combat");
            }

            nonCombatEngine->addStrategies("dps assist", "poisons", "stealth", "buff", "boost", NULL);

            // #367: rogue tank path.
            if (tab == 1)
            {
                if (char const* tank = TankPathStrategy(player))
                {
                    nonCombatEngine->addStrategies(tank, "tank assist", NULL);
                    nonCombatEngine->removeStrategy("dps assist");
                    nonCombatEngine->removeStrategy("stealth");
                }
            }
            break;
        }

        case CLASS_WARLOCK:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategy("affliction");
            }
            else if (tab == 1)
            {
                nonCombatEngine->addStrategy("demonology");
            }
            else
            {
                nonCombatEngine->addStrategy("destruction");
            }

            nonCombatEngine->addStrategies("dps assist", "pet", "buff", "boost", NULL);
            break;
        }

        case CLASS_MAGE:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategy("arcane");
            }
            else if (tab == 1)
            {
                nonCombatEngine->addStrategy("fire");
            }
            else
            {
                nonCombatEngine->addStrategy("frost");
            }

            nonCombatEngine->addStrategies("dps assist", "cure", "buff", "boost", NULL);
            break;
        }

        case CLASS_DRUID:
        {
            if (player->GetLevel() < 10)
            {
                nonCombatEngine->addStrategies("leveling", "dps assist", "cure", NULL);
                break;
            }

            if (tab == 1)
            {
                if (IsBearSpec(player) || player->HasSpell(16961) || player->HasSpell(16958))
                {
                    nonCombatEngine->addStrategies("tank feral", "tank assist", NULL);
                }
                else
                {
                    nonCombatEngine->addStrategies("dps feral", "dps assist", NULL);
                }
            }
            else if (tab == 2)
            {
                nonCombatEngine->addStrategies("restoration", "dps assist", NULL);
            }
            else
            {
                nonCombatEngine->addStrategies("balance", "dps assist", NULL);
            }

            nonCombatEngine->addStrategies("cure", "aoe", "cc", "buff", "boost", NULL);
            break;
        }

        case CLASS_WARRIOR:
        {
            if (tab == 2)
            {
                nonCombatEngine->addStrategies("protection", "tank assist", NULL);
            }
            else if(player->GetLevel() < 30 || tab == 0)
            {
                nonCombatEngine->addStrategies("arms", "dps assist", NULL);
            }
            else
            {
                nonCombatEngine->addStrategies("fury", "dps assist", NULL);
            }

            nonCombatEngine->addStrategies("buff", "boost", NULL);
            break;
        }

#ifdef MANGOSBOT_TWO
        case CLASS_DEATH_KNIGHT:
        {
            if (tab == 0)
            {
                nonCombatEngine->addStrategy("tank assist");
            }
            else
            {
                nonCombatEngine->addStrategy("dps assist");
            }

            nonCombatEngine->addStrategy("dksquest");

            break;
        }
#endif

        default:
        {
            nonCombatEngine->addStrategy("dps assist");
            break;
        }
    }

    nonCombatEngine->addStrategies("wbuff", NULL);
    nonCombatEngine->addStrategy("avoid mobs");

    if(sPlayerbotAIConfig.llmEnabled == 2)
        nonCombatEngine->addStrategy("ai chat");

    if (!player->InBattleGround())
    {
        PlayerbotAI* ai = GetBotAI(player);
        Player* master = ai ? ai->GetMaster() : nullptr;

        if (master && !GetBotAI(master))
        {
            const char* wanderFollow = sPlayerbotAIConfig.useWanderAsDefaultFollowStrategy ? "wander" : "follow";
            nonCombatEngine->addStrategies("racials", "nc", "food", wanderFollow, "default", "quest", "loot", "gather", "duel", "emote", "buff", "mount", NULL);
        }
        else
        {
            const char* wanderFollow = sPlayerbotAIConfig.useWanderAsDefaultFollowStrategy ? "wander" : "follow";
            nonCombatEngine->addStrategies("racials", "nc", "food", wanderFollow, "default", "quest", "loot", "gather", "duel", "emote", "buff", "mount", NULL);
        }
    }

    if ((facade->HasRealPlayerMaster() && sPlayerbotAIConfig.jumpWithPlayer) ||
        (player->InBattleGround() && sPlayerbotAIConfig.jumpInBg) ||
        (!player->InBattleGround() && !facade->HasRealPlayerMaster()))
    {
        if (frand(0.0f, 1.0f) < sPlayerbotAIConfig.jumpNoCombatChance)
        {
            nonCombatEngine->addStrategy("rpg jump");
        }
    }

    if (!player->InBattleGround() && sPlayerbotAIConfig.jumpFollow)
        nonCombatEngine->addStrategy("follow jump");

    if ((facade->IsRealPlayer() || sRandomPlayerbotMgr.IsFreeBot(player)) && !player->InBattleGround())
    {   
        Player* master = facade->GetMaster();

        nonCombatEngine->addStrategy("roll");
#ifdef MANGOSBOT_TWO
        nonCombatEngine->addStrategy("glyph");
#endif

        // let 25% of free bots start duels.
        if (!urand(0, 3))
        {
            nonCombatEngine->addStrategy("start duel");
        }

        if (sPlayerbotAIConfig.randomBotJoinLfg)
        {
            nonCombatEngine->addStrategy("lfg");
        }

        if (!player->GetGroup() || facade->IsGroupLeader())
        {
            // let 25% of random not grouped (or group leader) bots help other players
            if (!urand(0, 3))
            {
                nonCombatEngine->addStrategy("attack tagged");
            }

            nonCombatEngine->addStrategy("collision");
            nonCombatEngine->addStrategy("grind");            
            nonCombatEngine->addStrategy("group");
            nonCombatEngine->addStrategy("guild");

            if (sPlayerbotAIConfig.autoDoQuests)
            {
                nonCombatEngine->addStrategy("travel");
                nonCombatEngine->addStrategy("tfish");
                nonCombatEngine->addStrategy("rpg");                
            }

            if (sPlayerbotAIConfig.randomBotJoinBG)
            {
                nonCombatEngine->addStrategy("bg");
            }

            if(!master || GetBotAI(master))
            {
                nonCombatEngine->addStrategy("maintenance");
            }

            nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.randomBotNonCombatStrategies);
        }
        else 
        {
            if (facade)
            {
                if (master)
                {
                    if (GetBotAI(master) || sRandomPlayerbotMgr.IsFreeBot(player))
                    {
                        nonCombatEngine->addStrategy("collision");
                        nonCombatEngine->addStrategy("grind");
                        nonCombatEngine->addStrategy("group");
                        nonCombatEngine->addStrategy("guild");

                        if (sPlayerbotAIConfig.autoDoQuests)
                        {
                            nonCombatEngine->addStrategy("travel");
                            nonCombatEngine->addStrategy("tfish");
                            nonCombatEngine->addStrategy("rpg");
                        }

                        if (!master || GetBotAI(master))
                        {
                            nonCombatEngine->addStrategy("maintenance");
                        }

                        nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.randomBotNonCombatStrategies);
                    }
                    else
                    {
                        nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.nonCombatStrategies);
                    }
                }
            }
        }
    }
    else
    {
        nonCombatEngine->ChangeStrategy(sPlayerbotAIConfig.nonCombatStrategies);
    }

    // #365 step 2: ad-hoc quest groups, roster bots only, only while BotGroups.Enabled.
    if (sPlayerbotAIConfig.botGroupsEnabled && !player->InBattleGround() &&
        sRandomPlayerbotMgr.IsPersistentRosterMember(player->GetGUIDLow()))
        nonCombatEngine->addStrategy("adhoc group");

    // A3 step 5 (CombatRule.RestBeforePull, default 0): the combat rule's rest node, only for the bots the part applies to (with the part
    // off no engine holds it).
    if (ai::cohort::Applies(sPlayerbotAIConfig.combatRuleRestBeforePull, player->GetGUIDLow()) && !player->InBattleGround())
        nonCombatEngine->addStrategy("combat rule");

    // twow-repo#333 M2 Crafting.Consumables (owner list 07.11.2026, item 1): elixirs, flasks, scrolls and buff food from the bags
    // for a roster bot on its own in the switch's cohort. Useless under the item cheat (UseConsumableAction::isUseful).
    if (!player->InBattleGround() && ai::CraftingConsumablesFor(facade))
        nonCombatEngine->addStrategy("consumables");

    // Battleground switch
    if (player->InBattleGround())
    {
        nonCombatEngine->addStrategies("racials", "nc", "default", "buff", "food", "mount", "collision", "dps assist", "attack tagged", "emote", NULL);
        nonCombatEngine->removeStrategy("custom::say");
        nonCombatEngine->removeStrategy("travel");
        nonCombatEngine->removeStrategy("tfish");
        nonCombatEngine->removeStrategy("rpg");
        nonCombatEngine->removeStrategy("follow");
        nonCombatEngine->removeStrategy("wander");

        nonCombatEngine->removeStrategy("grind");

        BattleGroundTypeId bgType = player->GetBattleGroundTypeId();
#ifdef MANGOSBOT_TWO
        if (bgType == BATTLEGROUND_RB)
        {
            bgType = player->GetBattleGround()->GetTypeId(true);
        }
#endif

        bool isArena = false;

#ifndef MANGOSBOT_ZERO
        if (!player->IsBeingTeleported() && player->InArena())
        {
            isArena = true;
        }
#endif
        if (isArena)
        {
            nonCombatEngine->addStrategy("arena");
            nonCombatEngine->removeStrategy("mount");
        }
        else
        {
#ifndef MANGOSBOT_ZERO
#ifdef MANGOSBOT_TWO
            if (bgType <= BATTLEGROUND_EY || bgType == BATTLEGROUND_IC) // do not add for not supported bg
            {
                nonCombatEngine->addStrategy("battleground");
            }
#else
            if (bgType <= BATTLEGROUND_EY) // do not add for not supported bg
            {
                nonCombatEngine->addStrategy("battleground");
            }
#endif
#else
            if (bgType <= BATTLEGROUND_AB) // do not add for not supported bg
            {
                nonCombatEngine->addStrategy("battleground");
            }
#endif

            if (bgType == BATTLEGROUND_WS)
            {
                nonCombatEngine->addStrategy("warsong");
            }

            if (bgType == BATTLEGROUND_AV)
            {
                nonCombatEngine->addStrategy("alterac");
            }

            if (bgType == BATTLEGROUND_AB)
            {
                nonCombatEngine->addStrategy("arathi");
            }

#ifndef MANGOSBOT_ZERO
            if (bgType == BATTLEGROUND_EY)
            {
                nonCombatEngine->addStrategy("eye");
            }
#endif
#ifdef MANGOSBOT_TWO
            if (bgType == BATTLEGROUND_IC)
            {
                nonCombatEngine->addStrategy("isle");
            }
#endif
        }
    }

}

Engine* AiFactory::createNonCombatEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* AiObjectContext) 
{
	Engine* nonCombatEngine = new Engine(facade, AiObjectContext, BotState::BOT_STATE_NON_COMBAT);
    AddDefaultNonCombatStrategies(player, facade, nonCombatEngine);
	return nonCombatEngine;
}

void AiFactory::AddDefaultDeadStrategies(Player* player, PlayerbotAI* const facade, Engine* deadEngine)
{
    deadEngine->addStrategies("dead", "stay", "default", "follow", "group", NULL);
    if (sRandomPlayerbotMgr.IsFreeBot(player) && !player->GetGroup())
    {
        deadEngine->removeStrategy("follow");
    }

    const int tab = GetPlayerKitTab(player);   // twow-repo#602 (Rotation.TankKitFromLevel): the same kit tab in every engine
    switch (player->getClass())
    {
        case CLASS_SHAMAN:
        {
            if (tab == 0)
            {
                deadEngine->addStrategy("elemental");
            }
            else if (tab == 2)
            {
                deadEngine->addStrategy("restoration");
            }
            else
            {
                deadEngine->addStrategy("enhancement");
            }

            break;
        }

        case CLASS_ROGUE:
        {
            if (tab == 0)
            {
                deadEngine->addStrategy("assassination");
            }
            else if (tab == 2)
            {
                deadEngine->addStrategy("subtlety");
            }
            else
            {
                deadEngine->addStrategy("combat");
            }

            break;
        }

        case CLASS_WARLOCK:
        {
            if (tab == 0)
            {
                deadEngine->addStrategy("affliction");
            }
            else if (tab == 1)
            {
                deadEngine->addStrategy("demonology");
            }
            else
            {
                deadEngine->addStrategy("destruction");
            }

            break;
        }

        case CLASS_MAGE:
        {
            if (tab == 0)
            {
                deadEngine->addStrategy("arcane");
            }
            else if (tab == 1)
            {
                deadEngine->addStrategy("fire");
            }
            else
            {
                deadEngine->addStrategy("frost");
            }

            break;
        }

        case CLASS_PALADIN:
        {
            if (tab == 1)
            {
                deadEngine->addStrategy("protection");
            }
            else if (tab == 0)
            {
                deadEngine->addStrategy("holy");
            }
            else
            {
                deadEngine->addStrategy("retribution");
            }

            break;
        }

        case CLASS_WARRIOR:
        {
            if (tab == 2)
            {
                deadEngine->addStrategy("protection");
            }
            else if (tab == 0)
            {
                deadEngine->addStrategy("arms");
            }
            else
            {
                deadEngine->addStrategy("fury");
            }

            break;
        }

        case CLASS_DRUID:
        {
            if (player->GetLevel() < 10)
            {
                deadEngine->addStrategy("leveling");
                break;
            }

            if (tab == 1)
            {
                if (IsBearSpec(player) || player->HasSpell(16961) || player->HasSpell(16958))
                {
                    deadEngine->addStrategy("tank feral");
                }
                else
                {
                    deadEngine->addStrategy("dps feral");
                }
            }
            else if (tab == 2)
            {
                deadEngine->addStrategy("restoration");
            }
            else
            {
                deadEngine->addStrategy("balance");
            }

            break;
        }
        
        case CLASS_HUNTER:
        {
            if (tab == 0)
            {
                deadEngine->addStrategy("beast mastery");
            }
            else if (tab == 2)
            {
                deadEngine->addStrategy("survival");
            }
            else
            {
                deadEngine->addStrategy("marksmanship");
            }

            break;
        }

        case CLASS_PRIEST:
        {
            if (tab == 0)
            {
                deadEngine->addStrategy("discipline");
            }
            else if (tab == 1)
            {
                deadEngine->addStrategy("holy");
            }
            else
            {
                deadEngine->addStrategy("shadow");
            }

            break;
        }
    }

    if (facade->IsRealPlayer() || sRandomPlayerbotMgr.IsFreeBot(player))
    {
        deadEngine->ChangeStrategy(sPlayerbotAIConfig.randomBotDeadStrategies);
    }
    else
    {
        deadEngine->ChangeStrategy(sPlayerbotAIConfig.deadStrategies);
    }
}

Engine* AiFactory::createDeadEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* AiObjectContext)
{
    Engine* deadEngine = new Engine(facade, AiObjectContext, BotState::BOT_STATE_DEAD);
    AddDefaultDeadStrategies(player, facade, deadEngine);
    return deadEngine;
}

void AiFactory::AddDefaultReactionStrategies(Player* player, PlayerbotAI* const facade, ReactionEngine* reactionEngine)
{
    reactionEngine->addStrategies("react", "chat", "avoid aoe", "potions", NULL);

    const int tab = GetPlayerKitTab(player);   // twow-repo#602 (Rotation.TankKitFromLevel): the same kit tab in every engine
    switch (player->getClass())
    {
        case CLASS_SHAMAN:
        {
            if (tab == 0)
            {
                reactionEngine->addStrategy("elemental");
            }
            else if (tab == 2)
            {
                reactionEngine->addStrategy("restoration");
            }
            else
            {
                reactionEngine->addStrategy("enhancement");
            }

            break;
        }

        case CLASS_ROGUE:
        {
            if (tab == 0)
            {
                reactionEngine->addStrategy("assassination");
            }
            else if (tab == 2)
            {
                reactionEngine->addStrategy("subtlety");
            }
            else
            {
                reactionEngine->addStrategy("combat");
            }

            break;
        }

        case CLASS_WARLOCK:
        {
            if (tab == 0)
            {
                reactionEngine->addStrategy("affliction");
            }
            else if (tab == 1)
            {
                reactionEngine->addStrategy("demonology");
            }
            else
            {
                reactionEngine->addStrategy("destruction");
            }

            break;
        }

        case CLASS_MAGE:
        {
            if (tab == 0)
            {
                reactionEngine->addStrategy("arcane");
            }
            else if (tab == 1)
            {
                reactionEngine->addStrategy("fire");
            }
            else
            {
                reactionEngine->addStrategy("frost");
            }

            break;
        }

        case CLASS_PALADIN:
        {
            if (tab == 1)
            {
                reactionEngine->addStrategy("protection");
            }
            else if (tab == 0)
            {
                reactionEngine->addStrategy("holy");
            }
            else
            {
                reactionEngine->addStrategy("retribution");
            }

            break;
        }

        case CLASS_WARRIOR:
        {
            if (tab == 2)
            {
                reactionEngine->addStrategy("protection");
            }
            else if (tab == 0)
            {
                reactionEngine->addStrategy("arms");
            }
            else
            {
                reactionEngine->addStrategy("fury");
            }

            break;
        }

        case CLASS_DRUID:
        {
            if (player->GetLevel() < 10)
            {
                reactionEngine->addStrategy("leveling");
                break;
            }

            if (tab == 1)
            {
                if (IsBearSpec(player) || player->HasSpell(16961) || player->HasSpell(16958))
                {
                    reactionEngine->addStrategy("tank feral");
                }
                else
                {
                    reactionEngine->addStrategy("dps feral");
                }
            }
            else if (tab == 2)
            {
                reactionEngine->addStrategy("restoration");
            }
            else
            {
                reactionEngine->addStrategy("balance");
            }

            break;
        }

        case CLASS_HUNTER:
        {
            if (tab == 0)
            {
                reactionEngine->addStrategy("beast mastery");
            }
            else if (tab == 2)
            {
                reactionEngine->addStrategy("survival");
            }
            else
            {
                reactionEngine->addStrategy("marksmanship");
            }

            break;
        }

        case CLASS_PRIEST:
        {
            if (tab == 0)
            {
                reactionEngine->addStrategy("discipline");
            }
            else if (tab == 1)
            {
                reactionEngine->addStrategy("holy");
            }
            else
            {
                reactionEngine->addStrategy("shadow");
            }

            break;
        }
    }

    if (facade->IsRealPlayer() || sRandomPlayerbotMgr.IsFreeBot(player))
    {
        reactionEngine->ChangeStrategy(sPlayerbotAIConfig.randomBotReactStrategies);
    }
    else
    {
        reactionEngine->ChangeStrategy(sPlayerbotAIConfig.reactStrategies);
    }
}

ReactionEngine* AiFactory::createReactionEngine(Player* player, PlayerbotAI* const facade, AiObjectContext* AiObjectContext)
{
    ReactionEngine* reactionEngine = new ReactionEngine(facade, AiObjectContext, BotState::BOT_STATE_REACTION);
    AddDefaultReactionStrategies(player, facade, reactionEngine);
    return reactionEngine;
}
