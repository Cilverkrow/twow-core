#ifndef _PLAYERBOT_COMPANION_QUEST_SHARE_POLICY_H
#define _PLAYERBOT_COMPANION_QUEST_SHARE_POLICY_H

#include <cstdint>

namespace ai
{
namespace companion_quest_share
{
// This direct-share exception mirrors CanTakeQuest except for the two
// product-approved bypasses: level range and positive previous quests.
enum class ShareDenial : std::uint8_t
{
    None,
    MissingQuest,
    NotDirectPlayerShare,
    NotManagedCompanion,
    NotInPlayerParty,
    SharerQuestNotActive,
    QuestNotShareable,
    RepeatableQuest,
    AutoCompleteQuest,
    AutoRewardedQuest,
    AlreadyTaken,
    ExclusiveGroup,
    Class,
    RaceOrFaction,
    Skill,
    Condition,
    Reputation,
    RequiredActivePreviousQuest,
    TimedQuest,
    NextChain,
    PreviousChain,
    InactiveContent,
    ChallengeMode,
    QuestLogFull,
    SourceItemCapacity
};

struct AcceptanceFacts
{
    bool questExists = false;
    bool directPlayerShare = false;
    bool managedCompanion = false;
    bool inPlayerParty = false;
    bool sharerQuestActive = false;
    bool questShareable = false;
    bool repeatableQuest = false;
    bool autoCompleteQuest = false;
    bool autoRewardedQuest = false;
    bool statusSatisfied = false;
    bool exclusiveGroupSatisfied = false;
    bool classSatisfied = false;
    bool raceAndFactionSatisfied = false;
    bool levelRangeSatisfied = false;
    bool skillSatisfied = false;
    bool conditionSatisfied = false;
    bool reputationSatisfied = false;
    bool previousQuestSatisfied = false;
    bool nonBypassedPreviousQuestSatisfied = false;
    bool timedQuestSatisfied = false;
    bool nextChainSatisfied = false;
    bool previousChainSatisfied = false;
    bool activeContent = false;
    bool challengeModeSatisfied = false;
    bool questLogHasSpace = false;
    bool sourceItemCapacitySatisfied = false;
};

struct AcceptanceDecision
{
    ShareDenial denial = ShareDenial::MissingQuest;
    bool bypassedLevelRange = false;
    bool bypassedPreviousQuest = false;

