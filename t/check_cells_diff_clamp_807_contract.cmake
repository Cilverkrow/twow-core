# cmake 3.x script mode (Debian trixie / CI): without a policy version TRUE in while()/if() (CMP0012) and
# empty list elements (CMP0007) behave as in cmake 2.x; the host cmake 4.x has them NEW already.
cmake_policy(VERSION 3.16)
if (NOT DEFINED TW_CORE_ROOT)
  message(FATAL_ERROR "TW_CORE_ROOT is required")
endif()

# twow-repo#807 (OB30-CELLS-SPIKE-01): MapUpdate.UpdateCellsMaxDiff, default 0. Pins the default and its
# documentation, the single limit line in Map::UpdateCells (after the throttle and the _lastCellsUpdate stamp,
# before the cell update and the motion queue, so both get the same step) and the off rule of the policy.
# Pure logic: t/cells_diff_clamp_807_test.cpp.

function(read_source path out_var)
  file(READ "${TW_CORE_ROOT}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle label)
  string(FIND "${text}" "${needle}" offset)
  if (offset EQUAL -1)
    message(FATAL_ERROR "#807 clamp: missing ${label}: ${needle}")
  endif()
endfunction()

function(require_order text first second label)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if (a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "#807 clamp: order ${label}: '${first}' must come before '${second}'")
  endif()
endfunction()

function(count_text text needle out_var)
  string(LENGTH "${needle}" needle_len)
  set(count 0)
  set(rest "${text}")
  while (TRUE)
    string(FIND "${rest}" "${needle}" at)
    if (at EQUAL -1)
      break()
    endif()
    math(EXPR count "${count} + 1")
    math(EXPR next "${at} + ${needle_len}")
    string(SUBSTRING "${rest}" ${next} -1 rest)
  endwhile()
  set(${out_var} ${count} PARENT_SCOPE)
endfunction()

# The text between first (inclusive) and second (exclusive, searched after first).
function(slice text first second out_var)
  string(FIND "${text}" "${first}" a)
  if (a EQUAL -1)
    message(FATAL_ERROR "#807 clamp: slice start not found: ${first}")
  endif()
  string(SUBSTRING "${text}" ${a} -1 tail)
  string(LENGTH "${first}" first_len)
  string(SUBSTRING "${tail}" ${first_len} -1 after)
  string(FIND "${after}" "${second}" b)
  if (b EQUAL -1)
    message(FATAL_ERROR "#807 clamp: slice end not found: ${second}")
  endif()
  math(EXPR len "${first_len} + ${b}")
  string(SUBSTRING "${tail}" 0 ${len} part)
  set(${out_var} "${part}" PARENT_SCOPE)
endfunction()

read_source("src/game/World.h" world_h)
read_source("src/game/World.cpp" world_cpp)
read_source("src/mangosd/mangosd.conf.dist.in" dist)
read_source("src/game/Maps/Map.cpp" map_cpp)
read_source("src/shared/CellsDiffClampPolicy.h" policy)

# 1. The key: default 0, documented with that default.
require_text("${world_h}" "    CONFIG_UINT32_MAPUPDATE_UPDATE_CELLS_MAX_DIFF," "config enum")
require_text("${world_cpp}" "setConfig(CONFIG_UINT32_MAPUPDATE_UPDATE_CELLS_MAX_DIFF, \"MapUpdate.UpdateCellsMaxDiff\", 0);" "default 0")
require_text("${dist}" "\nMapUpdate.UpdateCellsMaxDiff = 0\n" "dist default")
slice("${dist}" "# MapUpdate.UpdateCellsMaxDiff" "MapUpdate.UpdateCellsMaxDiff = 0" dist_block)
require_text("${dist_block}" "Default: 0 (off, the step is unchanged)" "dist default text")
require_text("${dist_block}" "Values from 1 to 999 count as 1000." "dist floor")

# 2. One limit line in UpdateCells: after the throttle and the stamp, before every use of diff.
require_text("${map_cpp}" "#include \"CellsDiffClampPolicy.h\"" "policy include")
slice("${map_cpp}" "inline void Map::UpdateCells(uint32 map_diff)" "\nvoid Map::" cells)
set(clamp_line "    diff = cells_diff::Clamp(diff, sWorld.getConfig(CONFIG_UINT32_MAPUPDATE_UPDATE_CELLS_MAX_DIFF));")
require_text("${cells}" "${clamp_line}" "limit line")
count_text("${cells}" "CONFIG_UINT32_MAPUPDATE_UPDATE_CELLS_MAX_DIFF" n_read)
if (NOT n_read EQUAL 1)
  message(FATAL_ERROR "#807 clamp: UpdateCells must read the limit exactly once (found ${n_read})")
endif()
count_text("${map_cpp}" "cells_diff::Clamp(" n_clamp)
if (NOT n_clamp EQUAL 1)
  message(FATAL_ERROR "#807 clamp: the limit is applied in UpdateCells only (found ${n_clamp})")
endif()
require_order("${cells}" "        return;\n    _lastCellsUpdate = now;\n" "${clamp_line}" "throttle and stamp on the raw diff")
require_order("${cells}" "${clamp_line}" "UpdateActiveCellsAsynch(now, diff);" "limit before the async cell update")
require_order("${cells}" "${clamp_line}" "UpdateActiveCellsSynch(now, diff);" "limit before the sync cell update")
require_order("${cells}" "${clamp_line}" "UpdateMotionAsync(diff);" "limit before the motion queue")

# 3. The rule: 0 passes the diff unchanged, the floor protects ordinary slow ticks.
require_text("${policy}" "constexpr std::uint32_t kMinLimitMs = 1000;" "floor 1000 ms")
require_text("${policy}" "return configuredMs == 0 ? 0 : (configuredMs < kMinLimitMs ? kMinLimitMs : configuredMs);" "effective limit")
require_text("${policy}" "return (limit != 0 && diffMs > limit) ? limit : diffMs;" "off rule")

message(STATUS "cells_diff_clamp_807_contract: ok")
