
#include "playerbot/playerbot.h"
#include "playerbot/strategy/Strategy.h"
#include "playerbot/strategy/values/DeadValues.h"
#include "DeadStrategy.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/PlayerbotAIConfig.h"

using namespace ai;

void DeadStrategy::InitDeadTriggers(std::list<TriggerNode*>& triggers)
{
    PassTroughStrategy::InitDeadTriggers(triggers);

    triggers.push_back(new TriggerNode(
        "very often",
        NextAction::array(0, new NextAction("auto release", relevance), NULL)));

    triggers.push_back(new TriggerNode(
        "val::gt32::{death count," + std::to_string(DeadValueConstants::DEATH_COUNT_BEFORE_EVAC) + "}",
        NextAction::array(0, new NextAction("repop", relevance + 4.0f), NULL)));

    // G4: a death loop at one spot evacuates at once, whatever "death count" says.
    triggers.push_back(new TriggerNode(
        "val::death loop",
        NextAction::array(0, new NextAction("repop", relevance + 5.0f), NULL)));

    triggers.push_back(new TriggerNode(
        "very often",
        NextAction::array(0, new NextAction("self resurrect", relevance + 3.0f), NULL)));

    triggers.push_back(new TriggerNode(
        "val::should spirit healer",
        NextAction::array(0, new NextAction("spirit healer", relevance + 2.0f), NULL)));

    triggers.push_back(new TriggerNode(
        "dead",
       NextAction::array(0, new NextAction("find corpse", relevance), NULL)));

    triggers.push_back(new TriggerNode(
        "corpse near",
        NextAction::array(0, new NextAction("revive from corpse", relevance-1.0f), NULL)));

    // U1 (AiPlayerbot.Death.AcceptResurrectFirst, default 0): at plain relevance the offer loses the tick to repop (+4 / +5),
    // self resurrect (+3) and spirit healer (+2) and runs out. On, it ranks above all of them. Read when the strategy is built.
    bool const acceptFirst = ai::cohort::Applies(sPlayerbotAIConfig.deathAcceptResurrectFirst, ai->GetBot()->GetGUIDLow());
    triggers.push_back(new TriggerNode(
        "resurrect request",
        NextAction::array(0, new NextAction("accept resurrect", acceptFirst ? relevance + 10.0f : relevance), NULL)));

    triggers.push_back(new TriggerNode(
        "falling far",
        NextAction::array(0, new NextAction("repop", relevance+1), NULL)));

    triggers.push_back(new TriggerNode(
        "move long stuck",
        NextAction::array(0, new NextAction("repop", relevance+1), NULL)));
}
