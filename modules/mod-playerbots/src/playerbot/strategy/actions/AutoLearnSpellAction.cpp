
#include "playerbot/playerbot.h"
#include "AutoLearnSpellAction.h"
#include "playerbot/ServerFacade.h"
#include "Objects/Item.h"
#include <Mail/Mail.h>
#include "playerbot/PlayerbotAIConfig.h"
#include <array>
#include <mutex>
#include <vector>
#include "playerbot/ClassGrantPolicy.h"
#include "playerbot/SpecAuraPolicy.h"
#include "playerbot/RogueTankStancePolicy.h"   // twow-repo#654 (Rotation.RogueTankStance)
#include "playerbot/QuestTeachPolicy.h"
#include "playerbot/AiFactory.h"
#include <algorithm>
#include "playerbot/RandomPlayerbotMgr.h"

using namespace ai;

namespace
{
// #351 (train 6 tick regression): every level-up and every login scanned all
// creature entries (up to six passes) and all quest templates. After an L1
// reset 154 bots levelled 100-290 times an hour. The class and pet trainers
// and the class quests are static after load, so they are collected once per
// class - in the same ascending entry order the fixpoint loop relies on.
struct ClassLearnCache
{
    std::vector<CreatureInfo const*> trainers;
    std::vector<std::pair<uint32, Quest const*>> quests;
};

ClassLearnCache const& LearnCacheFor(uint8 cls)
{
    static std::array<ClassLearnCache, MAX_CLASSES> caches;
    static std::array<std::once_flag, MAX_CLASSES> built;
    static ClassLearnCache const empty;
    if (cls == 0 || cls >= MAX_CLASSES)
        return empty;

    std::call_once(built[cls], [cls]()
    {
        uint32 const started = WorldTimer::getMSTime();
        ClassLearnCache& cache = caches[cls];
        for (uint32 id : sCreatureStorage.Ids())
        {
            CreatureInfo const* co = sCreatureStorage.LookupEntry<CreatureInfo>(id);
            if (!co)
                continue;
            // Profession purchases are deliberately routed only through the
            // plan-aware action. Keep automatic learning for class and pet
            // trainers intact, but never turn the generic autolearn pass into a
            // tradeskill trainer bypass.
            if (co->TrainerType != TRAINER_TYPE_CLASS && co->TrainerType != TRAINER_TYPE_PETS)
                continue;
            if (co->TrainerType == TRAINER_TYPE_PETS && cls == CLASS_HUNTER)
                continue;
            if (co->TrainerClass != cls)
                continue;
            cache.trainers.push_back(co);
        }
        uint32 const scanMs = WorldTimer::getMSTimeDiff(started, WorldTimer::getMSTime());

        uint32 const classMask = 1 << (cls - 1);
        for (auto const& [questId, quest] : sObjectMgr.GetQuestTemplates())
        {
            if (!quest->GetRequiredClasses() || quest->IsRepeatable() || !(quest->GetRequiredClasses() & classMask))
                continue;
            cache.quests.emplace_back(questId, quest.get());
        }

        // One full creature scan is what every trainer pass cost before.
        sLog.outBasic("[AutoLearn] cache class=%u trainers=%u quests=%u full_scan_ms=%u (per pass, before #351)",
            uint32(cls), uint32(cache.trainers.size()), uint32(cache.quests.size()), scanMs);
    });
    return caches[cls];
}
}

bool AutoLearnSpellAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string param = event.getParam();

    std::ostringstream out;

    LearnSpells(&out);

    if (!out.str().empty())
    {
        const std::string& temp = out.str();
        out.seekp(0);
        out << temp;
        out.seekp(-2, out.cur);
        out << ".";

        std::map<std::string, std::string> args;
        args["%spells"] = out.str();
        ai->TellPlayer(requester, BOT_TEXT2("auto_learn_spell", args), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    }

    return true;
}

