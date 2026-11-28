// A3 step 3 (ADR-0041 + amendment 2026-11-06, OB-00 06.11.2026; AiPlayerbot.Supervisor): the pure rules of the activity
// planner scaffold (PlannerPolicy.h). The header names no game type, so this suite compiles it standalone. Nothing in the game
// calls the planner yet; t/contracts.d/a3s3_supervisor_scaffold_source_contract_tests.cmake pins the pure header.

#include "PlannerPolicy.h"
#include "CohortPolicy.h"   // W2 / W3: ModelModeFor against the cohort parity rule

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <limits>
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

bool Near(float a, float b)
{
    return std::fabs(a - b) < 1e-3f;
}

using namespace ai::planner;

Candidate Make(Kind kind, std::uint32_t id, float xp, float routeSec, float workSec)
{
    Candidate c;
    c.kind = kind;
    c.questId = id;
    c.destId = id;
    c.xp = xp;
    c.routeSec = routeSec;
    c.workSec = workSec;
    return c;
}

void TestXpPerMin()
{
    Weights w;
    Candidate c = Make(Kind::QuestObjective, 1, 600.0f, 60.0f, 120.0f);
    c.restSec = 60.0f;
    Require(Near(XpPerMin(c, w), 150.0f), "600 xp over 4 minutes = 150 per minute");
    c.followUpXp = 600.0f;
    Require(Near(XpPerMin(c, w), 300.0f), "the follow-up quest counts");
    Candidate zero = Make(Kind::QuestObjective, 2, 100.0f, 0.0f, 0.0f);
    Require(Near(XpPerMin(zero, w), 6000.0f), "a zero route gives a finite rate (1 s floor)");
    Candidate neg = Make(Kind::QuestObjective, 3, -50.0f, -10.0f, 60.0f);
    Require(Near(XpPerMin(neg, w), 0.0f), "negative inputs count as 0");
    Require(std::string(KindName(Kind::QuestTurnIn)) == "quest_turnin", "kind name");
    Require(std::string(ReasonName(Reason::TurnInFirst)) == "turnin_first", "reason name");
    Require(std::string(ReasonName(Reason::Incumbent)) == "incumbent" && std::string(ReasonName(Reason::MaxHold)) == "max_hold" &&
        std::string(ReasonName(Reason::BackToBand)) == "back_to_band" && std::string(ReasonName(Reason::RepeatCap)) == "repeat_cap" &&
        std::string(ReasonName(Reason::R1Hold)) == "r1_hold" && std::string(ReasonName(Reason::DeadTarget)) == "dead_target" &&
        std::string(ReasonName(Reason::BandTableOff)) == "band_table_off", "the planner reasons of P-2 (section 7)");
}

void TestTurnInFirst()
{
    Weights w;
    w.turnInWorkSec = 5.0f;
    // the same xp and route: the turn-in has (almost) no work, so it wins without any boost
    Candidate in[2] = {Make(Kind::QuestObjective, 10, 900.0f, 120.0f, 300.0f), Make(Kind::QuestTurnIn, 11, 900.0f, 120.0f, 300.0f)};
    Require(Near(WorkSec(in[1], w), 5.0f), "a turn-in's work time is turnInWorkSec");
    Scored out[2];
    std::size_t const n = Rank(in, 2, w, out, 2);
    Require(n == 2, "both ranked");
    Require(out[0].c == &in[1], "the turn-in beats an equal objective");
    Require(out[0].reason == Reason::TurnInFirst && out[1].reason == Reason::Alternative, "reason turnin_first");
}

void TestDanger()
{
    Weights w;
    w.dangerPenalty = 0.5f;
    Candidate c = Make(Kind::Grind, 1, 600.0f, 0.0f, 60.0f);
    float const safe = Value(c, w);
    c.danger = 1.0f;
    Require(Near(Value(c, w), safe * 0.5f), "full danger costs dangerPenalty of the value");
    c.danger = 7.0f;
    Require(Near(Value(c, w), safe * 0.5f), "danger is clamped to 1");
    w.dangerPenalty = 3.0f;
    Require(Near(Value(c, w), 0.0f), "the penalty is clamped to 1");
    c.danger = -1.0f;
    Require(Near(Value(c, w), safe), "negative danger is 0");
}

