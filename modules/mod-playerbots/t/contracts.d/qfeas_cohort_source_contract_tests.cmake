cmake_policy(VERSION 3.16)
# QFEAS-C (OB-10 decision 8860515f Nachtrag 2 and its three conditions, OB-00 go 05.12.2026): AiPlayerbot.QuestFeasibility.Cohort
# (default 0 = every bot, r01 rule: 0/1 all, 2 cohort B, 3 cohort A, other values no bot). A QuestFeasibility.Enable cohort unit
# must not switch S3Cohort: S3Cohort also gates ZoneExit.TurnInTravelStall (live 1) and HubPreloopSameFilters, so a 2/3 crossover
# on it would turn the stall off in the control arm. The new key is ANDed with S3For at the one choke point
# (PlayerbotAI::QuestFeasibilityReason), gates only the Enable group (lists and solo rules), never CraftOnlySkip (its own
# key and gate, live 1 = all), and an unknown value acts for no bot with one error line; the echo shows the value as read
# (Applies is false for it, so the echoed value is the effective one).
# Pins: the key (member, read, error line, echo in byte order, dist), FeasibilityFor on the member, the AND right after the
# S3 line, the only read; negative probes at the end prove the checks bite.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "qfeas cohort: PB_SOURCE_DIR is required")
endif()

set(TAG "qfeas cohort")

function(read_source path out_var)
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" conf_dist)
read_source("PlayerbotAI.cpp" ai_cpp)

set(KEY_H "    uint32 questFeasibilityCohort = 0;")
set(DECL_H "    bool S3For(uint32 guidLow) const;\n    // QFEAS-C (OB-10 05.12.2026): QuestFeasibility.Cohort, for which bots the feasibility rule acts, on top of S3For\n    bool FeasibilityFor(uint32 guidLow) const;")
set(KEY_CPP "\n    questFeasibilityCohort = config.GetIntDefault(\"AiPlayerbot.QuestFeasibility.Cohort\", 0);\n    if (questFeasibilityCohort > 3)\n        sLog.outError(\"[QuestFeasibility] config key=Cohort value=%u result=none")
set(FOR_CPP "bool PlayerbotAIConfig::FeasibilityFor(uint32 guidLow) const\n{\n    return ai::r01_cohort::Applies(questFeasibilityCohort, guidLow);\n}")
set(KEY_ECHO "            {\"QuestFeasibility.BlocklistWhileNoCustomStarts.count\", Value(uint32(questFeasibilityBlocklistWhileNoCustomStarts.size()))},\n            {\"QuestFeasibility.Cohort\", Value(questFeasibilityCohort)},\n            {\"QuestFeasibility.CraftOnlySkip\", Value(questFeasibilityCraftOnlySkip)},")
set(KEY_DIST "\nAiPlayerbot.QuestFeasibility.Enable = 0\n# Cohort (QFEAS-C")
set(KEY_DIST_VALUE "\nAiPlayerbot.QuestFeasibility.Cohort = 0\n")
set(CHOKE "    if (!sPlayerbotAIConfig.questFeasibilityEnable || !bot || !quest || !sPlayerbotAIConfig.S3For(bot->GetGUIDLow()))\n        return ai::quest_feasibility::Reason::None;\n    // QFEAS-C (OB-10 Nachtrag 2): QuestFeasibility.Cohort, ANDed with S3For - the Enable group only, CraftOnlySkip has its own gate\n    if (!sPlayerbotAIConfig.FeasibilityFor(bot->GetGUIDLow()))\n        return ai::quest_feasibility::Reason::None;\n")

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

# The craft-only gate: from its signature to the closing brace of the function.
function(craft_gate out_var)
  set(start "bool PlayerbotAI::SkipCraftOnlyQuest(Quest const* quest, ai::quest_craft_only::Path path)")
  string(FIND "${ai_cpp}" "${start}" a)
  if(a EQUAL -1)
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${ai_cpp}" ${a} -1 rest)
  string(FIND "${rest}" "\n}\n" b)
  string(SUBSTRING "${rest}" 0 ${b} gate)
  set(${out_var} "${gate}" PARENT_SCOPE)
endfunction()