void AutoLearnSpellAction::LearnSpells(std::ostringstream* out)
{
    BroadcastHelper::BroadcastLevelup(ai, bot);

    uint32 const learnStarted = WorldTimer::getMSTime();
    uint32 trainerPasses = 0;

    if (sPlayerbotAIConfig.autoLearnQuestSpells)
        LearnQuestSpells(out);

    // #356: class tools the quest path does not hand out (shaman totems).
    if (IsClassGrantBot() && bot->getClass() == CLASS_SHAMAN)
        GrantShamanTotems(out);

    // twow-repo#813 V1: off-faction class spells and Turtle shaman racials, before the trainer pass (Redemption r1
    // unblocks r2-r5 in the same run). Own switches, default off; persistent roster only.
    if (sPlayerbotAIConfig.classGrantPaladinQuests && bot->getClass() == CLASS_PALADIN &&
        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
        GrantPaladinQuestSpells(out);
    if (sPlayerbotAIConfig.classGrantRacials && bot->getClass() == CLASS_SHAMAN &&
        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
        GrantShamanRacials(out);

    // #357 / #367 O-12: talent auras the premade path pays for with talent points.
    if (sPlayerbotAIConfig.specAuraEnabled &&
        (!ai::spec_aura::AurasFor(bot->getClass()).empty() || !ai::spec_aura::KitFor(bot->getClass()).empty()) &&
        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
        GrantSpecAuras();

    if (sPlayerbotAIConfig.autoLearnTrainerSpells)
    {
        // To a fixpoint, not once. The scan walks trainers in creature-entry
        // order and a rank is GREEN only once its previous rank is known, so a
        // higher rank listed on a lower-entry trainer is skipped in the pass
        // that teaches the rank below it. One pass per level-up left chains
        // stuck mid-way (2026-09-04: level-22 paladins on Holy Light rank 2,
        // level-34 ones on rank 5). Repeat while a pass still learns something.
        for (int pass = 0; pass < 6; ++pass)
        {
            ++trainerPasses;
            size_t const before = bot->GetSpellMap().size();
            LearnTrainerSpells(out);
            if (bot->GetSpellMap().size() == before)
                break;
        }
    }

#ifdef MANGOSBOT_ZERO
    if (sPlayerbotAIConfig.autoLearnDroppedSpells)
        LearnDroppedSpells(out);
#endif

    // #351: cost of one level-up / login pass, for the before/after comparison.
    if (sPlayerbotAIConfig.autoLearnTimingTrace)
        sLog.outBasic("[AutoLearn] timing bot=%u level=%u class=%u ms=%u trainer_passes=%u",
            bot->GetGUIDLow(), bot->GetLevel(), uint32(bot->getClass()),
            WorldTimer::getMSTimeDiff(learnStarted, WorldTimer::getMSTime()), trainerPasses);

    if (!ai->HasActivePlayerMaster()) //Hunter spells for pets.
    {
        if (bot->getClass() == CLASS_HUNTER && bot->GetLevel() >= 10)
        {
#if !defined(MANGOSBOT_TWO) // Beast training not available in WotLK 
            bot->learnSpell(5149, false); //Beast training
#endif
            bot->learnSpell(883, false); //Call pet
            bot->learnSpell(982, false); //Revive pet
            bot->learnSpell(6991, false); //Feed pet
            bot->learnSpell(1515, false); //Tame beast
        }
    }
}

void AutoLearnSpellAction::LearnTrainerSpells(std::ostringstream* out)
{
    bot->learnDefaultSpells();

    // #351: cached class and pet trainers (tradeskill trainers never included).
    for (CreatureInfo const* co : LearnCacheFor(bot->getClass()).trainers)
    {

        uint32 trainerId = co->TrainerTemplateId;
        if (!trainerId)
            trainerId = co->Entry;

        TrainerSpellData const* trainer_spells = sObjectMgr.GetNpcTrainerTemplateSpells(trainerId);
        if (!trainer_spells)
            trainer_spells = sObjectMgr.GetNpcTrainerSpells(trainerId);

        if (!trainer_spells)
            continue;

        for (TrainerSpellMap::const_iterator itr = trainer_spells->spellList.begin(); itr != trainer_spells->spellList.end(); ++itr)
        {
            TrainerSpell const* tSpell = &itr->second;

            if (!tSpell)
                continue;

            uint32 reqLevel = 0;

            reqLevel = tSpell->isProvidedReqLevel ? tSpell->reqLevel : std::max(reqLevel, tSpell->reqLevel);
            TrainerSpellState state = bot->GetTrainerSpellState(tSpell, reqLevel);
            if (state != TRAINER_SPELL_GREEN)
                continue;

            if (co->TrainerType == TRAINER_TYPE_TRADESKILLS)
            {
                SpellEntry const* spell = sServerFacade.LookupSpellInfo(tSpell->spell);
                if (spell)
                {
                    std::string SpellName = spell->SpellName[0];
#ifdef MANGOSBOT_ZERO
                    if (spell->Effect[EFFECT_INDEX_1] == SPELL_EFFECT_SKILL_STEP)
#elif defined(MANGOSBOT_ONE) || defined(MANGOSBOT_TWO) // TBC OR WOTLK
                        if (spell->Effect[EFFECT_INDEX_1] == SPELL_EFFECT_SKILL || spell->Effect[EFFECT_INDEX_1] == SPELL_EFFECT_SKILL_STEP)
#endif
                        {
                            uint32 skill = spell->EffectMiscValue[EFFECT_INDEX_1];

                            if (skill)
                            {
                                SkillLineEntry const* pSkill = sSkillLineStore.LookupEntry(skill);
                                if (pSkill)
                                {
#ifdef MANGOSBOT_ZERO
                                    if (SpellName.find("Apprentice") != std::string::npos && pSkill->categoryId == SKILL_CATEGORY_PROFESSION || pSkill->categoryId == SKILL_CATEGORY_SECONDARY)
                                        continue;
#elif defined(MANGOSBOT_ONE) || defined(MANGOSBOT_TWO) // TBC OR WOTLK
                                    std::string SpellRank = spell->Rank[0];
                                    if (SpellName.find("Apprentice") != std::string::npos && (pSkill->categoryId == SKILL_CATEGORY_PROFESSION || pSkill->categoryId == SKILL_CATEGORY_SECONDARY))
                                        continue;
                                    else if (SpellRank.find("Apprentice") != std::string::npos && (pSkill->categoryId == SKILL_CATEGORY_PROFESSION || pSkill->categoryId == SKILL_CATEGORY_SECONDARY))
                                        continue;
#endif
                                }
                            }
                        }
                }

            }
#ifdef MANGOSBOT_ZERO // Vanilla
            LearnSpellFromSpell(tSpell->spell, out);
#elif defined(MANGOSBOT_ONE) || defined(MANGOSBOT_TWO)
            if (IsTeachingSpellListedAsSpell(tSpell->spell))
            {
                LearnSpellFromSpell(tSpell->spell, out);
            }
            else
            {
                LearnSpell(tSpell->spell, out);
            }
#endif
        }
    }
}

void AutoLearnSpellAction::LearnQuestSpells(std::ostringstream* out)
{
    // #351: cached class quests (RequiredClasses matching, not repeatable).
    // twow-repo#295 (owner 2026-10-02): class mounts stay quest rewards; this path is not behind the riding stages switch.
    for (auto const& [questId, quest] : LearnCacheFor(bot->getClass()).quests)
    {

        if (!bot->SatisfyQuestClass(quest, false) ||
            quest->GetMinLevel() > bot->GetLevel() ||
            !bot->SatisfyQuestRace(quest, false))
            continue;

        if (quest->GetRewSpellCast() > 0 &&
            quest->GetRewSpellCast() != 12510) // Prevents mages from learning the Teleport to Azushara Tower spell.
        {
            if (LearnSpellFromSpell(quest->GetRewSpellCast(), out))
            {
                if (IsClassGrantBot())
                    sLog.outBasic("[ClassGrant] state=granted source=quest bot=%u level=%u quest=%u teach_spell=%u",
                        bot->GetGUIDLow(), bot->GetLevel(), questId, quest->GetRewSpellCast());
                GetClassQuestItem(quest, out);
            }
            // Shaman Call of Air Quest casts Swift Wind on player and rewards Air Totem, Swift Wind is not to be learned however it is a one time cast.
            else if (quest->GetRewSpellCast() == 8385)
            {
                bool hasAirTotem = false;
                hasAirTotem = bot->HasItemCount(5178, 1, true);
                if (!hasAirTotem)
                {
                    GetClassQuestItem(quest, out);
                }
            }
        }
        else if (quest->GetRewSpell() > 0)
        {
            // twow-repo#578 (b) (AiPlayerbot.AutoLearnQuestTeachEffects, default 0): a teaching RewSpell is applied like the
            // turn-in cast (its LEARN_SPELL targets), retired quests teach nothing. Off: as before.
            SpellEntry const* rewSpell = sServerFacade.LookupSpellInfo(quest->GetRewSpell());
            ai::quest_teach::RewSpellMode const mode = ai::quest_teach::ForRewSpell(sPlayerbotAIConfig.autoLearnQuestTeachEffects,
                ai::quest_teach::IsRetiredQuest(questId, quest->GetTitle()), IsTeachingSpellListedAsSpell(quest->GetRewSpell()),
                rewSpell && ai::quest_teach::HasLearnEffect(rewSpell->Effect[0], rewSpell->Effect[1], rewSpell->Effect[2]));
            if (mode == ai::quest_teach::RewSpellMode::Skip)
                continue;
            if (mode == ai::quest_teach::RewSpellMode::TeachEffects)
            {
                if (LearnSpellFromSpell(quest->GetRewSpell(), out))
                {
                    GetClassQuestItem(quest, out);
                }
            }
            else
            {
                if (LearnSpell(quest->GetRewSpell(), out))
                {
                    GetClassQuestItem(quest, out);
                }
            }
        }
    }
}

bool AutoLearnSpellAction::IsClassGrantBot() const
{
    return sPlayerbotAIConfig.classGrantEnabled && sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow());
}

void AutoLearnSpellAction::GrantShamanTotems(std::ostringstream* out)
{
    for (class_grant::Grant const& grant : class_grant::ShamanTotems())
    {
        if (!class_grant::IsDue(grant, bot->GetLevel()))
            continue;

        // Idempotent: the reward spell only when unknown, the totem only when
        // it is neither in the bags nor in the bank.
        uint32 learned = 0;
        if (grant.teachSpell && LearnSpellFromSpell(grant.teachSpell, out))
            learned = grant.teachSpell;

        bool given = false;
        if (!bot->HasItemCount(grant.item, 1, true))
        {
            ItemPosCountVec dest;
            if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, grant.item, 1) == EQUIP_ERR_OK)
                given = bot->StoreNewItemInInventorySlot(grant.item, 1) != nullptr;
        }

        if (learned || given)
            sLog.outBasic("[ClassGrant] state=granted source=totem bot=%u level=%u item=%u given=%u teach_spell=%u",
                bot->GetGUIDLow(), bot->GetLevel(), grant.item, given ? 1u : 0u, learned);
    }
}

