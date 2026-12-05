// Mage/warlock trigger fixes (twow-repo#602 ROT-01 B1/B2; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 §4, OB-10 review 7cf2cbb5):
// AiPlayerbot.Rotation.MageWarlockTriggerFix, pure parts (MageWarlockTriggerFixPolicy.h). The key clamp (0/1 only), the old Cold Snap
// rule kept for the switch off, the fixed rule at each condition, and the counters.
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "MageWarlockTriggerFixPolicy.h"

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
    using namespace ai::mw_fix;

    // 1. Key clamp: only 0 or 1, every other value is 0 and flagged.
    bool bad = true;
    Require(ClampMode(0, bad) == 0 && !bad, "0 = off, not flagged");
    Require(ClampMode(1, bad) == 1 && !bad, "1 = on, not flagged");
    Require(ClampMode(2, bad) == 0 && bad, "2 = off, flagged");
    Require(ClampMode(-1, bad) == 0 && bad, "-1 = off, flagged");

    // 2. The old rule (switch off): fires only when 12472 (Cold Snap in vanilla) is on cooldown and 11958 (Ice Block) is ready.
    Require(ColdSnapOld(false, true), "old: 12472 on cooldown, 11958 ready -> fires (the bug: Cold Snap is on cooldown)");
    Require(!ColdSnapOld(true, true) && !ColdSnapOld(false, false) && !ColdSnapOld(true, false), "old: every other case quiet");

    // 3. The fixed rule: args = coldSnapKnown, coldSnapReady, iceBlockKnown, iceBlockReady, lowHealth, frostNovaKnown,
    //    frostNovaReady, enemyWithin10, belowMediumHealth.
    Require(ColdSnapWanted(true, true, true, false, true, false, false, false, false), "Ice Block used at low health: reset");
    Require(!ColdSnapWanted(true, true, true, false, false, false, false, false, true), "Ice Block used, health not low: no reset");
    Require(!ColdSnapWanted(true, true, true, true, true, false, false, false, true), "Ice Block ready: no reset for it");
    Require(ColdSnapWanted(true, true, false, false, false, true, false, true, true), "Frost Nova used, enemy near, below medium: reset");
    Require(!ColdSnapWanted(true, true, false, false, false, true, false, true, false), "Frost Nova branch needs below medium health (OB-10 Q3)");
    Require(!ColdSnapWanted(true, true, false, false, false, true, false, false, true), "Frost Nova used, no enemy near: no reset");
    Require(!ColdSnapWanted(true, true, false, false, false, true, true, true, true), "Frost Nova ready: no reset for it");
    Require(!ColdSnapWanted(false, true, true, false, true, true, false, true, true), "Cold Snap unknown: never");
    Require(!ColdSnapWanted(true, false, true, false, true, true, false, true, true), "Cold Snap on cooldown: never (the old bug)");
    Require(!ColdSnapWanted(true, true, false, true, true, false, true, true, true), "neither spell known: no reset");

    // 4. Ids and counters: no line without a count.
    Require(ColdSnapSpellId == 12472 && SoulLinkSpellId == 19028, "vanilla ids");
    Require(!AnyCount(0, 0, 0) && AnyCount(1, 0, 0) && AnyCount(0, 1, 0) && AnyCount(0, 0, 1), "line only with a count");
    Counters& c = Global();
    Require(c.coldSnapIceBlock.load() == 0 && c.coldSnapFrostNova.load() == 0 && c.soulLink.load() == 0, "counters start at 0");
    c.soulLink.fetch_add(2);
    Require(c.soulLink.exchange(0) == 2 && c.soulLink.load() == 0, "counters are increments, taken by exchange");

    std::cout << "mage_warlock_trigger_fix_policy: all checks passed\n";
    return 0;
}
