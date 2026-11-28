#pragma once

#include <cstddef>
#include <cstdint>

// A3 step 3 (ADR-0041 + amendment 2026-11-06, OB-00 06.11.2026; AiPlayerbot.Supervisor, default 0): the activity planner's pure
// rules. Design: ws-00/projekt-durchleuchtung/A3-S3-ENTWURF.md (c98e6ded), section 1.6. The planner ranks activities by value:
//   value = XpPerMin x (1 - dangerPenalty x danger) - switchCost x [zone change] + brainBonusMax x brainPref / 255
// "Turn-in first" falls out of the value (a turn-in has a small work time), it is no relevance boost. All weights are parameters
// (a PREREG sets them), never constants here. No game types, no config reads, no locks, no log calls. Nothing in the game calls
// these yet: the planner pair does, behind the switch and with its own A/B, after the quest-book core verdict and QB1/QB3
// (OB-00 06.11.2026).
namespace ai::planner
{
enum class Kind : std::uint8_t
{
    QuestObjective = 0,
    QuestTurnIn = 1,
    QuestPickup = 2,
    Grind = 3,
    Profession = 4,
    Errand = 5,
    Rest = 6,
};

inline char const* KindName(Kind kind)
{
    switch (kind)
    {
        case Kind::QuestObjective: return "quest_objective";
        case Kind::QuestTurnIn: return "quest_turnin";
        case Kind::QuestPickup: return "quest_pickup";
        case Kind::Grind: return "grind";
        case Kind::Profession: return "profession";
        case Kind::Errand: return "errand";
        case Kind::Rest: return "rest";
    }
    return "unknown";
}

// Filled by the adapter (a later pair) from the game: numbers and ids only.
struct Candidate
{
    Kind kind = Kind::QuestObjective;
    std::uint32_t questId = 0;
    std::uint32_t entry = 0;
    std::uint32_t destId = 0;
    std::uint32_t mapId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float xp = 0.0f;           // Quest::XPValue, or mob XP x expected kills for a grind window
    float followUpXp = 0.0f;   // follow-up quest (quest book, step 2); 0 until the quest book delivers it
    float routeSec = 0.0f;     // cached route cost
    float workSec = 0.0f;      // QB1/QB3 expected work; a parameter default until then
    float restSec = 0.0f;      // expected rest from the RestGate thresholds; a parameter
    float danger = 0.0f;       // 0..1 (danger map, destination deaths, camp block)
    bool zoneChange = false;   // the activity is in another zone than the bot
    std::uint8_t blockedReason = 0;   // != 0: not eligible (route danger, suppressed, QB2 mark, R9 close memory)
    std::uint8_t brainPref = 0;       // 0..255 bot brain preference (with a TTL, section 3 of the design)
    // W2 / W3 (twow-repo#726, OB-10 planner review 921038f9; Planner.ValueModel / Planner.DeathCost, default 0): filled only
    // when one of the two keys is not 0; read only by the ValueParams path below. Key 0 never reads them.
    float remaining = 1.0f;           // W2: share of the quest's counted objectives still missing (0..1; 1 = none counted)
    std::int16_t levelAbove = 0;      // W3: quest level - bot level (objectives)
    std::uint8_t destDeaths = 0;      // W3: the bot's own death record at this destination (DestinationDeathPolicy.h)
};

// W2 / W3 (twow-repo#726; design ws-10/planer-prereg-w2w3w4/DESIGN-PREREG-W2-VALUEMODEL-v0.1.md, -W3-DEATHCOST-v0.1.md): the
// value model "time until the XP lands" (W2) and death as a cost in seconds (W3). Every number is a parameter the PREREG sets.
// Rank without ValueParams (nullptr) is the pin-3j ranking, unchanged.
struct ValueParams
{
    bool valueModel = false;          // W2 on for this rank
    float objectiveWorkSec = 120.0f;  // the work of a full objective
    float pickupWorkSec = 10.0f;      // talk and accept
    float finishSec = 0.0f;           // last objective -> reward (route back and hand-in)
    float minRemaining = 0.1f;        // floor of Candidate::remaining
    bool deathCost = false;           // W3 on for this rank
    float deathCostSec = 0.0f;        // the cost of one death
    float riskPerLevel = 0.0f;        // per quest level above the bot (objectives only)
    float riskPerDestDeath = 0.0f;    // per recorded death at the destination
    float riskMax = 0.9f;             // cap (< 1: a cost, never a veto)
};

struct Weights
{
    float dangerPenalty = 0.0f;   // 0..1 share of the value a fully dangerous activity loses
    float switchCost = 0.0f;      // value lost by a zone change
    float brainBonusMax = 0.0f;   // cap of the bot brain bonus (brainPref 255)
    float turnInWorkSec = 0.0f;   // the work time of a turn-in (replaces workSec for QuestTurnIn)
};

// Why the top pick won (the reason= field of the [Plan] line).
enum class Reason : std::uint8_t
{
    Alternative = 0,     // not the pick
    BestValue = 1,
    TurnInFirst = 2,     // the pick is a turn-in
    OnlyCandidate = 3,   // nothing else was eligible
    // A3 step 3 planner P-2 (A3-S3-PLANER-ENTWURF.md v0.3 section 7, OB-10 N2): the reasons of the planner in the tick.
    Incumbent = 4,       // the pick stays (margin or bind time)
    R1Hold = 5,          // below the start zone level: no next zone
    DeadTarget = 6,      // the W8 dead target wait or close
    BandTableOff = 7,    // no band table: the plan zone is the current zone
    MaxHold = 8,         // a complete quest held longer than MaxHoldSec: its turn-in wins
    BackToBand = 9,      // no destination with an empty log outside the band: back to the band zone
    RepeatCap = 10,      // a repeatable quest held back by the re-take rule
};

inline char const* ReasonName(Reason reason)
{
    switch (reason)
    {
        case Reason::Alternative: return "alt";
        case Reason::BestValue: return "best_value";
        case Reason::TurnInFirst: return "turnin_first";
        case Reason::OnlyCandidate: return "only_candidate";
        case Reason::Incumbent: return "incumbent";
        case Reason::R1Hold: return "r1_hold";
        case Reason::DeadTarget: return "dead_target";
        case Reason::BandTableOff: return "band_table_off";
        case Reason::MaxHold: return "max_hold";
        case Reason::BackToBand: return "back_to_band";
        case Reason::RepeatCap: return "repeat_cap";
    }
    return "unknown";
}

struct Scored
{
    Candidate const* c = nullptr;
    float xpPerMin = 0.0f;
    float value = 0.0f;
    Reason reason = Reason::Alternative;
};

// The time base never drops below one second, so a zero route (already there) gives a finite rate.
constexpr float kMinTotalSec = 1.0f;

inline float NonNegative(float v)
{
    return v > 0.0f ? v : 0.0f;   // NaN and negatives become 0
}

inline float Clamp01(float v)
{
    if (!(v > 0.0f))
        return 0.0f;
    return v < 1.0f ? v : 1.0f;
}

inline float WorkSec(Candidate const& c, Weights const& w)
{
    return c.kind == Kind::QuestTurnIn ? NonNegative(w.turnInWorkSec) : NonNegative(c.workSec);
}

// (xp + followUpXp) per minute of route + work + rest.
inline float XpPerMin(Candidate const& c, Weights const& w)
{
    float total = NonNegative(c.routeSec) + WorkSec(c, w) + NonNegative(c.restSec);
    if (total < kMinTotalSec)
        total = kMinTotalSec;
    return (NonNegative(c.xp) + NonNegative(c.followUpXp)) * 60.0f / total;
}

inline float Value(Candidate const& c, Weights const& w)
{
    float const keep = 1.0f - Clamp01(w.dangerPenalty) * Clamp01(c.danger);
    float value = XpPerMin(c, w) * keep;
    if (c.zoneChange)
        value -= NonNegative(w.switchCost);
    value += NonNegative(w.brainBonusMax) * float(c.brainPref) / 255.0f;
    return value;
}

// W2 / W3: the mode of Planner.ValueModel / Planner.DeathCost for one bot. 0 off, 1 all, 2 cohort B (odd low guid), 3 cohort A,
// 4 shadow (all bots rank both ways, the old rule decides, the difference is counted). Any other value is off (fail closed).
enum class ModelMode : std::uint8_t
{
    Off = 0,
    Apply = 1,
    Shadow = 2,
};

inline ModelMode ModelModeFor(std::uint32_t key, bool cohortB)
{
    switch (key)
    {
        case 1: return ModelMode::Apply;
        case 2: return cohortB ? ModelMode::Apply : ModelMode::Off;
        case 3: return cohortB ? ModelMode::Off : ModelMode::Apply;
        case 4: return ModelMode::Shadow;
        default: return ModelMode::Off;
    }
}

// W2: the work of a candidate under the value model (time until its quest XP lands).
inline float ModelWorkSec(Candidate const& c, Weights const& w, ValueParams const& p)
{
    if (!p.valueModel)
        return WorkSec(c, w);
    float const objective = NonNegative(p.objectiveWorkSec);
    switch (c.kind)
    {
        case Kind::QuestObjective:
        {
            float const floor = Clamp01(p.minRemaining);
            float share = Clamp01(c.remaining);
            if (share < floor)
                share = floor;
            return objective * share + NonNegative(p.finishSec);
        }
        case Kind::QuestPickup:
            return NonNegative(p.pickupWorkSec) + objective + NonNegative(p.finishSec);
        default:
            return WorkSec(c, w);
    }
}

// W3: the death risk of a candidate (0..riskMax, riskMax at most 0.95). The level term counts for objectives only.
inline float DeathRisk(Candidate const& c, ValueParams const& p)
{
    if (!p.deathCost)
        return 0.0f;
    float risk = NonNegative(p.riskPerDestDeath) * float(c.destDeaths);
    if (c.kind == Kind::QuestObjective && c.levelAbove > 0)
        risk += NonNegative(p.riskPerLevel) * float(c.levelAbove);
    float cap = Clamp01(p.riskMax);
    if (cap > 0.95f)
        cap = 0.95f;
    if (!(risk > 0.0f))
        return 0.0f;
    return risk < cap ? risk : cap;
}

// W2 / W3: XpPerMin with the model work and the death cost in the time base.
inline float XpPerMinModel(Candidate const& c, Weights const& w, ValueParams const& p)
{
    float total = NonNegative(c.routeSec) + ModelWorkSec(c, w, p) + NonNegative(c.restSec) +
        DeathRisk(c, p) * NonNegative(p.deathCostSec);
    if (total < kMinTotalSec)
        total = kMinTotalSec;
    return (NonNegative(c.xp) + NonNegative(c.followUpXp)) * 60.0f / total;
}

// The same value as Value, on the model rate.
inline float ValueModel(Candidate const& c, Weights const& w, ValueParams const& p)
{
    float const keep = 1.0f - Clamp01(w.dangerPenalty) * Clamp01(c.danger);
    float value = XpPerMinModel(c, w, p) * keep;
    if (c.zoneChange)
        value -= NonNegative(w.switchCost);
    value += NonNegative(w.brainBonusMax) * float(c.brainPref) / 255.0f;
    return value;
}

// Ranks the eligible candidates (blockedReason == 0, value not NaN) by value, highest first, and writes the best k into out. Equal values keep
// the input order (stable), so the same input always gives the same pick. Returns how many were written.
// W2 / W3: p == nullptr (the default, and key 0) is the pin-3j rule; p set ranks by ValueModel.
inline std::size_t Rank(Candidate const* in, std::size_t n, Weights const& w, Scored* out, std::size_t k, ValueParams const* p = nullptr)
{
    if (!in || !out || k == 0)
        return 0;
    std::size_t written = 0;
    std::size_t eligible = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        Candidate const& c = in[i];
        if (c.blockedReason)
            continue;
        Scored s;
        s.c = &c;
        s.xpPerMin = p ? XpPerMinModel(c, w, *p) : XpPerMin(c, w);
        s.value = p ? ValueModel(c, w, *p) : Value(c, w);
        if (!(s.value == s.value))
            continue;   // NaN (an infinite input): not eligible
        ++eligible;
        // insertion: after every entry with a value >= this one (stable)
        std::size_t pos = written;
        while (pos > 0 && out[pos - 1].value < s.value)
            --pos;
        if (pos >= k)
            continue;
        std::size_t const last = written < k ? written : k - 1;
        for (std::size_t j = last; j > pos; --j)
            out[j] = out[j - 1];
        out[pos] = s;
        if (written < k)
            ++written;
    }
    for (std::size_t i = 0; i < written; ++i)
        out[i].reason = Reason::Alternative;
    if (written)
    {
        if (eligible == 1)
            out[0].reason = Reason::OnlyCandidate;
        else if (out[0].c->kind == Kind::QuestTurnIn)
            out[0].reason = Reason::TurnInFirst;
        else
            out[0].reason = Reason::BestValue;
    }
    return written;
}
}
