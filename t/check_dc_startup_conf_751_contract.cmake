# cmake 3.x script mode (Debian trixie / CI): without a policy version TRUE in while()/if() (CMP0012) and
# empty list elements (CMP0007) behave as in cmake 2.x; the host cmake 4.x has them NEW already.
cmake_policy(VERSION 3.16)
if (NOT DEFINED TW_CORE_ROOT)
  message(FATAL_ERROR "TW_CORE_ROOT is required")
endif()

# twow-repo#751 (T34-C 08.12.2026): mod-dungeon-clear's conf switches (DungeonClear.AutoRun with the bridge hooks,
# DungeonClear.Gate.ActiveRunOnly) were set only in WorldScript::OnAfterConfigLoad. At startup that hook fires from
# World::LoadConfigSettings() BEFORE sScriptMgr.Initialize() constructs the module scripts, so it never reached the
# module: both switches stayed at their code default 0 until a `.reload config`. Pins:
#   1. the world startup order the fix relies on: LoadConfigSettings(), then sScriptMgr.Initialize(), then the
#      WORLDHOOK_ON_STARTUP dispatch (all in World::SetInitialWorldSettings);
#   2. the registrar applies the switches from OnStartup AND OnAfterConfigLoad through one ApplyConf(), and the
#      two setters are called nowhere else in the module file;
#   3. the one startup KEYPROOF line "[dungeon-clear] startup autorun= hooks= active_run_only=";
#   4. the registrar is constructed in AddSC (so it exists when WORLDHOOK_ON_STARTUP is dispatched);
#   5. DcAutoRun::HooksRegistered() checks all three bridge hooks.

function(read_source path out_var)
  file(READ "${TW_CORE_ROOT}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle label)
  string(FIND "${text}" "${needle}" offset)
  if (offset EQUAL -1)
    message(FATAL_ERROR "#751 dc startup conf: missing ${label}: ${needle}")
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

function(require_count text needle expected label)
  count_text("${text}" "${needle}" n)
  if (NOT n EQUAL expected)
    message(FATAL_ERROR "#751 dc startup conf: ${label}: '${needle}' found ${n} times, expected ${expected}")
  endif()
endfunction()

# The text between first (inclusive) and second (exclusive, searched after first).
function(slice text first second out_var)
  string(FIND "${text}" "${first}" a)
  if (a EQUAL -1)
    message(FATAL_ERROR "#751 dc startup conf: slice start missing: ${first}")
  endif()
  string(SUBSTRING "${text}" ${a} -1 rest)
  string(FIND "${rest}" "${second}" b)
  if (b EQUAL -1)
    message(FATAL_ERROR "#751 dc startup conf: slice end missing after '${first}': ${second}")
  endif()
  string(SUBSTRING "${rest}" 0 ${b} out)
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(require_order text first second label)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if (a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "#751 dc startup conf: order ${label}: '${first}' must come before '${second}'")
  endif()
endfunction()

# 1. World startup order (inside SetInitialWorldSettings).
read_source("src/game/World.cpp" world)
slice("${world}" "void World::SetInitialWorldSettings()" "\nvoid World::" init)
require_count("${init}" "    LoadConfigSettings();" 1 "SetInitialWorldSettings: one initial config load")
require_count("${init}" "sScriptMgr.Initialize();" 1 "SetInitialWorldSettings: one script init")
require_count("${init}" "ForEachEnabledHook(WORLDHOOK_ON_STARTUP" 1 "SetInitialWorldSettings: one OnStartup dispatch")
require_order("${init}" "    LoadConfigSettings();" "sScriptMgr.Initialize();" "config load before script init")
require_order("${init}" "sScriptMgr.Initialize();" "ForEachEnabledHook(WORLDHOOK_ON_STARTUP" "script init before OnStartup")

# 2./3./4. The registrar.
read_source("modules/mod-dungeon-clear/src/DungeonClearModule.cpp" dc)
slice("${dc}" "class DungeonClearRegistrarWorldScript : public WorldScript" "\n};" reg)
slice("${reg}" "void OnAfterConfigLoad(bool reload) override" "if (!reload)" after_conf)
require_text("${after_conf}" "ApplyConf();" "OnAfterConfigLoad calls ApplyConf before the reload-only part")
slice("${reg}" "void OnStartup() override" "\n    }" startup)
require_text("${startup}" "ApplyConf();" "OnStartup calls ApplyConf")
require_text("${startup}" "\"[dungeon-clear] startup autorun={} hooks={} active_run_only={}\"" "the startup KEYPROOF line")
require_order("${startup}" "ApplyConf();" "[dungeon-clear] startup" "ApplyConf before the startup line")
require_text("${startup}" "DcAutoRun::HooksRegistered()" "startup line hooks= from the bridge")
require_text("${startup}" "DcStrategyGate::ActiveRunOnly()" "startup line active_run_only= from the gate")
slice("${reg}" "static void ApplyConf()" "\n    }" apply)
require_text("${apply}" "DcSettings::InvalidateConfCache();" "ApplyConf drops the conf cache")
require_text("${apply}" "DcStrategyGate::SetActiveRunOnly(DcSettings::GetBool(ObjectGuid::Empty, \"Gate.ActiveRunOnly\"));" "ApplyConf sets Gate.ActiveRunOnly")
require_text("${apply}" "DcAutoRun::SetEnabled(DcSettings::GetBool(ObjectGuid::Empty, \"AutoRun\"));" "ApplyConf sets AutoRun")
require_count("${dc}" "DcStrategyGate::SetActiveRunOnly(" 1 "SetActiveRunOnly only in ApplyConf")
require_count("${dc}" "DcAutoRun::SetEnabled(" 1 "SetEnabled only in ApplyConf")
require_count("${reg}" "ApplyConf();" 2 "ApplyConf called from OnStartup and OnAfterConfigLoad")
slice("${dc}" "void AddSC_dungeon_clear_module()" "\n}" addsc)
require_text("${addsc}" "new DungeonClearRegistrarWorldScript();" "registrar constructed in AddSC")

# 5. The bridge check.
read_source("modules/mod-dungeon-clear/src/DcAutoRun.cpp" ar)
slice("${ar}" "bool HooksRegistered()" "\n    }" hr)
require_text("${hr}" "hooks.start != nullptr" "HooksRegistered start")
require_text("${hr}" "hooks.stop != nullptr" "HooksRegistered stop")
require_text("${hr}" "hooks.runInfo != nullptr" "HooksRegistered runInfo")

message(STATUS "#751 dc startup conf contract: OK")