void AutoLearnSpellAction::GrantPaladinQuestSpells(std::ostringstream* out)
{
    for (class_grant::SpellGrant const& grant : class_grant::PaladinQuestSpells())
    {
        if (bot->GetLevel() < grant.level)
            continue;

        // Only for a paladin whose race cannot take the quest; the others keep doing it.
        Quest const* quest = sObjectMgr.GetQuestTemplate(grant.quest);
        if (!quest || bot->SatisfyQuestRace(quest, false))
            continue;

        if (LearnSpellFromSpell(grant.teachSpell, out))
            sLog.outBasic("[ClassGrant] state=granted source=paladin bot=%u level=%u quest=%u teach_spell=%u",
                bot->GetGUIDLow(), bot->GetLevel(), grant.quest, grant.teachSpell);
    }
}

void AutoLearnSpellAction::GrantShamanRacials(std::ostringstream* out)
{
    if (bot->GetLevel() < class_grant::RacialLevel)
        return;

    for (class_grant::RacialGrant const& grant : class_grant::ShamanRacials())
    {
        if (grant.race != bot->getRace())
            continue;

        if (LearnSpellFromSpell(grant.teachSpell, out))
            sLog.outBasic("[ClassGrant] state=granted source=racial bot=%u level=%u race=%u teach_spell=%u",
                bot->GetGUIDLow(), bot->GetLevel(), uint32(bot->getRace()), grant.teachSpell);
    }
}

