
#include "playerbot/playerbot.h"
#include "QuestValues.h"
#include "SharedValueContext.h"
#include "ItemUsageValue.h"
#include "playerbot/TravelMgr.h"
#include <algorithm>
#include "playerbot/RandomPlayerbotMgr.h"
#include "playerbot/QuestBook.h"   // A3 step 2 K2 (AiPlayerbot.QuestBook): the one level window and the QB5 list
#include "playerbot/LootChancePolicy.h"   // OB-00 08.11.: QuestRelation.GameObjectChanceDrops
#include "playerbot/QuestNeedPolicy.h"   // A3 step 2 H5 (QuestBook.NeedPerObjective): open-objective mask, item link rule, cap
#include "playerbot/EliteQuestPolicy.h"   // WS30-ELITE-QUEST-01: deferred elite entries (rank set, counters)
#include <chrono>
#include "playerbot/RepeatableTurnInPolicy.h"   // twow-repo#716 BOT-16: QuestTurnIn.RepeatableAutoComplete
#include "playerbot/QuestScriptCreditPolicy.h"   // AiPlayerbot.QuestScriptCredit: script-credit GO as quest objective
#include "Formulas.h"
#include "playerbot/strategy/deathknight/DKActions.h"

using namespace ai;

namespace
{
bool UsesQuestFirstProgression(Player const* bot)
{
    return bot && sPlayerbotAIConfig.questFirstProgressionEnabled &&
        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow());
}

uint32 ActiveQuestSlotCount(Player const* bot)
{
    uint32 count = 0;
    for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        if (bot->GetQuestSlotQuestId(slot))
            ++count;
    return count;
}
}


//What kind of a relation does this entry have with this quest.
EntryQuestRelationMap EntryQuestRelationMapValue::Calculate()
{
	EntryQuestRelationMap rMap;

	//Quest givers takers
	QuestObjectMgr* questObjectMgr = (QuestObjectMgr*)&sObjectMgr;

	for (auto [entry, questId] : questObjectMgr->GetCreatureQuestRelationsMap())
		rMap[entry][questId] |= (uint8)TravelDestinationPurpose::QuestGiver;

	for (auto [entry, questId] : questObjectMgr->GetCreatureQuestInvolvedRelationsMap())
		rMap[entry][questId] |= (uint8)TravelDestinationPurpose::QuestTaker;

	for (auto [entry, questId] : questObjectMgr->GetGOQuestRelationsMap())
		rMap[-(int32)entry][questId] |= (uint8)TravelDestinationPurpose::QuestGiver;

	for (auto [entry, questId] : questObjectMgr->GetGOQuestInvolvedRelationsMap())
		rMap[-(int32)entry][questId] |= (uint8)TravelDestinationPurpose::QuestTaker;

	//Quest objectives
	ObjectMgr::QuestMap const& questMap = sObjectMgr.GetQuestTemplates();

	for (auto& [questId, questPtr] : questMap)
	{
		Quest* quest = questPtr.get();

		for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; objective++)
		{
			uint32 relationFlag = 1 << (objective+1);

			//Kill objective
			if (quest->ReqCreatureOrGOId[objective])
				rMap[quest->ReqCreatureOrGOId[objective]][questId] |= relationFlag;

			//Loot objective
			if (quest->ReqItemId[objective])
			{
				uint32 itemId = quest->ReqItemId[objective];
				while (itemId)
				{
					ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);

					if (proto)
					{
						for (auto& entry : GAI_VALUE2(std::list<int32>, "item drop list", itemId))
						{
							std::string chanceQualifier = std::to_string(entry) + " " + std::to_string(itemId);
							// OB-00 08.11.2026: with LootChance.GameObjectEntryFix a game object has its real chance; the lever
							// QuestRelation.GameObjectChanceDrops (default 0) keeps the rule as it was: a game object only through a
							// quest item (LootChancePolicy.h).
							bool const chanceDrops = sPlayerbotAIConfig.questRelationGameObjectChanceDrops != 0;
							if (proto->Class == ITEM_CLASS_QUEST || (ai::loot_chance::AskChance(entry, chanceDrops) && GAI_VALUE2(float, "loot chance", chanceQualifier) > ai::loot_chance::RelationMinChance))
								rMap[entry][questId] |= relationFlag;
						}
					}

					itemId = ItemUsageValue::ItemCreatedFrom(itemId);
				}
			}

			//Buy from vendor objective
			if (quest->ReqItemId[objective])
			{
				for (auto& entry : GAI_VALUE2(std::list<int32>, "item vendor list", quest->ReqItemId[objective]))
					rMap[entry][questId] |= relationFlag;
			}
		}

		//Target entry of source item of quest. 
		if (quest->GetSrcItemId())
		{
			ItemRequiredTargetMapBounds bounds = sObjectMgr.GetItemRequiredTargetMapBounds(quest->GetSrcItemId());

			if (bounds.first != bounds.second) //Add target of source item to second quest objective.
				for (ItemRequiredTargetMap::const_iterator itr = bounds.first; itr != bounds.second; ++itr)
					rMap[itr->second.m_uiTargetEntry][questId] |= (uint8)TravelDestinationPurpose::QuestObjective2;
		}
	}

	//Hard coded:
