#include "FleeRingPolicy.h"

#include <cstdlib>
#include <iostream>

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
    using ai::flee_ring::PointDistance;

    // Off: every ring places its point at the maximum, as before.
    Require(PointDistance(false, 40.0f, 40.0f) == 40.0f, "off: outer ring");
    Require(PointDistance(false, 40.0f, 8.0f) == 40.0f, "off: inner ring still at the maximum");

    // On: the point lies on its ring.
    Require(PointDistance(true, 40.0f, 40.0f) == 40.0f, "on: outer ring");
    Require(PointDistance(true, 40.0f, 8.0f) == 8.0f, "on: inner ring");
    return 0;
}
