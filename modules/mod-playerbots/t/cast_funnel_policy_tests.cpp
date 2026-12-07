// Per-spell cast funnel for the ROT-01 U2 retest (twow-repo#602; OB-10 07.12.2026): AiPlayerbot.Rotation.CastFunnel, pure parts
// (CastFunnelPolicy.h). The key clamp (0/1, and 1 only with the cast trace), the spell list by id and by action name, the server
// code as a stage, the counters (one stage per call, the last refusal code kept), the Soul Link conditions counted one by one, and
// no line without a count.
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "CastFunnelPolicy.h"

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
    using namespace ai::cast_funnel;

    // 1. Key clamp: 0/1 only, and 1 needs the cast trace (the funnel counts on its hooks).
    bool bad = true;
    Require(ClampMode(0, false, bad) == 0 && !bad, "0 = off, not flagged (trace off)");
    Require(ClampMode(0, true, bad) == 0 && !bad, "0 = off, not flagged (trace on)");
    Require(ClampMode(1, true, bad) == 1 && !bad, "1 with the trace = on");
    Require(ClampMode(1, false, bad) == 0 && bad, "1 without the trace = off, flagged");
    Require(ClampMode(2, true, bad) == 0 && bad, "2 = off, flagged");
    Require(ClampMode(-1, true, bad) == 0 && bad, "-1 = off, flagged");

    // 2. The spell list: by the SMSG_CAST_RESULT id and by the action's name; anything else is not counted.
    Require(IndexOfId(12472) == ColdSnap && IndexOfId(19028) == SoulLink, "ids on the list");
    Require(IndexOfId(11958) == -1 && IndexOfId(12042) == -1 && IndexOfId(0) == -1, "Ice Block, Arcane Power, 0: not on the list");
    Require(IndexOfName("cold snap") == ColdSnap && IndexOfName("soul link") == SoulLink, "action names on the list");
    Require(IndexOfName("ice block") == -1 && IndexOfName("Cold Snap") == -1 && IndexOfName("") == -1, "other names: not counted");
    Require(Id(ColdSnap) == ColdSnapSpellId && Id(SoulLink) == SoulLinkSpellId && Id(-1) == 0, "index -> id");
    Require(std::string(Name(ColdSnap)) == "cold_snap" && std::string(Name(SoulLink)) == "soul_link", "index -> name");

    // 3. Server code -> stage (RotCastPolicy.h: 0xFF ok, 0x303 other, 0x304 short, a result byte = fail).
    Require(ServerStage(0xFF, 0xFF, 0x303, 0x304) == ServerOk, "ok");
    Require(ServerStage(0x303, 0xFF, 0x303, 0x304) == ServerOther && ServerStage(0x304, 0xFF, 0x303, 0x304) == ServerOther, "other / short");
    Require(ServerStage(0x0C, 0xFF, 0x303, 0x304) == ServerFail, "a result byte = fail");

    // 4. Counters: one stage per call, the last refusal code kept; out-of-list calls change nothing.
    Counters& c = Global();
    Require(c.stage[ColdSnap][StartOk].load() == 0 && c.soulLinkEvaluated.load() == 0, "counters start at 0");
    Record(ColdSnap, PossibleNo, 0x48);
    Record(ColdSnap, PossibleNo, 0x0C);
    Record(ColdSnap, ServerFail, 0x1E);
    Record(SoulLink, UsefulYes, 0);
    Record(-1, StartOk, 0);
    Record(SpellCount, StartOk, 0);
    Require(c.stage[ColdSnap][PossibleNo].load() == 2 && c.lastEvalFail[ColdSnap].load() == 0x0C, "possible-no counted, last code kept");
    Require(c.stage[ColdSnap][ServerFail].load() == 1 && c.lastServerFail[ColdSnap].load() == 0x1E, "server fail counted, code kept");
    Require(c.stage[SoulLink][UsefulYes].load() == 1 && c.stage[SoulLink][StartOk].load() == 0, "one stage per call");
    Require(c.stage[ColdSnap][StartOk].load() == 0, "out-of-list index ignored");

    // 5. Soul Link conditions: evaluated always, each condition on its own.
    SoulLinkConditions(true, false, true);
    SoulLinkConditions(false, true, false);
    Require(c.soulLinkEvaluated.load() == 2 && c.soulLinkHasSpell.load() == 1 && c.soulLinkNoAura.load() == 1 && c.soulLinkPet.load() == 1,
        "conditions counted one by one");

    // 6. No line without a count.
    std::uint64_t none[StageCount] = {};
    std::uint64_t one[StageCount] = {};
    one[ServerOther] = 1;
    Require(!AnyCount(none) && AnyCount(one), "line only with a count");

    std::cout << "cast_funnel_policy: all checks passed\n";
    return 0;
}
