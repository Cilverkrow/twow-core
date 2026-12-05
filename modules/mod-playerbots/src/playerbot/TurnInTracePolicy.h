#pragma once

// twow-repo#601 (AiPlayerbot.ActivityTrace.TurnIn, OB-00 04.12.2026, log only, default 0): one [QuestTurnIn] line per quest a bot
// hands in. The live pin 3s log proxy (OB-30 c52bdcb2, CLI-Deep RESULT 05911ee7) had no turn-in line except [QuestReward], which
// is written only for 2-5 reward choices: 22 of 540 bots had none in 24 h, 12 of them turned in 0-choice quests all day. This line
// covers every choice count. It is written at the bot's three reward notes (the same places as TeleNoteTurnIn): the reward packet
// of RewardQuest with announce = true (xp and money as the core sent them) and the two announce = false calls (RewardNoItem,
// RewardAction; xp and money as the change of the bot's total XP and money around the call). The core's own auto-rewards
// (Player.cpp, RewardQuest from the core with announce = false) are not seen, as for [BotHour]. xp is the core's quest XP, before
// the AiPlayerbot.XPRate correction of free bots; the packet of a turn-in that dings the level cap carries xp 0 and the max-level
// money (the core checks the level after GiveXP). Plain data, no game types.

#include <cstdint>
#include <cstdio>
#include <string>

namespace ai::turnin_trace
{
enum class Source : std::uint8_t
{
    Packet = 0,   // SMSG_QUESTGIVER_QUEST_COMPLETE (RewardQuest with announce = true)
    Direct = 1,   // RewardQuest with announce = false and a mark before it
    Unmarked = 2, // announce = false without a mark for this quest: xp and money unknown (-1)
};

inline char const* SourceName(Source s)
{
    switch (s)
    {
        case Source::Packet: return "packet";
        case Source::Direct: return "direct";
        case Source::Unmarked: return "unmarked";
    }
    return "-";
}

// The planner's tier as PlanState::lastTier keeps it since #1259 (tier + 1: A = 1, B = 2, C = 3; 0 = no plan yet); anything else,
// and the planner off, is "-". The same mapping as ai::death_context::TierText (the policy test checks all 256 values).
inline char const* TierLabel(std::uint8_t tier)
{
    switch (tier)
    {
        case 1: return "A";
        case 2: return "B";
        case 3: return "C";
    }
    return "-";
}

// The bot's total XP: the XP of all levels below its level plus the XP of the current one (as TeleSnapshot counts it).
struct XpMark
{
    std::uint32_t questId = 0;   // 0 = no mark
    std::uint64_t xpTotal = 0;
    std::uint32_t money = 0;
};

// The change between the mark and now; -1 when the mark is for another quest (or none).
inline std::int64_t XpGained(XpMark const& m, std::uint32_t questId, std::uint64_t xpTotalNow)
{
    if (!m.questId || m.questId != questId)
        return -1;
    return xpTotalNow >= m.xpTotal ? std::int64_t(xpTotalNow - m.xpTotal) : 0;
}

inline std::int64_t MoneyChange(XpMark const& m, std::uint32_t questId, std::uint32_t moneyNow)
{
    if (!m.questId || m.questId != questId)
        return -1;
    return std::int64_t(moneyNow) - std::int64_t(m.money);
}

struct Facts
{
    std::uint32_t guid = 0;
    std::uint32_t level = 0;        // after the reward
    std::uint32_t questId = 0;
    std::uint32_t questLevel = 0;
    std::uint32_t choices = 0;      // reward choices of the quest (0..6); [QuestReward] exists only for 2+
    bool repeatable = false;
    std::int64_t xp = -1;           // -1 = unknown
    std::int64_t money = -1;        // copper; packet: the quest's money (negative = required money); direct: the change
    Source source = Source::Packet;
    std::uint8_t planTier = 0;      // PlanState::lastTier (tier + 1, 0 = none)
    char const* planKind = nullptr; // the planner's current pick (nullptr = none)
    std::uint32_t planQuest = 0;
};

// "[QuestTurnIn] bot= level= quest= ql= choices= rep= xp= money= src=packet|direct|unmarked plan_tier=A|B|C|- plan_pick=<kind>:<quest>|-
// plan_match=0|1" - plan_match=1: the planner's current pick is this quest.
inline std::string FormatLine(Facts const& f)
{
    char pick[48];
    if (f.planKind)
        std::snprintf(pick, sizeof(pick), "%s:%u", f.planKind, f.planQuest);
    else
        std::snprintf(pick, sizeof(pick), "-");
    char buf[320];
    std::snprintf(buf, sizeof(buf),
        "[QuestTurnIn] bot=%u level=%u quest=%u ql=%u choices=%u rep=%u xp=%lld money=%lld src=%s plan_tier=%s plan_pick=%s "
        "plan_match=%u",
        f.guid, f.level, f.questId, f.questLevel, f.choices, f.repeatable ? 1u : 0u, static_cast<long long>(f.xp),
        static_cast<long long>(f.money), SourceName(f.source), TierLabel(f.planTier), pick,
        f.planKind && f.planQuest == f.questId ? 1u : 0u);
    return buf;
}
}
