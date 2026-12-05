// twow-repo#807 (OB30-CELLS-SPIKE-01, PerformanceLog.CellsSlowMs): pure parts of the [CellsSlow] line - the
// threshold rule (off, throttled phase, below / at the threshold) and the exact line. No server needed
// (src/shared/CellsSlowPolicy.h); the rate limit is tick_diag::RateLimiter (t/tick_diag_597_test.cpp).
#include "../src/shared/CellsSlowPolicy.h"
#include "../src/shared/TickDiagPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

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

void ShouldLogTest()
{
    cells_slow::Sample s;
    Require(!cells_slow::ShouldLog(500, s, 900), "a phase that did not run (throttled or switch off) writes no line");
    s.ran = true;
    Require(!cells_slow::ShouldLog(0, s, 5000), "threshold 0 = off, even for a long phase");
    Require(!cells_slow::ShouldLog(500, s, 499), "below the threshold: no line");
    Require(cells_slow::ShouldLog(500, s, 500), "at the threshold: a line");
    Require(cells_slow::ShouldLog(500, s, 1616), "above the threshold: a line");
}

void FormatTest()
{
    cells_slow::Sample s;
    s.diffMs = 104;
    s.creatures = 1834;
    s.gameObjects = 412;
    s.gridsLoaded = 3;
    s.motionUnits = 57;
    s.markedCells = 960;
    s.activeNonPlayers = 12;
    s.players = 41;
    s.objectsUs = 1450999;   // 1450.999 ms -> 1450
    s.motionUs = 165400;     // 165.4 ms -> 165
    s.async = false;
    s.ran = true;
    std::string const line = cells_slow::FormatLine(1, 31, 1616, s, 2);
    Require(line == "[CellsSlow] map=1 inst=31 ms=1616 creatures_updated=1834 gos=412 grids_loaded_this_tick=3 diff=104"
                    " objects_ms=1450 motion_ms=165 mvt_units=57 marked_cells=960 active_nonplayers=12 players=41"
                    " path=sync dropped=2",
        "the [CellsSlow] line, sync path");
    s.async = true;
    Require(cells_slow::FormatLine(1, 31, 1616, s, 0).find(" path=async dropped=0") != std::string::npos, "async path");
    Require(cells_slow::Sample().creatures == 0 && !cells_slow::Sample().ran && !cells_slow::Sample().async,
        "a fresh sample is empty");
}

void LimitTest()
{
    tick_diag::RateLimiter limiter(cells_slow::kLinesPerMinute);
    for (std::uint32_t i = 0; i < cells_slow::kLinesPerMinute; ++i)
        Require(limiter.Allow(1000 + i), "20 lines allowed in a minute");
    Require(!limiter.Allow(2000), "line 21 held back");
    Require(limiter.Allow(61000) && limiter.TakeDropped() == 1, "next minute: a line again, dropped=1");
}
}

int main()
{
    ShouldLogTest();
    FormatTest();
    LimitTest();
    std::cout << "cells_slow_807_test: OK\n";
    return 0;
}