bool AutoLearnSpellAction::GrantSpecKitForTestSeat()

{
    // Only a seat whose path HAS a kit at its level (today the rogue tank 4.3 from 12): every other seat - dps paths of
    // classes with managed auras included - is left exactly as before, without a line.
    std::uint8_t const path = ai::spec_aura::PathFor(bot->getClass(), AiFactory::GetPremadePathName(bot));
    std::vector<uint32> const kit = path ? ai::spec_aura::WantedKit(bot->getClass(), path, bot->GetLevel()) : std::vector<uint32>();
    if (kit.empty())
        return false;

    // The kit belongs to SpecAura: switched off, the seat stays without it. Say so - an A/B on such a realm would test a
    // tank without its taunt.
    if (!sPlayerbotAIConfig.specAuraEnabled)
    {
        sLog.outBasic("[ClassGrant] state=skip source=dc_seat bot=%u level=%u path=%u reason=spec_aura_off",
            bot->GetGUIDLow(), bot->GetLevel(), uint32(path));
        return false;
    }

    auto const knownKit = [&]() {
        uint32 n = 0;
        for (uint32 spellId : kit)
            if (bot->HasSpell(spellId))
                ++n;
        return n;
    };
    uint32 const before = knownKit();
    GrantSpecAuras();
    uint32 const after = knownKit();
    // kit= counts the path kit only (what GrantSpecAuras manages besides it logs its own [SpecAura] lines).
    sLog.outBasic("[ClassGrant] state=%s source=dc_seat bot=%u level=%u path=%u kit=%u known_before=%u known_after=%u",
        after > before ? "granted" : "known", bot->GetGUIDLow(), bot->GetLevel(), uint32(path), uint32(kit.size()), before, after);
    return true;
}

