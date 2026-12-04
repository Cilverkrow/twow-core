// Feral stealth idle (CLI-Deep 05911ee7; OB-10 go 05.12.2026): AiPlayerbot.Rotation.FeralStealthIdleDrop, pure parts
// (FeralStealthIdlePolicy.h). The mode clamp (OB-10: > 3 = all), the reach rule of StealthTrigger, the drop rule, its complement to
// the Prowl rule over a fact grid (no flip-flop), the master condition, the log cooldown and the counters.
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "CohortPolicy.h"
#include "FeralStealthIdlePolicy.h"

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

// StealthTrigger after its early outs (not stealthed, out of combat, Prowl ready): cast Prowl when the target is in reach.
bool ProwlRule(ai::feral_stealth::ReachFacts const& r)
{
    return ai::feral_stealth::TargetInReach(r);
}
}

int main()
{
    using namespace ai::feral_stealth;

    // 1. Mode clamp: 0 off, 1-3 as given, > 3 = 1 (all, OB-10), < 0 = 0; and the cohort mapping of the modes.
    Require(ClampMode(0) == 0 && ClampMode(1) == 1 && ClampMode(2) == 2 && ClampMode(3) == 3, "modes 0-3 kept");
    Require(ClampMode(4) == 1 && ClampMode(99) == 1, "above 3 = all");
    Require(ClampMode(-1) == 0 && ClampMode(-2147483647 - 1) == 0, "below 0 = off");
    Require(ai::cohort::Applies(2, 7) && !ai::cohort::Applies(2, 8), "mode 2 = cohort B (odd)");
    Require(ai::cohort::Applies(3, 8) && !ai::cohort::Applies(3, 7), "mode 3 = cohort A (even)");
    Require(ai::cohort::Applies(1, 7) && ai::cohort::Applies(1, 8) && !ai::cohort::Applies(0, 7), "mode 1 all, 0 none");

    // 2. Reach rule: the old StealthTrigger numbers.
    ReachFacts r;
    r.hasTarget = true;
    Require(ReachYards(r) == 30.0f, "30 yd");
    r.targetHasVictim = true;
    Require(ReachYards(r) == 20.0f, "victim: 20 yd");
    r.targetMovingWithVictim = true;
    Require(ReachYards(r) == 10.0f, "moving with a victim: 10 yd");
    r.inBattleground = true;
    Require(ReachYards(r) == 30.0f, "battleground +20");
    r.inArena = true;
    Require(ReachYards(r) == 50.0f, "arena +20 more");
    ReachFacts edge;
    edge.hasTarget = true;
    edge.distance = 30.0f;
    Require(!TargetInReach(edge), "exactly 30 yd is out of reach (strict <)");
    edge.distance = 29.99f;
    Require(TargetInReach(edge), "just inside");
    ReachFacts none;
    none.distance = 0.0f;
    Require(!TargetInReach(none), "no target, never in reach");

    // 3. The drop rule: every single condition blocks it.
    IdleFacts base;
    base.stealthed = true;
    base.nonCombat = true;
    Require(DropIdleProwl(base), "stealthed, out of combat, nothing near: drop");
    {
        IdleFacts f = base; f.stealthed = false;      Require(!DropIdleProwl(f), "not stealthed");
        f = base; f.nonCombat = false;                Require(!DropIdleProwl(f), "combat engine");
        f = base; f.inBattleground = true;            Require(!DropIdleProwl(f), "battleground");
        f = base; f.inDungeon = true;                 Require(!DropIdleProwl(f), "dungeon");
        f = base; f.hasAttackers = true;              Require(!DropIdleProwl(f), "attacked");
        f = base; f.enemyPlayers = true;              Require(!DropIdleProwl(f), "enemy players");
        f = base; f.masterStealthed = true;           Require(!DropIdleProwl(f), "stealthed master (OB-10 condition 3)");
        f = base; f.targetInReach = true;             Require(!DropIdleProwl(f), "a stealth target in reach");
    }

    // 4. Complement over a fact grid (OB-10 condition 2): for the same reach facts, Prowl's rule and the drop never both hold;
    //    out of combat with nothing else blocking, exactly one of them holds.
    int grid = 0;
    for (int hasTarget = 0; hasTarget < 2; ++hasTarget)
        for (int victim = 0; victim < 2; ++victim)
            for (int moving = 0; moving < 2; ++moving)
                for (int bg = 0; bg < 2; ++bg)
                    for (int arena = 0; arena < 2; ++arena)
                        for (int d = 0; d <= 60; d += 3)
                        {
                            ReachFacts rf;
                            rf.hasTarget = hasTarget != 0;
                            rf.distance = float(d) + 0.5f;
                            rf.targetHasVictim = victim != 0;
                            rf.targetMovingWithVictim = victim != 0 && moving != 0;
                            rf.inBattleground = bg != 0;
                            rf.inArena = arena != 0;
                            IdleFacts f = base;
                            f.targetInReach = TargetInReach(rf);
                            Require(!(ProwlRule(rf) && DropIdleProwl(f)), "prowl and drop never both hold");
                            Require(ProwlRule(rf) != DropIdleProwl(f), "out of combat, open world: exactly one holds");
                            ++grid;
                        }
    Require(grid == 2 * 2 * 2 * 2 * 2 * 21, "the whole grid ran");

    // 5. Log cooldown: first line at once, then at most one per LogCooldownSeconds.
    Require(LogCooldownSeconds == 300, "300 s cooldown");
    Require(LogDue(1000, 0), "first line");
    Require(!LogDue(1299, 1000), "inside the window");
    Require(LogDue(1300, 1000), "window over");

    // 6. Counters start at 0 and are increments.
    Counters& c = Global();
    Require(c.checks[0].load() == 0 && c.idle[1].load() == 0 && c.drops[0].load() == 0, "counters start at 0");
    c.drops[1].fetch_add(3);
    Require(c.drops[1].exchange(0) == 3 && c.drops[1].load() == 0, "counters are increments");

    std::cout << "feral_stealth_idle_policy: all checks passed (" << grid << " grid cases)\n";
    return 0;
}
