#pragma once

#include "playerbot/strategy/Action.h"
#include "MovementActions.h"
#include "GenericActions.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/TravelChoosePolicy.h"
#include "playerbot/QuestSearchPolicy.h"
#include "playerbot/ContestedObjectivePolicy.h"   // twow-repo#601 F5 (diagnostic): death_suppressed by source

namespace ai::quest_band { struct WalkPlan; }   // twow-repo#601 S5a F4 (QuestBandPolicy.h)
namespace ai::planner_write { struct Feed; }   // A3 step 3 planner P-3a (PlannerWrite.h)

namespace ai
{
    const std::vector<uint32> travelPartitions = { 100, 250, 500, 1000, 2000, 3000, 4000, 5000, 6000, 10000, 50000, 100000, 500000 };

    class ChooseTravelTargetAction : public Action {
    public:
        ChooseTravelTargetAction(PlayerbotAI* ai, std::string name = "choose travel target") : Action(ai, name) {}

        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
        static void ReportTravelTarget(Player* bot, Player* requester, TravelTarget* newTarget, TravelTarget* oldTarget);
    protected:
        // A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2, default 0): false only when the arbiter denied the copy; the caller
        // then returns before its follow-up writes. The #485 parked refusal returns true, as the callers continued before.
        bool setNewTarget(Player* requester, TravelTarget* newTarget, TravelTarget* oldTarget);

        bool SetBestTarget(Player* requester, TravelTarget* target, PartitionedTravelList& travelPartitions, bool onlyActive = true,
            TravelTarget const* excludedTurnInTarget = nullptr);

        // #416: SetBestTarget ran out of time; resume with the next list.
        ai::travel_choose::Resume chooseResume;
        bool chooseBudgetExceeded = false;
        bool turnInDeferFullList = false;   // twow-repo#726 W4: set for the next SetBestTarget over the whole list
        uint32 lastChooseBudgetLog = 0;
        // #421: why the last choice found nothing, per reason.
        ai::quest_search::RejectCounts lastRejects;
        // twow-repo#601 F5 (diagnostic): its death_suppressed skips by suppression source.
        ai::contested_objective::SourceCounts lastSuppressSources{};
        // twow-repo#601 (QuestFirstProgression.SkipSkillLockedObjectives): objects skipped because their lock needs a profession the bot
        // lacks; an own [QuestFirstRoute] state=skill_locked line after an empty search, only when > 0.
        uint32 lastSkillLocked = 0;
        // twow-repo#601 cand4 (i) (QuestFirstProgression.StaleObjectiveFilter): objectives skipped as realm-wide stale; an own
        // [QuestFirstRoute] state=stale_objective line after an empty search, only when > 0.
        uint32 lastStaleObjective = 0;
        // A3 step 3 planner P-3a (AiPlayerbot.Planner = 2 with Planner.WriteCohort, default 0): the F1 feed of the running choice
        // (Execute's stack; nullptr outside it) and the local target its plan attempt chose (setNewTarget's ApplyWatch).
        ai::planner_write::Feed* planFeed_ = nullptr;
        TravelTarget const* planFedTarget_ = nullptr;
        // #421 B: no quest target - widen the quest search.
        void WidenQuestSearch(uint32 ranges);
        // twow-repo#601 S5a (AiPlayerbot.QuestFirstProgression.BandLadder): the band step from the empty quest search
        // (QuestBand.cpp). True = a band trip started. F4: a non-null walkPlan gets the rung of a due backoff walk (no step).
        bool TryBandStep(Player* requester, TravelTarget* travelTarget, uint32 searchedStage, bool freshBot, bool rescueRequested,
            ai::quest_band::WalkPlan* walkPlan);
        // twow-repo#601 S5a F4 (BandWalkAfterEmptySearches): the backoff walk to the planned rung, ending at walkEnd (QuestBand.cpp).
        // True = the walk started.
        bool StartBandWalk(Player* requester, TravelTarget* travelTarget, ai::quest_band::WalkPlan const& plan, uint32 walkEnd);
    public:
        static DestinationList FindDestination(PlayerTravelInfo info, std::string name, bool zones = true, bool npcs = true, bool quests = true, bool mobs = true, bool bosses = true, bool gather = true);
    private:
#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "choose travel target"; } //Must equal iternal name
        virtual std::string GetHelpDescription()
        {
            return "This action is used to select a target for the bots to travel to.\n"
                "Bots will travel to specific places for specific reasons.\n"
                "For example bots will travel to a vendor if they need to sell stuff\n"
                "The current destination or those of group members are also options.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return { "travel target", "group or", "should sell","can sell","can ah sell","should repair","can repair","following party","near leader","should get money","can fight equal","can fight elite","can fight boss","can free move","rpg target","attack target",}; }
#endif 
    };

    class ChooseGroupTravelTargetAction : public ChooseTravelTargetAction {
    public:
        ChooseGroupTravelTargetAction(PlayerbotAI* ai, std::string name = "choose group travel target") : ChooseTravelTargetAction(ai, name) {}

        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };

    class RefreshTravelTargetAction : public ChooseTravelTargetAction {
    public:
        RefreshTravelTargetAction(PlayerbotAI* ai, std::string name = "refresh travel target") : ChooseTravelTargetAction(ai, name) {}

        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };

    class ResetTargetAction : public ChooseTravelTargetAction {
    public:
        ResetTargetAction(PlayerbotAI* ai, std::string name = "reset travel target") : ChooseTravelTargetAction(ai, name) {}

        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
    };    

    class RequestTravelTargetAction : public Action, public Qualified {
    public:
        RequestTravelTargetAction(PlayerbotAI* ai, std::string name = "request travel target") : Action(ai, name), Qualified() {}
    private:
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;
        virtual bool isAllowed() const;
    };

    class RequestNamedTravelTargetAction : public RequestTravelTargetAction {
    public:
        RequestNamedTravelTargetAction(PlayerbotAI* ai, std::string name = "request named travel target") : RequestTravelTargetAction(ai, name) {}
    private:
        virtual bool Execute(Event& event) override;
        virtual bool isAllowed() const override;
    };

    class RequestQuestTravelTargetAction : public RequestTravelTargetAction {
    public:
        RequestQuestTravelTargetAction(PlayerbotAI* ai, std::string name = "request quest travel target") : RequestTravelTargetAction(ai, name) {}
    private:
        virtual bool Execute(Event& event) override;
        virtual bool isAllowed() const override;
    };

    class FocusTravelTargetAction : public ChatCommandAction {
    public:
        FocusTravelTargetAction(PlayerbotAI* ai, std::string name = "focus travel target") : ChatCommandAction(ai, name) {}

        virtual bool Execute(Event& event) override;

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "focus travel target"; } //Must equal iternal name
        virtual std::string GetHelpDescription()
        {
            return "This command specifies quests the bot should focus on.";
        }
        virtual std::vector<std::string> GetUsedActions() { return {}; }
        virtual std::vector<std::string> GetUsedValues() { return {}; }
#endif 
    };
}