#ifdef MANGOSBOT_TWO
	rMap[28406][12733] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Death Knight Initiate][Death's Challenge]
	rMap[28605][12680] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Havenshire Stallion][Grand Theft Palomino]
	rMap[28606][12680] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Havenshire Mare][Grand Theft Palomino]
	rMap[28607][12680] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Havenshire Cotl][Grand Theft Palomino]
	rMap[28653][12680] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Salanar the Horseman][Grand Theft Palomino]	

	rMap[28909][12687] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Dark Rider of Acherus][Into the Realm of Shadows]	
	rMap[28782][12687] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Acherus Deathcharger][Into the Realm of Shadows]	
	rMap[29501][12687] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Scourge Gryphon][Into the Realm of Shadows]	
	
	rMap[28577][12678] |= (uint8)TravelDestinationPurpose::QuestObjective2; //[Citizen of Havenshire][If Chaos Drives, Let Suffering Hold The Reins]
	rMap[28576][12678] |= (uint8)TravelDestinationPurpose::QuestObjective2; //[Citizen of Havenshire][If Chaos Drives, Let Suffering Hold The Reins]

	rMap[28658][12698] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Gothic the Harvester][The Gift That Keeps On Giving]	
	rMap[28819][12698] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Scarlet Miner][The Gift That Keeps On Giving]	

	rMap[-190767][12701] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Inconspicuous mine car][Massacre At Light's Point]	
	rMap[28833][12701] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Scarlet Cannon][Massacre At Light's Point]	

	rMap[28941][12722] |= (uint8)TravelDestinationPurpose::QuestObjective2; //[Citizen of New Avalon][Lambs To The Slaughter]
    rMap[28942][12722] |= (uint8)TravelDestinationPurpose::QuestObjective2; //[Citizen of Havenshire][Lambs To The Slaughter]

	rMap[28912][12727] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Koltira Deathweaver][Bloody Breakout]

	rMap[28936][12754] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Scarlet Commander][Ambush At The Overlook]
    rMap[29076][12754] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Scarlet Courier][Ambush At The Overlook]    


	rMap[29102][12779] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[HearthglenCrusader][An End To All Things]    
	rMap[29103][12779] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Tirisfal Crusader][An End To All Things]    
	rMap[29104][12779] |= (uint8)TravelDestinationPurpose::QuestObjective2; //[Scarlet Ballista][An End To All Things]    

	rMap[29173][12801] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Highlord Darion Mograine][The Light of Dawn]    
	rMap[29175][12801] |= (uint8)TravelDestinationPurpose::QuestObjective1; //[Highlord Tirion Fordring][The Light of Dawn]    
	
#endif
	// AiPlayerbot.QuestScriptCredit (bug fix, default 0, restart-only): a script-credit quest's objective is a helper creature with no
	// spawn, so the loop above gives it no travel destination. With the key on, the GO whose script gives the credit becomes the
	// objective (negative entry, as 190767 above), only if the quest template still names the helper; one boot line per row.
	// Key 0: nothing here runs, the map is unchanged.
	if (ai::quest_script_credit::KeyOn(sPlayerbotAIConfig.questScriptCredit))
	{
		for (ai::quest_script_credit::Row const& row : ai::quest_script_credit::kTable)
		{
			Quest const* const quest = sObjectMgr.GetQuestTemplate(row.quest);
			char const* const skip = ai::quest_script_credit::BootSkipReason(quest != nullptr,
				quest && row.objective < QUEST_OBJECTIVES_COUNT ? quest->ReqCreatureOrGOId[row.objective] : 0,
				sObjectMgr.GetCreatureTemplate(row.helper) != nullptr, sObjectMgr.GetGameObjectInfo(row.go) != nullptr, row);
			if (!skip)
				rMap[-int32(row.go)][row.quest] |= ai::quest_script_credit::ObjectiveFlag(row);
			sLog.outBasic("%s", ai::quest_script_credit::FormatBootLine(row, skip).c_str());
		}
	}
	return rMap;
}


//Get all the objective entries for a specific quest.
void FindQuestObjectData::GetObjectiveEntries()
{
	relationMap = GAI_VALUE(EntryQuestRelationMap, "entry quest relation");
}

//Data worker. Checks for a specific creature what quest they are needed for and puts them in the proper place in the quest map.
bool FindQuestObjectData::operator()(CreatureDataPair const& dataPair)
{
	uint32 entry = dataPair.second.creature_id[0];

	for (auto& [questId, flag] : relationMap[entry])
	{
		data[questId][flag][entry].push_back(GuidPosition(&dataPair));
	}

	return false;
}

//GameObject data worker. Checks for a specific gameObject what quest they are needed for and puts them in the proper place in the quest map.
bool FindQuestObjectData::operator()(GameObjectDataPair const& dataPair)
{
	int32 entry = dataPair.second.id * -1;

	for (auto& [questId,flag] : relationMap[entry])
	{
		data[questId][flag][entry].push_back(GuidPosition(&dataPair));
	}

	return false;
}

//Goes past all creatures and gameobjects and creatures the full quest guid map.
questGuidpMap QuestGuidpMapValue::Calculate()
{
	FindQuestObjectData worker;
	sObjectMgr.DoCreatureData(worker);
	sObjectMgr.DoGOData(worker);
	return worker.GetResult();
}

