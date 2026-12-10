#include "CompanionQuestSharePolicy.h"

#include <cstdlib>
#include <iostream>

namespace
{
int failures = 0;
#define CHECK(expression) do { if (!(expression)) { std::cerr << "CHECK failed at line " << __LINE__ << ": " #expression "\n"; ++failures; } } while (false)

using ai::companion_quest_share::AcceptanceDecision;
using ai::companion_quest_share::AcceptanceFacts;
using ai::companion_quest_share::EvaluateAcceptance;
using ai::companion_quest_share::LifecycleDecision;
using ai::companion_quest_share::NativeQuestStatus;
using ai::companion_quest_share::ParticipationState;
using ai::companion_quest_share::QuestHistoryFacts;
using ai::companion_quest_share::ShareDenial;

AcceptanceFacts AllowedFacts()
{
    AcceptanceFacts facts;
    facts.questExists = true;
    facts.directPlayerShare = true;
    facts.managedCompanion = true;
    facts.inPlayerParty = true;
    facts.sharerQuestActive = true;
    facts.questShareable = true;
    facts.statusSatisfied = true;
    facts.exclusiveGroupSatisfied = true;
    facts.classSatisfied = true;
    facts.raceAndFactionSatisfied = true;
    facts.levelRangeSatisfied = true;
    facts.skillSatisfied = true;
    facts.conditionSatisfied = true;
    facts.reputationSatisfied = true;
    facts.previousQuestSatisfied = true;
    facts.nonBypassedPreviousQuestSatisfied = true;
    facts.timedQuestSatisfied = true;
    facts.nextChainSatisfied = true;
    facts.previousChainSatisfied = true;
    facts.activeContent = true;
    facts.challengeModeSatisfied = true;
    facts.questLogHasSpace = true;
    facts.sourceItemCapacitySatisfied = true;
    return facts;
}

void CheckDenied(AcceptanceFacts facts, ShareDenial expected)
{
    AcceptanceDecision const decision = EvaluateAcceptance(facts);
    CHECK(!decision.Allowed());
    CHECK(decision.denial == expected);
    CHECK(!decision.bypassedLevelRange);
    CHECK(!decision.bypassedPreviousQuest);
    CHECK(!decision.WritesPrerequisiteHistory());
}

void TestOnlyLevelAndPositivePrerequisiteAreBypassed()
{
    AcceptanceFacts facts = AllowedFacts();
    facts.levelRangeSatisfied = false;
    facts.previousQuestSatisfied = false;
    AcceptanceDecision decision = EvaluateAcceptance(facts);
    CHECK(decision.Allowed());
    CHECK(decision.bypassedLevelRange);
    CHECK(decision.bypassedPreviousQuest);
    CHECK(!decision.WritesPrerequisiteHistory());

    facts = AllowedFacts();
    facts.levelRangeSatisfied = false;
    decision = EvaluateAcceptance(facts);
    CHECK(decision.Allowed());
    CHECK(decision.bypassedLevelRange);
    CHECK(!decision.bypassedPreviousQuest);

    facts = AllowedFacts();
    facts.previousQuestSatisfied = false;
    decision = EvaluateAcceptance(facts);
    CHECK(decision.Allowed());
    CHECK(!decision.bypassedLevelRange);
    CHECK(decision.bypassedPreviousQuest);
}

void TestDirectPlayerPartyBoundary()
{
    AcceptanceFacts facts = AllowedFacts();
    facts.directPlayerShare = false;
    CheckDenied(facts, ShareDenial::NotDirectPlayerShare);

    facts = AllowedFacts(); facts.managedCompanion = false;
    CheckDenied(facts, ShareDenial::NotManagedCompanion);
    facts = AllowedFacts(); facts.inPlayerParty = false;
    CheckDenied(facts, ShareDenial::NotInPlayerParty);
    facts = AllowedFacts(); facts.sharerQuestActive = false;
    CheckDenied(facts, ShareDenial::SharerQuestNotActive);
    facts = AllowedFacts(); facts.questShareable = false;
    CheckDenied(facts, ShareDenial::QuestNotShareable);
}

void TestEveryStructuralGateStillDenies()
{
    AcceptanceFacts facts = AllowedFacts(); facts.questExists = false;
    CheckDenied(facts, ShareDenial::MissingQuest);
    facts = AllowedFacts(); facts.statusSatisfied = false;
    CheckDenied(facts, ShareDenial::AlreadyTaken);
    facts = AllowedFacts(); facts.exclusiveGroupSatisfied = false;
    CheckDenied(facts, ShareDenial::ExclusiveGroup);
    facts = AllowedFacts(); facts.classSatisfied = false;
    CheckDenied(facts, ShareDenial::Class);
    facts = AllowedFacts(); facts.raceAndFactionSatisfied = false;
    CheckDenied(facts, ShareDenial::RaceOrFaction);
    facts = AllowedFacts(); facts.skillSatisfied = false;
    CheckDenied(facts, ShareDenial::Skill);
    facts = AllowedFacts(); facts.conditionSatisfied = false;
    CheckDenied(facts, ShareDenial::Condition);
    facts = AllowedFacts(); facts.reputationSatisfied = false;
    CheckDenied(facts, ShareDenial::Reputation);
    facts = AllowedFacts(); facts.nonBypassedPreviousQuestSatisfied = false;
    CheckDenied(facts, ShareDenial::RequiredActivePreviousQuest);
    facts = AllowedFacts(); facts.timedQuestSatisfied = false;
    CheckDenied(facts, ShareDenial::TimedQuest);
    facts = AllowedFacts(); facts.nextChainSatisfied = false;
    CheckDenied(facts, ShareDenial::NextChain);
    facts = AllowedFacts(); facts.previousChainSatisfied = false;
    CheckDenied(facts, ShareDenial::PreviousChain);
    facts = AllowedFacts(); facts.activeContent = false;
    CheckDenied(facts, ShareDenial::InactiveContent);
    facts = AllowedFacts(); facts.challengeModeSatisfied = false;
    CheckDenied(facts, ShareDenial::ChallengeMode);
    facts = AllowedFacts(); facts.questLogHasSpace = false;
    CheckDenied(facts, ShareDenial::QuestLogFull);
    facts = AllowedFacts(); facts.sourceItemCapacitySatisfied = false;
    CheckDenied(facts, ShareDenial::SourceItemCapacity);
}

void TestRepeatableAndAutomaticQuestsAreExcluded()
{
    AcceptanceFacts facts = AllowedFacts();
    facts.repeatableQuest = true;
    CheckDenied(facts, ShareDenial::RepeatableQuest);

    facts = AllowedFacts(); facts.autoCompleteQuest = true;
    CheckDenied(facts, ShareDenial::AutoCompleteQuest);
    facts = AllowedFacts(); facts.autoRewardedQuest = true;
    CheckDenied(facts, ShareDenial::AutoRewardedQuest);
}

void TestParticipationTransitionsAreDurableAndIdempotent()
{
    LifecycleDecision decision = ai::companion_quest_share::OnSharePrepared(ParticipationState::NONE);
    CHECK(decision.nextState == ParticipationState::PREPARED);
    CHECK(decision.persistState);
    CHECK(!decision.attemptReward);

    decision = ai::companion_quest_share::OnSharePrepared(ParticipationState::PREPARED);
    CHECK(decision.nextState == ParticipationState::PREPARED);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::OnParticipationPersisted(ParticipationState::PREPARED);
    CHECK(decision.nextState == ParticipationState::PARTICIPATING);
    CHECK(decision.persistState);

    decision = ai::companion_quest_share::OnParticipationPersisted(ParticipationState::PARTICIPATING);
    CHECK(decision.nextState == ParticipationState::PARTICIPATING);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::PARTICIPATING, false);
    CHECK(decision.nextState == ParticipationState::PARTICIPATING);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::PARTICIPATING, true);
    CHECK(decision.nextState == ParticipationState::PLAYER_REWARDED);
    CHECK(decision.persistState);

    // Replaying the owner transition changes no durable state. Recovery may
    // later reconcile a reward that native history already proves.
    decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::PLAYER_REWARDED, true);
    CHECK(decision.nextState == ParticipationState::PLAYER_REWARDED);
    CHECK(!decision.persistState);
}

