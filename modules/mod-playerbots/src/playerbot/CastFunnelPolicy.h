#pragma once

#include <atomic>
#include <cstdint>
#include <string>

// Per-spell cast funnel for the ROT-01 U2 retest (twow-repo#602; OB-10 07.12.2026 after the casters48 arm A RESULT d1b1eb0c):
// AiPlayerbot.Rotation.CastFunnel (0 off = default, 1 on; log only). The [RotCast] rows print only the top 25 keys a minute and
// the top 40 an hour, so a rare cast such as Cold Snap never shows there, and "no row" is not "0 casts". The funnel counts every
// step of a fixed short list of spells outside the [RotCast] book: action useful (the aura check), possible (CanCastSpell, with
// the last refusal code), start (PlayerbotAI::CastSpell) and the server's answer (SMSG_CAST_RESULT, with the last fail code).
// The trigger fires stay in "[MageWarlockTriggerFix] summary". For Soul Link the trigger's three conditions are counted one by
// one (evaluated, spell known, aura missing, pet), so 0 fires can be told apart from a trigger that is never evaluated.
// The counts ride on the CastTrace hooks (RotEval / RotStart / the SMSG_CAST_RESULT block), so the switch needs
// AiPlayerbot.Rotation.CastTrace = 1; without it the switch is 0 with an error line.
//
// Pure: no project include, no lock, no allocation in the counters. The atomics are the minute counters (map threads write, the
// world thread reads and takes them).
namespace ai::cast_funnel
{
// Vanilla/Turtle ids (OB-50 spec-rotations v3; MageWarlockTriggerFixPolicy.h).
constexpr std::uint32_t ColdSnapSpellId = 12472;
constexpr std::uint32_t SoulLinkSpellId = 19028;

enum Spell : std::uint8_t { ColdSnap, SoulLink, SpellCount };

enum Stage : std::uint8_t
{
    UsefulYes, UsefulNo, PossibleYes, PossibleNo, StartOk, StartFail, ServerOk, ServerFail, ServerOther, StageCount
};

// 0 or 1; 1 needs the cast trace (the hooks it counts on). Anything else, or 1 without the trace, is 0 and the caller writes an
// error line (bad = true).
inline std::uint32_t ClampMode(std::int32_t value, bool castTrace, bool& bad)
{
    bad = (value != 0 && value != 1) || (value == 1 && !castTrace);
    return value == 1 && castTrace ? 1u : 0u;
}

// The funnel index of a spell id from SMSG_CAST_RESULT, or -1.
inline int IndexOfId(std::uint32_t spellId)
{
    if (spellId == ColdSnapSpellId)
        return ColdSnap;
    if (spellId == SoulLinkSpellId)
        return SoulLink;
    return -1;
}

// The funnel index of a spell action's name ("cold snap", "soul link": the names the actions are built with), or -1.
inline int IndexOfName(std::string const& name)
{
    if (name == "cold snap")
        return ColdSnap;
    if (name == "soul link")
        return SoulLink;
    return -1;
}

inline char const* Name(int index)
{
    return index == ColdSnap ? "cold_snap" : index == SoulLink ? "soul_link" : "unknown";
}

inline std::uint32_t Id(int index)
{
    return index == ColdSnap ? ColdSnapSpellId : index == SoulLink ? SoulLinkSpellId : 0;
}

// A server code (RotCastPolicy.h ServerCode: 0xFF ok, a SpellCastResult byte for a fail, ServerOther / ServerShort) as a stage.
inline Stage ServerStage(std::uint16_t code, std::uint16_t resultOk, std::uint16_t serverOther, std::uint16_t serverShort)
{
    if (code == resultOk)
        return ServerOk;
    if (code == serverOther || code == serverShort)
        return ServerOther;
    return ServerFail;
}

// Per-minute counts (increments over all bots). lastEvalFail / lastServerFail: the code of the last refusal (0 = none this minute).
struct Counters
{
    std::atomic<std::uint64_t> stage[SpellCount][StageCount] {};
    std::atomic<std::uint16_t> lastEvalFail[SpellCount] {};
    std::atomic<std::uint16_t> lastServerFail[SpellCount] {};
    // Soul Link trigger checks with MageWarlockTriggerFix on: evaluated, and of those: spell known, aura missing, pet target set.
    std::atomic<std::uint64_t> soulLinkEvaluated {};
    std::atomic<std::uint64_t> soulLinkHasSpell {};
    std::atomic<std::uint64_t> soulLinkNoAura {};
    std::atomic<std::uint64_t> soulLinkPet {};
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}

inline void Record(int index, Stage stage, std::uint16_t code)
{
    if (index < 0 || index >= SpellCount || stage >= StageCount)
        return;
    Counters& c = Global();
    c.stage[index][stage].fetch_add(1, std::memory_order_relaxed);
    if (stage == PossibleNo)
        c.lastEvalFail[index].store(code, std::memory_order_relaxed);
    else if (stage == ServerFail)
        c.lastServerFail[index].store(code, std::memory_order_relaxed);
}

inline void SoulLinkConditions(bool hasSpell, bool noAura, bool pet)
{
    Counters& c = Global();
    c.soulLinkEvaluated.fetch_add(1, std::memory_order_relaxed);
    if (hasSpell)
        c.soulLinkHasSpell.fetch_add(1, std::memory_order_relaxed);
    if (noAura)
        c.soulLinkNoAura.fetch_add(1, std::memory_order_relaxed);
    if (pet)
        c.soulLinkPet.fetch_add(1, std::memory_order_relaxed);
}

// A spell's line is written only when one of its stages moved this minute.
inline bool AnyCount(std::uint64_t const (&v)[StageCount])
{
    for (std::uint64_t n : v)
        if (n != 0)
            return true;
    return false;
}

// "[CastFunnel] spell=<id> name=<name> useful=<yes>/<no> possible=<yes>/<no> last_eval_fail=<code> start=<ok>/<fail>
// server=<ok>/<fail>/<other> last_server_fail=<code>" and "[CastFunnel] soul_link_cond evaluated= has_spell= no_aura= pet="
// once per minute when a count moved (RotCastTrace.cpp; called from RandomPlayerbotMgr, world thread).
void Report();
}