//Selects all questgivers for a specific level (range).
questGiverMap QuestGiversValue::Calculate()
{
	uint32 level = 0;
	std::string q = getQualifier();
	bool hasQualifier = !q.empty();

	if (hasQualifier)
		level = stoi(q);

	questGuidpMap questMap = GAI_VALUE(questGuidpMap, "quest guidp map");

	questGiverMap guidps;

    // This value feeds autonomous travel only. A real-player-directed quest
    // still uses the normal Core hard limit and is not rejected here.
    bool const questFirst = UsesQuestFirstProgression(bot);
    // A3 step 2 K2 (AiPlayerbot.QuestBook, default 0): a bot with an active quest book filters the givers by the book's one level
    // window and the QB5 list; every other bot keeps the quest-first deltas below.
    bool const questBook = ai->ActiveQuestBook() != nullptr;
    if (questFirst && ActiveQuestSlotCount(bot) >= sPlayerbotAIConfig.questFirstProgressionAutonomousLogSoftLimit)
        return guidps;

	for (auto& [questId, questRelationGuidps]: questMap)
	{
		for (auto& entry : questRelationGuidps[(uint8)TravelDestinationPurpose::QuestGiver])
		{
			for (auto& guidp : entry.second)
			{
				if (hasQualifier)
				{
					Quest const* quest = sObjectMgr.GetQuestTemplate(questId);

                    if (quest && questBook)
                    {
                        if (ai::questbook::Excluded(questId) ||
                            ai::questbook::TemplateWindow(quest, level, MaNGOS::XP::GetGrayLevel(level)) != ai::questbook::NoReason::None)
                            continue;
                    }
                    else if (quest && (level < quest->GetMinLevel() ||
                        (int32)level >= quest->GetQuestLevel() +
                            (questFirst ? sPlayerbotAIConfig.questFirstProgressionRejectBelowLevelDelta : 10) ||
                        (questFirst && (int32)quest->GetQuestLevel() >
                            (int32)level + sPlayerbotAIConfig.questFirstProgressionMaxAboveLevelDelta)))
						continue;
				}

				guidps[questId].push_back(guidp);
			}
		}
	}

	return guidps;
}

std::list<GuidPosition> ActiveQuestGiversValue::Calculate()
{
	questGiverMap qGivers = GAI_VALUE2(questGiverMap, "quest givers", bot->GetLevel());

	std::list<GuidPosition> retQuestGivers;

	for (auto& [questId, guidPs] :qGivers)
	{
		Quest const* quest = sObjectMgr.GetQuestTemplate(questId);

		if (!quest || !quest->IsActive())
		{
			continue;
		}

		if (!bot->CanTakeQuest(quest, false))
			continue;

		QuestStatus status = bot->GetQuestStatus(questId);

		if (status != QUEST_STATUS_NONE)
			continue;

		for (auto& guidp : guidPs)
		{
			CreatureInfo const* creatureInfo = guidp.GetCreatureTemplate();

			if (creatureInfo)
			{
				if (!ai->IsFriendlyTo(creatureInfo->Faction))
					continue;
			}

			if (guidp.isDead(bot->GetInstanceId()))
				continue;

			retQuestGivers.push_back(guidp);
		}
	}

	return retQuestGivers;
}

std::list<GuidPosition> ActiveQuestTakersValue::Calculate()
{
	questGuidpMap questMap = GAI_VALUE(questGuidpMap, "quest guidp map");

	std::list<GuidPosition> retQuestTakers;

	QuestStatusMap& questStatusMap = bot->getQuestStatusMap();

	for (auto& [questId, questStatusData]: questStatusMap)
	{
		Quest const* quest = sObjectMgr.GetQuestTemplate(questId);

		if (!quest || !quest->IsActive())
		{
			continue;
		}

		QuestStatus status = questStatusData.m_status;

		if ((status != QUEST_STATUS_COMPLETE || bot->GetQuestRewardStatus(questId)) && (!quest->IsAutoComplete() || !bot->CanTakeQuest(quest, false)))
			continue;

		auto q = questMap.find(questId);

		if (q == questMap.end())
			continue;

		auto qt = q->second.find((uint8)TravelDestinationPurpose::QuestTaker);

		if (qt == q->second.end())
			continue;		

		for (auto& [entry, guidps] : qt->second)
		{
			if (entry > 0)
			{
				CreatureInfo const* info = sObjectMgr.GetCreatureTemplate(entry);

				if (info)
				{
					if (!ai->IsFriendlyTo(info->Faction))
						continue;
				}
			}

			for (auto& guidp : guidps)
			{
				if (guidp.isDead(bot->GetInstanceId()))
					continue;

				retQuestTakers.push_back(guidp);
			}
		}
	}

	return retQuestTakers;
}

