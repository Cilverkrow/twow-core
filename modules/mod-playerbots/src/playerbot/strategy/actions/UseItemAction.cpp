
#include "playerbot/playerbot.h"
#include "UseItemAction.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "Database/DBCStore.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/HomeBindArea.h"
#include "CheckMountStateAction.h"
#include "TellLosAction.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "playerbot/strategy/values/ItemCountValue.h"
#include "playerbot/strategy/values/LastSpellCastValue.h"   // twow-repo#333 finding 4: the hearthstone as the last spell cast
#include "playerbot/TravelMgr.h"
#include "playerbot/HomeBindPolicy.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "playerbot/ConsumablesPolicy.h"
#include "playerbot/QuestFeasibilityPolicy.h"
#include "playerbot/QuestScriptCreditPolicy.h"   // AiPlayerbot.QuestScriptCredit: H4 (ACTIVE table GO) and the [QuestScriptCredit] line
#include "playerbot/strategy/triggers/ProfessionUseTriggers.h"

using namespace ai;

constexpr std::string_view LOS_GOS_PARAM = "los gos";

// twow-repo#485 (RosterConsumables.UseReal): the config check first, so the switch off (0) costs nothing.
bool ai::UsesRealConsumables(PlayerbotAI* ai)
{
    return sPlayerbotAIConfig.rosterConsumablesUseReal && IsRosterBotOnItsOwn(ai);
}

namespace
{
    consumables::Kind ConsumableKind(ItemPrototype const* proto)
    {
        return consumables::Classify(ItemUsageValue::IsHealingPotion(proto), ItemUsageValue::IsManaPotion(proto),
            ItemUsageValue::IsBandage(proto) && !ItemUsageValue::IsAntiVenom(proto));
    }

    // [Consumable]: the first use of a kind logs, later ones are counted until the cooldown ran
    // (one line per bot and kind per TraceCooldownSeconds, two value lookups per use, no SQL).
    void TraceRealConsumable(PlayerbotAI* ai, ItemPrototype const* proto)
    {
        if (!sPlayerbotAIConfig.rosterConsumablesTrace)
            return;

        Player* bot = ai->GetBot();
        AiObjectContext* context = ai->GetAiObjectContext();
        consumables::Kind const kind = ConsumableKind(proto);
        std::string const name = consumables::Name(kind);
        std::string const countKey = "consumable uses " + name;
        std::string const timeKey = "consumable trace " + name;

        int const uses = AI_VALUE2(int, "manual int", countKey) + 1;
        time_t const now = time(nullptr);
        if (!consumables::TraceDue(now, AI_VALUE2(time_t, "manual time", timeKey), sPlayerbotAIConfig.rosterConsumablesTraceCooldownSeconds))
        {
            SET_AI_VALUE2(int, "manual int", countKey, uses);
            return;
        }

        SET_AI_VALUE2(int, "manual int", countKey, 0);
        SET_AI_VALUE2(time_t, "manual time", timeKey, now);
        sLog.outBasic("[Consumable] used=%s item=%u hp_pct=%u mana_pct=%u combat=%u uses=%d left=%u bot=%u level=%u",
            name.c_str(), proto->ItemId, uint32(bot->GetHealthPercent()),
            bot->GetMaxPower(POWER_MANA) ? uint32(bot->GetPowerPercent(POWER_MANA)) : 0, bot->IsInCombat() ? 1 : 0,
            uses, bot->GetItemCount(proto->ItemId), bot->GetGUIDLow(), bot->GetLevel());
    }
}

bool ai::UsesRealConsumable(PlayerbotAI* ai, ItemPrototype const* proto)
{
    return proto && sPlayerbotAIConfig.rosterConsumablesUseReal &&
        consumables::UsesReal(true, IsRosterBotOnItsOwn(ai), ConsumableKind(proto));
}

uint32 ai::BestBandageInBags(PlayerbotAI* ai)
{
    Player* bot = ai->GetBot();
    AiObjectContext* context = ai->GetAiObjectContext();
    uint32 best = 0;
    uint32 bestRank = 0;
    uint32 bestLevel = 0;
    for (Item* item : AI_VALUE2(std::list<Item*>, "inventory items", "bandage"))
    {
        ItemPrototype const* proto = item ? item->GetProto() : nullptr;
        if (!proto || !ItemUsageValue::IsBandage(proto) || ItemUsageValue::IsAntiVenom(proto) || bot->CanUseItem(proto) != EQUIP_ERR_OK)
            continue;

        if (!best || proto->RequiredSkillRank > bestRank || (proto->RequiredSkillRank == bestRank && proto->ItemLevel > bestLevel))
        {
            best = proto->ItemId;
            bestRank = proto->RequiredSkillRank;
            bestLevel = proto->ItemLevel;
        }
    }
    return best;
}

SpellCastResult BotUseItemSpell::ForceSpellStart(SpellCastTargets const* targets, Aura* triggeredByAura)
{
    // USE-AFTER-FREE FIX.
    //
    // Original bug: this method pre-queued a `SpellEvent` (lines 37-38 in
    // the prior code) and then called `Prepare()`, which calls
    // `Spell::prepare()`, which queues a SECOND SpellEvent for the same
    // Spell*. When the cast finished, the first SpellEvent's destructor
    // called `m_Spell->Delete()` (frees the Spell). The second SpellEvent
    // remained in the EventProcessor queue with a dangling m_Spell —
    // next tick its Execute() crashed reading m_spellState (offset 0x268)
    // on freed memory.
    //
    // Symptom: ~1-2 min into bot combat with consumable use (Dark Rune
    // mana potion / healthstone / dispel trinket) → ACCESS_VIOLATION READ
    // at +0x268 from a freed Spell. Repro 100% under PageHeap.
    //
    // Fix: drop the manual SpellEvent queue. Let `prepare()` be the sole
    // owner of the Spell + SpellEvent lifecycle. The `m_targets` assignment
    // is kept BEFORE PreCastCheck because lock-check / reagent-check read
    // m_targets. On the failure path we must `Delete()` ourselves since no
    // SpellEvent owns this Spell yet.
    m_targets = *targets;

    if (triggeredByAura)
        m_triggeredByAuraSpell = triggeredByAura->GetSpellProto();

    SpellCastResult result = PreCastCheck();
    bool failed = result != SPELL_CAST_OK;
    if (result == SPELL_FAILED_BAD_TARGETS && OpenLockCheck())
    {
        failed = false;
        m_IsTriggeredSpell = true;
        m_ignoreCastTime = true;
    }

    if (result == SPELL_FAILED_REAGENTS && itemCheats)
    {
        failed = false;
    }

    if (failed)
    {
        SendCastResult(result);
        finish(false);
        // No SpellEvent owns this Spell, so the standard destruction path
        // (~SpellEvent → m_Spell->Delete()) won't fire. Delete ourselves.
        Delete();
        return result;
    }

    // Hand off to Spell::prepare which creates exactly one SpellEvent and
    // becomes the sole owner of this Spell.
    return prepare(*targets, triggeredByAura);
}

