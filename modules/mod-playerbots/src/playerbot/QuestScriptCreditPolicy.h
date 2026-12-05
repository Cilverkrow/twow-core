#pragma once

// AiPlayerbot.QuestScriptCredit (bug fix, default 0; 1 only after the acceptance unit and OB-10): quests whose objective is a kill
// credit on a helper creature with no spawn, given by a GameObject script when the player uses the object. Quest 40003 "Hookah for
// Your Troubles": the objective is helper 60301 (0 spawns); go_shagu_shisha (pGOHello) on GO 2010700 gives KilledMonster(60301)
// and casts 26389 (Strawberry Schnapps: inebriate + trigger 26390, a dummy glow aura) on the user. Live: 13 holders, 0 rewards in
// 24 h. Two causes: no travel destination (the helper has no spawn) and the bot's GO-use gate wants GO_STATE_READY while both
// spawns are GO_STATE_ACTIVE (DB state 0; the core's use path has no state check). The table maps each row to the GO the bot uses.
// Plain data, no game types: the unit test checks the lookup, the caps and the line formats.

#include <cstdint>
#include <cstdio>
#include <string>

namespace ai::quest_script_credit
{
struct Row
{
    std::uint32_t quest;
    std::uint32_t objective;   // 0..3, the ReqCreatureOrGOId slot of the helper
    std::uint32_t helper;      // the credit creature (no spawn)
    std::uint32_t go;          // the GameObject whose script gives the credit
};

inline constexpr Row kTable[] = {
    {40003u, 0u, 60301u, 2010700u},   // Hookah for Your Troubles / Shagu's Shisha (go_shagu_shisha)
};

inline constexpr std::uint32_t kMaxUses = 2;            // failed uses per bot and quest (OB-10 D3 i: no use loop); in memory for the
                                                        // session, cleared on a credit, a relog starts again
inline constexpr std::uint32_t kMaxReasserts = 5;       // rpg target re-asserts per WORK phase (OB-10 d-1)
inline constexpr std::uint32_t kReassertGapMs = 10000;  // at most one re-assert per 10 s (OB-10 d-1)
inline constexpr float kSearchYards = 20.0f;            // GO search around the bot, on its own map

// 1 = on; every other value is off (fail closed; the config load logs and clears anything but 0 and 1).
inline constexpr bool KeyOn(std::uint32_t key) { return key == 1u; }

// The row of a GO entry, nullptr if none. A constexpr loop over the table, no allocation (OB-10 condition 4).
inline constexpr Row const* RowForGo(std::uint32_t goEntry)
{
    for (Row const& row : kTable)
        if (row.go == goEntry)
            return &row;
    return nullptr;
}

// Travel destinations keep GameObjects as negative entries.
inline constexpr Row const* RowForDestinationEntry(std::int32_t entry)
{
    return entry < 0 ? RowForGo(static_cast<std::uint32_t>(-static_cast<std::int64_t>(entry))) : nullptr;
}

// The relation map's objective bit for a row: the same rule as the generic objective loop (1 << (objective + 1)).
inline constexpr std::uint8_t ObjectiveFlag(Row const& row) { return static_cast<std::uint8_t>(1u << (row.objective + 1u)); }

// "need quest objective" qualifier ("<quest>,<objective>") and the per-bot use counter ("manual int").
inline std::string NeedQualifier(Row const& row) { return std::to_string(row.quest) + "," + std::to_string(row.objective); }
inline std::string UsesQualifier(Row const& row) { return "qsc uses " + std::to_string(row.quest); }

// Boot check of a row against the DB templates; nullptr = ok, else the skip reason (no silent inert row).
inline char const* BootSkipReason(bool questFound, std::int32_t reqCreatureOrGo, bool helperFound, bool goFound, Row const& row)
{
    if (!questFound)
        return "quest_missing";
    if (row.objective >= 4u || reqCreatureOrGo != static_cast<std::int32_t>(row.helper))
        return "objective_mismatch";
    if (!helperFound)
        return "helper_missing";
    if (!goFound)
        return "go_missing";
    return nullptr;
}

// "[QuestScriptCredit] boot quest= obj= helper= go= result=ok|skip:<reason>"
inline std::string FormatBootLine(Row const& row, char const* skipReason)
{
    char buf[160];
    std::snprintf(buf, sizeof(buf), "[QuestScriptCredit] boot quest=%u obj=%u helper=%u go=%u result=%s%s", row.quest, row.objective,
        row.helper, row.go, skipReason ? "skip:" : "ok", skipReason ? skipReason : "");
    return buf;
}

// H3b (OB-10 d-1): the re-assert of the rpg target in WORK has its own bound, independent of the use cap. One re-assert at most
// every kReassertGapMs, at most kMaxReasserts per WORK phase; then the bot leaves the GO for this phase (one reassert_cap line).
struct ReassertState
{
    std::uint32_t count = 0;
    std::uint32_t lastMs = 0;
    bool capped = false;
};

enum class Reassert : std::uint8_t
{
    Set = 0,      // set the target now (count + 1)
    Wait = 1,     // the last re-assert is < kReassertGapMs ago
    Cap = 2,      // the cap is reached now: log reassert_cap once, then Capped
    Capped = 3,   // already capped in this phase
};

// nowMs is a wrapping millisecond clock; the gap is computed modulo 2^32.
inline Reassert NextReassert(ReassertState& s, std::uint32_t nowMs)
{
    if (s.capped)
        return Reassert::Capped;
    if (s.count >= kMaxReasserts)
    {
        s.capped = true;
        return Reassert::Cap;
    }
    if (s.count && static_cast<std::uint32_t>(nowMs - s.lastMs) < kReassertGapMs)
        return Reassert::Wait;
    ++s.count;
    s.lastMs = nowMs;
    return Reassert::Set;
}

struct UseFacts
{
    std::uint32_t guid = 0;
    std::uint32_t level = 0;
    std::uint32_t quest = 0;
    std::uint32_t objective = 0;
    std::uint32_t go = 0;
    std::uint32_t goGuid = 0;
    float dist = 0.0f;
    bool coreRange = false;          // GameObject::IsAtInteractDistance (the core's own range test)
    std::uint32_t goState = 0;       // GOState: 0 active, 1 ready, 2 active alternative
    std::uint32_t uses = 0;          // this use included
    std::uint32_t reasserts = 0;     // H3b re-asserts in the current WORK phase
    std::uint32_t statusBefore = 0;  // QuestStatus from the raw quest status map
    std::uint32_t countBefore = 0;
    std::uint32_t countAfter = 0;
    std::uint32_t statusAfter = 0;
};

inline bool Credited(UseFacts const& f) { return f.countAfter > f.countBefore || (f.statusAfter != f.statusBefore && f.statusAfter == 1u); }

// "[QuestScriptCredit] bot= level= quest= obj= go= guid= dist= core_range= go_state= uses= reasserts= status_before= count_before=
// count_after= status_after= result=credit|no_effect" (status 1 = QUEST_STATUS_COMPLETE)
inline std::string FormatUseLine(UseFacts const& f)
{
    char buf[400];
    std::snprintf(buf, sizeof(buf),
        "[QuestScriptCredit] bot=%u level=%u quest=%u obj=%u go=%u guid=%u dist=%.1f core_range=%u go_state=%u uses=%u reasserts=%u "
        "status_before=%u count_before=%u count_after=%u status_after=%u result=%s",
        f.guid, f.level, f.quest, f.objective, f.go, f.goGuid, static_cast<double>(f.dist), f.coreRange ? 1u : 0u, f.goState, f.uses,
        f.reasserts, f.statusBefore, f.countBefore, f.countAfter, f.statusAfter, Credited(f) ? "credit" : "no_effect");
    return buf;
}

// "[QuestScriptCredit] bot= level= quest= go= event=reassert_cap reasserts= uses=" (once per capped WORK phase)
inline std::string FormatCapLine(std::uint32_t guid, std::uint32_t level, Row const& row, std::uint32_t reasserts, std::uint32_t uses)
{
    char buf[200];
    std::snprintf(buf, sizeof(buf), "[QuestScriptCredit] bot=%u level=%u quest=%u go=%u event=reassert_cap reasserts=%u uses=%u", guid,
        level, row.quest, row.go, reasserts, uses);
    return buf;
}
}