bool ai::GrantSpecKitFor(PlayerbotAI* ai)
{
    if (!ai || !ai->GetBot())
        return false;
    AutoLearnSpellAction action(ai);
    return action.GrantSpecKitForTestSeat();
}

void AutoLearnSpellAction::GrantSpecAuras()
{
    std::uint8_t const path = ai::spec_aura::PathFor(bot->getClass(), AiFactory::GetPremadePathName(bot));
    // twow-repo#409 stage 2: real talents are the talent system's; only the kit stays here.
    bool const auraTalentsAreReal = ai::spec_aura::AuraTalentsAreReal(bot->getClass(), sPlayerbotAIConfig.specAuraTalentClasses);
    std::vector<uint32> wanted = path ? ai::spec_aura::ManagedWantedAuras(bot->getClass(), path, bot->GetLevel(), auraTalentsAreReal) : std::vector<uint32>();
    // #367: the kit of the path (Spit, Shadow Dance for 4.3) comes the same way, for free.
    if (path)
        for (uint32 spellId : ai::spec_aura::WantedKit(bot->getClass(), path, bot->GetLevel()))
            wanted.push_back(spellId);
    std::vector<uint32> known = ai::spec_aura::ManagedAllAuras(bot->getClass(), auraTalentsAreReal);
    for (uint32 spellId : ai::spec_aura::ManagedAllKit(bot->getClass(), auraTalentsAreReal))
        known.push_back(spellId);

    // twow-repo#654 (Rotation.RogueTankStance): with the switch the Shadow Dance stance is managed here too - taught on the rogue tank
    // path from 20 while the core switch covers bots, otherwise a known stance goes with its aura. Switch off: as before (untouched).
    if (bot->getClass() == CLASS_ROGUE && ai::rogue_tank_stance::Applies(sPlayerbotAIConfig.rotationRogueTankStance, bot->GetGUIDLow()))
    {
        bool const coreCovers = ai::rogue_tank_stance::CoreCoversBots(sWorld.getConfig(CONFIG_UINT32_FUNSERVER_ROGUE_SHADOW_DANCE_STANCE));
        known.push_back(ai::rogue_tank_stance::StanceSpell);
        if (ai::rogue_tank_stance::Teach(true, coreCovers, (path & ai::spec_aura::RogueTank) != 0, bot->GetLevel()))
            wanted.push_back(ai::rogue_tank_stance::StanceSpell);
        else
            bot->RemoveAurasDueToSpell(ai::rogue_tank_stance::StanceSpell);
    }

    // Idempotent. A lower rank the level has outgrown, or an aura of another
    // path after a respec, goes; no lower rank is taught back.
    for (uint32 spellId : known)
    {
        if (std::find(wanted.begin(), wanted.end(), spellId) != wanted.end() || !bot->HasSpell(spellId))
            continue;
        bot->removeSpell(spellId, false, false);
        sLog.outBasic("[SpecAura] state=remove bot=%u level=%u path=%u spell=%u",
            bot->GetGUIDLow(), bot->GetLevel(), uint32(path), spellId);
    }

    for (uint32 spellId : wanted)
    {
        if (bot->HasSpell(spellId))
            continue;

        // The spell_template rows come with OB-20's route B migration.
        if (!sSpellTemplate.LookupEntry<SpellEntry>(spellId))
        {
            sLog.outBasic("[SpecAura] state=missing_spell bot=%u level=%u path=%u spell=%u",
                bot->GetGUIDLow(), bot->GetLevel(), uint32(path), spellId);
            continue;
        }

        bot->learnSpell(spellId, false);
        sLog.outBasic("[SpecAura] state=grant bot=%u level=%u path=%u spell=%u",
            bot->GetGUIDLow(), bot->GetLevel(), uint32(path), spellId);
    }
}