bool BotUseItemSpell::OpenLockCheck()
{
    for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        // for effects of spells that have only one target
        switch (m_spellInfo->Effect[i])
        {
#ifndef MANGOSBOT_TWO
            case SPELL_EFFECT_OPEN_LOCK_ITEM:
#endif
            case SPELL_EFFECT_OPEN_LOCK:
            {
                if (m_caster->GetTypeId() != TYPEID_PLAYER) // only players can open locks, gather etc.
                    return false;

                // we need a go target in case of TARGET_GAMEOBJECT (for other targets acceptable GO and items)
                if (m_spellInfo->EffectImplicitTargetA[i] == TARGET_GAMEOBJECT)
                {
                    if (!m_targets.getGOTarget())
                        return false;
                }

                // get the lock entry
                uint32 lockId;
                if (GameObject* go = m_targets.getGOTarget())
                {
                    // In BattleGround players can use only flags and banners
                    if (((Player*)m_caster)->InBattleGround() &&
                        !((Player*)m_caster)->CanUseBattleGroundObject())
                        return false;

                    lockId = go->GetGOInfo()->GetLockId();
                    if (!lockId)
                        return false;

                    // check if its in use only when cast is finished (called from spell::cast() with strict = false)
                    if (go->IsInUse())
                        return false;

                    if (go->HasFlag(GAMEOBJECT_FLAGS, GO_FLAG_IN_USE))
                        return false;

                    // done in client but we need to recheck anyway
                    if (go->GetGOInfo()->CannotBeUsedUnderImmunity() && m_caster->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE))
                        return false;
                }
                else if (Item* item = m_targets.getItemTarget())
                {
                    // not own (trade?)
                    if (item->GetOwner() != m_caster)
                        return false;

                    lockId = item->GetProto()->LockID;

                    // if already unlocked
                    if (!lockId || item->HasFlag(ITEM_FIELD_FLAGS, ITEM_DYNFLAG_UNLOCKED))
                        return false;
                }
                else
                    return false;

                if (!lockId)                                            // possible case for GO and maybe for items.
                    return false;

                // Get LockInfo
                LockEntry const* lockInfo = sLockStore.LookupEntry(lockId);

                if (!lockInfo)
                    return false;

                // check lock compatibility
                SpellEffectIndex effIdx = SpellEffectIndex(i);
                SpellCastResult res = CanOpenLock(effIdx, lockId, m_effectSkillInfo[effIdx].skillId, m_effectSkillInfo[effIdx].reqSkillValue, m_effectSkillInfo[effIdx].skillValue);
                if (res == SPELL_FAILED_BAD_TARGETS)
                    return true;
            }
        }
    }

    return false;
}

bool IsFoodOrDrink(const ItemPrototype* proto, uint32 spellCategory)
{
    return proto->Class == ITEM_CLASS_CONSUMABLE &&
           (proto->SubClass == ITEM_SUBCLASS_FOOD || proto->SubClass == ITEM_SUBCLASS_CONSUMABLE) &&
           proto->Spells[0].SpellCategory == spellCategory;
}

bool IsFood(const ItemPrototype* proto)
{
    return IsFoodOrDrink(proto, 11);
}

bool IsDrink(const ItemPrototype* proto)
{
    return IsFoodOrDrink(proto, 59);
}

bool IsTargetValidForItemUse(uint32 itemID, Unit* target)
{
    ItemRequiredTargetMapBounds bounds = sObjectMgr.GetItemRequiredTargetMapBounds(itemID);
    if (bounds.first == bounds.second)
    {
        return true;
    }

    if (target)
    {
        for (ItemRequiredTargetMap::const_iterator itr = bounds.first; itr != bounds.second; ++itr)
        {
            if (itr->second.IsFitToRequirements(target))
            {
                return true;
            }
        }
    }

    return false;
}

bool RequiresItemToUse(const ItemPrototype* itemProto, PlayerbotAI* ai, Player* bot)
{
    // If no item cheat
    if (!ai->HasCheat(BotCheatMask::item))
        return true;

    // twow-repo#485 (RosterConsumables.UseReal): bandages and potions of a roster bot on its own
    // are used from the bags and consumed, the item cheat notwithstanding.
    if (UsesRealConsumable(ai, itemProto))
        return true;

    // Exception items                                 Jujus                                            Holy water    
    const std::unordered_set<uint32> itemExceptions = { 12450, 12451, 12455, 12457, 12458, 12459, 12460, 13180, 7189 };
    if (itemExceptions.find(itemProto->ItemId) != itemExceptions.end())
        return false;

    // Required items                                  Hearthstone, Scourgestone
    const std::unordered_set<uint32> itemsRequired = { 6948, 40582 };
    if (itemsRequired.find(itemProto->ItemId) != itemsRequired.end())
        return true;

    // If item must be equipped
    if (itemProto->InventoryType != INVTYPE_NON_EQUIP)
        return true;

    // If item starts quest
    if (itemProto->StartQuest > 0)
        return true;

    // Quest related items
    if (itemProto->Class == ITEM_CLASS_QUEST)
        return true;

#ifndef MANGOSBOT_ZERO
    // If item is a gem
    if (itemProto->Class == ITEM_CLASS_GEM)
        return true;
#endif

    return false;
}