std::list<GuidPosition> ActiveQuestObjectivesValue::Calculate()
{
	questGuidpMap questMap = GAI_VALUE(questGuidpMap, "quest guidp map");

	std::list<GuidPosition> retQuestObjectives;

	QuestStatusMap& questStatusMap = bot->getQuestStatusMap();

	for (auto& [questId, questStatusData] : questStatusMap)
	{		
		Quest const* quest = sObjectMgr.GetQuestTemplate(questId);

		if (!quest || !quest->IsActive())
		{
			continue;
		}

		if (questStatusData.m_status != QUEST_STATUS_INCOMPLETE)
			continue;

		for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; objective++)
		{
			if (quest->ReqItemCount[objective])
			{
				uint32  reqCount = quest->ReqItemCount[objective];
				uint32  hasCount = questStatusData.m_itemcount[objective];

				if (!reqCount || hasCount >= reqCount)
					continue;
			}

			if (quest->ReqCreatureOrGOCount[objective])
			{
				uint32 reqCount = quest->ReqCreatureOrGOCount[objective];
				uint32 hasCount = questStatusData.m_creatureOrGOcount[objective];

				if (!reqCount || hasCount >= reqCount)
					continue;
			}

			auto q = questMap.find(questId);

			if (q == questMap.end())
				continue;

			auto qt = q->second.find((uint8)TravelDestinationPurpose(1<<(objective+1)));

			if (qt == q->second.end())
				continue;

			for (auto& entry : qt->second)
			{
				for (auto& guidp : entry.second)
				{
					if (guidp.isDead(bot->GetInstanceId()))
						continue;

					retQuestObjectives.push_back(guidp);
				}
			}
		}
	}

	return retQuestObjectives;
}

bool NeedForQuestValue::Calculate()
{
	if (!Qualified::isValidNumberString(getQualifier()))
		return false;

	int32 entry = stoi(getQualifier());

	// Hotfix 8.33 (twow-repo#544): one shared, sorted list per bot instead of a quest and destination
	// walk per asked entry; the same answer (an entry of a quest with a still needed objective).
	std::vector<int32> const& needed = AI_VALUE(std::vector<int32>, "needed quest entries");
	return std::binary_search(needed.begin(), needed.end(), entry);
}

// A3 step 2 H5 (a): the creature drops an item of an item requirement of the quest that is still open (the global "item drop list",
// the same source as the [QuestNeed] stale check in ChooseTargetActions.cpp).
static bool SourceOfOpenItem(Quest const* quest, QuestStatusData const& status, int32 entry)
{
	for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; objective++)
	{
		if (!quest->ReqItemId[objective] || status.m_itemcount[objective] >= quest->ReqItemCount[objective])
			continue;
		std::list<int32> const dropList = GAI_VALUE2(std::list<int32>, "item drop list", quest->ReqItemId[objective]);
		if (std::find(dropList.begin(), dropList.end(), entry) != dropList.end())
			return true;
	}
	return false;
}

namespace
{
// WS30-ELITE-QUEST-01 (QuestElite.Defer; ultracode review 28.11.): one walk for both sets - E2's deferred entries and the 1b
// pursued entries - from the open objectives' quest destinations, the source "needed quest entries" uses (kill targets AND the
// droppers of open quest items). A bot without an incomplete scope quest walks nothing. Bot thread only.
void EliteEntrySets(PlayerbotAI* ai, Player* bot, std::vector<int32>* deferredOut, std::vector<int32>* pursuedOut)
{
	std::vector<int32> deferred, pursued, keep;
	bool anyScope = false;
	for (auto const& questStatus : bot->getQuestStatusMap())
		if (questStatus.second.m_status == QUEST_STATUS_INCOMPLETE && PlayerbotAI::EliteQuestScope(questStatus.first))
		{
			anyScope = true;
			break;
		}
	if (anyScope)
	{
		const PlayerTravelInfo info(bot);
		for (auto const& questStatus : bot->getQuestStatusMap())
		{
			uint32 const questId = questStatus.first;
			Quest const* const quest = sObjectMgr.GetQuestTemplate(questId);
			QuestStatusData const& status = questStatus.second;
			if (!quest || !quest->IsActive() || status.m_status != QUEST_STATUS_INCOMPLETE)
				continue;
			uint32 openMask = 0;
			for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; ++objective)
				if ((quest->ReqCreatureOrGOCount[objective] && status.m_creatureOrGOcount[objective] < quest->ReqCreatureOrGOCount[objective]) ||
					(quest->ReqItemCount[objective] && status.m_itemcount[objective] < quest->ReqItemCount[objective]))
					openMask |= ai::quest_need::ObjectiveBit(objective);
			if (!openMask)
				continue;
			bool const inScope = PlayerbotAI::EliteQuestScope(questId) != nullptr;
			bool const isDeferred = inScope && ai->EliteQuestDeferred(questId);
			for (auto destination : sTravelMgr.GetDestinations(info, openMask, {int32(questId)}, false, 0))
			{
				int32 const entry = destination->GetEntry();
				CreatureInfo const* const target = entry > 0 ? sObjectMgr.GetCreatureTemplate(uint32(entry)) : nullptr;
				bool const elite = target && ai::elite_quest::EliteRank(target->Rank);
				if (isDeferred)
				{
					if (elite)
						deferred.push_back(entry);
				}
				else
				{
					keep.push_back(entry);
					if (inScope && elite)
						pursued.push_back(entry);
				}
			}
		}
	}
	ai::elite_quest::FinishEntrySets(deferred, pursued, keep);
	if (deferredOut)
		*deferredOut = std::move(deferred);
	if (pursuedOut)
		*pursuedOut = std::move(pursued);
}
}

