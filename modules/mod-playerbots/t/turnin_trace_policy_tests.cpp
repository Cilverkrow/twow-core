// AiPlayerbot.ActivityTrace.TurnIn (twow-repo#601, log only): the [QuestTurnIn] line format, the source and tier labels and the
// XP / money change around a mark (TurnInTracePolicy.h). Hand-rolled Require(), std::exit(1) on failure, no gtest, no game library.
#include "TurnInTracePolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}
}

int main()
{
    using namespace ai::turnin_trace;

    // 1) Labels: three sources, tiers A/B/C (PlanState::lastTier 0..2), everything else "-".
    {
        Require(std::string(SourceName(Source::Packet)) == "packet", "packet");
        Require(std::string(SourceName(Source::Direct)) == "direct", "direct");
        Require(std::string(SourceName(Source::Unmarked)) == "unmarked", "unmarked");
        Require(std::string(TierLabel(0)) == "A" && std::string(TierLabel(1)) == "B" && std::string(TierLabel(2)) == "C",
            "tiers A/B/C");
        Require(std::string(TierLabel(0xFF)) == "-" && std::string(TierLabel(3)) == "-", "no tier");
    }

    // 2) The change around a mark: only for the marked quest; XP never negative; money may be negative (required money).
    {
        XpMark m;
        Require(XpGained(m, 233, 1000) == -1 && MoneyChange(m, 233, 50) == -1, "no mark: unknown");
        m.questId = 233;
        m.xpTotal = 400;
        m.money = 100;
        Require(XpGained(m, 233, 1030) == 630, "xp gained across a level-up (total XP)");
        Require(XpGained(m, 233, 400) == 0, "0 xp (grey or repeatable)");
        Require(XpGained(m, 233, 300) == 0, "never negative");
        Require(XpGained(m, 234, 1030) == -1, "another quest: unknown");
        Require(MoneyChange(m, 233, 175) == 75, "money gained");
        Require(MoneyChange(m, 233, 40) == -60, "required money paid");
        Require(MoneyChange(m, 234, 175) == -1, "another quest: unknown money");
    }

    // 3) The line: every choice count, planner fields, plan_match.
    {
        Facts f;
        f.guid = 599;
        f.level = 2;
        f.questId = 233;
        f.questLevel = 3;
        f.choices = 0;
        f.xp = 60;
        f.money = 0;
        f.source = Source::Direct;
        Require(FormatLine(f) == "[QuestTurnIn] bot=599 level=2 quest=233 ql=3 choices=0 rep=0 xp=60 money=0 src=direct "
            "plan_tier=- plan_pick=- plan_match=0", "planner off");

        f.planTier = 0;
        f.planKind = "quest_turnin";
        f.planQuest = 233;
        Require(FormatLine(f) == "[QuestTurnIn] bot=599 level=2 quest=233 ql=3 choices=0 rep=0 xp=60 money=0 src=direct "
            "plan_tier=A plan_pick=quest_turnin:233 plan_match=1", "the pick is this quest");

        f.planQuest = 5722;
        f.choices = 5;
        f.repeatable = true;
        f.xp = -1;
        f.money = -250;
        f.source = Source::Packet;
        Require(FormatLine(f) == "[QuestTurnIn] bot=599 level=2 quest=233 ql=3 choices=5 rep=1 xp=-1 money=-250 src=packet "
            "plan_tier=A plan_pick=quest_turnin:5722 plan_match=0", "another pick, 5 choices, required money");

        f.guid = 4294967295u;
        f.level = 60;
        f.questId = 4294967295u;
        f.questLevel = 63;
        f.xp = 4294967295LL;
        f.money = -2147483648LL;
        f.planKind = "quest_objective";
        f.planQuest = 4294967295u;
        std::string const big = FormatLine(f);
        Require(big.size() < 320 && big.find("plan_match=1") != std::string::npos, "widest values fit the buffer");
    }

    std::cout << "turnin_trace_policy_tests passed\n";
    return 0;
}
