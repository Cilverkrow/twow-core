// Feral stealth idle (CLI-Deep 05911ee7; OB-10 go 05.12.2026, variant (a)): AiPlayerbot.Rotation.FeralStealthIdleDrop, pure parts
// (FeralStealthIdlePolicy.h). The mode clamp (OB-10: > 3 = all), the drop rule (each blocking fact alone, over the whole fact grid),
// the log cooldown, the drop -> recast window and the counters.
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

    // 2. The drop rule: the idle case drops, every single blocking fact stops it.
    IdleFacts base;
    base.stealthed = true;
    base.nonCombat = true;
    Require(DropIdleProwl(base), "stealthed, out of combat, nothing near: drop (no reach condition, OB-10 (a))");
    {
        IdleFacts f = base; f.stealthed = false;      Require(!DropIdleProwl(f), "not stealthed");
        f = base; f.nonCombat = false;                Require(!DropIdleProwl(f), "combat engine");
        f = base; f.inBattleground = true;            Require(!DropIdleProwl(f), "battleground");
        f = base; f.inDungeon = true;                 Require(!DropIdleProwl(f), "dungeon");
        f = base; f.hasAttackers = true;              Require(!DropIdleProwl(f), "attacked");
        f = base; f.enemyPlayers = true;              Require(!DropIdleProwl(f), "enemy players");
        f = base; f.masterStealthed = true;           Require(!DropIdleProwl(f), "stealthed master (OB-10 condition 3)");
    }

    // 3. The whole grid of the seven facts: drop exactly when stealthed and out of combat and no blocking fact holds.
    int grid = 0;
    int drops = 0;
    for (unsigned bits = 0; bits < 128u; ++bits)
    {
        IdleFacts f;
        f.stealthed = (bits & 1u) != 0;
        f.nonCombat = (bits & 2u) != 0;
        f.inBattleground = (bits & 4u) != 0;
        f.inDungeon = (bits & 8u) != 0;
        f.hasAttackers = (bits & 16u) != 0;
        f.enemyPlayers = (bits & 32u) != 0;
        f.masterStealthed = (bits & 64u) != 0;
        bool const expected = bits == 3u;
        Require(DropIdleProwl(f) == expected, "drop only in the one idle combination");
        drops += DropIdleProwl(f) ? 1 : 0;
        ++grid;
    }
    Require(grid == 128 && drops == 1, "the whole grid ran, one drop combination");

    // 4. Log cooldown: first line at once, then at most one per LogCooldownSeconds.
    Require(LogCooldownSeconds == 300, "300 s cooldown");
    Require(LogDue(1000, 0), "first line");
    Require(!LogDue(1299, 1000), "inside the window");
    Require(LogDue(1300, 1000), "window over");

    // 5. Drop -> recast window (OB-10 flip-flop guard): a cast less than 10 s after the last drop.
    Require(RecastWindowSeconds == 10, "10 s window");
    Require(!QuickRecast(1000, 0), "never dropped: no pair");
    Require(QuickRecast(1000, 1000) && QuickRecast(1009, 1000), "0-9 s after the drop: pair");
    Require(!QuickRecast(1010, 1000), "10 s after the drop: no pair");
    Require(!QuickRecast(999, 1000), "a clock step back: no pair");

    // 6. Counters start at 0 and are increments.
    Counters& c = Global();
    Require(c.checks[0].load() == 0 && c.idle[1].load() == 0 && c.drops[0].load() == 0, "counters start at 0");
    Require(c.prowls[1].load() == 0 && c.recast10[0].load() == 0, "cast counters start at 0");
    c.drops[1].fetch_add(3);
    Require(c.drops[1].exchange(0) == 3 && c.drops[1].load() == 0, "counters are increments");

    std::cout << "feral_stealth_idle_policy: all checks passed (" << grid << " grid cases)\n";
    return 0;
}