void TestSwitchCostAndBrain()
{
    Weights w;
    w.switchCost = 20.0f;
    w.brainBonusMax = 10.0f;
    Candidate here = Make(Kind::QuestObjective, 1, 600.0f, 0.0f, 60.0f);
    Candidate there = here;
    there.zoneChange = true;
    Require(Near(Value(here, w) - Value(there, w), 20.0f), "a zone change costs switchCost");
    Candidate liked = here;
    liked.brainPref = 255;
    Require(Near(Value(liked, w) - Value(here, w), 10.0f), "brainPref 255 = brainBonusMax");
    liked.brainPref = 51;
    Require(Near(Value(liked, w) - Value(here, w), 2.0f), "the bonus scales with brainPref");
    w.brainBonusMax = -5.0f;
    Require(Near(Value(liked, w), Value(here, w)), "a negative cap gives no bonus");
}

void TestRankOrder()
{
    Weights w;
    Candidate in[5] = {
        Make(Kind::QuestObjective, 1, 100.0f, 0.0f, 60.0f),   // 100/min
        Make(Kind::QuestObjective, 2, 300.0f, 0.0f, 60.0f),   // 300/min
        Make(Kind::Grind, 3, 300.0f, 0.0f, 60.0f),            // 300/min, after #2 (stable)
        Make(Kind::QuestObjective, 4, 900.0f, 0.0f, 60.0f),   // blocked
        Make(Kind::Errand, 5, 200.0f, 0.0f, 60.0f),           // 200/min
    };
    in[3].blockedReason = 1;
    Scored out[3];
    std::size_t const n = Rank(in, 5, w, out, 3);
    Require(n == 3, "top 3 written");
    Require(out[0].c == &in[1] && out[1].c == &in[2] && out[2].c == &in[4], "by value, ties in input order, blocked left out");
    Require(out[0].reason == Reason::BestValue, "reason best_value");
    Require(Near(out[0].xpPerMin, 300.0f) && Near(out[0].value, 300.0f), "scored fields");

    Scored again[3];
    Rank(in, 5, w, again, 3);
    for (std::size_t i = 0; i < 3; ++i)
        Require(again[i].c == out[i].c, "deterministic");

    Scored one[1];
    Require(Rank(in, 5, w, one, 1) == 1 && one[0].c == &in[1], "k = 1 keeps the best");
    Require(Rank(in, 5, w, one, 0) == 0, "k = 0 writes nothing");
    Require(Rank(nullptr, 5, w, one, 1) == 0, "no input");
    Require(Rank(in, 0, w, one, 1) == 0, "an empty list");

    Candidate solo[2] = {Make(Kind::Grind, 8, 50.0f, 0.0f, 60.0f), Make(Kind::QuestObjective, 9, 900.0f, 0.0f, 60.0f)};
    solo[1].blockedReason = 3;
    Scored s[2];
    Require(Rank(solo, 2, w, s, 2) == 1 && s[0].reason == Reason::OnlyCandidate, "only one eligible: only_candidate");

    Candidate inf[2] = {Make(Kind::Grind, 1, std::numeric_limits<float>::infinity(), 0.0f, 60.0f),
        Make(Kind::Grind, 2, 60.0f, 0.0f, 60.0f)};
    Weights full;
    full.dangerPenalty = 1.0f;
    inf[0].danger = 1.0f;   // inf x 0 = NaN
    Require(Rank(inf, 2, full, s, 2) == 1 && s[0].c == &inf[1], "a NaN value is not eligible");
}

void TestRankKeepsBestAcrossLongLists()
{
    Weights w;
    Candidate in[12];
    for (std::size_t i = 0; i < 12; ++i)
        in[i] = Make(Kind::QuestObjective, std::uint32_t(i), float((i * 7) % 12) * 60.0f, 0.0f, 60.0f);
    Scored out[3];
    Require(Rank(in, 12, w, out, 3) == 3, "three of twelve");
    Require(out[0].value >= out[1].value && out[1].value >= out[2].value, "sorted");
    Require(Near(out[0].value, 660.0f) && Near(out[1].value, 600.0f) && Near(out[2].value, 540.0f), "the three best of twelve");
}