bool UseAction::Execute(Event& event)
{
    Player* requester = event.getOwner();
    std::string useName = event.getParam();

    if (useName.empty())
    {
        useName = getQualifier();
    }

    if (useName.empty())
    {
        useName = name;
    }

    MakeVerbose(requester != nullptr);

    uint32 itemID = 0;
    Item* targetItem = nullptr;
    GameObject* targetGameObject = nullptr;

    if (useName == "go")
    {
        float closest = 9999.0f;
        std::list<ObjectGuid> nearestGOs = AI_VALUE(std::list<ObjectGuid>, "nearest game objects no los");
        for (const ObjectGuid& goGUID : nearestGOs)
        {
            GameObject* go = ai->GetGameObject(goGUID);
            if (go)
            {
                const float distance = bot->GetDistance(go);
                if (distance < closest)
                {
                    targetGameObject = go;
                    closest = distance;
                }
            }
        }
    }
    else if (useName.find(LOS_GOS_PARAM) == 0)
    {
       std::list<GameObject*> gos;
       std::vector<LosModifierStruct> mods = TellLosAction::ParseLosModifiers(useName.substr(LOS_GOS_PARAM.size()));
       gos = TellLosAction::FilterGameObjects(requester, TellLosAction::GoGuidListToObjList(ai, AI_VALUE(std::list<ObjectGuid>, "nearest game objects no los")), mods);

       for (GameObject* go : gos)
       {
          if (go)
          {
             targetGameObject = go;
             break;
          }
       }
    }
    else
    {
        std::vector<uint32> items = chat->parseItemsUnordered(useName, false);
        if (items.empty())
        {
            std::list<Item*> inventoryItems = AI_VALUE2(std::list<Item*>, "inventory items", useName);
            for (Item* inventoryItem : inventoryItems)
            {
                if (inventoryItem)
                {
                    items.push_back(inventoryItem->GetEntry());
                }
            }
        }

        if (!items.empty())
        {
            itemID = items[0];
            if (items.size() > 1)
            {
                targetItem = bot->GetItemByEntry(items[1]);
            }
        }

        std::list<ObjectGuid> gos = chat->parseGameobjects(useName);
        if (!gos.empty())
        {
            targetGameObject = ai->GetGameObject(*gos.begin());
        }

        // twow-repo#601 cr2-C GO diagnosis (CLI-Deep 26.10.2026): the name search is only the fallback without a game object link, and
        // it matches a name that CONTAINS the text. It ran after the link and tested find() as a bool (true = NOT found), so the
        // nearest unrelated object replaced the linked one: the key path of OpenLootAction ("use <key item> <chest>") cast the Digging
        // Claw (5166) on that object - BAD_TARGETS (lock key item does not fit), Silithid Mound (quest 868) never opened.
        float closest = 9999.0f;
        std::list<ObjectGuid> nearestGOs = targetGameObject ? std::list<ObjectGuid>() : AI_VALUE(std::list<ObjectGuid>, "nearest game objects no los");
        for (const ObjectGuid& goGUID : nearestGOs)
        {
            GameObject* go = ai->GetGameObject(goGUID);
            if (go && std::string(go->GetName()).find(useName) != std::string::npos)
            {
                const float distance = bot->GetDistance(go);
                if (distance < closest)
                {
                    targetGameObject = go;
                    closest = distance;
                }
            }
        }
    }

    if (targetGameObject != nullptr)
    {
        if (itemID != 0)
        {
            return UseItem(requester, itemID, targetGameObject);
        }
        else
        {
            return UseGameObject(requester, event, targetGameObject);
        }
    }
    else
    {
        if (itemID != 0)
        {
            if (targetItem)
            {
                return UseItem(requester, itemID, targetItem);
            }
            else
            {
                Unit* target = nullptr;
                if (requester && ai->HasActivePlayerMaster() && requester->GetSelectionGuid())
                {
                    target = ai->GetUnit(requester->GetSelectionGuid());
                }

                return UseItem(requester, itemID, target);
            }
        }
    }

    ai->TellPlayerNoFacing(requester, "No items or game objects available");
    return false;
}

bool UseAction::UseItem(Player* requester, uint32 itemId, Unit* target)
{
    return UseItemInternal(requester, itemId, target, nullptr, nullptr);
}

bool UseAction::UseItem(Player* requester, uint32 itemId, GameObject* target)
{
    return UseItemInternal(requester, itemId, nullptr, target, nullptr);
}

bool UseAction::UseItem(Player* requester, uint32 itemId, Item* target)
{
    return UseItemInternal(requester, itemId, nullptr, nullptr, target);
}

bool UseAction::UseItemInternal(Player* requester, uint32 itemId, Unit* unit, GameObject* gameObject, Item* item)
{
    // Check for valid item ID
    const ItemPrototype* proto = sObjectMgr.GetItemPrototype(itemId);
    if (!proto)
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = itemId;
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_invalid_item", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        return false;
    }

    if (proto->Flags & ITEM_FLAG_HAS_LOOT)
    {
        std::list<Item*> items = AI_VALUE2(std::list<Item*>, "inventory items", ChatHelper::formatQItem(itemId));
        if (!items.empty())
        {
            return OpenItem(requester, items.front());
        }
    }

    // If bot has no item cheat (or other conditions) it needs to own the item to cast
    Item* itemUsed = nullptr;
    if (RequiresItemToUse(proto, ai, bot))
    {
        std::list<Item*> items = AI_VALUE2(std::list<Item*>, "inventory items", ChatHelper::formatQItem(itemId));
        if (!items.empty())
        {
            itemUsed = items.front();
        }
        else
        {
            if (verbose)
            {
                std::map<std::string, std::string> replyArgs;
                replyArgs["%item"] = ChatHelper::formatItem(proto);
                ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_item_not_owned", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            }

            return false;
        }
    }

    // Check for items that give quests on use (must have item in inventory)
    if (proto->StartQuest > 0)
    {
        return UseQuestGiverItem(requester, itemUsed);
    }

#ifndef MANGOSBOT_ZERO
    // Check for gem items
    if (proto->Class == ITEM_CLASS_GEM)
    {
        return UseGemItem(requester, item, itemUsed, true);
    }
#endif

    // Check for item equipped, skip exceptions listed in RequiresItemToUse
    if (proto->InventoryType != INVTYPE_NON_EQUIP && itemUsed && !itemUsed->IsEquipped())
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = chat->formatItem(proto);
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_item_error", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        return false;
    }

    // Check for item usable
    InventoryResult invResult = bot->CanUseItem(proto);
    if (invResult != EQUIP_ERR_OK)
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = chat->formatItem(proto);
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_item_error", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        return false;
    }

    // Check for trade
    if (itemUsed && itemUsed->IsInTrade())
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = chat->formatItem(proto);
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_item_error", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        return false;
    }

    // Check for item cooldown
    if (HasItemCooldown(itemId))
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = chat->formatItem(proto);
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_item_cooldown", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        return false;
    }

    Unit* unitTarget = nullptr;
    Item* itemTarget = nullptr;
    GameObject* gameObjectTarget = nullptr;

    uint8 successCasts = 0;
    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        // No spell
        const auto& spellData = proto->Spells[i];
        if (!spellData.SpellId)
        {
            continue;
        }

        // Wrong triggering type
#ifdef MANGOSBOT_ZERO
        if (spellData.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE && spellData.SpellTrigger != ITEM_SPELLTRIGGER_ON_NO_DELAY_USE)