void AutoLearnSpellAction::LearnDroppedSpells(std::ostringstream* out)
{   //       Class       Level      // Spells
    std::map<uint8, std::map<uint8, std::vector<uint32>>> spellList;
    spellList[CLASS_WARRIOR][60] = { 25289, 25288, 25286 };
    spellList[CLASS_PALADIN][60] = { 25291, 25290, 25292 };
    spellList[CLASS_HUNTER][60] = { 19801, 25296, 25294, 25295 };
    spellList[CLASS_ROGUE][60] = { 25300, 25347, 25302, 31016 };
    spellList[CLASS_PRIEST][48] = { 21562 };
    // Spell 27683 Prayer of Shadow Protection https://www.wowhead.com/classic/spell=27683/prayer-of-shadow-protection book requires level 60, spell requires 56. 
    // Went with the book requirement.
    spellList[CLASS_PRIEST][60] = { 25314, 25315, 25316,21564,27683 };
    spellList[CLASS_SHAMAN][60] = { 29228, 25359, 25357, 25361 };
    spellList[CLASS_MAGE][56] = { 23028 };
    // Spell 25345 Arcane Missiles https://www.wowhead.com/classic/spell=25345/arcane-missiles book requires level 60, spell requires 56.
    // Went with the book requirement.
    spellList[CLASS_MAGE][60] = { 28612, 28609, 25345, 25306, 25304, 28271 };
    spellList[CLASS_WARLOCK][50] = { 1122 };
    spellList[CLASS_WARLOCK][60] = { 18540, 25311, 25309, 25307, 28610 };
    spellList[CLASS_DRUID][50] = { 21849 };
    spellList[CLASS_DRUID][60] = { 31018, 25297, 25299, 25298, 21850 };
    
    for (const auto& levelSpells : spellList[bot->getClass()])
    {
        if (bot->GetLevel() >= levelSpells.first)
        {
            for (uint32 spellId : levelSpells.second)
            {
                if (!bot->HasSpell(spellId))
                {
                    bot->learnSpell(spellId, false);
                }
            }
        }
    }
}

/**
* Attempts to add the quest item
* If the bot's bag is full report to player.
*/
void AutoLearnSpellAction::GetClassQuestItem(Quest const* quest, std::ostringstream* out)
{
    if (quest->GetRewItemsCount() > 0)
    {
        for (uint32 i = 0; i < quest->GetRewItemsCount(); i++)
        {
            ItemPosCountVec itemVec;
            ItemPrototype const* itemP = sObjectMgr.GetItemPrototype(quest->RewItemId[i]);
            InventoryResult result = bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, itemVec, itemP->ItemId, quest->RewItemCount[i]);
            if (result == EQUIP_ERR_OK)
            {
                if (quest->RewItemId[i] != 8432 && // Stops Rogues from getting a quest reward item that is a quest item itself.
                    quest->RewItemId[i] != 8095)   // Stops Rogues from getting a quest reward item that is a quest item itself.
                {
                    ItemPosCountVec itemVec;
                    ItemPrototype const* itemP = sObjectMgr.GetItemPrototype(quest->RewItemId[i]);
                    InventoryResult result = bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, itemVec, itemP->ItemId, quest->RewItemCount[i]);
                    if (result == EQUIP_ERR_OK)
                    {
                        bot->StoreNewItemInInventorySlot(itemP->ItemId, quest->RewItemCount[i]);
                        *out << "Got " << chat->formatItem(itemP, 1, 1) << " from " << quest->GetTitle();
                    }
                    else if (result == EQUIP_ERR_INVENTORY_FULL)
                    {
                        MailDraft draft("Item(s) from quest reward", quest->GetTitle());
                        Item* item = Item::CreateItem(itemP->ItemId, quest->RewItemCount[i]);
                        draft.AddItem(item);
                        draft.SendMailTo(MailReceiver(bot), MailSender(bot));
                        *out << "Could not add item " << chat->formatItem(itemP) << " from " << quest->GetTitle() << ". " << bot->GetName() << "'s inventory is full.";
                    }
                }
            }
        }
    }
}

std::string formatSpell(SpellEntry const* sInfo)
{
    std::ostringstream out;
    std::string rank = sInfo->Rank[0];

    if (rank.empty())
        out << "|cffffffff|Hspell:" << sInfo->Id << "|h[" << sInfo->SpellName[LOCALE_enUS] << "]|h|r" << " (" << sInfo->Id << ")";
    else
        out << "|cffffffff|Hspell:" << sInfo->Id << "|h[" << sInfo->SpellName[LOCALE_enUS] << " " << rank << "]|h|r" << " (" << sInfo->Id << ")";
    return out.str();
}

