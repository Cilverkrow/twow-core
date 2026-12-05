#pragma once

// twow-repo#807 (OB30-CELLS-SPIKE-01, PerformanceLog.CellsSlowMs, default 0 = off): pure parts of the [CellsSlow]
// line. With the switch, Map::UpdateCells counts its work (creatures and gameobjects updated, grids loaded during the
// phase, units in the motion queue, marked cells, creatures due for respawn) and times its two parts (cell objects,
// motion); Map::Update writes one line when the cells phase took at least N ms. Measurement only, no behaviour
// change. Off: no clock read, no counter, no line.
//
// The [CellsClamp] line (MapUpdate.UpdateCellsMaxDiff > 0): one line for each cells phase whose step was cut, with
// the same sample, so a wake-up after an empty-region skip shows where its work came from.
//
// Header-only and free of server types (std only) so t/cells_slow_807_test.cpp can check it without a world.

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace cells_slow
{
// At most this many [CellsSlow] lines a minute per map (region); the rest is counted in dropped= of the next line.
constexpr std::uint32_t kLinesPerMinute = 20;
// The same for [CellsClamp] lines, with their own counter.
constexpr std::uint32_t kClampLinesPerMinute = 20;

// Map tiles: int(32 - coord / 533.33333), x from the position x, y from the position y - the convention of OB-20's
// R31 tables (ACTIVE-TILES.tsv), so a line can be laid next to them. Out-of-map coordinates are held at the edge.
constexpr int kTilesPerSide = 64;

inline int TileOf(float coord)
{
    int const tile = static_cast<int>(32.0 - double(coord) / 533.33333);
    return tile < 0 ? 0 : (tile >= kTilesPerSide ? kTilesPerSide - 1 : tile);
}

// The tiles a set of objects stands on: how many distinct ones and their bounding box.
struct TileBox
{
    std::uint32_t count = 0;
    int minX = 0;
    int maxX = 0;
    int minY = 0;
    int maxY = 0;
};

// Collects positions into a TileBox (map thread, only while a phase is sampled).
class TileSpan
{
public:
    void Add(float x, float y)
    {
        int const tx = TileOf(x);
        int const ty = TileOf(y);
        std::size_t const bit = std::size_t(tx) * kTilesPerSide + std::size_t(ty);
        if (m_seen.test(bit))
            return;
        m_seen.set(bit);
        if (m_box.count == 0)
        {
            m_box.minX = m_box.maxX = tx;
            m_box.minY = m_box.maxY = ty;
        }
        else
        {
            m_box.minX = tx < m_box.minX ? tx : m_box.minX;
            m_box.maxX = tx > m_box.maxX ? tx : m_box.maxX;
            m_box.minY = ty < m_box.minY ? ty : m_box.minY;
            m_box.maxY = ty > m_box.maxY ? ty : m_box.maxY;
        }
        ++m_box.count;
    }

    TileBox const& Box() const { return m_box; }

private:
    std::bitset<kTilesPerSide * kTilesPerSide> m_seen;
    TileBox m_box;
};

// "0" for none, else "<distinct tiles>:<x min>-<x max>,<y min>-<y max>".
inline std::string FormatTiles(TileBox const& box)
{
    if (box.count == 0)
        return "0";
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%u:%d-%d,%d-%d", unsigned(box.count), box.minX, box.maxX, box.minY, box.maxY);
    return buf;
}

// Why the step was cut: not at all, the first phase after MapManager skipped the empty map, or any other long gap
// (a stalled map update).
enum class ClampCause : std::uint8_t
{
    None,
    Skip,
    Stall,
};

inline ClampCause CauseOf(std::uint32_t rawDiffMs, std::uint32_t diffMs, bool resumedFromSkip)
{
    if (diffMs >= rawDiffMs)
        return ClampCause::None;
    return resumedFromSkip ? ClampCause::Skip : ClampCause::Stall;
}

inline char const* CauseName(ClampCause cause)
{
    switch (cause)
    {
        case ClampCause::Skip: return "skip";
        case ClampCause::Stall: return "stall";
        default: return "none";
    }
}

// One cells phase (Map::UpdateCells) with the switch on or with a cut step. Filled by the map thread; the creature /
// gameobject / grid / respawn counts are summed from relaxed atomics after the cell threads have finished.
struct Sample
{
    std::uint32_t diffMs = 0;           // the diff the objects get (after MapUpdate.UpdateCellsMaxDiff)
    std::uint32_t rawDiffMs = 0;        // time since the last cells update, before the limit
    ClampCause clamp = ClampCause::None;
    std::uint32_t creatures = 0;        // creatures updated (ObjectUpdater)
    std::uint32_t gameObjects = 0;      // gameobjects updated (ObjectUpdater)
    std::uint32_t gridsLoaded = 0;      // grids whose objects were loaded during the phase (Map::EnsureGridLoaded)
    std::uint32_t respawnsDue = 0;      // dead creatures in updated cells whose respawn time had passed
    std::uint32_t motionUnits = 0;      // units in the motion queue (UpdateMotionAsync)
    std::uint32_t markedCells = 0;      // cells marked for update
    std::uint32_t activeNonPlayers = 0; // active non-player objects that mark cells
    std::uint32_t players = 0;          // players on the map (they mark cells)
    TileBox tilesPlayers;               // tiles the players (bots included) stand on
    TileBox tilesActive;                // tiles the active non-player objects stand on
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
// marked_cells= active_nonplayers= players= path=async|sync dropped= raw_diff= clamp=none|skip|stall tiles_players=
// tiles_active= respawns_due=" - ms = the cells phase of the map update line. The fields after dropped= came with
// the [CellsClamp] follow-up; the ones before it are unchanged.
inline std::string FormatLine(std::uint32_t mapId, std::uint32_t instanceId, std::uint32_t cellsMs, Sample const& s,
    std::uint32_t dropped)
{
    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "[CellsSlow] map=%u inst=%u ms=%u creatures_updated=%u gos=%u grids_loaded_this_tick=%u diff=%u objects_ms=%u"
        " motion_ms=%u mvt_units=%u marked_cells=%u active_nonplayers=%u players=%u path=%s dropped=%u"
        " raw_diff=%u clamp=%s tiles_players=%s tiles_active=%s respawns_due=%u",
        unsigned(mapId), unsigned(instanceId), unsigned(cellsMs), unsigned(s.creatures), unsigned(s.gameObjects),
        unsigned(s.gridsLoaded), unsigned(s.diffMs), unsigned(UsToMs(s.objectsUs)), unsigned(UsToMs(s.motionUs)),
        unsigned(s.motionUnits), unsigned(s.markedCells), unsigned(s.activeNonPlayers), unsigned(s.players),
        s.async ? "async" : "sync", unsigned(dropped), unsigned(s.rawDiffMs), CauseName(s.clamp),
        FormatTiles(s.tilesPlayers).c_str(), FormatTiles(s.tilesActive).c_str(), unsigned(s.respawnsDue));
    return buf;
}

// "[CellsClamp] map= inst= raw_diff= limit= cause=skip|stall players= active_nonplayers= marked_cells=
// tiles_players= tiles_active= respawns_due= dropped=" - one cut cells phase; limit = the step the objects got.
inline std::string FormatClampLine(std::uint32_t mapId, std::uint32_t instanceId, Sample const& s,
    std::uint32_t dropped)
{
    char buf[400];
    std::snprintf(buf, sizeof(buf),
        "[CellsClamp] map=%u inst=%u raw_diff=%u limit=%u cause=%s players=%u active_nonplayers=%u marked_cells=%u"
        " tiles_players=%s tiles_active=%s respawns_due=%u dropped=%u",
        unsigned(mapId), unsigned(instanceId), unsigned(s.rawDiffMs), unsigned(s.diffMs), CauseName(s.clamp),
        unsigned(s.players), unsigned(s.activeNonPlayers), unsigned(s.markedCells),
        FormatTiles(s.tilesPlayers).c_str(), FormatTiles(s.tilesActive).c_str(), unsigned(s.respawnsDue),
        unsigned(dropped));
    return buf;
}
}