#else
        if (spellData.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
#endif
        {
            continue;
        }

        const SpellEntry* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellData.SpellId);
        if (!spellInfo)
        {
            continue;
        }

        if (IsNonCombatSpell(spellInfo) && bot->IsInCombat())
        {
            continue;
        }

        // Check if valid targets
        bool validTarget = false;
        SpellCastTargets targets;
        
        // Try to figure out which targets are allowed if the spell doesn't provide it
        uint32 spellTargets = spellInfo->Targets;
        if (spellTargets == 0)
        {
            // Unit target
            if ((spellInfo->EffectImplicitTargetA[0] == TARGET_UNIT || spellInfo->EffectImplicitTargetA[0] == TARGET_UNIT_ENEMY) || // Unit Target
                (proto->Class == ITEM_CLASS_CONSUMABLE && proto->SubClass == ITEM_SUBCLASS_SCROLL) || // Scrolls
                (proto->Class == ITEM_CLASS_TRADE_GOODS && proto->SubClass == ITEM_SUBCLASS_EXPLOSIVES) || // Explosives
                (spellData.SpellCategory == 150) || // First aid
                (spellData.SpellCategory == 831)) // Soulstone 
            {
                spellTargets |= TARGET_FLAG_UNIT;
            }

            // Location target
            if ((spellInfo->EffectImplicitTargetA[0] == TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC) || // Hostile Aoe Spell
                (proto->Class == ITEM_CLASS_TRADE_GOODS && proto->SubClass == ITEM_SUBCLASS_EXPLOSIVES)) // Explosives
            {
                spellTargets |= TARGET_FLAG_DEST_LOCATION;
            }

            // No target
            if (spellTargets == 0 && 
                (spellInfo->EffectImplicitTargetA[0] == TARGET_NONE || // No target
                 spellInfo->EffectImplicitTargetA[0] == TARGET_UNIT_CASTER)) // Self Target
            {
                validTarget = true;
            }
        }

        if (spellTargets & TARGET_FLAG_DEST_LOCATION)
        {
            if (unit)
            {
                unitTarget = unit;
                targets.setDestination(unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ());
                validTarget = true;
            }
            else if (gameObject && gameObject->IsSpawned())
            {
                gameObjectTarget = gameObject;
                targets.setDestination(gameObject->GetPositionX(), gameObject->GetPositionY(), gameObject->GetPositionZ());
                validTarget = true;
            }
        }
        
        if (spellTargets & TARGET_FLAG_UNIT && !validTarget)
        {
            if (unit && IsTargetValidForItemUse(itemId, unit))
            {
                unitTarget = unit;
                targets.setUnitTarget(unit);
                validTarget = true;
            }
        }
        
        if ((spellTargets & TARGET_FLAG_GAMEOBJECT || spellTargets & TARGET_FLAG_LOCKED) && !validTarget)
        {
            if (gameObject && gameObject->IsSpawned())
            {
                gameObjectTarget = gameObject;
                targets.setGOTarget(gameObject);
                targets.m_targetMask = TARGET_FLAG_GAMEOBJECT;
                validTarget = true;
            }
        }

        if (spellTargets & TARGET_FLAG_ITEM && !validTarget)
        {
            if (item)
            {
                itemTarget = item;
                targets.setItemTarget(item);
                validTarget = true;
            }
            else
            {
                // Try to figure out the item target
                Item* itemForSpell = AI_VALUE2(Item*, "item for spell", spellInfo->Id);
                if (itemForSpell)
                {
                    if (!itemForSpell->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
                    {
                        validTarget = true;
                        itemTarget = itemForSpell;

                        if (bot->GetTrader())
                        {
                            targets.setTradeItemTarget(bot);
                        }
                        else
                        {
                            targets.setItemTarget(itemForSpell);
                        }
                    }
                }
            }
        }
        
        if (!validTarget)
        {
            targets.setUnitTarget(bot);
            targets.m_targetMask = TARGET_FLAG_SELF;
            validTarget = true;
        }

        if (validTarget)
        {
            // Validate spellInfo is a proper sSpellTemplate entry before constructing (mirrors MANGOS_ASSERT in Spell::Spell)
            if (!spellInfo || spellInfo != sSpellTemplate.LookupEntry<SpellEntry>(spellInfo->Id))
            {
                continue;
            }

            // Use triggered flag only for items with many spell casts and for not first cast
            BotUseItemSpell* spell = new BotUseItemSpell(bot, spellInfo, (successCasts > 0) ? TRIGGERED_OLD_TRIGGERED : TRIGGERED_NONE);
            spell->m_clientCast = true;
            
#ifdef MANGOSBOT_ONE
            // used in item_template.spell_2 with spell_id with SPELL_GENERIC_LEARN in spell_1
            if (spellInfo->Id == SPELL_ID_GENERIC_LEARN && proto->Spells[1].SpellTrigger == ITEM_SPELLTRIGGER_LEARN_SPELL_ID)
                spell->m_currentBasePoints[EFFECT_INDEX_0] = proto->Spells[1].SpellId; 
#endif
#ifdef MANGOSBOT_TWO
            // used in item_template.spell_2 with spell_id with SPELL_GENERIC_LEARN in spell_1
            if ((spellInfo->Id == SPELL_ID_GENERIC_LEARN
                || spellInfo->Id == SPELL_ID_GENERIC_LEARN_PET) && proto->Spells[1].SpellTrigger == ITEM_SPELLTRIGGER_LEARN_SPELL_ID)
                spell->m_currentBasePoints[EFFECT_INDEX_0] = proto->Spells[1].SpellId;
#endif

            // Spend the item if used in the spell
            if (itemUsed)
            {
                spell->SetCastItem(itemUsed);
                itemUsed->SetUsedInSpell(true);
            }

            // Stop the movement for casted items
            const bool isCastedSpell = spell->GetCastedTime() > 0 || IsChanneledSpell(spellInfo);
            if (isCastedSpell)
            {
                ai->StopMoving();
            }

            const SpellCastResult result = spell->ForceSpellStart(&targets);

            // Check for using item on trade item
            bool successCast = result == SPELL_CAST_OK;
            if (result == SPELL_FAILED_DONT_REPORT && (targets.m_targetMask & TARGET_FLAG_TRADE_ITEM))
            {
                successCast = true;
            }

            if (successCast)
            {
                if (itemUsed == nullptr && ai->HasCheat(BotCheatMask::item))
                {
                    if (!HasItemCooldown(itemId))
                    {
                        // twow-repo#333 M2 shadow counter, CLI-ROT oil loop (OB-00 06.11.: counter only): the cooldown set
                        // here while the spell is still preparing (an instant is only queued) blocks that very cast.
                        if (sPlayerbotAIConfig.cheatItemTrace)
                        {
                            ai->NoteCheatItem(ai::cheat_item::Site::CheatCdSet);
                            if (spell->getState() == SPELL_STATE_PREPARING)
                                ai->NoteCheatItem(ai::cheat_item::Site::SelfBlocked);
                        }
                        bot->RemoveSpellCooldown(*spellInfo, false);
                        bot->AddCooldown(*spellInfo, proto, false);
                    }
                }

                if (IsFood(proto) || IsDrink(proto))
                {
                    SetDuration(24000);
                }
                else
                {
                    SetDuration(ai->GetSpellCastDuration(spell));
                }

                ++successCasts;
            }
            else
            {
                break;
            }
        }
    }

    // twow-repo#485: [Consumable] for a bandage or potion used from the bags (itemUsed is only
    // compared, not read: the cast may already have consumed it).
    if (successCasts > 0 && itemUsed && UsesRealConsumable(ai, proto))
    {
        TraceRealConsumable(ai, proto);
    }

    // twow-repo#333 M2 shadow counter (CheatItem.Trace, log only): the item cheat cast the item's spell without the item;
    // "use" when the bags held none, "use_had" when they held one the cheat kept.
    if (sPlayerbotAIConfig.cheatItemTrace && successCasts > 0 && !itemUsed && ai->HasCheat(BotCheatMask::item))
        ai->NoteCheatItem(ai::cheat_item::UseSite(bot->GetItemCount(proto->ItemId)));

    if (successCasts > 0)
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%target"] = chat->formatItem(proto);
            std::ostringstream replyStr; replyStr << BOT_TEXT("use_command");

            // Target
            if (itemTarget)
            {
                replyArgs["%item"] = chat->formatItem(itemTarget);
                replyStr << " " << BOT_TEXT("command_target_item");
            }
            else if (unitTarget)
            {
                replyArgs["%unit"] = unitTarget->GetName();
                replyStr << " " << BOT_TEXT("command_target_unit");
            }
            else if (gameObjectTarget)
            {
                replyArgs["%gameobject"] = chat->formatGameobject(gameObjectTarget);
                replyStr << " " << BOT_TEXT("command_target_go");
            }
            else
            {
                replyStr << " " << BOT_TEXT("command_target_self");
            }

            if (itemUsed && proto->Stackable > 1)
            {
                uint32 count = itemUsed->GetCount();
                if (count > 1)
                {
                    replyArgs["%amount"] = count;
                    replyStr << " " << BOT_TEXT("use_command_remaining");
                }
                else
                {
                    replyStr << " " << BOT_TEXT("use_command_last");
                }
            }

            ai->TellPlayerNoFacing(requester, BOT_TEXT2(replyStr.str(), replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        RESET_AI_VALUE2(uint32, "item count", itemId);

        return true;
    }
    else
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = chat->formatItem(proto);
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_item_error", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }
    }

    return false;
}

