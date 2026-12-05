#pragma once

// twow-repo#807 (OB30-CELLS-SPIKE-01, PerformanceLog.CellsSlowMs, default 0 = off): pure parts of the [CellsSlow]
// line. With the switch, Map::UpdateCells counts its work (creatures and gameobjects updated, grids loaded during the
// phase, units in the motion queue, marked cells) and times its two parts (cell objects, motion); Map::Update writes
// one line when the cells phase took at least N ms. Measurement only, no behaviour change. Off: no clock read, no
// counter, no line.
//
// Header-only and free of server types (std only) so t/cells_slow_807_test.cpp can check it without a world.

#include <cstdint>
#include <cstdio>
#include <string>

namespace cells_slow
{
// At most this many [CellsSlow] lines a minute per map (region); the rest is counted in dropped= of the next line.
constexpr std::uint32_t kLinesPerMinute = 20;

// One cells phase (Map::UpdateCells) with the switch on. Filled by the map thread; the creature / gameobject /
// grid counts are summed from relaxed atomics after the cell threads have finished.
struct Sample
{
    std::uint32_t diffMs = 0;           // time since the last cells update (the diff the objects get)
    std::uint32_t creatures = 0;        // creatures updated (ObjectUpdater)
    std::uint32_t gameObjects = 0;      // gameobjects updated (ObjectUpdater)
    std::uint32_t gridsLoaded = 0;      // grids whose objects were loaded during the phase (Map::EnsureGridLoaded)
    std::uint32_t motionUnits = 0;      // units in the motion queue (UpdateMotionAsync)
    std::uint32_t markedCells = 0;      // cells marked for update
    std::uint32_t activeNonPlayers = 0; // active non-player objects that mark cells
    std::uint32_t players = 0;          // players on the map (they mark cells)
    std::uint32_t objectsUs = 0;        // marking + cell object updates
    std::uint32_t motionUs = 0;         // motion queue
    bool async = false;                 // cell threads (true) or the synchronous path (false)
    bool ran = false;                   // the phase did its work (not throttled by MapUpdate.UpdateCellsDiff)
};

// Off (threshold 0), a throttled phase or one below the threshold: no line.
inline bool ShouldLog(std::uint32_t thresholdMs, Sample const& sample, std::uint32_t cellsMs)
{
    return thresholdMs != 0 && sample.ran && cellsMs >= thresholdMs;
}

inline std::uint32_t UsToMs(std::uint32_t us)
{
    return us / 1000;
}

// "[CellsSlow] map= inst= ms= creatures_updated= gos= grids_loaded_this_tick= diff= objects_ms= motion_ms= mvt_units=
// marked_cells= active_nonplayers= players= path=async|sync dropped=" - ms = the cells phase of the map update line.
inline std::string FormatLine(std::uint32_t mapId, std::uint32_t instanceId, std::uint32_t cellsMs, Sample const& s,
    std::uint32_t dropped)
{
    char buf[400];
    std::snprintf(buf, sizeof(buf),
        "[CellsSlow] map=%u inst=%u ms=%u creatures_updated=%u gos=%u grids_loaded_this_tick=%u diff=%u objects_ms=%u"
        " motion_ms=%u mvt_units=%u marked_cells=%u active_nonplayers=%u players=%u path=%s dropped=%u",
        unsigned(mapId), unsigned(instanceId), unsigned(cellsMs), unsigned(s.creatures), unsigned(s.gameObjects),
        unsigned(s.gridsLoaded), unsigned(s.diffMs), unsigned(UsToMs(s.objectsUs)), unsigned(UsToMs(s.motionUs)),
        unsigned(s.motionUnits), unsigned(s.markedCells), unsigned(s.activeNonPlayers), unsigned(s.players),
        s.async ? "async" : "sync", unsigned(dropped));
    return buf;
}
}
