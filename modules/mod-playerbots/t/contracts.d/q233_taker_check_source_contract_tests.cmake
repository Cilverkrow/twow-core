cmake_policy(VERSION 3.16)
# twow-repo#601 Q233 (CLI-Deep 05.12.2026, OB-10 decision 8860515f (a)): AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.TakerCheck
# (default 0). Below StartZoneMinLevel the main loop defers every point outside the bot's start zone, quest takers too (owner rule
# R1, PostActiveDeferralOf StartZone). The taker pre-check (PreValidateTurnIns) did not know that rule: it counted such a taker as
# routable, every request became turn-in-only (no giver, no objective, no grind) and the quest was never parked (live pin 3s: humans
# holding 233 at L1-2 for 24 h). With the switch the pre-check answers "not now" for that taker, with the main loop's three conditions.
# Pins: the key (default 0, clamp, echo, dist), the block (after the danger map, before routable = true, not now - never a structural
# answer), R1's own deferral unchanged, the key read only there. Negative probes at the end prove the checks bite.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "q233 taker check: PB_SOURCE_DIR is required")
endif()

set(TAG "q233 taker check")

function(read_source path out_var)
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" conf_dist)
read_source("ZoneKeepPolicy.h" policy)
read_source("strategy/actions/ChooseTravelTargetAction.cpp" choose)

set(KEY_H "    uint32 questFirstProgressionStartZoneTakerCheck = 0;")
set(KEY_CPP "    questFirstProgressionStartZoneTakerCheck = config.GetIntDefault(\"AiPlayerbot.QuestFirstProgression.StartZoneMinLevel.TakerCheck\", 0);\n    int32 const takerCheckRaw = int32(questFirstProgressionStartZoneTakerCheck);\n    questFirstProgressionStartZoneTakerCheck = ai::zone_keep::ClampTakerCheckMode(takerCheckRaw);")
set(KEY_ECHO "            {\"QuestFirstProgression.StartZoneMinLevel.ObjectiveWindow.AboveLevels\", Value(questFirstProgressionStartZoneObjectiveWindowAbove)},\n            {\"QuestFirstProgression.StartZoneMinLevel.TakerCheck\", Value(questFirstProgressionStartZoneTakerCheck)},\n            {\"QuestFirstProgression.TransientCountsAfter\"")
set(KEY_DIST "\nAiPlayerbot.QuestFirstProgression.StartZoneMinLevel.TakerCheck = 0\n")
set(CLAMP "inline std::uint32_t ClampTakerCheckMode(std::int32_t mode)\n{\n    return mode >= 0 && mode <= 3 ? std::uint32_t(mode) : 0u;\n}")
set(DANGER_MAP "                        point->getY(), bot->GetLevel(), uint32(time(nullptr)), DangerMapParams(bot)).cells)\n                {\n                    notNowPoint = true;\n                    continue;\n                }\n")
set(BLOCK "                if (ai::cohort::Applies(sPlayerbotAIConfig.questFirstProgressionStartZoneTakerCheck, bot->GetGUIDLow()) &&\n                    sPlayerbotAIConfig.questFirstProgressionStartZoneMinLevel && ai::zone_keep::StartZoneHolds(bot, ai) &&\n                    ai::zone_keep::OutsideStartZone(bot, point))\n                {\n                    notNowPoint = true;\n                    continue;\n                }\n                routable = true;\n")
set(R1 "    if (position && sPlayerbotAIConfig.questFirstProgressionStartZoneMinLevel && ai::zone_keep::StartZoneHolds(bot, ai) &&\n        ai::zone_keep::OutsideStartZone(bot, position))\n        return PostActiveDeferral::StartZone;")