std::vector<int32> DeferredEliteEntriesValue::Calculate()
{
	std::vector<int32> deferred;
	if (!ai->EliteRuleJudges())
		return deferred;   // switch 0 / not judged / a formed group: nothing is read
	EliteEntrySets(ai, bot, &deferred, nullptr);
	return deferred;
}

std::vector<int32> PursuedEliteEntriesValue::Calculate()
{
	std::vector<int32> pursued;
	if (!ai->EliteRuleJudges())
		return pursued;
	EliteEntrySets(ai, bot, nullptr, &pursued);
	return pursued;
}

std::vector<int32> NeededQuestEntriesValue::Calculate()
{
	std::vector<int32> needed;

	// A3 step 2 H5 (AiPlayerbot.QuestBook.NeedPerObjective, default 0): with part (a) only the open objectives' entries; with .Log the
	// run is timed and counted for the [QuestNeed] line (both cohorts). Off: one config read each, the old walk below.
	bool const perObjective = ai->QuestNeedApplies();
	ai::quest_need::BotState* const needLog = sPlayerbotAIConfig.questBookNeedPerObjectiveLog ? ai->QuestNeedState() : nullptr;
	std::chrono::steady_clock::time_point const needStart = needLog ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();

	const PlayerTravelInfo& info(bot);

	QuestStatusMap& questStatusMap = bot->getQuestStatusMap();

	for (auto& questStatus : questStatusMap)
	{
		uint32 questId = questStatus.first;

		Quest const* quest = sObjectMgr.GetQuestTemplate(questId);

		if (!quest || !quest->IsActive())
		{
			continue;
		}

		QuestStatusData statusData = questStatus.second;

		if (statusData.m_status != QUEST_STATUS_INCOMPLETE)
			continue;

		if (perObjective)
		{
			// one fetch with the bits of the open objectives (the same predicate as below, asked for every objective)
			uint32 openMask = 0;
			for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; objective++)
			{
				std::vector<std::string> qualifier = { std::to_string(questId), std::to_string(objective) };
				if (AI_VALUE2(bool, "need quest objective", Qualified::MultiQualify(qualifier, ",")))
					openMask |= ai::quest_need::ObjectiveBit(objective);
			}

			if (!openMask)
				continue;

			DestinationList destinations = sTravelMgr.GetDestinations(info, openMask, {int32(questId)}, false, 0);

			// a slot can carry a kill AND an item requirement and stays open for its item after the kills are done (H5 smoke
			// 17.11., quest 843): its finished kill target leaves the set unless it still drops an open item of the quest
			std::array<ai::quest_need::SlotKill, 4> slots{};
			for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT && objective < 4; objective++)
			{
				if (!quest->ReqCreatureOrGOCount[objective])
					continue;
				slots[objective].target = quest->ReqCreatureOrGOId[objective];
				slots[objective].open = statusData.m_creatureOrGOcount[objective] < quest->ReqCreatureOrGOCount[objective];
			}

			for (auto destination : destinations)
			{
				int32 const entry = destination->GetEntry();
				bool const finishedKill = ai::quest_need::FinishedKillTarget(entry, slots);
				if (finishedKill && ai::quest_need::DropFromNeedSet(finishedKill, SourceOfOpenItem(quest, statusData, entry)))
					continue;
				needed.push_back(entry);
			}

			continue;
		}

		for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT; objective++)
		{
			std::vector<std::string> qualifier = { std::to_string(questId), std::to_string(objective) };

			if (!AI_VALUE2(bool, "need quest objective", Qualified::MultiQualify(qualifier, ",")))
				continue;

			// The destinations are those of the whole quest (all objectives): one walk per quest is enough.
			DestinationList destinations = sTravelMgr.GetDestinations(info, uint32(TravelDestinationPurpose::QuestAllObjective), {int32(questId)}, false, 0);

			for (auto destination : destinations)
				needed.push_back(destination->GetEntry());

			break;
		}
	}

	std::sort(needed.begin(), needed.end());
	needed.erase(std::unique(needed.begin(), needed.end()), needed.end());

	if (needLog)
	{
		needLog->stats.calc++;
		needLog->stats.calcUs += uint64(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - needStart).count());
		needLog->stats.setN += needed.size();
	}
	return needed;
}

uint8 FreeQuestLogSlotValue::Calculate()
{
	uint8 numQuest = 0;
	for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
	{
		uint32 questId = bot->GetQuestSlotQuestId(slot);

		if (!questId)
			continue;

		Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
		if (!quest)
			continue;

		numQuest++;
	}

	return MAX_QUEST_LOG_SIZE - numQuest;
}

