// Spec rotations mage/warlock P1 (twow-repo#602 ROT-01; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1, OB-10 design OK 7cf2cbb5):
// AiPlayerbot.Rotation.SpecMage / Rotation.SpecWarlock, pure parts (SpecRotationPolicy.h). The key clamp (0/1 only), the Arcane
// Rupture rule, the Health Funnel guards, the affliction Drain Life rule, and the counters.
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "SpecRotationPolicy.h"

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
    using namespace ai::spec_rotation;

    // 1. Key clamp: only 0 or 1, every other value is 0 and flagged.
    bool bad = true;
    Require(ClampMode(0, bad) == 0 && !bad, "0 = off, not flagged");
    Require(ClampMode(1, bad) == 1 && !bad, "1 = on, not flagged");
    Require(ClampMode(2, bad) == 0 && bad, "2 = off, flagged");
    Require(ClampMode(-1, bad) == 0 && bad, "-1 = off, flagged");

    // 2. M4 Arcane Rupture: known, ready, buff missing, target.
    Require(RuptureWanted(true, true, false, true), "rupture: known, ready, no buff, target -> cast");
    Require(!RuptureWanted(false, true, false, true), "rupture: unknown -> never");
    Require(!RuptureWanted(true, false, false, true), "rupture: on cooldown -> no");
    Require(!RuptureWanted(true, true, true, true), "rupture: buff up -> no refresh");
    Require(!RuptureWanted(true, true, false, false), "rupture: no target -> no");
    Require(ArcaneRuptureBuffId == 52502, "rupture buff id (core spell_mage.cpp)");

    // 3. W2 Health Funnel: args = known, petAlive, petHealthPct, ownHealthPct, mediumHealth, enemyTargetsBot, mounted.
    Require(FunnelPetHealthPct == 40, "pet threshold 40 %");
    Require(FunnelWanted(true, true, 39, 80, 60, false, false), "funnel: pet below 40, bot safe -> cast");
    Require(!FunnelWanted(true, true, 40, 80, 60, false, false), "funnel: pet at 40 -> no");
    Require(FunnelWanted(true, true, 10, 60, 60, false, false), "funnel: bot exactly at medium health -> cast");
    Require(!FunnelWanted(true, true, 10, 59, 60, false, false), "funnel: bot below medium health -> no");
    Require(!FunnelWanted(true, true, 10, 80, 60, true, false), "funnel: enemy targets the bot -> no");
    Require(!FunnelWanted(true, true, 10, 80, 60, false, true), "funnel: mounted -> no");
    Require(!FunnelWanted(true, false, 0, 80, 60, false, false), "funnel: pet dead -> no");
    Require(!FunnelWanted(false, true, 10, 80, 60, false, false), "funnel: unknown -> never");

    // 4. W3 affliction Drain Life: args = known, corruptionUp, agonyUp, ownHealthPct, mediumHealth.
    Require(DrainLifeWanted(true, true, true, 59, 60), "drain life: both dots up, below medium -> cast");
    Require(!DrainLifeWanted(true, true, true, 60, 60), "drain life: at medium health -> no");
    Require(!DrainLifeWanted(true, false, true, 30, 60), "drain life: corruption missing -> no");
    Require(!DrainLifeWanted(true, true, false, 30, 60), "drain life: agony missing -> no");
    Require(!DrainLifeWanted(false, true, true, 30, 60), "drain life: unknown -> never");

    // 5. Counters: no line without a count; increments taken by exchange.
    Require(!AnyCount(0, 0, 0, 0), "no line without a count");
    Require(AnyCount(1, 0, 0, 0) && AnyCount(0, 1, 0, 0) && AnyCount(0, 0, 1, 0) && AnyCount(0, 0, 0, 1), "line with any count");
    Counters& c = Global();
    Require(c.rupture.load() == 0 && c.surge.load() == 0 && c.funnel.load() == 0 && c.drainLife.load() == 0, "counters start at 0");
    c.funnel.fetch_add(3);
    Require(c.funnel.exchange(0) == 3 && c.funnel.load() == 0, "counters are increments, taken by exchange");

    std::cout << "spec_rotation_policy: all checks passed\n";
    return 0;
}
