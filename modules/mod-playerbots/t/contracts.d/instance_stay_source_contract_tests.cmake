cmake_policy(VERSION 3.16)
# twow-repo#752 fix A (AiPlayerbot.Rescue.StayInInstance, OB-00 08.12.2026; default 0, the flip after measurement): an alive bot on a
# dungeon/raid map without a real player master gets only a reset for "move/combat long stuck" - no hearthstone, no repop, no
# RepopDeadOnly fallback. This contract pins:
#   - the switch: member default 0, key read with default 0 through instance_stay::ClampMode, echoed sorted between
#     Rescue.RepopDeadOnly and Revive.*, documented once = 0 in the dist;
#   - both long-stuck branches check the gate FIRST (before the prepared hearthstone, the hearthstone and the repop) and answer
#     with the reset; the gate uses the cohort mode, IsAlive, IsDungeon and HasRealPlayerMaster and logs one [Rescue] line;
#   - InstanceStayPolicy.h names no game header and reads no config / log; the unit test is registered.
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "instance stay: PB_SOURCE_DIR is required")
endif()
if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "instance stay: PB_MODULE_DIR is required")
endif()

set(TAG "instance stay")

function(read_source path out_var)
  if(NOT EXISTS "${PB_SOURCE_DIR}/${path}")
    message(FATAL_ERROR "${TAG}: missing source ${path}")
  endif()
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle what)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${TAG}: ${what} - missing: ${needle}")
  endif()
endfunction()

function(forbid_text text needle what)
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "${TAG}: ${what} - must not contain: ${needle}")
  endif()
endfunction()

function(require_order text first second what)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "${TAG}: ${what} - expected '${first}' before '${second}'")
  endif()
endfunction()

# the text after `start` up to (not including) the first `stop` after it
function(between text start stop out_var)
  string(FIND "${text}" "${start}" a)
  if(a EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing anchor ${start}")
  endif()
  string(SUBSTRING "${text}" ${a} -1 rest)
  string(FIND "${rest}" "${stop}" b)
  if(b EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing end anchor ${stop} after ${start}")
  endif()
  string(SUBSTRING "${rest}" 0 ${b} region)
  set(${out_var} "${region}" PARENT_SCOPE)
endfunction()

read_source("InstanceStayPolicy.h" policy)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" conf_dist)
read_source("strategy/actions/UnstuckAction.cpp" unstuck)
file(READ "${PB_MODULE_DIR}/tests.cmake" tests_cmake)
string(REPLACE "\r" "" tests_cmake "${tests_cmake}")

# 1. The switch.
require_text("${config_h}" "    uint32 rescueStayInInstance = 0;\n" "member default 0")
require_text("${config_cpp}" "rescueStayInInstance = ai::instance_stay::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rescue.StayInInstance\", 0));" "loader")
require_text("${config_cpp}" "#include \"playerbot/InstanceStayPolicy.h\"" "loader include")
require_text("${config_cpp}" "            {\"Rescue.RepopDeadOnly\", Value(rescueRepopDeadOnly)},\n            {\"Rescue.StayInInstance\", Value(rescueStayInInstance)},\n" "echo after Rescue.RepopDeadOnly")
require_order("${config_cpp}" "{\"Rescue.StayInInstance\", Value(rescueStayInInstance)}," "{\"Revive.CorpseRunFirst\", Value(reviveCorpseRunFirst)}," "echo before Revive.*")
require_text("${conf_dist}" "\nAiPlayerbot.Rescue.StayInInstance = 0\n" "dist default 0")
string(REGEX MATCHALL "\nAiPlayerbot\\.Rescue\\.StayInInstance =" dist_hits "${conf_dist}")
list(LENGTH dist_hits dist_count)
if(NOT dist_count EQUAL 1)
  message(FATAL_ERROR "${TAG}: dist documents the key ${dist_count} times, expected 1")
endif()

# 2. The gate and the log line.
require_text("${unstuck}" "#include \"playerbot/InstanceStayPolicy.h\"" "unstuck include")
between("${unstuck}" "auto const stayInInstance = [&](ai::repop_dead_only::Source src)" "\n    };" gate)
require_text("${gate}" "ai::cohort::Applies(sPlayerbotAIConfig.rescueStayInInstance, bot->GetGUIDLow())" "cohort mode")
require_text("${gate}" "ai::instance_stay::Holds(bot->IsAlive(), map && map->IsDungeon(), ai->HasRealPlayerMaster())" "the gate")
require_text("${gate}" "[Rescue] bot=%u cohort=%c level=%u map=%u zone=%u src=%s stage=instance_stay alive=1" "rescue line")
forbid_text("${gate}" "DoSpecificAction" "the gate itself starts no action")

# 3. Both long-stuck branches: the gate first, then the reset.
foreach(pair "move long stuck|// Handle combat stuck scenarios|MoveLong" "combat long stuck|// Fallback to reset|CombatLong")
  string(REPLACE "|" ";" parts "${pair}")
  list(GET parts 0 src_text)
  list(GET parts 1 stop)
  list(GET parts 2 src)
  between("${unstuck}" "if (source.find(\"${src_text}\") != std::string::npos)" "${stop}" branch)
  require_text("${branch}" "        if (stayInInstance(ai::repop_dead_only::Source::${src}))\n            return ai->DoSpecificAction(\"reset\", event, true);\n" "${src}: gate answers with reset")
  require_order("${branch}" "if (stayInInstance(" "if (hearthPrepared())" "${src}: gate before the prepared hearthstone")
  require_order("${branch}" "if (stayInInstance(" "\"repop\"" "${src}: gate before the repop")
endforeach()

# 4. The policy stays pure; the unit test is registered.
foreach(bad "#include \"Player" "#include \"Map" "sPlayerbotAIConfig" "sLog" "GetIntDefault")
  forbid_text("${policy}" "${bad}" "policy is pure")
endforeach()
require_text("${tests_cmake}" "add_executable(instance_stay_policy_tests\n  \"\${PB_MODULE_DIR}/t/instance_stay_policy_tests.cpp\")" "unit test target")
require_text("${tests_cmake}" "add_test(NAME instance_stay_policy\n  COMMAND instance_stay_policy_tests" "unit test registered")

message(STATUS "instance stay source contract: ok")