uint32 DialogStatusValue::getDialogStatus(Player* bot, int32 questgiver, uint32 questId)
{
	uint32 dialogStatus = DIALOG_STATUS_NONE;

	QuestRelationsMapBounds rbounds;                        // QuestRelations (quest-giver)
	QuestRelationsMapBounds irbounds;                       // InvolvedRelations (quest-finisher)

	if (questgiver > 0)
	{
		rbounds = sObjectMgr.GetCreatureQuestRelationsMapBounds(questgiver);
		irbounds = sObjectMgr.GetCreatureQuestInvolvedRelationsMapBounds(questgiver);
	}
	else
	{
		rbounds = sObjectMgr.GetGOQuestRelationsMapBounds(questgiver * -1);
		irbounds = sObjectMgr.GetGOQuestInvolvedRelationsMapBounds(questgiver * -1);
	}

	// Check markings for quest-finisher
	for (QuestRelationsMap::const_iterator itr = irbounds.first; itr != irbounds.second; ++itr)
	{
		if (questId && itr->second != questId)
			continue;

		Quest const* pQuest = sObjectMgr.GetQuestTemplate(itr->second);

		uint32 dialogStatusNew = DIALOG_STATUS_NONE;

		if (!pQuest || !pQuest->IsActive())
		{
			continue;
		}

		QuestStatus status = bot->GetQuestStatus(itr->second);

		if ((status == QUEST_STATUS_COMPLETE && !bot->GetQuestRewardStatus(itr->second)) ||
			(pQuest->IsAutoComplete() && bot->CanTakeQuest(pQuest, false)))
		{
			if (pQuest->IsAutoComplete() && pQuest->IsRepeatable())
			{
				dialogStatusNew = DIALOG_STATUS_REWARD_REP;
			}
			else
			{
				dialogStatusNew = DIALOG_STATUS_REWARD2;
			}
		}
		else if (status == QUEST_STATUS_INCOMPLETE)
		{
			dialogStatusNew = DIALOG_STATUS_INCOMPLETE;
		}

		if (dialogStatusNew > dialogStatus)
		{
			dialogStatus = dialogStatusNew;
		}
	}

	// check markings for quest-giver
	for (QuestRelationsMap::const_iterator itr = rbounds.first; itr != rbounds.second; ++itr)
	{
		if (questId && itr->second != questId)
			continue;

		Quest const* pQuest = sObjectMgr.GetQuestTemplate(itr->second);

		uint32 dialogStatusNew = DIALOG_STATUS_NONE;

		if (!pQuest || !pQuest->IsActive())
		{
			continue;
		}

		QuestStatus status = bot->GetQuestStatus(itr->second);

		if (status == QUEST_STATUS_NONE)                    // For all other cases the mark is handled either at some place else, or with involved-relations already
		{
			if (bot->CanSeeStartQuest(pQuest))
			{
				if (bot->SatisfyQuestLevel(pQuest, false))
				{
					int32 lowLevelDiff = sWorld.getConfig(CONFIG_INT32_QUEST_LOW_LEVEL_HIDE_DIFF);
					if (pQuest->IsAutoComplete() || (pQuest->IsRepeatable() && bot->getQuestStatusMap()[itr->second].m_rewarded))
					{
						dialogStatusNew = DIALOG_STATUS_REWARD_REP;
					}
                    else if (lowLevelDiff < 0 || bot->GetLevel() <= bot->GetQuestLevelForPlayer(pQuest) + uint32(lowLevelDiff) || pQuest->GetRequiredClasses())
					{
						dialogStatusNew = DIALOG_STATUS_AVAILABLE;
					}
					else
					{
#ifndef MANGOSBOT_TWO
						dialogStatusNew = DIALOG_STATUS_CHAT;
#else
						dialogStatusNew = DIALOG_STATUS_LOW_LEVEL_AVAILABLE;
#endif
					}
				}
				else
				{
					dialogStatusNew = DIALOG_STATUS_UNAVAILABLE;
				}
			}
		}

		if (dialogStatusNew > dialogStatus)
		{
			dialogStatus = dialogStatusNew;
		}
	}

	return dialogStatus;
}

bool CanTurnInQuestValue::Calculate()
{
	uint32 dialogStatus = AI_VALUE2(uint32, "dialog status", getQualifier());
#ifdef MANGOSBOT_ZERO
	bool const byDialogStatus = dialogStatus == DIALOG_STATUS_REWARD2;
#else
	bool const byDialogStatus = dialogStatus == DIALOG_STATUS_REWARD2 || dialogStatus == DIALOG_STATUS_REWARD;
#endif
	// twow-repo#716 BOT-16 (AiPlayerbot.QuestTurnIn.RepeatableAutoComplete, default 0 = the dialog status rule alone): a complete
	// quest that is auto-complete AND repeatable only marks its taker REWARD_REP (the Blood Shard quests 889, 5042-5046), and an
	// AVAILABLE quest of the same NPC hides even that. Where the switch applies, the taker also counts while this bot holds such a
	// quest complete in its log and the core would reward it now (CanRewardQuest). Only the bot's own quest map, static templates.
	if (byDialogStatus || !ai::repeatable_turnin::Applies(sPlayerbotAIConfig.questTurnInRepeatableAutoComplete, bot->GetGUIDLow()))
		return byDialogStatus;

	int32 const questgiver = stoi(getQualifier());
	QuestRelationsMapBounds const irbounds = questgiver > 0 ? sObjectMgr.GetCreatureQuestInvolvedRelationsMapBounds(questgiver) :
		sObjectMgr.GetGOQuestInvolvedRelationsMapBounds(questgiver * -1);
	for (QuestRelationsMap::const_iterator itr = irbounds.first; itr != irbounds.second; ++itr)
	{
		Quest const* quest = sObjectMgr.GetQuestTemplate(itr->second);
		if (!quest)
			continue;

		ai::repeatable_turnin::EnderQuest held;
		held.active = quest->IsActive();
		held.complete = bot->GetQuestStatus(itr->second) == QUEST_STATUS_COMPLETE;
		held.rewarded = bot->GetQuestRewardStatus(itr->second);
		held.autoComplete = quest->IsAutoComplete();
		held.repeatable = quest->IsRepeatable();
		if (ai::repeatable_turnin::HeldForTurnIn(held) && bot->CanRewardQuest(quest, false))
			return true;
	}

	return false;
}

