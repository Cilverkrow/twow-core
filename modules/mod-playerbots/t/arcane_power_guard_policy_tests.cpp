// Arcane Power mana guard (twow-repo#602 ROT-01; design v0.4 after the OB-10 review 05.12.2026): AiPlayerbot.Rotation.ArcanePowerManaGuard,
// pure parts (ArcanePowerGuardPolicy.h). The key clamps (0/1 only, reserve 0..60), the script's arithmetic (drain per tick, kill
// floor at mana * 10 < max, ticks left), gate 1 (start) and gate 2 (casts while the aura is up) at their exact edges, the mana
// shield rule both ways, the fail-closed spell data check, the death window (wrap-safe) and the counters.
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "ArcanePowerGuardPolicy.h"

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
    using namespace ai::ap_guard;

    // 1. Key clamps (OB-10 05.12. (6)): only 0 or 1, every other value is 0 and flagged; the reserve is clamped to 0..60.
    bool bad = true;
    Require(ClampMode(0, bad) == 0 && !bad, "0 = off, not flagged");
    Require(ClampMode(1, bad) == 1 && !bad, "1 = on, not flagged");
    Require(ClampMode(2, bad) == 0 && bad, "2 = off, flagged");
    Require(ClampMode(-1, bad) == 0 && bad, "-1 = off, flagged");
    Require(ClampReservePct(-5) == 0 && ClampReservePct(0) == 0, "reserve below 0 = 0");
    Require(ClampReservePct(20) == 20 && ClampReservePct(60) == 60, "reserve 0..60 kept");
    Require(ClampReservePct(61) == 60 && ClampReservePct(1000) == 60, "reserve above 60 = 60");

    // 2. The script's arithmetic. Drain: maxMana * amount / 100, rounded up (never less than the core takes).
    Require(TickMana(5000, 1) == 50 && TickMana(5001, 1) == 51 && TickMana(5000, 2) == 100, "drain per tick");
    Require(TickMana(5000, 0) == 0 && TickMana(5000, -1) == 0, "no drain from a non-positive amount");
    // Kill: mana * 10 < maxMana dies, so the floor is the lowest mana with mana * 10 >= maxMana.
    Require(KillFloor(5000) == 500 && 500u * 10 >= 5000u && 499u * 10 < 5000u, "floor at 5000 max mana");
    Require(KillFloor(5001) == 501 && 501u * 10 >= 5001u && 500u * 10 < 5001u, "floor at 5001 max mana");
    Require(KillFloor(0) == 0, "no mana pool, no floor");
    // Ticks left: a started interval counts whole.
    Require(Ticks(20000, 1000) == 20 && Ticks(19001, 1000) == 20 && Ticks(19000, 1000) == 19, "ticks left");
    Require(Ticks(1, 1000) == 1 && Ticks(0, 1000) == 0 && Ticks(-5, 1000) == 0 && Ticks(1000, 0) == 0, "ticks left edges");

    // 3. Spell data (fail closed): only the scripted shape passes.
    SpellFacts f;
    f.auraType = PeriodicManaLeechAura;
    f.amount = 1;
    f.amplitudeMs = 1000;
    f.durationMs = 20000;
    Require(Valid(f), "the scripted shape is valid");
    {
        SpellFacts g = f;
        g.auraType = 65;
        Require(!Valid(g) && !StartAllowed(g, 5000, 5000, 0, 0, 0), "another aura on effect 1: blocked");
        g = f;
        g.amount = 0;
        Require(!Valid(g) && !StartAllowed(g, 5000, 5000, 0, 0, 0), "no drain amount: blocked");
        g = f;
        g.amplitudeMs = 0;
        Require(!Valid(g) && !StartAllowed(g, 5000, 5000, 0, 0, 0), "no tick interval: blocked");
        g = f;
        g.durationMs = 0;
        Require(!Valid(g) && !StartAllowed(g, 5000, 5000, 0, 0, 0), "no duration: blocked");
    }

    // 4. Gate 1 at 5000 max mana, 1 %, 20 ticks: keep = 500 floor + 20 * 50 + 50 margin = 1550; reserve 20 % = 1000 -> 2550.
    Require(Keep(5000, 50, 20) == 1550, "keep after the start");
    Require(StartAllowed(f, 2550, 5000, 0, 20, 0), "exactly the need: start");
    Require(!StartAllowed(f, 2549, 5000, 0, 20, 0), "one below the need: no start");
    Require(StartAllowed(f, 2650, 5000, 100, 20, 0) && !StartAllowed(f, 2649, 5000, 100, 20, 0), "own cost counted");
    Require(StartAllowed(f, 1550, 5000, 0, 0, 0) && !StartAllowed(f, 1549, 5000, 0, 0, 0), "reserve 0: floor + ticks + margin");
    Require(StartAllowed(f, 4550, 5000, 0, 60, 0) && StartAllowed(f, 4550, 5000, 0, 99, 0), "reserve clamped to 60 inside");
    // A mana shield blocks only through the mana it can still drain (OB-10 05.12.): need 1550 + drain.
    Require(StartAllowed(f, 5000, 5000, 0, 0, 3450) && !StartAllowed(f, 5000, 5000, 0, 0, 3451), "shield drain added to the need");
    Require(ShieldDrain(1000, 2.0f) == 2000 && ShieldDrain(1001, 1.5f) == 1502 && ShieldDrain(100, 0.25f) == 25, "shield drain, rounded up");
    Require(ShieldDrain(0, 2.0f) == 0 && ShieldDrain(-5, 2.0f) == 0 && ShieldDrain(1000, 0.0f) == 0, "spent shield or no multiplier: no drain");
    Require(!StartAllowed(f, 50, 5000, 100, 0, 0), "mana below the cost: no start");
    Require(!StartAllowed(f, 0, 0, 0, 0, 0), "no mana pool: no start");

    // 5. Gate 2 while the aura is up, 10 ticks left: keep = 500 + 10 * 50 + 50 = 1050.
    Require(CastAllowed(2000, 5000, 950, 50, 10, false, 0), "cast leaves exactly keep: allowed");
    Require(!CastAllowed(2000, 5000, 951, 50, 10, false, 0), "cast leaves one below keep: blocked");
    Require(CastAllowed(100, 5000, 0, 50, 10, false, 0), "no mana cost (potion, gem, drink, Evocation): never blocked (OB-10 (2))");
    Require(!CastAllowed(100, 5000, 200, 50, 10, false, 0), "cost above the mana: blocked");
    Require(!CastAllowed(5000, 5000, 0, 50, 10, true, 0), "mana shield: always blocked while the aura is up (OB-10 (b))");
    Require(CastAllowed(1100, 5000, 50, 50, 0, false, 0) && !CastAllowed(1100, 5000, 551, 50, 0, false, 0), "last tick done: floor + margin");
    // A shield already up keeps what it can still drain (the reserve gate 1 added for it is not spent on casts).
    Require(CastAllowed(2300, 5000, 950, 50, 10, false, 300) && !CastAllowed(2300, 5000, 951, 50, 10, false, 300),
        "shield drain kept like the ticks");
    Require(CastAllowed(2000, 5000, 950, 50, 10, false, 0) && !CastAllowed(2000, 5000, 950, 50, 10, false, 1), "same cast, shield up: blocked");

    // 6. External loss and the near-kill sample.
    Require(LowBeforeCast(999, 5000, 50, 10, 0) && !LowBeforeCast(1000, 5000, 50, 10, 0), "low before the cast: floor + ticks left");
    Require(NearKill(549, 5000, 50, 0) && !NearKill(550, 5000, 50, 0), "near kill: within one tick of the floor");
    Require(LowBeforeCast(1099, 5000, 50, 10, 100) && NearKill(649, 5000, 50, 100) && !NearKill(650, 5000, 50, 100), "shield drain counts as near");

    // 7. The death window (OB-10 (4)): the aura seen at most DeathWindowMs before the first dead tick; wrap-safe.
    Sample s;
    Require(!DeathInWindow(s, 1000), "never seen: no AP death");
    s.seenMs = 1000;
    Require(DeathInWindow(s, 1000) && DeathInWindow(s, 1000 + DeathWindowMs), "seen within the window: AP death");
    Require(!DeathInWindow(s, 1001 + DeathWindowMs), "seen before the window: not an AP death");
    s.seenMs = 0xFFFFFF00u;
    Require(DeathInWindow(s, 0x100u), "ms clock wrap inside the window");

    // 8. No line without a count, and the counters are increments.
    Require(!AnyCount(0, 0, 0, 0) && AnyCount(1, 0, 0, 0) && AnyCount(0, 1, 0, 0) && AnyCount(0, 0, 1, 0) && AnyCount(0, 0, 0, 1),
        "line only with a count");
    Require(WindowTicks(19990, 990, 1000) == 19 && WindowTicks(19990, 1000, 1000) == 19 && WindowTicks(19990, 1001, 1000) == 18,
        "window ticks from the remaining duration");
    Require(WindowTicks(19990, 19500, 1000) == 0 && WindowTicks(5000, 0, 0) == 0 && WindowTicks(990, 0, 1000) == 1, "window ticks: edges");
    Sample fresh;
    Require(!fresh.open && fresh.seenMs == 0 && fresh.casts == 0 && fresh.amplitudeMs == 0 && fresh.shieldMax == 0 && fresh.durStart == 0, "a fresh sample is closed and empty");
    Counters& c = Global();
    Require(c.checks.load() == 0 && c.blockedStart.load() == 0 && c.deathsApWindow.load() == 0, "counters start at 0");
    c.blockedCast.fetch_add(3);
    Require(c.blockedCast.exchange(0) == 3 && c.blockedCast.load() == 0, "counters are increments");

    // 9. f1 trace (Rotation.ArcanePowerTrace, OB-10 07.12.2026): the effect-1 ticks between two samples, from the aura ms elapsed
    // (the core ticks every amplitude from the apply), the samples' distance to them, and "unscharf".
    Require(TicksDone(0, 1000) == 0 && TicksDone(999, 1000) == 0 && TicksDone(1000, 1000) == 1 && TicksDone(-5, 1000) == 0 &&
        TicksDone(5000, 0) == 0, "ticks done: edges");
    TickCross t = Cross(950, 1050, 1000);
    Require(t.n == 1 && t.ageBeforeMs == 50 && t.ageAfterMs == 50 && !Unscharf(t), "one tick between two close samples: sharp");
    t = Cross(950, 2100, 1000);
    Require(t.n == 2 && t.ageBeforeMs == 50 && t.ageAfterMs == 100 && Unscharf(t), "two ticks between the samples: unscharf");
    t = Cross(1000, 1999, 1000);
    Require(t.n == 0 && !Unscharf(t), "no tick between the samples");
    Require(SharpAgeMs == 300, "unscharf threshold 300 ms (OB-10 07.12., fixed before the run)");
    t = Cross(700, 1000, 1000);
    Require(t.n == 1 && t.ageBeforeMs == 300 && t.ageAfterMs == 0 && !Unscharf(t), "a sample exactly SharpAgeMs before the tick is sharp");
    t = Cross(699, 1000, 1000);
    Require(t.n == 1 && t.ageBeforeMs == 301 && Unscharf(t), "a sample 1 ms more than SharpAgeMs before the tick: unscharf");
    t = Cross(950, 1301, 1000);
    Require(t.n == 1 && t.ageBeforeMs == 50 && t.ageAfterMs == 301 && Unscharf(t), "a sample more than SharpAgeMs after the tick: unscharf");
    t = Cross(500, 3500, 3000);
    Require(t.n == 1 && t.ageBeforeMs == 2500 && t.ageAfterMs == 500 && Unscharf(t), "a long amplitude: both samples far from the tick");
    Require(Cross(5000, 1000, 1000).n == 0, "time does not run back");
    Require(fresh.prevMs == 0 && fresh.belowFloorMs == 0 && fresh.serverOk == 0 && fresh.targetHpPct == -1 && fresh.lastCheckSpell == 0,
        "a fresh sample has no trace state");
    TraceCounters& tc = TraceGlobal();
    Require(tc.tickLines.load() == 0 && tc.deathLines.load() == 0, "trace counters start at 0");
    tc.unscharf.fetch_add(2);
    Require(tc.unscharf.exchange(0) == 2 && tc.unscharf.load() == 0, "trace counters are increments");

    std::cout << "arcane_power_guard_policy: all checks passed\n";
    return 0;
}