void TestPersistedStateValuesAndPendingClassification()
{
    // These values are durable database data, not an implementation detail.
    CHECK(static_cast<std::uint32_t>(ParticipationState::NONE) == 0u);
    CHECK(static_cast<std::uint32_t>(ParticipationState::PREPARED) == 1u);
    CHECK(static_cast<std::uint32_t>(ParticipationState::PARTICIPATING) == 2u);
    CHECK(static_cast<std::uint32_t>(ParticipationState::PLAYER_REWARDED) == 3u);
    CHECK(static_cast<std::uint32_t>(ParticipationState::BOT_REWARDED) == 4u);
    CHECK(static_cast<std::uint32_t>(ParticipationState::CLOSED_UNPARTICIPATED) == 5u);

    CHECK(!ai::companion_quest_share::IsPending(ParticipationState::NONE));
    CHECK(ai::companion_quest_share::IsPending(ParticipationState::PREPARED));
    CHECK(ai::companion_quest_share::IsPending(ParticipationState::PARTICIPATING));
    CHECK(ai::companion_quest_share::IsPending(ParticipationState::PLAYER_REWARDED));
    CHECK(!ai::companion_quest_share::IsPending(ParticipationState::BOT_REWARDED));

    // CLOSED is terminal for delivery but intentionally remains pending for
    // native turn-in interception. Unknown persisted values also fail closed.
    CHECK(ai::companion_quest_share::IsPending(ParticipationState::CLOSED_UNPARTICIPATED));
    CHECK(ai::companion_quest_share::IsPending(
        static_cast<ParticipationState>(999u)));

    LifecycleDecision decision = ai::companion_quest_share::OnSharePrepared(
        ParticipationState::CLOSED_UNPARTICIPATED);
    CHECK(decision.nextState == ParticipationState::CLOSED_UNPARTICIPATED);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::OnParticipationPersisted(
        ParticipationState::CLOSED_UNPARTICIPATED);
    CHECK(decision.nextState == ParticipationState::CLOSED_UNPARTICIPATED);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::EvaluateRewardDelivery(
        ParticipationState::CLOSED_UNPARTICIPATED, false, true);
    CHECK(decision.nextState == ParticipationState::CLOSED_UNPARTICIPATED);
    CHECK(!decision.attemptReward);
    CHECK(!decision.persistState);
}

