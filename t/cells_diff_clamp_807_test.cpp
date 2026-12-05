// twow-repo#807 (OB30-CELLS-SPIKE-01, MapUpdate.UpdateCellsMaxDiff): the limit rule for the cells step - off
// passes every diff unchanged, a set limit cuts only larger steps, and limits under the floor are raised.
// No server needed (src/shared/CellsDiffClampPolicy.h).
#include "../src/shared/CellsDiffClampPolicy.h"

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

void OffTest()
{
    Require(cells_diff::EffectiveLimit(0) == 0, "0 = off");
    Require(cells_diff::Clamp(40, 0) == 40, "off: a normal step passes");
    Require(cells_diff::Clamp(1616, 0) == 1616, "off: a slow tick passes");
    Require(cells_diff::Clamp(3600000, 0) == 3600000, "off: an hour of idle time passes (today's behaviour)");
    Require(cells_diff::Clamp(0xFFFFFFFFu, 0) == 0xFFFFFFFFu, "off: the largest value passes");
}

void LimitTest()
{
    Require(cells_diff::EffectiveLimit(5000) == 5000, "a limit above the floor stays");
    Require(cells_diff::Clamp(40, 5000) == 40, "a normal step is not touched");
    Require(cells_diff::Clamp(1616, 5000) == 1616, "a slow tick under the limit is not touched");
    Require(cells_diff::Clamp(5000, 5000) == 5000, "at the limit: unchanged");
    Require(cells_diff::Clamp(5001, 5000) == 5000, "just above the limit: cut");
    Require(cells_diff::Clamp(3600000, 5000) == 5000, "an hour of idle time: cut to the limit");
}

void FloorTest()
{
    Require(cells_diff::kMinLimitMs == 1000, "floor 1000 ms");
    Require(cells_diff::EffectiveLimit(1) == 1000, "1 counts as the floor");
    Require(cells_diff::EffectiveLimit(999) == 1000, "999 counts as the floor");
    Require(cells_diff::EffectiveLimit(1000) == 1000, "the floor itself stays");
    Require(cells_diff::Clamp(800, 100) == 800, "a limit under the floor never slows an ordinary slow step");
    Require(cells_diff::Clamp(60000, 100) == 1000, "a limit under the floor cuts at the floor");
}
}

int main()
{
    OffTest();
    LimitTest();
    FloorTest();
    std::cout << "cells_diff_clamp_807_test: OK\n";
    return 0;
}
