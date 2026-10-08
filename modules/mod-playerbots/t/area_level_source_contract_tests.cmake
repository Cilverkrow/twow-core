function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "Missing ${description}: ${needle}")
  endif()
endfunction()

file(READ "${PB_SOURCE_DIR}/TravelMgr.cpp" travel_mgr)

# #416 (7.3): no world creature scan per area at runtime; the startup load
# covers every area id.
require_text("${travel_mgr}" "ai::area_level::MayUseCreatureLevels(loadingAreaLevels)" "creature levels only at startup")
require_text("${travel_mgr}" "ai::area_level::AreaIdEnd(sAreaStore.GetMaxEntry(), sAreaStore.GetNumRows())" "full area id range")
require_text("${travel_mgr}" "std::lock_guard<std::recursive_mutex> lock(areaLevelMutex);" "area level lock")

# GetAreaLevel itself scans no creatures any more; the one pass lives in
# LoadCreatureAreaLevels, which directly follows it.
string(FIND "${travel_mgr}" "int32 TravelMgr::GetAreaLevel(uint32 area_id)" get_at)
string(FIND "${travel_mgr}" "void TravelMgr::LoadCreatureAreaLevels()" load_at)
string(FIND "${travel_mgr}" "void TravelMgr::LoadAreaLevels()" area_load_at)
if(get_at EQUAL -1 OR load_at LESS get_at OR area_load_at LESS load_at)
  message(FATAL_ERROR "Unexpected order of GetAreaLevel / LoadCreatureAreaLevels / LoadAreaLevels")
endif()
math(EXPR get_len "${load_at} - ${get_at}")
string(SUBSTRING "${travel_mgr}" ${get_at} ${get_len} get_body)
string(FIND "${get_body}" "getCreaturesNear" get_scan)
if(NOT get_scan EQUAL -1)
  message(FATAL_ERROR "GetAreaLevel must not scan the world's creatures")
endif()
math(EXPR load_len "${area_load_at} - ${load_at}")
string(SUBSTRING "${travel_mgr}" ${load_at} ${load_len} load_body)
require_text("${load_body}" "WorldPosition().getCreaturesNear()" "the one pass in LoadCreatureAreaLevels")

# twow-repo#541 (deep dive C1): after the startup load GetAreaLevel reads a frozen table without the
# lock - flag (acquire), overrides first, then the table, all before the lock; the fast path never
# writes. The table is filled once after the generation, under the lock, before the flag (release).
function(require_order text first second description)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "#541: order ${description}: '${first}' must come before '${second}'")
  endif()
endfunction()
string(REPLACE "\r" "" get_body "${get_body}")
require_order("${get_body}" "if (areaLevelsFrozen.load(std::memory_order_acquire))" "sPlayerbotAIConfig.areaLevelOverrides.find(area_id)" "flag before overrides")
require_order("${get_body}" "sPlayerbotAIConfig.areaLevelOverrides.find(area_id)" "ai::area_level::FrozenLookup(frozenAreaLevels, area_id, frozenLevel)" "overrides before the table")
require_order("${get_body}" "ai::area_level::FrozenLookup(frozenAreaLevels, area_id, frozenLevel)" "std::lock_guard<std::recursive_mutex> lock(areaLevelMutex);" "table before the lock")
string(FIND "${get_body}" "std::lock_guard<std::recursive_mutex> lock(areaLevelMutex);" c1_lock_at)
string(SUBSTRING "${get_body}" 0 ${c1_lock_at} c1_fast_path)
string(FIND "${c1_fast_path}" "areaLevels[" c1_fast_write)
string(FIND "${c1_fast_path}" "frozenAreaLevels =" c1_fast_freeze)
if(NOT c1_fast_write EQUAL -1 OR NOT c1_fast_freeze EQUAL -1)
  message(FATAL_ERROR "#541: the lock-free path of GetAreaLevel must not write")
endif()

string(FIND "${travel_mgr}" "void TravelMgr::SetMobAvoidArea()" avoid_at)
math(EXPR c1_load_len "${avoid_at} - ${area_load_at}")
string(SUBSTRING "${travel_mgr}" ${area_load_at} ${c1_load_len} c1_load_body)
string(REPLACE "\r" "" c1_load_body "${c1_load_body}")
require_order("${c1_load_body}" "std::lock_guard<std::recursive_mutex> lock(areaLevelMutex);" "if (!areaLevels.empty())" "freeze under the lock")
require_order("${c1_load_body}" "if (!areaLevels.empty())" "if (!areaLevelsFrozen.load(std::memory_order_acquire))" "reload freezes once")
string(FIND "${c1_load_body}" ">> Generated " c1_generated_at)
string(SUBSTRING "${c1_load_body}" ${c1_generated_at} -1 c1_after_generation)
require_order("${c1_after_generation}" "frozenAreaLevels = ai::area_level::FreezeLevels(levels" "areaLevelsFrozen.store(true, std::memory_order_release);" "freeze after the generation, table before the flag")