bool NeedQuestRewardValue::Calculate()
{
	uint32 questId = stoi(getQualifier());
	Quest const* pQuest = sObjectMgr.GetQuestTemplate(questId);

	if (pQuest->GetRequiredClasses()) //Always try to do class quests.
        return true;

	for (uint8 i = 0; i < pQuest->GetRewChoiceItemsCount(); ++i)
	{
		ItemUsage usage = AI_VALUE2_LAZY(ItemUsage, "item usage", pQuest->RewChoiceItemId[i]);
		if (usage == ItemUsage::ITEM_USAGE_EQUIP || usage == ItemUsage::ITEM_USAGE_BAD_EQUIP)
			return true;
	}

	return false;
}

bool NeedQuestObjectiveValue::CanGetItemSomewhere(const uint32 itemId, const uint32 reqCount, Player* bot)
{
    if (!GAI_VALUE2(std::list<int32>, "item drop list", itemId).empty()) //Can get it from drop.
        return true;

    if (GAI_VALUE2(std::list<int32>, "item vendor list", itemId).empty()) //Can not get it from vendor.
        return true;

    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);

    if (!proto)
        return true;

    if (bot->GetMoney() > proto->BuyPrice * reqCount) //Bot has money to buy item from vendor.
        return true;

	return false;
}

bool NeedQuestObjectiveValue::Calculate()
{
	uint32 questId = getMultiQualifierInt(getQualifier(),0,",");
	if (!bot->IsActiveQuest(questId))
		return false;

	QuestStatusData& questStatus = bot->getQuestStatusMap().at(questId);

	if (getQualifier().find("reward") != std::string::npos)
    {
        return !questStatus.m_rewarded; //Still need the reward
    }

	if (questStatus.m_status != QUEST_STATUS_INCOMPLETE)
		return false;

	if (getQualifier().find(",") == std::string::npos) //Status of entire quest.
		return true;

#ifdef MANGOSBOT_TWO        
		switch (questId) {
		case 12687: //Into the Realm of Shadows
			return true; //No objectives for this quest.
		}
#endif

	Quest const* pQuest = sObjectMgr.GetQuestTemplate(questId);

	uint32 objective = getMultiQualifierInt(getQualifier(), 1, ",");

	uint32  reqCount = pQuest->ReqItemCount[objective];
	uint32  hasCount = questStatus.m_itemcount[objective];

	bool needItems = false;
    bool needCreatures = false;

	if (reqCount && hasCount < reqCount)
	{
		uint32 itemId = pQuest->ReqItemId[objective];

        if (CanGetItemSomewhere(itemId, reqCount, bot))
            needItems = true;
	}

	reqCount = pQuest->ReqCreatureOrGOCount[objective];
	hasCount = questStatus.m_creatureOrGOcount[objective];

	if (reqCount && hasCount < reqCount)
        needCreatures = true;

	return needItems || needCreatures;
}

bool CanUseItemOn::Calculate()
{
	uint32 itemId = getMultiQualifierInt(getQualifier(), 0, ",");
	std::string guidPString = getMultiQualifierStr(getQualifier(), 1, ",");
	GuidPosition guidP(guidPString);

	Unit* unit = nullptr;
	GameObject* gameObject = nullptr;

	if (!guidP)
		return false;

	switch (itemId)
    {
        case 17117:                                                                                                                 //Rat Catcher's Flute
            return guidP.IsCreature() && guidP.GetEntry() == 13016;                                                                 //Deeprun Rat
        case 52566:                                                                                                                 //Motivate-a-Tron (currently broken?)
            return guidP.IsCreature() && guidP.GetEntry() == 39623;                                                                 //Gnome Citizen
        case 38607:                                                                                                                 //Battle-worn Sword
            return guidP.IsGameObject() && (std::find(RUNEFORGES.begin(), RUNEFORGES.end(), guidP.GetEntry()) != RUNEFORGES.end()); //Runeforge
        case 39253:                                                                                                                 //Gift of the Harester
            return guidP.IsCreature() && guidP.GetEntry() == 28819;                                                                 //Scarlet Miner
        case 39645:                                                                                                                 //Makeshift Cover
            return guidP.IsCreature() && guidP.GetEntry() == 28936;                                                                 //Scarlet Commander
            /*        case 39700:                                                                                                                 //Horn of the Frostbrood
        
			switch (AI_VALUE(TravelTarget*, "travel target")->GetEntry())
            case 29102: //HearthglenCrusader
            case 29103: //Tirisfal Crusader
            case 29104: //Scarlet Ballista
		
            return !AI_VALUE2(bool, "trigger active", "in vehicle") && AI_VALUE2(bool, "need quest objective", "12779"); //Mount up!
		*/
    }

	if (guidP.IsUnit())
		unit = guidP.GetUnit(bot->GetInstanceId());
	else if (guidP.IsGameObject())
		gameObject = guidP.GetGameObject(bot->GetInstanceId());

	ItemPrototype const* proto = sObjectMgr.GetItemPrototype(itemId);

	if (!proto)
		return false;

	bool tryRandomCast = !urand(0, 20);

	uint32 spellId = proto->Spells[0].SpellId;
	if (spellId)
	{
		SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellId);

		if (unit)
		{
			if (spellInfo->Effect[0] == SPELL_EFFECT_DUMMY && spellInfo->Id == 19938)  // Awaken Lazy Peon (hardcoded in core!)
			{
				// 17743 = Lazy Peon Sleep | 10556 = Lazy Peon
				if (!unit->HasAura(17743) || unit->GetEntry() != 10556)
					return false;

				return true;
			}

			if (ai->CanCastSpell(spellId, unit, 0, false, nullptr, true))
				return ai->QuestNeedItemUseApplies() ? UseByNeed(itemId, spellId, guidP) : tryRandomCast;   // H5 (b), off: the dice
		}
		else if (gameObject)
		{
			if (ai->CanCastSpell(spellId, gameObject, 0, false, true))
				return ai->QuestNeedItemUseApplies() ? UseByNeed(itemId, spellId, guidP) : tryRandomCast;   // H5 (b), off: the dice
		}
	}

	return false;
};