// W2 / W3 (twow-repo#726): the mode rule, fail closed above 4, and 1..3 equal to the cohort parity rule.
void TestModelMode()
{
    for (std::uint32_t guid = 1; guid <= 4; ++guid)
    {
        bool const inB = ai::cohort::InB(guid);
        for (std::uint32_t key = 0; key <= 3; ++key)
            Require((ModelModeFor(key, inB) == ModelMode::Apply) == ai::cohort::Applies(key, guid), "modes 0..3 = cohort::Applies");
        Require(ModelModeFor(4, inB) == ModelMode::Shadow, "mode 4 = shadow for every bot");
        Require(ModelModeFor(5, inB) == ModelMode::Off && ModelModeFor(0xFFFFFFFFu, inB) == ModelMode::Off, "above 4 = off");
    }
}

// W2 / W3: a ValueParams with both parts off ranks exactly as the pin-3j rule (same picks, same values).
void TestModelOffIsPin3j()
{
    Weights w;
    w.turnInWorkSec = 5.0f;
    Candidate in[4] = {Make(Kind::QuestPickup, 1, 600.0f, 30.0f, 10.0f), Make(Kind::QuestObjective, 2, 600.0f, 30.0f, 120.0f),
        Make(Kind::QuestTurnIn, 3, 400.0f, 60.0f, 0.0f), Make(Kind::Grind, 4, 200.0f, 10.0f, 60.0f)};
    in[1].remaining = 0.2f;
    in[1].levelAbove = 4;
    in[0].destDeaths = 1;
    ValueParams off;
    Scored a[4], b[4];
    Require(Rank(in, 4, w, a, 4) == 4 && Rank(in, 4, w, b, 4, &off) == 4, "both rank four");
    for (int i = 0; i < 4; ++i)
        Require(a[i].c == b[i].c && Near(a[i].value, b[i].value) && a[i].reason == b[i].reason, "params off = old rule");
}

// W2: the pickup carries the whole quest ahead; the objective only what is missing, plus the finish.
void TestValueModel()
{
    Weights w;
    ValueParams p;
    p.valueModel = true;
    p.objectiveWorkSec = 120.0f;
    p.pickupWorkSec = 10.0f;
    p.finishSec = 60.0f;
    p.minRemaining = 0.1f;
    Candidate pick = Make(Kind::QuestPickup, 1, 600.0f, 30.0f, 10.0f);
    Candidate obj = Make(Kind::QuestObjective, 2, 600.0f, 30.0f, 120.0f);
    obj.remaining = 0.5f;
    // pickup: 30 + 10 + 120 + 60 = 220 s; objective: 30 + 60 + 60 = 150 s
    Require(Near(XpPerMinModel(pick, w, p), 600.0f * 60.0f / 220.0f), "pickup time base = route + pickup + objective + finish");
    Require(Near(XpPerMinModel(obj, w, p), 600.0f * 60.0f / 150.0f), "objective time base = route + work x remaining + finish");
    obj.remaining = 0.0f;
    Require(Near(ModelWorkSec(obj, w, p), 120.0f * 0.1f + 60.0f), "remaining has the MinRemaining floor");
    obj.remaining = 7.0f;
    Require(Near(ModelWorkSec(obj, w, p), 120.0f + 60.0f), "remaining above 1 is 1");
    // the old rule ranks the pickup first (10 s of work), the model the objective
    obj.remaining = 0.5f;
    Candidate in[2] = {pick, obj};
    Scored out[2];
    Require(Rank(in, 2, w, out, 2) == 2 && out[0].c->kind == Kind::QuestPickup, "old rule: the pickup wins");
    Require(Rank(in, 2, w, out, 2, &p) == 2 && out[0].c->kind == Kind::QuestObjective, "model: the half-done objective wins");
    Candidate turnIn = Make(Kind::QuestTurnIn, 3, 600.0f, 30.0f, 0.0f);
    w.turnInWorkSec = 5.0f;
    Require(Near(XpPerMinModel(turnIn, w, p), XpPerMin(turnIn, w)), "a turn-in is unchanged by the model");
    Candidate grind = Make(Kind::Grind, 4, 200.0f, 10.0f, 60.0f);
    Require(Near(XpPerMinModel(grind, w, p), XpPerMin(grind, w)), "a grind is unchanged by the model");
}