function(need var needle what)
  string(FIND "${${var}}" "${needle}" at)
  if(at EQUAL -1)
    set(R "${R}|missing: ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(count_is var needle n what)
  string(REPLACE "${needle}" "" stripped "${${var}}")
  string(LENGTH "${${var}}" l1)
  string(LENGTH "${stripped}" l2)
  string(LENGTH "${needle}" ln)
  math(EXPR c "(${l1} - ${l2}) / ${ln}")
  if(NOT c EQUAL ${n})
    set(R "${R}|count ${c} != ${n}: ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(before var first second what)
  string(FIND "${${var}}" "${first}" a)
  string(FIND "${${var}}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(R "${R}|order: ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(run_checks out_var)
  set(R "")
  need(config_h "${KEY_H}" "member default off")
  need(config_cpp "${KEY_CPP}" "key read default 0, clamped")
  need(config_cpp "[ZoneKeep] config key=StartZoneMinLevel.TakerCheck value=%d result=off" "an unknown mode is logged")
  need(config_cpp "${KEY_ECHO}" "ConfigEcho entry in byte order")
  need(conf_dist "${KEY_DIST}" "documented default 0")
  need(policy "${CLAMP}" "modes 0..3, other values 0")
  # The pre-check: right after the danger map (the main loop's order: R1 comes after the route danger rule and the danger map),
  # the last answer before routable = true, and "not now" - never crossMap / zoneLevel (structural, a park and an abandon).
  need(choose "${BLOCK}" "the block, the last answer right before routable = true")
  before(choose "${DANGER_MAP}" "${BLOCK}" "the block after the danger map")
  count_is(choose "questFirstProgressionStartZoneTakerCheck" 1 "the key read once in ChooseTravelTargetAction.cpp (the pre-check)")
  # R1 itself unchanged: the main loop's start-zone deferral, the same three conditions.
  need(choose "${R1}" "PostActiveDeferralOf StartZone (owner rule R1) unchanged")
  set(${out_var} "${R}" PARENT_SCOPE)
endfunction()

run_checks(r)
if(r)
  message(FATAL_ERROR "${TAG}: ${r}")
endif()

# The key acts only in the pre-check: no other file reads it.
foreach(path IN ITEMS "TravelMgr.cpp" "RandomPlayerbotMgr.cpp" "PlayerbotAI.cpp" "PlannerShadow.cpp" "strategy/actions/DropQuestAction.cpp")
  read_source("${path}" text)
  string(FIND "${text}" "questFirstProgressionStartZoneTakerCheck" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "${TAG}: ${path} reads questFirstProgressionStartZoneTakerCheck (pre-check only)")
  endif()
endforeach()

set(caught 0)
function(probe name var from to)
  string(REPLACE "${from}" "${to}" edited "${${var}}")
  if("${edited}" STREQUAL "${${var}}")
    message(FATAL_ERROR "${TAG}: probe '${name}' did not change the text")
  endif()
  set(${var} "${edited}")
  run_checks(pr)
  if(NOT pr)
    message(FATAL_ERROR "${TAG}: probe '${name}' was not caught")
  endif()
  math(EXPR n "${caught} + 1")
  set(caught ${n} PARENT_SCOPE)
endfunction()

probe("default on" config_cpp "StartZoneMinLevel.TakerCheck\", 0);" "StartZoneMinLevel.TakerCheck\", 1);")
probe("dist on" conf_dist "${KEY_DIST}" "\nAiPlayerbot.QuestFirstProgression.StartZoneMinLevel.TakerCheck = 1\n")
probe("echo dropped" config_cpp "            {\"QuestFirstProgression.StartZoneMinLevel.TakerCheck\", Value(questFirstProgressionStartZoneTakerCheck)},\n" "")
probe("clamp keeps 4" policy "mode <= 3 ? std::uint32_t(mode)" "mode <= 4 ? std::uint32_t(mode)")
probe("block dropped" choose "${BLOCK}" "                routable = true;\n")
probe("structural answer" choose "${BLOCK}" "                if (ai::cohort::Applies(sPlayerbotAIConfig.questFirstProgressionStartZoneTakerCheck, bot->GetGUIDLow()) &&\n                    sPlayerbotAIConfig.questFirstProgressionStartZoneMinLevel && ai::zone_keep::StartZoneHolds(bot, ai) &&\n                    ai::zone_keep::OutsideStartZone(bot, point))\n                {\n                    zoneLevel = true;\n                    continue;\n                }\n                routable = true;\n")
probe("without the switch" choose "ai::cohort::Applies(sPlayerbotAIConfig.questFirstProgressionStartZoneTakerCheck, bot->GetGUIDLow()) &&\n                    sPlayerbotAIConfig.questFirstProgressionStartZoneMinLevel" "sPlayerbotAIConfig.questFirstProgressionStartZoneMinLevel")
probe("R1 changed" choose "${R1}" "    if (position && sPlayerbotAIConfig.questFirstProgressionStartZoneMinLevel && ai::zone_keep::StartZoneHolds(bot, ai) &&\n        ai::zone_keep::OutsideStartZone(bot, position) && !isTaker)\n        return PostActiveDeferral::StartZone;")

message(STATUS "q233 taker check source contract passed (${caught} negative probes caught)")
