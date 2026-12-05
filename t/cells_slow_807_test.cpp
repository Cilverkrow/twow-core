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
    s.rawDiffMs = 104;
    std::string const line = cells_slow::FormatLine(1, 31, 1616, s, 2);
    Require(line == "[CellsSlow] map=1 inst=31 ms=1616 creatures_updated=1834 gos=412 grids_loaded_this_tick=3 diff=104"
                    " objects_ms=1450 motion_ms=165 mvt_units=57 marked_cells=960 active_nonplayers=12 players=41"
                    " path=sync dropped=2 raw_diff=104 clamp=none tiles_players=0 tiles_active=0 respawns_due=0",
        "the [CellsSlow] line, sync path, no cut step");
    s.async = true;
    Require(cells_slow::FormatLine(1, 31, 1616, s, 0).find(" path=async dropped=0") != std::string::npos, "async path");
    Require(cells_slow::Sample().creatures == 0 && !cells_slow::Sample().ran && !cells_slow::Sample().async
                && cells_slow::Sample().clamp == cells_slow::ClampCause::None && cells_slow::Sample().respawnsDue == 0
                && cells_slow::Sample().tilesPlayers.count == 0 && cells_slow::Sample().tilesActive.count == 0,
        "a fresh sample is empty");
}

// Tiles as OB-20's R31 tables: int(32 - coord / 533.33333), held at the map edge.
void TileTest()
{
    Require(cells_slow::TileOf(-600.0f) == 33 && cells_slow::TileOf(1700.0f) == 28, "Desolace tile 33,28");
    Require(cells_slow::TileOf(-100.0f) == 32 && cells_slow::TileOf(1200.0f) == 29, "tile 32,29");
    Require(cells_slow::TileOf(0.0f) == 32, "the map centre is tile 32");
    Require(cells_slow::TileOf(20000.0f) == 0 && cells_slow::TileOf(-20000.0f) == 63, "outside the map: held at the edge");

    cells_slow::TileSpan none;
    Require(cells_slow::FormatTiles(none.Box()) == "0", "no object: 0");

    cells_slow::TileSpan span;
    span.Add(-600.0f, 1700.0f);
    span.Add(-610.0f, 1710.0f);   // the same tile again
    span.Add(-100.0f, 1200.0f);
    Require(span.Box().count == 2, "distinct tiles are counted once");
    Require(cells_slow::FormatTiles(span.Box()) == "2:32-33,28-29", "count and bounding box");

    cells_slow::TileSpan wide;
    wide.Add(-600.0f, 1700.0f);    // 33,28 Desolace
    wide.Add(-6000.0f, 3000.0f);   // 43,26
    Require(cells_slow::FormatTiles(wide.Box()) == "2:33-43,26-28", "a wide box from two far tiles");
}

void ClampTest()
{
    Require(cells_slow::CauseOf(40, 40, false) == cells_slow::ClampCause::None, "no cut: none");
    Require(cells_slow::CauseOf(40, 40, true) == cells_slow::ClampCause::None, "no cut after a skip: none");
    Require(cells_slow::CauseOf(3600000, 5000, true) == cells_slow::ClampCause::Skip, "cut after the empty skip: skip");
    Require(cells_slow::CauseOf(9000, 5000, false) == cells_slow::ClampCause::Stall, "cut without a skip: stall");
    Require(std::string(cells_slow::CauseName(cells_slow::ClampCause::None)) == "none"
                && std::string(cells_slow::CauseName(cells_slow::ClampCause::Skip)) == "skip"
                && std::string(cells_slow::CauseName(cells_slow::ClampCause::Stall)) == "stall",
        "cause names");

    cells_slow::Sample s;
    s.rawDiffMs = 3600000;
    s.diffMs = 5000;
    s.clamp = cells_slow::ClampCause::Skip;
    s.players = 1;
    s.activeNonPlayers = 271;
    s.markedCells = 4200;
    s.respawnsDue = 512;
    cells_slow::TileSpan players;
    players.Add(-600.0f, 1700.0f);
    cells_slow::TileSpan active;
    active.Add(-600.0f, 1700.0f);
    active.Add(-6000.0f, 3000.0f);
    s.tilesPlayers = players.Box();
    s.tilesActive = active.Box();
    Require(cells_slow::FormatClampLine(1, 31, s, 3)
                == "[CellsClamp] map=1 inst=31 raw_diff=3600000 limit=5000 cause=skip players=1 active_nonplayers=271"
                   " marked_cells=4200 tiles_players=1:33-33,28-28 tiles_active=2:33-43,26-28 respawns_due=512 dropped=3",
        "the [CellsClamp] line");
    s.ran = true;
    Require(cells_slow::FormatLine(1, 31, 900, s, 0).find(" dropped=0 raw_diff=3600000 clamp=skip"
                " tiles_players=1:33-33,28-28 tiles_active=2:33-43,26-28 respawns_due=512") != std::string::npos,
        "the same fields at the end of [CellsSlow]");
    Require(cells_slow::kClampLinesPerMinute == 20, "20 clamp lines a minute");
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
    TileTest();
    ClampTest();
    LimitTest();
    std::cout << "cells_slow_807_test: OK\n";
    return 0;
}