// W3: risk in seconds in the time base, capped, the level term for objectives only.
void TestDeathCost()
{
    Weights w;
    ValueParams p;
    p.deathCost = true;
    p.deathCostSec = 200.0f;
    p.riskPerLevel = 0.1f;
    p.riskPerDestDeath = 0.5f;
    p.riskMax = 0.9f;
    Candidate obj = Make(Kind::QuestObjective, 1, 600.0f, 60.0f, 120.0f);
    obj.levelAbove = 3;
    Require(Near(DeathRisk(obj, p), 0.3f), "three levels above = 0.3");
    Require(Near(XpPerMinModel(obj, w, p), 600.0f * 60.0f / (60.0f + 120.0f + 0.3f * 200.0f)), "risk x DeathCostSec in the time base");
    obj.destDeaths = 1;
    Require(Near(DeathRisk(obj, p), 0.8f), "plus one recorded death");
    obj.levelAbove = 9;
    Require(Near(DeathRisk(obj, p), 0.9f), "capped at RiskMax");
    p.riskMax = 1.0f;
    Require(Near(DeathRisk(obj, p), 0.95f), "RiskMax is at most 0.95");
    obj.levelAbove = -4;
    obj.destDeaths = 0;
    Require(Near(DeathRisk(obj, p), 0.0f), "a quest below the bot has no level risk");
    Candidate pick = Make(Kind::QuestPickup, 2, 600.0f, 60.0f, 10.0f);
    pick.levelAbove = 5;
    Require(Near(DeathRisk(pick, p), 0.0f), "the level term counts for objectives only");
    pick.destDeaths = 1;
    Require(Near(DeathRisk(pick, p), 0.5f), "a recorded death counts for every kind");
    // W3 alone keeps the old work times
    Require(Near(ModelWorkSec(pick, w, p), WorkSec(pick, w)), "W3 alone: the old work time");
    // a cost, never a veto: a risky candidate still ranks
    Candidate in[1] = {obj};
    in[0].levelAbove = 20;
    Scored out[1];
    Require(Rank(in, 1, w, out, 1, &p) == 1 && out[0].value > 0.0f, "a risky candidate keeps a value");

    // OB-60 F1: with W2 on in both rankings, only W3 separates them (the dc_diff comparison of the plan).
    ValueParams full;
    full.valueModel = true;
    full.finishSec = 60.0f;
    full.deathCost = true;
    full.deathCostSec = 300.0f;
    full.riskPerLevel = 0.2f;
    full.riskMax = 0.9f;
    ValueParams noDeath = full;
    noDeath.deathCost = false;
    Candidate a = Make(Kind::QuestObjective, 10, 600.0f, 30.0f, 120.0f);   // near, 4 levels above
    a.levelAbove = 4;
    Candidate b = Make(Kind::QuestObjective, 11, 600.0f, 90.0f, 120.0f);   // farther, equal level
    Candidate pair[2] = {a, b};
    Scored withDeath[1], without[1];
    Require(Rank(pair, 2, w, without, 1, &noDeath) == 1 && without[0].c->questId == 10, "W2 only: the near objective wins");
    Require(Rank(pair, 2, w, withDeath, 1, &full) == 1 && withDeath[0].c->questId == 11, "W2 + W3: the safe objective wins");
}
}

int main()
{
    TestXpPerMin();
    TestTurnInFirst();
    TestDanger();
    TestSwitchCostAndBrain();
    TestRankOrder();
    TestRankKeepsBestAcrossLongLists();
    TestModelMode();
    TestModelOffIsPin3j();
    TestValueModel();
    TestDeathCost();
    std::cout << "planner_policy_tests: OK\n";
    return 0;
}
