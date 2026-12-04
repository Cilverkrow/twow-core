#pragma once

#include "TrainerAction.h"
#include "playerbot/RosterProfessionTrace.h"

namespace ai
{
class RosterProfessionTrainerAction : public TrainerAction
{
public:
    RosterProfessionTrainerAction(PlayerbotAI* ai) : TrainerAction(ai, "roster profession trainer") {}
    bool Execute(Event& event) override;

    // Valid persisted pair of a persistent roster bot, otherwise 0.
    static uint32 PlannedPairFor(Player* bot);
    static uint32 GetTrainerSpellSkill(TrainerSpell const* spell);
    // F0 trainer path diagnostics: a rank teaching spell has a SKILL_STEP effect;
    // the fields string is " spell= skill= rank= skill_value= skill_max=".
    static bool IsRankTeachingSpell(TrainerSpell const* spell);
    static std::string SpellTraceFields(Player* bot, TrainerSpell const* spell);

protected:
    bool AllowsTradeSkillTrainer(Creature const* creature) const override;
    bool AllowsTrainerSpell(Creature const* creature, TrainerSpell const* spell) const override;
    bool UsesFreeTraining() const override;
    void OnTrainerSpellOutcome(ObjectGuid trainerGuid, TrainerSpell const* spell, uint32 cost, char const* outcome) override;

private:
    uint32 GetPlannedPair() const;
    void TraceDecision(char const* state, char const* reason, Creature const* trainer) const;

    mutable RosterProfessionTraceGate traceGate;
    mutable ObjectGuid lastAllowedTrainer;
};
}