// A3 step 2 H5 part (b) (AiPlayerbot.QuestBook.NeedPerObjective.ItemUse, default 0; QuestNeedPolicy.h): the item is used on the
// target only when an open objective of an incomplete quest links them - L1: the quest takes the item's spell on that target
// (QUEST_SPECIAL_FLAG_KILL_OR_CAST, ReqSpell), L2: the item is the quest's source item and the target an open objective - and the
// per-bot cap has not refused the target or the item. No link: no use (no dice).
bool CanUseItemOn::UseByNeed(uint32 itemId, uint32 spellId, GuidPosition const& guidP)
{
	ai::quest_need::BotState* const state = ai->QuestNeedState();
	bool const gameObject = guidP.IsGameObject();
	bool const creature = guidP.IsCreature();
	uint32 const entry = guidP.GetEntry();
	bool linked = false;

	for (auto& questStatus : bot->getQuestStatusMap())
	{
		if (questStatus.second.m_status != QUEST_STATUS_INCOMPLETE)
			continue;

		Quest const* quest = sObjectMgr.GetQuestTemplate(questStatus.first);
		if (!quest || !quest->IsActive())
			continue;

		bool sourceItem = quest->GetSrcItemId() == itemId;
		for (uint32 i = 0; i < QUEST_SOURCE_ITEM_IDS_COUNT && !sourceItem; ++i)
			sourceItem = quest->ReqSourceId[i] == itemId;

		for (uint32 objective = 0; objective < QUEST_OBJECTIVES_COUNT && !linked; ++objective)
		{
			int32 const req = quest->ReqCreatureOrGOId[objective];
			ai::quest_need::ObjectiveLink link;
			link.targetMatches = (req > 0 && creature && uint32(req) == entry) || (req < 0 && gameObject && uint32(-req) == entry);
			link.open = questStatus.second.m_creatureOrGOcount[objective] < quest->ReqCreatureOrGOCount[objective];
			link.killOrCast = quest->HasSpecialFlag(QUEST_SPECIAL_FLAG_KILL_OR_CAST);
			link.spellMatches = quest->ReqSpell[objective] && quest->ReqSpell[objective] == spellId;
			link.sourceItem = sourceItem;
			linked = ai::quest_need::Link(link) != ai::quest_need::LinkKind::None;
		}

		if (linked)
			break;
	}

	if (!linked)
	{
		if (state)
			state->stats.refusedNolink++;
		return false;
	}

	if (state)
	{
		state->stats.linked++;
		if (state->cap.Check(itemId, guidP.GetRawValue(), WorldTimer::getMSTime()) != ai::quest_need::CapVerdict::Allowed)
		{
			state->stats.refusedCap++;
			return false;
		}
	}

	return true;
}

bool HasNearbyQuestTakerValue::Calculate()
{
	std::list<ObjectGuid> possibleTargets = AI_VALUE(std::list<ObjectGuid>, "possible rpg targets");

	int32 travelEntry = AI_VALUE(TravelTarget*, "travel target")->GetEntry();
	
	for (auto& target : possibleTargets)
	{
		if (target.GetEntry() == travelEntry)
			continue;

		if(AI_VALUE2(bool, "can turn in quest npc", target.GetEntry()))
			return true;
	}

	std::list<ObjectGuid> possibleObjects = bot->GetMap()->IsDungeon() ? AI_VALUE(std::list<ObjectGuid>, "nearest game objects") : AI_VALUE(std::list<ObjectGuid>, "nearest game objects no los");

	for (auto& target : possibleObjects)
	{
		if (target.GetEntry() == (travelEntry * -1))
			continue;

		if (AI_VALUE2(bool, "can turn in quest npc", target.GetEntry()))
			return true;
	}

	return false;
};
