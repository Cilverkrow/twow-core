#pragma once

// twow-repo#807 (OB30-CELLS-SPIKE-01, MapUpdate.UpdateCellsMaxDiff): pure limit rule for the time step that
// Map::UpdateCells hands to the objects in the active cells. A region map that was skipped while empty
// (MapUpdate.Empty.UpdateTime) resumes with a cells diff equal to its whole idle time; with the key set, that
// step is cut to the limit, so creature AI and movement resume where they stopped instead of replaying the
// idle time in one pass. 0 = off (the diff passes unchanged). No server needed: t/cells_diff_clamp_807_test.cpp.

#include <cstdint>

namespace cells_diff
{
// A limit below an ordinary slow tick would slow creatures down in normal play; values under this floor are raised.
constexpr std::uint32_t kMinLimitMs = 1000;

// The limit in effect for a configured value: 0 stays 0 (off), anything else is at least kMinLimitMs.
constexpr std::uint32_t EffectiveLimit(std::uint32_t configuredMs)
{
    return configuredMs == 0 ? 0 : (configuredMs < kMinLimitMs ? kMinLimitMs : configuredMs);
}

// The cells diff after the limit: unchanged when off or not above the limit.
constexpr std::uint32_t Clamp(std::uint32_t diffMs, std::uint32_t configuredMs)
{
    std::uint32_t const limit = EffectiveLimit(configuredMs);
    return (limit != 0 && diffMs > limit) ? limit : diffMs;
}
}
