# twow-repo#575 F4-3 (P2 review row 12, OB-00 05.12.2026; default 0 until its acceptance): AiPlayerbot.Path.MoveFailSuppress. When the
# move retries of a travel target ran out, only a progress-aware turn-in left a record (#485 park); every other destination could be
# picked again after the cooldown. This contract pins the keys (dist 0 / 1800, members, reads with the clamps, [ConfigEcho] sorted),
# the hook in OnMoveRetryCooldown before the turn-in return, the off path first, the exemption facts, the own bounded map with the
# death counting rule, the suppression with the SourceRoute tag, the slot mapping in the quest search (no old clamp left), the line,
# and the unit tests.

cmake_policy(VERSION 3.16)

set(TAG "MoveFailSuppress")

function(read_source path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing ${description}: ${needle}")
  endif()
endfunction()

function(forbid_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(NOT offset EQUAL -1)
    message(FATAL_ERROR "${TAG}: ${description}: ${needle}")
  endif()
endfunction()

function(require_order text first second description)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "${TAG}: order ${description}: '${first}' must come before '${second}'")
  endif()
endfunction()

function(count_text text needle expected description)
  set(rest "${text}")
  set(n 0)
  string(LENGTH "${needle}" len)
  while(TRUE)
    string(FIND "${rest}" "${needle}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR n "${n} + 1")
    math(EXPR cut "${at} + ${len}")
    string(SUBSTRING "${rest}" ${cut} -1 rest)
  endwhile()
  if(NOT n EQUAL expected)
    message(FATAL_ERROR "${TAG}: ${description}: expected ${expected}, found ${n}: ${needle}")
  endif()
endfunction()

# region(text start end out): from start up to and including the first end after it.
function(region text start end out_var)
  string(FIND "${text}" "${start}" a)
  if(a EQUAL -1)
    message(FATAL_ERROR "${TAG}: region start not found: ${start}")
  endif()
  string(SUBSTRING "${text}" ${a} -1 tail)
  string(FIND "${tail}" "${end}" b)
  if(b EQUAL -1)
    message(FATAL_ERROR "${TAG}: region end not found after: ${start}")
  endif()
  string(LENGTH "${end}" elen)
  math(EXPR blen "${b} + ${elen}")
  string(SUBSTRING "${tail}" 0 ${blen} part)
  set(${out_var} "${part}" PARENT_SCOPE)
endfunction()

read_source("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_source("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_source("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" dist)
read_source("${PB_SOURCE_DIR}/TravelMgr.h" travel_h)
read_source("${PB_SOURCE_DIR}/TravelMgr.cpp" travel_cpp)
read_source("${PB_SOURCE_DIR}/MoveFailSuppressPolicy.h" policy)
read_source("${PB_SOURCE_DIR}/DestinationDeathPolicy.h" death)
read_source("${PB_SOURCE_DIR}/ContestedObjectivePolicy.h" contested)
read_source("${PB_SOURCE_DIR}/strategy/actions/ChooseTravelTargetAction.cpp" choose)
read_source("${PB_SOURCE_DIR}/strategy/actions/MoveToTravelTargetAction.cpp" move)
read_source("${PB_MODULE_DIR}/tests.cmake" tests)
read_source("${PB_MODULE_DIR}/t/unreachable_giveup_policy_tests.cpp" giveup_tests)

# Keys: off by default everywhere.
require_text("${dist}" "\nAiPlayerbot.Path.MoveFailSuppress.Max = 0\nAiPlayerbot.Path.MoveFailSuppress.Seconds = 1800\n" "dist keys, Max 0")
require_text("${config_h}" "    uint32 pathMoveFailSuppressMax = 0;" "member Max 0")
require_text("${config_h}" "    uint32 pathMoveFailSuppressSeconds = 1800;" "member Seconds 1800")
require_text("${config_cpp}" "pathMoveFailSuppressMax = ai::move_fail_suppress::ClampMax(config.GetIntDefault(\"AiPlayerbot.Path.MoveFailSuppress.Max\", 0));" "Max read with 0 and clamped")
require_text("${config_cpp}" "pathMoveFailSuppressSeconds = ai::move_fail_suppress::ClampSeconds(config.GetIntDefault(\"AiPlayerbot.Path.MoveFailSuppress.Seconds\", int(ai::move_fail_suppress::DefaultSeconds)));" "Seconds read and clamped")
require_text("${config_cpp}" "            {\"Path.IslandStepOffYards\", Value(pathIslandStepOffYards)},\n            {\"Path.MoveFailSuppress.Max\", Value(pathMoveFailSuppressMax)},\n            {\"Path.MoveFailSuppress.Seconds\", Value(pathMoveFailSuppressSeconds)},\n" "[ConfigEcho] entries")
require_order("${config_cpp}" "{\"Path.MoveFailSuppress.Seconds\"" "{\"Path.PartialNoop\"" "echo entries sorted")
require_text("${policy}" "constexpr std::uint32_t DefaultSeconds = 1800;" "default seconds")

# The hook: in OnMoveRetryCooldown, before the turn-in return (objectives, givers and grind spots get here), once.
region("${travel_cpp}" "void TravelTarget::OnMoveRetryCooldown()\n{" "\n}\n" on_cooldown)
require_order("${on_cooldown}" "    NoteMoveFailCooldown();\n" "    if (!IsProgressAwareTurnIn())\n        return;\n" "hook before the turn-in return")
count_text("${travel_cpp}" "NoteMoveFailCooldown();" 1 "one call")
require_text("${move}" "            target->OnMoveRetryCooldown();\n            target->SetStatus(TravelStatus::TRAVEL_STATUS_COOLDOWN);" "the cooldown path that calls the hook (forced still set)")
require_order("${move}" "            target->OnMoveRetryCooldown();" "            target->SetForced(false);" "the hook sees the forced flag")

# The rule body.
region("${travel_cpp}" "void TravelTarget::NoteMoveFailCooldown()\n{" "\n}\n" note)
require_order("${note}" "    if (!sPlayerbotAIConfig.pathMoveFailSuppressMax || !bot)\n        return;\n" "move_fail_suppress::Facts facts;" "off: not even the facts")
foreach(fact IN ITEMS
    "facts.destination = tDestination && !dynamic_cast<NullTravelDestination const*>(tDestination);"
    "facts.progressTurnIn = facts.destination && IsProgressAwareTurnIn();"
    "facts.forced = IsForced();"
    "facts.roster = sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow());"
    "facts.realMaster = ai->HasRealPlayerMaster();"
    "facts.inCombat = bot->IsInCombat();"
    "facts.alive = bot->IsAlive();"
    "facts.taxi = bot->IsTaxiFlying();"
    "facts.transport = bot->GetTransport() != nullptr;"
    "facts.resting = RestGateValue::Resting(ai);")
  require_text("${note}" "${fact}" "exemption fact")
endforeach()
require_order("${note}" "if (move_fail_suppress::ExemptOf(facts) != move_fail_suppress::Exempt::Count)\n        return;" "moveFailCooldowns[tDestination]" "exempt before counting")
require_text("${note}" "if (moveFailCooldowns.size() > 64 && moveFailCooldowns.find(tDestination) == moveFailCooldowns.end())\n        moveFailCooldowns.clear();" "bounded map")
require_text("${note}" "destination_death::RecordDeath(moveFailCooldowns[tDestination], WorldTimer::getMSTime(), facts.max, cooldownMs)" "the death counting rule, own map")
forbid_text("${note}" "destinationDeaths[" "never counts in the death map")
require_order("${note}" "    SuppressCurrentDestination(cooldownMs);\n    TagCurrentSuppression(destination_death::SourceRoute);\n" "[MoveFailSuppress] bot=%u" "suppress, tag, then the line")
require_text("${note}" "\"[MoveFailSuppress] bot=%u level=%u dest_kind=%s dest_entry=%d quest=%u map=%d x=%.1f y=%.1f z=%.1f dist=%.1f cooldowns=%u seconds=%u\"" "line format")
require_text("${travel_h}" "        std::map<TravelDestination const*, destination_death::Record> moveFailCooldowns;" "own map")

# The source and its slot: route has its own slot, the old six fields stay byte-identical, the old clamp is gone.
require_text("${death}" "SourceContested = 4, SourceRoute = 5,\n    SourceCount = 6 };" "SourceRoute and SourceCount")
require_text("${contested}" "static_assert(destination_death::SourceCount == 6" "the static_assert that ties sources to slots")
require_text("${contested}" "    if (c[SlotRoute])\n        out += \",route:\" + std::to_string(c[SlotRoute]);" "route appended only when > 0")
require_text("${choose}" "++lastSuppressSources[ai::contested_objective::SlotOf(persistentTarget->DestinationSuppressSource(destination))];" "slot mapping in the quest search")
forbid_text("${choose}" "DestinationSuppressSource(destination), ai::contested_objective::SourceGather - 1)" "old clamp (route would count as contested)")

# Unit tests.
require_text("${tests}" "add_test(NAME move_fail_suppress_policy\n  COMMAND move_fail_suppress_policy_tests" "policy test registered")
require_text("${giveup_tests}" "Require(firstGiveUp(1, 3) == 640," "#703 item 4 live cadence: one mob K at 640 s")
require_text("${giveup_tests}" "Require(firstGiveUp(4, 270) == 0," "#703 item 4 live cadence: a ring of four never reaches K")