function(run_checks out_var)
  set(R "")
  need(config_h "${KEY_H}" "member default 0 (every bot)")
  need(config_h "${DECL_H}" "FeasibilityFor declared next to S3For")
  need(config_cpp "${KEY_CPP}" "key read default 0, an unknown value logged (result=none)")
  count_is(config_cpp "\"AiPlayerbot.QuestFeasibility.Cohort\"" 1 "the key read once")
  need(config_cpp "${FOR_CPP}" "FeasibilityFor on the parsed member, r01 rule (other values: no bot)")
  need(config_cpp "${KEY_ECHO}" "ConfigEcho entry in byte order between its neighbours")
  need(conf_dist "${KEY_DIST}" "documented right after Enable")
  need(conf_dist "${KEY_DIST_VALUE}" "dist default 0")
  # The AND: right after the S3 line, the same early return, nothing in between.
  need(ai_cpp "${CHOKE}" "FeasibilityFor right after the S3For line at the choke point")
  count_is(ai_cpp "FeasibilityFor(" 1 "one FeasibilityFor in PlayerbotAI.cpp (the choke point)")
  count_is(ai_cpp "questFeasibilityCohort" 0 "PlayerbotAI.cpp reads the key only through FeasibilityFor")
  count_is(ai_cpp "S3For(" 1 "S3For stays the one S3 read in PlayerbotAI.cpp (r01 contract)")
  # CraftOnlySkip is not gated by the new key (OB-10 condition 2).
  craft_gate(gate)
  if(gate STREQUAL "")
    set(R "${R}|missing: the craft-only gate SkipCraftOnlyQuest")
  else()
    foreach(n IN ITEMS "FeasibilityFor" "questFeasibilityCohort")
      string(FIND "${gate}" "${n}" at)
      if(NOT at EQUAL -1)
        set(R "${R}|craft-only gate reads ${n}")
      endif()
    endforeach()
  endif()
  set(${out_var} "${R}" PARENT_SCOPE)
endfunction()

run_checks(r)
if(r)
  message(FATAL_ERROR "${TAG}: ${r}")
endif()

# The key acts only at the choke point: no other path reads it.
foreach(path IN ITEMS "TravelMgr.cpp" "RandomPlayerbotMgr.cpp" "PlannerShadow.cpp" "strategy/actions/DropQuestAction.cpp"
    "strategy/actions/AcceptQuestAction.cpp" "strategy/actions/UseItemAction.cpp" "strategy/actions/ChooseTravelTargetAction.cpp")
  read_source("${path}" text)
  foreach(n IN ITEMS "questFeasibilityCohort" "FeasibilityFor(")
    string(FIND "${text}" "${n}" at)
    if(NOT at EQUAL -1)
      message(FATAL_ERROR "${TAG}: ${path} reads ${n} (choke point only)")
    endif()
  endforeach()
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

probe("default cohort B" config_cpp "QuestFeasibility.Cohort\", 0);" "QuestFeasibility.Cohort\", 2);")
probe("dist cohort B" conf_dist "${KEY_DIST_VALUE}" "\nAiPlayerbot.QuestFeasibility.Cohort = 2\n")
probe("no error line" config_cpp "        sLog.outError(\"[QuestFeasibility] config key=Cohort value=%u result=none" "        // \"[QuestFeasibility] config key=Cohort value=%u result=none")
probe("echo dropped" config_cpp "            {\"QuestFeasibility.Cohort\", Value(questFeasibilityCohort)},\n" "")
probe("FeasibilityFor on S3Cohort" config_cpp "Applies(questFeasibilityCohort, guidLow)" "Applies(questFirstProgressionS3Cohort, guidLow)")
probe("OR instead of AND" ai_cpp "${CHOKE}" "    if (!sPlayerbotAIConfig.questFeasibilityEnable || !bot || !quest || (!sPlayerbotAIConfig.S3For(bot->GetGUIDLow()) && !sPlayerbotAIConfig.FeasibilityFor(bot->GetGUIDLow())))\n        return ai::quest_feasibility::Reason::None;\n")
probe("S3For replaced by the new key" ai_cpp "!sPlayerbotAIConfig.S3For(bot->GetGUIDLow()))\n        return ai::quest_feasibility::Reason::None;\n    // QFEAS-C" "!sPlayerbotAIConfig.FeasibilityFor(bot->GetGUIDLow()))\n        return ai::quest_feasibility::Reason::None;\n    // QFEAS-C")
probe("gate dropped" ai_cpp "    if (!sPlayerbotAIConfig.FeasibilityFor(bot->GetGUIDLow()))\n        return ai::quest_feasibility::Reason::None;\n" "")
probe("craft-only gated" ai_cpp "bool PlayerbotAI::SkipCraftOnlyQuest(Quest const* quest, ai::quest_craft_only::Path path)\n{\n" "bool PlayerbotAI::SkipCraftOnlyQuest(Quest const* quest, ai::quest_craft_only::Path path)\n{\n    if (!sPlayerbotAIConfig.FeasibilityFor(bot->GetGUIDLow()))\n        return false;\n")

message(STATUS "qfeas cohort source contract passed (${caught} negative probes caught)")
