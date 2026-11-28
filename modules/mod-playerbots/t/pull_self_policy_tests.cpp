// twow-repo#726 PULL-SELF (owner decision 27.11.2026 via OB-00): AiPlayerbot.Grind.PullToSelf - a warrior's Charge only on an isolated
// creature (C1), one step back after it (C2), the dungeon pack order counted in shadow (C4); the [PullSelf] episode rules and the
// CLI-ROT [RotPull] near= suffix.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "PullSelfPolicy.h"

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

bool Near(float a, float b)
{
    return std::fabs(a - b) < 0.001f;
}
}

int main()
{
    using namespace ai::pull_self;

    // 1) Mode: 0 off, 1 all, 2 cohort B, 3 cohort A (the other cohort in shadow), 4 shadow only; unknown values act like 0.
    Require(!Computes(0) && Computes(1) && Computes(2) && Computes(3) && Computes(4) && !Computes(5), "computed in modes 1-4 only");
    Require(Applies(1, 8) && Applies(1, 9), "mode 1 applies to everybody");
    Require(!Applies(2, 8) && Applies(2, 9), "mode 2 applies to cohort B (odd low guid) only");
    Require(Applies(3, 8) && !Applies(3, 9), "mode 3 applies to cohort A (even low guid) only");
    Require(!Applies(4, 8) && !Applies(4, 9), "mode 4 applies to nobody (shadow)");
    Require(!Applies(0, 9) && !Applies(7, 9), "off and unknown apply to nobody");

    // 2) Clamps: radius 6-10 (owner ~6-10 yd), step back 0-5 (owner 3-4 steps).
    Require(DefaultRadius == 8 && DefaultStepBack == 3, "defaults 8 / 3");
    Require(ClampRadius(-3) == 6 && ClampRadius(0) == 6 && ClampRadius(6) == 6 && ClampRadius(8) == 8 && ClampRadius(10) == 10 &&
        ClampRadius(40) == 10, "radius clamped to 6-10");
    Require(ClampStepBack(-1) == 0 && ClampStepBack(0) == 0 && ClampStepBack(4) == 4 && ClampStepBack(5) == 5 &&
        ClampStepBack(9) == 5, "step back clamped to 0-5");

    // 3) C1: isolated = no neighbour; the gate only where the switch applies.
    Require(Isolated(0) && !Isolated(1) && !Isolated(CountCap), "isolated = zero neighbours");
    Require(ChargeAllowed(true, 0) && !ChargeAllowed(true, 1), "applied: Charge only on an isolated target");
    Require(ChargeAllowed(false, 0) && ChargeAllowed(false, 5), "not applied (off, shadow, other cohort): Charge as before");

    // 4) Neighbour tally (the caller skips the target itself before Note; CLI-ROT 28.11.2026).
    {
        NeighbourTally t;
        Require(t.count == 0 && t.nearest < 0.0f, "empty scan: count 0, nearest -1");
        t.Note(12.0f, 8.0f);
        Require(t.count == 0 && Near(t.nearest, 12.0f), "beyond the radius: not counted, but nearest");
        t.Note(8.0f, 8.0f);
        Require(t.count == 1 && Near(t.nearest, 8.0f), "on the radius: counted (<=)");
        t.Note(3.5f, 8.0f);
        Require(t.count == 2 && Near(t.nearest, 3.5f), "nearest takes the minimum");
        t.Note(5.0f, 8.0f);
        Require(Near(t.nearest, 3.5f), "a farther one keeps the nearest");
    }
    {
        NeighbourTally t;
        for (int i = 0; i < 20; ++i)
            t.Note(9.0f - 0.25f * float(i), 10.0f);
        Require(t.count == CountCap, "count capped at CountCap");
        Require(Near(t.nearest, 9.0f - 0.25f * 19.0f), "the cap does not stop the walk: nearest seen after the cap");
    }

    // 5) C2: the step is due 0.4-3 s after the Charge.
    Require(!StepDue(0) && !StepDue(StepMinMs - 1) && StepDue(StepMinMs) && StepDue(1500) && StepDue(StepMaxMs) &&
        !StepDue(StepMaxMs + 1), "step back window 400-3000 ms");
    Require(!StepDue(StepMinMs, true) && !StepDue(1500, true) && StepDue(1500, false), "never while the Charge movement runs");

    // 5b) C1 counting point: the first check within Charge range (<= 25 yd), not at target pick 30-60 yd away.
    Require(ChargeCountAt(8.5f) && ChargeCountAt(25.0f) && !ChargeCountAt(25.1f) && !ChargeCountAt(60.0f) && !ChargeCountAt(-1.0f),
        "count the Charge decision within 25 yd only");

    // 6) C4 (shadow): fewest neighbours, then nearest, inside nearest + 15 yd.
    Require(InSlack(20.0f, 5.0f) && !InSlack(20.1f, 5.0f), "slack = nearest + 15 yd");
    Require(BetterPull(0, 30.0f, 2, 5.0f), "a lone mob before a pack");
    Require(BetterPull(1, 10.0f, 1, 12.0f) && !BetterPull(1, 12.0f, 1, 10.0f), "same count: the nearer");
    Require(!BetterPull(3, 1.0f, 2, 20.0f), "a bigger pack loses even when near");

    // 7) Episode: adds = most attackers - 1, never negative.
    Require(Adds(0) == 0 && Adds(1) == 0 && Adds(2) == 1 && Adds(5) == 4, "adds = max attackers - 1");
    Require(SampleMs == 1000 && LateMs == 5000 && EpisodeMaxMs == 120000 && EngageMaxMs == 30000, "episode timings");
    {
        Episode e;
        Require(!e.open && !e.engaged && !e.applied && !e.dungeon && !e.charged && !e.blocked && !e.late && e.maxAttackers == 0,
            "a new episode is empty");
    }

    // 8) Line budget: 300 a minute, machine-wide, reset per minute.
    {
        std::uint32_t taken = 0;
        for (int i = 0; i < 400; ++i)
            taken += TakeLineBudget(6000) ? 1u : 0u;
        Require(taken == LineBudget, "300 lines in one minute");
        Require(TakeLineBudget(6060), "a new minute resets the budget");
    }

    // 9) [RotPull] suffix (CLI-ROT 28.11.2026).
    Require(FormatNear(true, 2, 8, 3.46f, 17) == " near=2 near_r=8 nearest=3.5 near_us=17", "suffix with a neighbour");
    Require(FormatNear(true, 0, 8, -1.0f, 9) == " near=0 near_r=8 nearest=-1 near_us=9", "suffix without any idle hostile");
    Require(FormatNear(false, 5, 10, 2.0f, 40) == " near=-1 near_r=10 nearest=-1 near_us=0", "not a creature: not scanned");
    Require(FormatNear(true, CountCap, 10, 0.0f, 4294967295u).size() < 96, "suffix bounded");

    std::cout << "pull_self_policy_tests passed\n";
    return 0;
}