void TestOnlyParticipantsFollowThePlayerRewardTransition()
{
    LifecycleDecision decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::NONE, true);
    CHECK(decision.nextState == ParticipationState::NONE);
    CHECK(!decision.persistState);
    CHECK(!decision.attemptReward);

    // A PREPARED write is not participation yet and may not follow the owner.
    decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::PREPARED, true);
    CHECK(decision.nextState == ParticipationState::PREPARED);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::CLOSED_UNPARTICIPATED, true);
    CHECK(decision.nextState == ParticipationState::CLOSED_UNPARTICIPATED);
    CHECK(!decision.persistState);
    CHECK(!decision.attemptReward);
    CHECK(ai::companion_quest_share::IsPending(ParticipationState::CLOSED_UNPARTICIPATED));

    // Admission itself never requests a reward or rewrites objectives.
    decision = ai::companion_quest_share::OnSharePrepared(ParticipationState::NONE);
    CHECK(decision.nextState == ParticipationState::PREPARED);
    CHECK(!decision.attemptReward);
}

void TestRewardSafetyRetryAndNativeReconciliation()
{
    LifecycleDecision decision = ai::companion_quest_share::EvaluateRewardDelivery(
        ParticipationState::PLAYER_REWARDED, false, false);
    CHECK(decision.nextState == ParticipationState::PLAYER_REWARDED);
    CHECK(!decision.attemptReward);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::EvaluateRewardDelivery(
        ParticipationState::PLAYER_REWARDED, false, true);
    CHECK(decision.nextState == ParticipationState::PLAYER_REWARDED);
    CHECK(decision.attemptReward);

    decision = ai::companion_quest_share::OnRewardAttempted(
        ParticipationState::PLAYER_REWARDED, false);
    CHECK(decision.nextState == ParticipationState::PLAYER_REWARDED);
    CHECK(!decision.persistState);

    decision = ai::companion_quest_share::OnRewardAttempted(
        ParticipationState::PLAYER_REWARDED, true);
    CHECK(decision.nextState == ParticipationState::BOT_REWARDED);
    CHECK(decision.persistState);

    // Restart recovery: native reward history wins only after the verified
    // player transition is already durable.
    decision = ai::companion_quest_share::EvaluateRewardDelivery(
        ParticipationState::PLAYER_REWARDED, true, true);
    CHECK(decision.nextState == ParticipationState::BOT_REWARDED);
    CHECK(decision.persistState);
    CHECK(decision.reconciledNativeReward);
    CHECK(!decision.attemptReward);

    decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::BOT_REWARDED, true);
    CHECK(decision.nextState == ParticipationState::BOT_REWARDED);
    CHECK(!decision.persistState);
}