bool AutoLearnSpellAction::LearnSpell(uint32 spellId, std::ostringstream* out)
{
    bool learned = false;
    if (IsValidSpell(spellId))
    {
        SpellEntry const* proto = sServerFacade.LookupSpellInfo(spellId);

        if (!proto)
            return false;
        if (!learned && !bot->HasSpell(spellId)) {
            bot->learnSpell(spellId, false);
            *out << formatSpell(proto) << ", ";

            learned = bot->HasSpell(spellId);
        }
    }
    return learned;
}

bool AutoLearnSpellAction::LearnSpellFromSpell(uint32 spellId, std::ostringstream* out)
{
    SpellEntry const* proto = sServerFacade.LookupSpellInfo(spellId);

    if (!proto)
        return false;

    bool learned = false;
    for (int j = 0; j < 3; ++j)
    {
        if (proto->Effect[j] == SPELL_EFFECT_LEARN_SPELL)
        {
            uint32 learnedSpell = proto->EffectTriggerSpell[j];

            if (IsValidSpell(learnedSpell))
            {
                if (!bot->HasSpell(learnedSpell))
                {
                    bot->learnSpell(learnedSpell, false);
                    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(learnedSpell);
                    *out << formatSpell(spellInfo) << ", ";
                    learned = true;
                }
            }
        }
    }
    return learned;
}
/**
* Some spells are being learned when they shouldn't be, either they are left over spells from previous patches or from mobs, or just unused blizz spells or in some cases the spell passed is also the spell that is used to teach the actual spell.
*/
bool AutoLearnSpellAction::IsValidSpell(uint32 spellId)
{
    bool isSpellValid = true;
#ifdef MANGOSBOT_ZERO
    isSpellValid =
        // All Classes (Classic)
        spellId != 6463 && // Incorrect lock pick skill that was taught to all classes (Rogues still learn correct lock pick skill) (DB Error)
        spellId != 6461 &&  // Incorrect lock pick skill that was taught to all classes (Rogues still learn correct lock pick skill) (DB Error)
        // Warrior (Classic)
        spellId != 877 && // Prevent Warriors from learning Elemental Fury (DB Error)
        // Shaman (Classic)
        spellId != 8385 && // Prevents Shaman from learning Swift Wind spell which is cast onto player as a reward, the spell is not supposed to be learned.
        // Hunter
        spellId != 542  && // Prevents hunter from learning pet skill zzOLDLearn Nature Resistance.
        spellId != 6284 && // Prevents hunter from learning pet skill Pet Hardiness Rank 1
        spellId != 6287 && // Prevents hunter from learning pet skill Pet Hardiness Rank 2
        spellId != 6288 && // Prevents hunter from learning pet skill Pet Hardiness Rank 3
        spellId != 6289 && // Prevents hunter from learning pet skill Pet Hardiness Rank 4
        spellId != 6290 && // Prevents hunter from learning pet skill Pet Hardiness Rank 5
        spellId != 6312 && // Prevents hunter from learning pet skill Pet Aggression Rank 1
        spellId != 6318 && // Prevents hunter from learning pet skill Pet Aggression Rank 2
        spellId != 6319 && // Prevents hunter from learning pet skill Pet Aggression Rank 3
        spellId != 6320 && // Prevents hunter from learning pet skill Pet Aggression Rank 4
        spellId != 6321 && // Prevents hunter from learning pet skill Pet Aggression Rank 5
        spellId != 6329 && // Prevents hunter from learning pet skill Pet Recovery Rank 1
        spellId != 6335 && // Prevents hunter from learning pet skill Pet Recovery Rank 2
        spellId != 6336 && // Prevents hunter from learning pet skill Pet Recovery Rank 3
        spellId != 6337 && // Prevents hunter from learning pet skill Pet Recovery Rank 4
        spellId != 6338 && // Prevents hunter from learning pet skill Pet Recovery Rank 5
        spellId != 6448 && // Prevents hunter from learning pet skill Pet Resistance Rank 1
        spellId != 6450 && // Prevents hunter from learning pet skill Pet Resistance Rank 2
        spellId != 6451 && // Prevents hunter from learning pet skill Pet Resistance Rank 3
        spellId != 6452 && // Prevents hunter from learning pet skill Pet Resistance Rank 4
        spellId != 6453 && // Prevents hunter from learning pet skill Pet Resistance Rank 5
        // Paladin
        spellId != 1973; // Prevents Paladins from learning zzOldHip Shot III.
#elif MANGOSBOT_ONE
    isSpellValid =
        // Paladin
        spellId != 10321 &&       // Prevents Paladin from learning judgment training spell.   
        // Hunter
        spellId != 530;     // Prevents hunter from learning Charm (Possess) (Spell is attached to a pet trainer)
#elif MANGOSBOT_TWO
    isSpellValid =
        // Rogue
        spellId != 1785 && // Rogue Stealth no longer has ranks so remove learning ranks 2-4
        spellId != 1786 && // Rogue Stealth no longer has ranks so remove learning ranks 2-4
        spellId != 1787 && // Rogue Stealth no longer has ranks so remove learning ranks 2-4
        // Druid
        spellId != 6783 && // Druid Prowl no longer has ranks so remove learning ranks 2-3
        spellId != 9913 && // Druid Prowl no longer has ranks so remove learning ranks 2-3
        // DK
        spellId != 51426 && // DK Pestilence doesn't have ranks
        spellId != 51427 && // DK Pestilence doesn't have ranks
        spellId != 51428 && // DK Pestilence doesn't have ranks
        spellId != 51429 && // DK Pestilence doesn't have ranks
        spellId != 49913 && // DK Strangulate doesn't have ranks
        spellId != 49914 && // DK Strangulate doesn't have ranks
        spellId != 49915 && // DK Strangulate doesn't have ranks
        spellId != 49916 && // DK Strangulate doesn't have ranks
        // Mage
        spellId != 526 &&   // Prevents mage from learning shaman Cure Toxins
        spellId != 52127 && // Prevents mage from learning shaman Water Shield Rank 1
        spellId != 52129 && // Prevents mage from learning shaman Water Shield Rank 2
        spellId != 52131 && // Prevents mage from learning shaman Water Shield Rank 3
        spellId != 52134 && // Prevents mage from learning shaman Water Shield Rank 4
        spellId != 52136 && // Prevents mage from learning shaman Water Shield Rank 5
        spellId != 52138 && // Prevents mage from learning shaman Water Shield Rank 6
        spellId != 51730 && // Prevents mage from learning shaman Earthliving Weapon 1
        spellId != 51988 && // Prevents mage from learning shaman Earthliving Weapon 2
        spellId != 51991 && // Prevents mage from learning shaman Earthliving Weapon 3
        spellId != 51992 && // Prevents mage from learning shaman Earthliving Weapon 4
        spellId != 51993 && // Prevents mage from learning shaman Earthliving Weapon 5
        spellId != 51994 && // Prevents mage from learning shaman Earthliving Weapon 6
        spellId != 66842 && // Prevents mage from learning shaman Call of the Elements
        spellId != 66843 && // Prevents mage from learning shaman Call of the Ancestors
        spellId != 66844 && // Prevents mage from learning shaman Call of the Spirits
        spellId != 42748 && // Prevents mage from learning shaman Shadow Axe
        spellId != 2894 &&  // Prevents mage from learning shaman Fire Elemental Totem
        spellId != 51505 && // Prevents mage from learning shaman Lave Burst Rank 1
        spellId != 51514;   // Prevents mage from learning shaman Hex
#endif
    return isSpellValid;
}

bool AutoLearnSpellAction::IsTeachingSpellListedAsSpell(uint32 spellId)
{
    bool isTeachingSpellListedAsSpell = false;
#ifdef MANGOSBOT_ZERO
    isTeachingSpellListedAsSpell =
        spellId == 19318 ||    // Touch of weakness Teaching Spell listed as actual spell
        spellId == 2946  ||    // Devouring Plague Teaching Spell listed as actual spell
        spellId == 19325 ||    // Hex Of Weakness Teaching Spell listed as actual spell
        spellId == 19331 ||    // Shadowguard Teaching Spell listed as actual spell
        spellId == 19338 ||    // Desperate Prayer Teaching Spell listed as actual spell
        spellId == 19345 ||    // Feed Back Teaching Spell listed as actual spell
        spellId == 19337 ||    // Fear Ward Teaching Spell listed as actual spell
        spellId == 19357 ||    // Elune's Grace Teaching Spell listed as actual spell
        spellId == 19350;      // Starshards Teaching Spell listed as actual spell
#endif
        return isTeachingSpellListedAsSpell;
}
