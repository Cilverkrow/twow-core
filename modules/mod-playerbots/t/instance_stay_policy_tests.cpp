#include "InstanceStayPolicy.h"

#include <cstdlib>
#include <iostream>

// twow-repo#752 fix A (AiPlayerbot.Rescue.StayInInstance): the pure rules of InstanceStayPolicy.h - an alive bot on a
// dungeon/raid map without a real player master gets only a reset for "move/combat long stuck".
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
    using namespace ai::instance_stay;

    // 1. Config loader: modes 0-3 pass, an unknown mode is off.
    Require(ClampMode(0) == 0 && ClampMode(1) == 1 && ClampMode(2) == 2 && ClampMode(3) == 3, "modes 0-3 pass");
    Require(ClampMode(4) == 0 && ClampMode(-1) == 0 && ClampMode(99) == 0, "an unknown mode acts like 0");

    // 2. The gate: only alive + in an instance + not led by a real player.
    Require(Holds(true, true, false), "alive bot on its own inside an instance stays");
    Require(!Holds(false, true, false), "a ghost in an instance keeps the old answer");
    Require(!Holds(true, false, false), "outside an instance: old answer");
    Require(!Holds(true, true, true), "a real player's bot keeps the old answer");
    Require(!Holds(false, false, false) && !Holds(false, false, true) && !Holds(false, true, true) && !Holds(true, false, true),
            "every other combination keeps the old answer");

    std::cout << "instance stay policy tests: ok\n";
    return 0;
}