bool UseAction::UseGameObject(Player* requester, Event& event, GameObject* gameObject)
{
    if (gameObject == nullptr)
    {
        ai->TellPlayerNoFacing(requester, "Invalid game object", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    ObjectGuid guid = gameObject->GetObjectGuid();
    // AiPlayerbot.QuestScriptCredit (bug fix, default 0), H4: a script-credit GO (QuestScriptCreditPolicy.h) whose spawn is in the
    // ACTIVE state (DB state 0; nothing resets a QUESTGIVER object to READY) is usable: the core's use path has no state check
    // (SpellHandler.cpp HandleGameObjectUseOpcode, GameObject::Use -> OnGameObjectUse before the type switch). Spawned and not in use
    // stay required. Key 0 or any other GO: scriptActive is false and the READY gate below is unchanged.
    ai::quest_script_credit::Row const* const scriptRow =
        ai::quest_script_credit::KeyOn(sPlayerbotAIConfig.questScriptCredit) ? ai::quest_script_credit::RowForGo(gameObject->GetEntry()) : nullptr;
    bool const scriptActive = scriptRow && sServerFacade.isSpawned(gameObject) && !gameObject->IsInUse() &&
        gameObject->GetGoState() == GO_STATE_ACTIVE;
    if (!scriptActive && (!sServerFacade.isSpawned(gameObject) || gameObject->IsInUse() || gameObject->GetGoState() != GO_STATE_READY))
    {
        std::ostringstream out; out << "I can't use " << chat->formatGameobject(gameObject);
        ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    if (bot->GetDistance(gameObject) > INTERACTION_DISTANCE)
    {
        std::ostringstream out; out << "I'm too far away from " << chat->formatGameobject(gameObject);
        ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return false;
    }

    if (gameObject->GetGoType() == GAMEOBJECT_TYPE_CHEST)
    {
        SET_AI_VALUE(LootObject, "loot target", LootObject(bot, guid));

        if (ai->DoSpecificAction("open loot", event, true))
        {
            std::ostringstream out; out << "Looting " << chat->formatGameobject(gameObject);
            ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return true;
        }
        else
        {
            std::ostringstream out; out << "Failed to loot " << chat->formatGameobject(gameObject);
            ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return false;
        }
    }
    else if(gameObject->GetGoType() == GAMEOBJECT_TYPE_DOOR)
    {
        uint32 lockId = gameObject->GetGOInfo()->GetLockId();
        LockEntry const* lockInfo = sLockStore.LookupEntry(lockId);
        if (lockInfo)
        {
            uint32 keyRequired = 0;
            auto CanOpenLock = [&](const SpellEntry* pSpellInfo, GameObject* go) -> bool
            {
                if (!pSpellInfo)
                    return false;

                for (int effIndex = 0; effIndex <= EFFECT_INDEX_2; effIndex++)
                {
                    if (pSpellInfo->Effect[effIndex] != SPELL_EFFECT_OPEN_LOCK && pSpellInfo->Effect[effIndex] != SPELL_EFFECT_SKINNING)
                        return false;

                    for (int j = 0; j < 8; ++j)
                    {
                        if (lockInfo->Type[j] == LOCK_KEY_ITEM)
                        {
                            keyRequired = lockInfo->Index[j];
                        }
                        else if (lockInfo->Type[j] == LOCK_KEY_SKILL)
                        {
                            if (uint32(pSpellInfo->EffectMiscValue[effIndex]) != lockInfo->Index[j])
                            {
                                continue;
                            }

                            uint32 skillId = SkillByLockType(LockType(lockInfo->Index[j]));
                            if (skillId == SKILL_NONE)
                            {
                                continue;
                            }

                            uint32 skillValue = bot->GetSkillValue(skillId);
                            uint32 reqSkillValue = lockInfo->Skill[j];
                            if (skillValue >= reqSkillValue || !reqSkillValue)
                            {
                                return true;
                            }
                        }
                    }
                }

                return false;
            };

            // Find a spell that can open the door
            uint32 spellId = 0;
            for (PlayerSpellMap::iterator itr = bot->GetSpellMap().begin(); itr != bot->GetSpellMap().end(); ++itr)
            {
                uint32 possibleSpellId = itr->first;
                if (itr->second.state == PLAYERSPELL_REMOVED || itr->second.disabled || IsPassiveSpell(possibleSpellId))
                    continue;

                if (CanOpenLock(sServerFacade.LookupSpellInfo(possibleSpellId), gameObject))
                {
                    spellId = possibleSpellId;
                    break;
                }
            }

            if (spellId)
            {
                uint32 spellDuration = sPlayerbotAIConfig.globalCoolDown;
                if (ai->CastSpell(spellId, gameObject, nullptr, true, &spellDuration))
                {
                    std::ostringstream out; out << "Opening " << chat->formatGameobject(gameObject);
                    ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
                    SetDuration(spellDuration);
                    return true;
                }
            }
            else if (keyRequired > 0)
            {
                std::list<Item*> items = AI_VALUE2(std::list<Item*>, "inventory items", chat->formatQItem(keyRequired));
                if (!items.empty())
                {
                    gameObject->Use(bot);
                    std::ostringstream out; out << "Opening " << chat->formatGameobject(gameObject);
                    ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
                    return true;
                }
            }

            std::ostringstream out; out << "I can't open " << chat->formatGameobject(gameObject);
            ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            return false;
        }
    }
    else if (gameObject->GetGoType() == GAMEOBJECT_TYPE_QUESTGIVER)
    {
        if (gameObject->ActivateToQuest(bot))
        {
            Event event("use game object", gameObject->GetObjectGuid(), bot);
            ai->DoSpecificAction("talk to quest giver", event, true);
        }
    }

    // AiPlayerbot.QuestScriptCredit: proof of effect for a script-credit GO. The use counter (the cap of RpgUseAction::isUseful and
    // the H3 target) counts every use; the raw quest status map before and after the synchronous use (UseGameObjectDirect ->
    // HandleGameObjectUseOpcode -> GameObject::Use -> pGOHello -> KilledMonster) gives result=credit|no_effect. core_range = the core's
    // own range test, which differs from the bot's gate above (a silent drop in the handler shows as no_effect core_range=0).
    ai::quest_script_credit::UseFacts scriptFacts;
    if (scriptRow)
    {
        std::string const usesKey = ai::quest_script_credit::UsesQualifier(*scriptRow);
        scriptFacts.uses = uint32(std::max(0, AI_VALUE2(int, "manual int", usesKey))) + 1;
        SET_AI_VALUE2(int, "manual int", usesKey, int(scriptFacts.uses));
        scriptFacts.guid = bot->GetGUIDLow();
        scriptFacts.level = bot->GetLevel();
        scriptFacts.quest = scriptRow->quest;
        scriptFacts.objective = scriptRow->objective;
        scriptFacts.go = scriptRow->go;
        scriptFacts.goGuid = gameObject->GetGUIDLow();
        scriptFacts.dist = bot->GetDistance(gameObject);
        scriptFacts.coreRange = gameObject->IsAtInteractDistance(bot);
        scriptFacts.goState = uint32(gameObject->GetGoState());
        scriptFacts.reasserts = AI_VALUE(TravelTarget*, "travel target")->GetQuestScriptReasserts();
        auto const& before = bot->getQuestStatusMap();
        auto const it = before.find(scriptRow->quest);
        if (it != before.end())
        {
            scriptFacts.statusBefore = uint32(it->second.m_status);
            scriptFacts.countBefore = it->second.m_creatureOrGOcount[scriptRow->objective];
        }
    }

    ai->UseGameObjectDirect(guid);   // Hotfix 8.8 (#474)

    if (scriptRow)
    {
        auto const& after = bot->getQuestStatusMap();
        auto const it = after.find(scriptRow->quest);
        if (it != after.end())
        {
            scriptFacts.statusAfter = uint32(it->second.m_status);
            scriptFacts.countAfter = it->second.m_creatureOrGOcount[scriptRow->objective];
        }
        sLog.outBasic("%s", ai::quest_script_credit::FormatUseLine(scriptFacts).c_str());
        // A credit clears the counter (review QSC-2): the cap bounds failed uses, a re-taken quest starts again.
        if (ai::quest_script_credit::Credited(scriptFacts))
            SET_AI_VALUE2(int, "manual int", ai::quest_script_credit::UsesQualifier(*scriptRow), 0);
    }
    
    std::ostringstream out; out << "Using " << chat->formatGameobject(gameObject);
    ai->TellPlayerNoFacing(requester, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}

bool UseAction::UseQuestGiverItem(Player* requester, Item* item)
{
    if (!item)
        return false;

    const ItemPrototype* proto = item->GetProto();
    if (!proto || !proto->StartQuest)
        return false;

    const Quest* quest = sObjectMgr.GetQuestTemplate(proto->StartQuest);
    if (!quest)
        return false;

    if (!bot->CanTakeQuest(quest, false))
        return false;

    if (item->GetOwnerGuid() != bot->GetObjectGuid())
        return false;

    if (!bot->HasItemCount(proto->ItemId, 1))
        return false;

    Item* validItem = bot->GetItemByGuid(item->GetObjectGuid());
    if (!validItem || validItem != item)
        return false;

    if (!bot->CanAddQuest(quest, true))
        return false;

    bot->AddQuest(quest, nullptr);

    if (bot->CanCompleteQuest(quest->GetQuestId()))
        bot->CompleteQuest(quest->GetQuestId());

    bot->DestroyItemCount(proto->ItemId, 1, true);

    if (verbose)
    {
        std::map<std::string, std::string> replyArgs;
        replyArgs["%quest"] = chat->formatQuest(quest);
        ai->TellPlayerNoFacing(requester, BOT_TEXT2("quest_accepted", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    }

    return true;
}

bool UseAction::OpenItem(Player* requester, Item* item)
{
    if (!item)
        return false;

    uint32 spellId = 0;
    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        if (item->GetProto()->Spells[i].SpellId > 0)
        {
            spellId = item->GetProto()->Spells[i].SpellId;
            break;
        }
    }

    if (spellId)
        return false;

    if (!(item->GetProto()->Flags & ITEM_FLAG_HAS_LOOT))
        return false;

        // Open quest item in inventory, containing related items (e.g Gnarlpine necklace, containing Tallonkai's Jewel)
        std::unique_ptr<WorldPacket> packet(new WorldPacket(CMSG_OPEN_ITEM, 2));
        *packet << item->GetBagSlot();
        *packet << item->GetSlot();
        // Hotfix 8.9 (twow-repo#474): a queued packet is never processed for a bot session, so
        // quest containers were never opened. The caller returns right after, the item is not
        // touched again, so the handler is called directly.
        ai->GetItemUseTrace().OnOpen(uint32(time(nullptr)));
        bot->GetSession()->HandleOpenItemOpcode(*packet);
        return true;
}


bool UseAction::HasItemCooldown(uint32 itemId) const
{
    const ItemPrototype* proto = sObjectMgr.GetItemPrototype(itemId);
    if (proto)
    {
        uint32 spellId = 0;
        for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        {
            if (proto->Spells[i].SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
            {
                continue;
            }

            if (proto->Spells[i].SpellId > 0)
            {
                if (!sServerFacade.IsSpellReady(bot, proto->Spells[i].SpellId))
                    return true;

                if (!sServerFacade.IsSpellReady(bot, proto->Spells[i].SpellId, itemId))
                    return true;
            }
        }
    }

    return false;
}

#ifndef MANGOSBOT_ZERO
bool UseAction::UseGemItem(Player* requester, Item* item, Item* gem, bool replace)
{
    if (!item || !gem)
    {
        return false;
    }

    WorldPacket* const packet = new WorldPacket(CMSG_SOCKET_GEMS);
    *packet << item->GetObjectGuid();

    bool fits = false;
    for (uint32 enchant_slot = SOCK_ENCHANTMENT_SLOT; enchant_slot < SOCK_ENCHANTMENT_SLOT + MAX_GEM_SOCKETS; ++enchant_slot)
    {
        uint8 SocketColor = item->GetProto()->Socket[enchant_slot - SOCK_ENCHANTMENT_SLOT].Color;
        GemPropertiesEntry const* gemProperty = sGemPropertiesStore.LookupEntry(gem->GetProto()->GemProperties);
        if (gemProperty && (gemProperty->color & SocketColor))
        {
            if (fits)
            {
                *packet << ObjectGuid();
                continue;
            }

            uint32 enchant_id = item->GetEnchantmentId(EnchantmentSlot(enchant_slot));
            if (!enchant_id)
            {
                *packet << gem->GetObjectGuid();
                fits = true;
                continue;
            }

            SpellItemEnchantmentEntry const* enchantEntry = sSpellItemEnchantmentStore.LookupEntry(enchant_id);
            if (!enchantEntry || !enchantEntry->GemID)
            {
                *packet << gem->GetObjectGuid();
                fits = true;
                continue;
            }

            if (replace && enchantEntry->GemID != gem->GetProto()->ItemId)
            {
                *packet << gem->GetObjectGuid();
                fits = true;
                continue;
            }
        }

        *packet << ObjectGuid();
    }

    if (fits)
    {
        if (verbose)
        {
            std::map<std::string, std::string> replyArgs;
            replyArgs["%item"] = chat->formatItem(item);
            replyArgs["%gem"] = chat->formatItem(gem);
            ai->TellPlayerNoFacing(requester, BOT_TEXT2("use_command_socket", replyArgs), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        bot->GetSession()->HandleSocketOpcode(*packet);

        return true;
    }
    else
    {
        if (verbose)
        {
            ai->TellPlayerNoFacing(requester, BOT_TEXT("use_command_socket_error"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }

        return false;
    }
}
#endif

bool UseItemIdAction::Execute(Event& event)
{
    Player* requester = event.getOwner();
    MakeVerbose(requester != nullptr);

    uint32 itemId = 0;
    Unit* unitTarget = nullptr;
    GameObject* gameObjectTarget = nullptr;

    if (getQualifier().empty())
    {
        itemId = GetItemId();
        unitTarget = GetTarget();
        std::string params = event.getParam();
        std::list<ObjectGuid> gos = chat->parseGameobjects(params);
        if (!gos.empty())
        {
            gameObjectTarget = ai->GetGameObject(*gos.begin());
        }
    }
    else
    {
        std::vector<std::string> params = getMultiQualifiers(getQualifier(), ",");
        itemId = stoi(params[0]);
        if (params.size() > 1)
        {
            std::list<GuidPosition> guidPs = AI_VALUE(std::list<GuidPosition>, params[1]);
            if (!guidPs.empty())
            {
                GuidPosition guidP = *guidPs.begin();
                if (guidP.IsGameObject())
                {
                    gameObjectTarget = guidP.GetGameObject(bot->GetInstanceId());
                }
                else
                {
                    unitTarget = guidP.GetUnit(bot->GetInstanceId());
                }
            }
        }
    }

    if (gameObjectTarget)
    {
        return UseItem(requester, itemId, gameObjectTarget);
    }
    else
    {
        return UseItem(requester, itemId, unitTarget);
    }
}

bool UseItemIdAction::isPossible()
{
    uint32 itemId = GetItemId();
    if (!itemId)
        return false;

    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);
    if (!proto)
        return false;

    if (HasItemCooldown(itemId))
        return false;

        // twow-repo#485: under RosterConsumables.UseReal a bandage or potion must be in the bags.
        if ((!ai->HasCheat(BotCheatMask::item) || UsesRealConsumable(ai, proto)) && !bot->HasItemCount(itemId, 1))
        return false;


    uint32 spellCount = 0;

    for (int i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        _Spell const& spellData = proto->Spells[i];

        // no spell
        if (!spellData.SpellId)
            continue;

        // wrong triggering type
#ifdef MANGOSBOT_ZERO
        if (spellData.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE && spellData.SpellTrigger != ITEM_SPELLTRIGGER_ON_NO_DELAY_USE)
#else
        if (spellData.SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
#endif
            continue;

        SpellEntry const* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellData.SpellId);
        if (!spellInfo)
        {
            continue;
        }

        spellCount++;        
    }

    return spellCount;
}

bool UseItemIdAction::isUseful()
{
    if (!getQualifier().empty() && (getMultiQualifierStr(getQualifier(), 0, ",").find_first_not_of("0123456789") != std::string::npos))
    {
        sLog.outError("UseItemIdAction::isUseful with qualifier %s, should be number.", getQualifier().c_str());
        return false;
    }

    const ItemPrototype* proto = sObjectMgr.GetItemPrototype(GetItemId());
    if (proto)
    {
        std::set<uint32>& skipSpells = AI_VALUE(std::set<uint32>&, "skip spells list");
        if(!skipSpells.empty())
        {
            for (int i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
            {
                const _Spell& spellData = proto->Spells[i];
                if (spellData.SpellId)
                {
                    if (skipSpells.find(spellData.SpellId) != skipSpells.end())
                    {
                        return false;
                    }
                }
            }
        }

        return true;
    }

    return false;
}

bool UsePotionAction::isUseful()
{
    if (!UseItemIdAction::isUseful() || !AI_VALUE2(bool, "combat", "self target"))
        return false;

    // twow-repo#485 (RosterConsumables.UseReal): HealingPotionPct / ManaPotionPct, 100 = the trigger alone.
    if (!UsesRealConsumables(ai))
        return true;

    if (effect == SPELL_EFFECT_HEAL)
        return consumables::AtOrBelow(bot->GetHealthPercent(), sPlayerbotAIConfig.rosterConsumablesHealingPotionPct);

    if (effect == SPELL_EFFECT_ENERGIZE)
        return consumables::AtOrBelow(bot->GetPowerPercent(POWER_MANA), sPlayerbotAIConfig.rosterConsumablesManaPotionPct);

    return true;
}

bool UseSpellItemAction::isUseful()
{
   return AI_VALUE2(bool, "spell cast useful", getName());
}

bool UseHearthStoneAction::Execute(Event& event)
{
    if (bot->IsMoving())
    {
        ai->StopMoving();
    }

    if (AI_VALUE2(uint32, "current mount speed", "self target"))
    {
        if (bot->IsFlying() && WorldPosition(bot).currentHeight() > 10.0f)
            return false;

        ai->Unmount();
    }

    ai->RemoveShapeshift();

    if (!bot->HasItemCount(6948, 1)) //Hearthstone
    {
        if (!bot->HasItemCount(40582, 1)) //Scourgestone
            return false;

        event = Event(event.getSource(), "scourgestone");
    }

    const bool used = UseAction::Execute(event);
    if (used)
    {
        sPlayerbotAIConfig.logEvent(ai, "UseHearthStoneAction", event.getParam(), event.getSource());
        RESET_AI_VALUE(bool, "combat::self target");
        RESET_AI_VALUE(WorldPosition, "current position");
        // A3 R9 / R2 wiring pair R9-2 (twow-repo#575): the hearth label for the jump at the end of the cast (one site for every
        // hearthstone caller); the teleport ack confirms it (ReplanWirePolicy.h).
        ai->SetLastRelocSource(ai::replan::RelocSource::Hearth);

        // twow-repo#333 finding 4 (TeleportCastPolicy.h): the callers hold the AI for the cast. Recorded as the last spell cast,
        // an interrupted or failed hearthstone (SMSG_SPELL_FAILURE -> PlayerbotAI::SpellInterrupted) ends that hold at once,
        // as for every spell cast through PlayerbotAI::CastSpell; the item path did not record it.
        if (Spell* const spell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL))
            AI_VALUE(LastSpellCast&, "last spell cast").Set(spell->m_spellInfo->Id, bot->GetObjectGuid(), time(nullptr));
    }

    return used;
}

bool UseHearthStoneAction::isUseful() 
{
    uint32 spellId = 8690;
    if (!bot->HasItemCount(6948, 1)) //Hearthstone
    {
        if (!bot->HasItemCount(40582, 1)) //Scourgestone
            return false;

        spellId = 54403;
    }

    if (!ai->HasActivePlayerMaster() && ai->IsGroupLeader()) //Only hearthstone if entire group can use it.
    {
        if (AI_VALUE2(bool, "group or", "not::spell ready::" + std::to_string(spellId)))
            return false;
    }
    else if (!AI_VALUE2(bool, "spell ready", spellId))
        return false;

    if (bot->InBattleGround())
        return false;

    Player* master = ai->GetMaster();

    //Do not HS in dungeons when master is inside the dungeon or dead.
    if (master && master != bot && !WorldPosition(bot).isOverworld() && (bot->GetMapId() == master->GetMapId() || !master->IsAlive()))
        return false;

    if (bot->IsFlying() && WorldPosition(bot).currentHeight() > 10.0f)
        return false;

    // #307: a roster bot does not hearth into a zone far above its level (e.g.
    // a level 3 bot bound in Southshore). "unstuck" then falls back to repop,
    // which returns it to its level-appropriate start.
    if (sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))
    {
        WorldPosition const bind = AI_VALUE(WorldPosition, "home bind");
        // Real area level (Lakeshire 15), not the zone row (Redridge 0).
        if (homebind::IsZoneClearlyAboveLevel(uint32(std::max<int32>(0, ai::home_bind::AreaLevel(bot, bind))), bot->GetLevel()))   // twow-repo#596 D
            return false;
    }

    return true;
}

bool UseRandomRecipeAction::isUseful()
{
   return !bot->IsInCombat() && !bot->InBattleGround();
}

bool UseRandomRecipeAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();

    std::list<Item*> recipes = AI_VALUE2(std::list<Item*>, "inventory items", "recipe"); 

    std::string recipeName = "";
    for (auto& recipe : recipes)
    {
        if (bot->HasSpell(ItemUsageValue::GetRecipeSpell(recipe->GetProto())))
            continue;

        recipeName = chat->formatItem(recipe);
        if (!urand(0, 10))
            break;
    }

    if (recipeName.empty())
        return false;

    if (bot->IsMoving())
    {
        ai->StopMoving();
    }

    Event rEvent = Event(name, recipeName);

    bool didUse = UseAction::Execute(rEvent);

    if (didUse && bot->GetCurrentSpell(CURRENT_GENERIC_SPELL))
        ai->TellPlayerNoFacing(requester, "Learning " + recipeName, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);

    return didUse;
}

bool OpenRandomItemAction::isUseful()
{
    return !bot->IsInCombat() && !ai->HasActivePlayerMaster() && !bot->InBattleGround();
}

bool OpenRandomItemAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();

    std::list<Item*> items = AI_VALUE2(std::list<Item*>, "inventory items", "open");

    std::string itemName = "";
    for (auto& item : items)
    {
        if (!urand(0, 10))
            break;

        itemName = chat->formatItem(item);
    }

    if (itemName.empty())
        return false;

    if (bot->IsMoving())
    {
        ai->StopMoving();
    }

    Event rEvent = Event(name, itemName);

    bool didUse = UseAction::Execute(rEvent);

    if (didUse)
        ai->TellPlayerNoFacing(requester, "Opening " + itemName, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);

    return didUse;
}


bool UseRandomQuestItemAction::isUseful()
{
    return !ai->HasActivePlayerMaster() && !bot->InBattleGround() && !bot->IsTaxiFlying();
}

bool UseRandomQuestItemAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    Unit* unitTarget = nullptr;
    GameObject* goTarget = nullptr;

    std::list<Item*> questItems = AI_VALUE2(std::list<Item*>, "inventory items", "quest");
    if (questItems.empty())
        return false;

    Item* item = nullptr;
    for (uint8 i = 0; i< 5;i++)
    {
        auto itr = questItems.begin();
        std::advance(itr, urand(0, questItems.size()- 1));
        Item* questItem = *itr;

        const ItemPrototype* proto = questItem->GetProto();
        if (proto->StartQuest)
        {
            Quest const* qInfo = sObjectMgr.GetQuestTemplate(proto->StartQuest);
            if (bot->CanTakeQuest(qInfo, false))
            {
                // twow-repo#601 S3a (QuestFeasibility.Enable; off = no change): a roster bot on its own does not start a
                // quest it cannot finish from an item in its bags (path G); the item stays in the bag.
                if (sPlayerbotAIConfig.questFeasibilityEnable && ai->SkipInfeasibleQuest(qInfo, ai::quest_feasibility::Path::Item))
                    continue;
                item = questItem;
                break;
            }
        }
        /*
        uint32 spellId = proto->Spells[0].SpellId;
        if (spellId)
        {
            SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellId);

            std::list<ObjectGuid> npcs = AI_VALUE(std::list<ObjectGuid>, ("nearest npcs"));
            for (auto& npc : npcs)
            {
                Unit* unit = ai->GetUnit(npc);
                if (ai->CanCastSpell(spellId, unit, 0, false))
                {
                    item = questItem;
                    unitTarget = unit;
                    break;
                }
            }

            std::list<ObjectGuid> gos = AI_VALUE(std::list<ObjectGuid>, ("nearest game objects no los"));
            for (auto& go : gos)
            {
                GameObject* gameObject = ai->GetGameObject(go);
                GameObjectInfo const* goInfo = gameObject->GetGOInfo();
                if (!goInfo->GetLockId())
                    continue;

                LockEntry const* lock = sLockStore.LookupEntry(goInfo->GetLockId());

                for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
                {
                    if (!lock->Type[i])
                        continue;
                    if (lock->Type[i] != LOCK_KEY_ITEM)
                        continue;

                    if (lock->Index[i] == proto->ItemId)
                    {
                        item = questItem;
                        goTarget = go;
                        unitTarget = nullptr;
                        break;
                    }
                }               
            }
        }
        */
    }

    bool success = false;
    if (item)
    {
        if (goTarget)
        {
            success = UseItem(requester, item->GetEntry(), goTarget);
        }
        else
        {
            success = UseItem(requester, item->GetEntry(), unitTarget);
        }
    }

    if (success)
    {
        SetDuration(sPlayerbotAIConfig.globalCoolDown);
    }

    return success;
}
