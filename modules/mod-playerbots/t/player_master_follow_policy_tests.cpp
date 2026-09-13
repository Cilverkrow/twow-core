#include "PlayerMasterFollowPolicy.h"

#include <cstdlib>
#include <iostream>

namespace
{
int failures = 0;
#define CHECK(expression) do { if (!(expression)) { std::cerr << "CHECK failed at line " << __LINE__ << ": " #expression "\n"; ++failures; } } while (false)

bool Decide(bool hasMaster = true, bool targetIsMaster = true,
    bool botInWorld = true, bool targetInWorld = true, bool sameMap = true,
    bool taxi = false, bool targetFlying = false, bool botFreeFlying = false)
{
    return ai::follow::UseDynamicMasterFollow(hasMaster, targetIsMaster,
        botInWorld, targetInWorld, sameMap, taxi, targetFlying, botFreeFlying);
}
}

int main()
{
    // Distance and JumpFollow are intentionally absent from this policy: a
    // safe same-map master remains a live target on either side of SightDistance.
    CHECK(Decide());

    CHECK(!Decide(false));
    CHECK(!Decide(true, false));
    CHECK(!Decide(true, true, false));
    CHECK(!Decide(true, true, true, false));
    CHECK(!Decide(true, true, true, true, false));
    CHECK(!Decide(true, true, true, true, true, true));
    CHECK(!Decide(true, true, true, true, true, false, true, false));
    CHECK(Decide(true, true, true, true, true, false, true, true));

    if (failures)
        return EXIT_FAILURE;
    std::cout << "PLAYER_MASTER_FOLLOW_POLICY_TESTS=PASS\n";
    return EXIT_SUCCESS;
}