void TestVanCleefParticipantNeedsNoSyntheticQuestHead()
{
    // Quest 166 uses personal quest loot. Persisted participation plus the
    // fresh human turn-in reaches delivery based on output safety alone; the
    // lifecycle has no objective-completion or item-fabrication transition.
    LifecycleDecision decision = ai::companion_quest_share::OnPlayerRewardObserved(
        ParticipationState::PARTICIPATING, true);
    CHECK(decision.nextState == ParticipationState::PLAYER_REWARDED);
    CHECK(decision.persistState);

    decision = ai::companion_quest_share::EvaluateRewardDelivery(
        ParticipationState::PLAYER_REWARDED, false, true);
    CHECK(decision.attemptReward);
    CHECK(!decision.reconciledNativeReward);
}

void TestOutOfOrderQ1Q2Q3HistoryMatrix()
{
    QuestHistoryFacts const q1Before{NativeQuestStatus::None, false, false};
    QuestHistoryFacts const q2Before{NativeQuestStatus::Incomplete, false, false};
    QuestHistoryFacts const q3Before{NativeQuestStatus::None, false, false};

    QuestHistoryFacts const q2After = ai::companion_quest_share::RecordOutOfOrderReward(q2Before);
    CHECK(q2After.status == NativeQuestStatus::None);
    CHECK(q2After.rewarded);

    // Q1 remains normally takeable because Q2 is no longer active. Q2's
    // reward bit still opens Q3 and prevents a duplicate Q2 acceptance.
    CHECK(!ai::companion_quest_share::BlocksEarlierChainQuest(q2After));
    CHECK(ai::companion_quest_share::SatisfiesPositivePreviousQuest(q2After));
    CHECK(ai::companion_quest_share::IsTakenForNormalAcceptance(q2After));

    // Recording Q2 by value cannot globally fill or rewrite Q1/Q3 history.
    CHECK(q1Before.status == NativeQuestStatus::None);
    CHECK(!q1Before.rewarded);
    CHECK(q3Before.status == NativeQuestStatus::None);
    CHECK(!q3Before.rewarded);
    CHECK(!ai::companion_quest_share::IsTakenForNormalAcceptance(q1Before));
    CHECK(!ai::companion_quest_share::SatisfiesPositivePreviousQuest(q3Before));

    QuestHistoryFacts q2Matrix{NativeQuestStatus::Complete, true, false};
    CHECK(ai::companion_quest_share::BlocksEarlierChainQuest(q2Matrix));
    CHECK(ai::companion_quest_share::SatisfiesPositivePreviousQuest(q2Matrix));
    CHECK(ai::companion_quest_share::IsTakenForNormalAcceptance(q2Matrix));

    q2Matrix = QuestHistoryFacts{NativeQuestStatus::Incomplete, false, false};
    CHECK(ai::companion_quest_share::BlocksEarlierChainQuest(q2Matrix));
    CHECK(!ai::companion_quest_share::SatisfiesPositivePreviousQuest(q2Matrix));
    CHECK(ai::companion_quest_share::IsTakenForNormalAcceptance(q2Matrix));

    q2Matrix = QuestHistoryFacts{NativeQuestStatus::None, false, false};
    CHECK(!ai::companion_quest_share::BlocksEarlierChainQuest(q2Matrix));
    CHECK(!ai::companion_quest_share::SatisfiesPositivePreviousQuest(q2Matrix));
    CHECK(!ai::companion_quest_share::IsTakenForNormalAcceptance(q2Matrix));

    // Native repeatable cycles remain unchanged; companion sharing rejects
    // repeatables before this history shape can be created by the feature.
    q2Matrix = QuestHistoryFacts{NativeQuestStatus::None, true, true};
    CHECK(!ai::companion_quest_share::BlocksEarlierChainQuest(q2Matrix));
    CHECK(ai::companion_quest_share::SatisfiesPositivePreviousQuest(q2Matrix));
    CHECK(!ai::companion_quest_share::IsTakenForNormalAcceptance(q2Matrix));
}
}

int main()
{
    TestOnlyLevelAndPositivePrerequisiteAreBypassed();
    TestDirectPlayerPartyBoundary();
    TestEveryStructuralGateStillDenies();
    TestRepeatableAndAutomaticQuestsAreExcluded();
    TestParticipationTransitionsAreDurableAndIdempotent();
    TestPersistedStateValuesAndPendingClassification();
    TestOnlyParticipantsFollowThePlayerRewardTransition();
    TestRewardSafetyRetryAndNativeReconciliation();
    TestVanCleefParticipantNeedsNoSyntheticQuestHead();
    TestOutOfOrderQ1Q2Q3HistoryMatrix();

    if (failures)
        return EXIT_FAILURE;

    std::cout << "COMPANION_QUEST_SHARE_POLICY_TESTS=PASS\n";
    return EXIT_SUCCESS;
}