    bool Allowed() const { return denial == ShareDenial::None; }
    // Acceptance adds the shared quest only; it never fills chain history.
    bool WritesPrerequisiteHistory() const { return false; }
};

inline AcceptanceDecision EvaluateAcceptance(AcceptanceFacts const& facts)
{
    AcceptanceDecision decision;

    if (!facts.questExists) decision.denial = ShareDenial::MissingQuest;
    else if (!facts.directPlayerShare) decision.denial = ShareDenial::NotDirectPlayerShare;
    else if (!facts.managedCompanion) decision.denial = ShareDenial::NotManagedCompanion;
    else if (!facts.inPlayerParty) decision.denial = ShareDenial::NotInPlayerParty;
    else if (!facts.sharerQuestActive) decision.denial = ShareDenial::SharerQuestNotActive;
    else if (!facts.questShareable) decision.denial = ShareDenial::QuestNotShareable;
    else if (facts.repeatableQuest) decision.denial = ShareDenial::RepeatableQuest;
    else if (facts.autoCompleteQuest) decision.denial = ShareDenial::AutoCompleteQuest;
    else if (facts.autoRewardedQuest) decision.denial = ShareDenial::AutoRewardedQuest;
    else if (!facts.statusSatisfied) decision.denial = ShareDenial::AlreadyTaken;
    else if (!facts.exclusiveGroupSatisfied) decision.denial = ShareDenial::ExclusiveGroup;
    else if (!facts.classSatisfied) decision.denial = ShareDenial::Class;
    else if (!facts.raceAndFactionSatisfied) decision.denial = ShareDenial::RaceOrFaction;
    else if (!facts.skillSatisfied) decision.denial = ShareDenial::Skill;
    else if (!facts.conditionSatisfied) decision.denial = ShareDenial::Condition;
    else if (!facts.reputationSatisfied) decision.denial = ShareDenial::Reputation;
    else if (!facts.nonBypassedPreviousQuestSatisfied) decision.denial = ShareDenial::RequiredActivePreviousQuest;
    else if (!facts.timedQuestSatisfied) decision.denial = ShareDenial::TimedQuest;
    else if (!facts.nextChainSatisfied) decision.denial = ShareDenial::NextChain;
    else if (!facts.previousChainSatisfied) decision.denial = ShareDenial::PreviousChain;
    else if (!facts.activeContent) decision.denial = ShareDenial::InactiveContent;
    else if (!facts.challengeModeSatisfied) decision.denial = ShareDenial::ChallengeMode;
    else if (!facts.questLogHasSpace) decision.denial = ShareDenial::QuestLogFull;
    else if (!facts.sourceItemCapacitySatisfied) decision.denial = ShareDenial::SourceItemCapacity;
    else decision.denial = ShareDenial::None;

    if (decision.Allowed())
    {
        decision.bypassedLevelRange = !facts.levelRangeSatisfied;
        decision.bypassedPreviousQuest = !facts.previousQuestSatisfied;
    }
    return decision;
}

// Values are persisted in the configured playerbot event store. Do not
// reorder or reuse them.
enum class ParticipationState : std::uint32_t
{
    NONE = 0,
    PREPARED = 1,
    PARTICIPATING = 2,
    PLAYER_REWARDED = 3,
    BOT_REWARDED = 4,
    // The offer was durably prepared but never reached persisted
    // participation before the player's turn-in or another terminal gate.
    // Keep the row so the bot cannot later turn the shared quest in on its
    // own, but never retry reward delivery from this state.
    CLOSED_UNPARTICIPATED = 5
};

inline bool IsPending(ParticipationState state)
{
    return state != ParticipationState::NONE &&
           state != ParticipationState::BOT_REWARDED;
}

struct LifecycleDecision
{
    ParticipationState nextState = ParticipationState::NONE;
    bool persistState = false;
    bool attemptReward = false;
    bool reconciledNativeReward = false;
};

inline LifecycleDecision OnSharePrepared(ParticipationState current)
{
    LifecycleDecision decision;
    decision.nextState = current;
    if (current == ParticipationState::NONE)
    {
        decision.nextState = ParticipationState::PREPARED;
        decision.persistState = true;
    }
    return decision;
}

inline LifecycleDecision OnParticipationPersisted(ParticipationState current)
{
    LifecycleDecision decision;
    decision.nextState = current;
    if (current == ParticipationState::PREPARED)
    {
        decision.nextState = ParticipationState::PARTICIPATING;
        decision.persistState = true;
    }
    return decision;
}

// The human's verified turn-in is the reward qualification for a persisted
// participant. Objective state is neither filled nor rewritten.
inline LifecycleDecision OnPlayerRewardObserved(
    ParticipationState current, bool playerRewarded)
{
    LifecycleDecision decision;
    decision.nextState = current;
    if (current == ParticipationState::NONE || current == ParticipationState::BOT_REWARDED)
        return decision;
    if (!playerRewarded || (current != ParticipationState::PARTICIPATING &&
                            current != ParticipationState::PLAYER_REWARDED))
        return decision;

    decision.nextState = ParticipationState::PLAYER_REWARDED;
    decision.persistState = current != ParticipationState::PLAYER_REWARDED;
    return decision;
}

// Reward-output capacity and the remaining non-objective safety checks stay
// live in the delivery path. An unsafe delivery leaves durable pending state
// for a later retry.
inline LifecycleDecision EvaluateRewardDelivery(
    ParticipationState current, bool botNativeRewarded, bool canRewardQuest)
{
    LifecycleDecision decision;
    decision.nextState = current;
    if (current != ParticipationState::PLAYER_REWARDED)
        return decision;
    if (botNativeRewarded)
    {
        decision.nextState = ParticipationState::BOT_REWARDED;
        decision.persistState = true;
        decision.reconciledNativeReward = true;
        return decision;
    }
    decision.attemptReward = canRewardQuest;
    return decision;
}

inline LifecycleDecision OnRewardAttempted(ParticipationState current, bool succeeded)
{
    LifecycleDecision decision;
    decision.nextState = current;
    if (current == ParticipationState::PLAYER_REWARDED && succeeded)
    {
        decision.nextState = ParticipationState::BOT_REWARDED;
        decision.persistState = true;
    }
    return decision;
}

// Q2 may be rewarded out of order with active status NONE. Its reward bit
// opens Q3, NONE leaves Q1 unblocked, and the pair prevents duplicate Q2.
enum class NativeQuestStatus : std::uint8_t
{
    None,
    Complete,
    Incomplete,
    Other
};

struct QuestHistoryFacts
{
    NativeQuestStatus status = NativeQuestStatus::None;
    bool rewarded = false;
    bool repeatable = false;
};

inline QuestHistoryFacts RecordOutOfOrderReward(QuestHistoryFacts history)
{
    history.status = NativeQuestStatus::None;
    history.rewarded = true;
    return history;
}

inline bool BlocksEarlierChainQuest(QuestHistoryFacts const& laterQuest)
{
    return laterQuest.status == NativeQuestStatus::Complete ||
           laterQuest.status == NativeQuestStatus::Incomplete;
}

inline bool SatisfiesPositivePreviousQuest(QuestHistoryFacts const& previousQuest)
{
    return previousQuest.rewarded;
}

inline bool IsTakenForNormalAcceptance(QuestHistoryFacts const& quest)
{
    return quest.status != NativeQuestStatus::None ||
           (quest.rewarded && !quest.repeatable);
}
}
}

#endif
