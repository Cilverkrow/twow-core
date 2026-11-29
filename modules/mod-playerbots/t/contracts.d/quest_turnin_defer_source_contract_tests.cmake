cmake_policy(VERSION 3.16)
# twow-repo#726 W4 (AiPlayerbot.QuestTurnIn.DeferCount, default 0): counting only. Pins the key, the single main-loop note
# behind it, the full-list rule, the partial-pass guard, the end rules, the per-bot book and the untouched [QuestFirstRoute]
# lines. The negative probes at the end break one rule each and expect the check to notice.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "turn-in defer: PB_SOURCE_DIR is required")
endif()

function(read_source path out_var)
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "turn-in defer: missing ${description}: ${needle}")
  endif()
endfunction()

# Counts without a CMake list, so a ';' in the needle or the text cannot split anything.
function(count_text text needle_var out)
  set(rest "${text}")
  set(needle "${${needle_var}}")
  string(LENGTH "${needle}" size)
  set(n 0)
  while(TRUE)
    string(FIND "${rest}" "${needle}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR n "${n} + 1")
    math(EXPR from "${at} + ${size}")
    string(SUBSTRING "${rest}" ${from} -1 rest)
  endwhile()
  set(${out} ${n} PARENT_SCOPE)
endfunction()

# The destination choice: where episodes start, where takers are noted, where they end as targeted.
function(check_choose text out)
  foreach(v
      "std::optional<ai::turnin_defer::Choice> deferChoice;\n    if (sPlayerbotAIConfig.questTurnInDeferCount && deferFullList)\n        deferChoice.emplace();"
      "if (sPlayerbotAIConfig.questTurnInDeferCount)\n        travelTarget->CheckTurnInDeferrals();"
      "if (sPlayerbotAIConfig.questTurnInDeferCount && dest->GetPurpose() == TravelDestinationPurpose::QuestTaker)"
      "if (deferChoice)\n                    NoteTurnInTaker(*deferChoice, bot, destination, deferral);\n                switch (deferral)"
      "turnInDeferFullList = !planFeed.fed;\n    if (!planFeed.fed && !SetBestTarget(requester, &newTarget, destinationList, true, travelTarget))"
      "if (deferChoice && !chooseBudgetExceeded && !resumeSkip)\n    {\n        ai::turnin_defer::counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0].choicesFull.fetch_add(1, std::memory_order_relaxed);")
    set(needle "${v}")
    count_text("${text}" needle n)
    if(NOT n EQUAL 1)
      set(${out} "'${v}' found ${n} times, want 1" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # Only the main-loop call site notes takers (never the hub pre-loop); the full-list flag is set once and cleared once; one
  # targeted end.
  set(needle "NoteTurnInTaker(*deferChoice")
  count_text("${text}" needle n)
  if(NOT n EQUAL 1)
    set(${out} "taker note sites: ${n}, want 1" PARENT_SCOPE)
    return()
  endif()
  set(needle "turnInDeferFullList = ")
  count_text("${text}" needle n)
  if(NOT n EQUAL 2)
    set(${out} "full-list flag writes: ${n}, want 2 (the full-list call and the reset)" PARENT_SCOPE)
    return()
  endif()
  set(needle "ai::turnin_defer::End::Targeted")
  count_text("${text}" needle n)
  if(NOT n EQUAL 1)
    set(${out} "targeted ends in the choice: ${n}, want 1" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# The per-bot side: the end rules.
function(check_travel text out)
  set(needle "ai::turnin_defer::End::Targeted")
  count_text("${text}" needle n)
  if(NOT n EQUAL 0)
    set(${out} "a targeted end in TravelMgr (the target may be stale at a choice)" PARENT_SCOPE)
    return()
  endif()
  set(needle "else if (!inLog || bot->GetQuestStatus(questId) != QUEST_STATUS_COMPLETE)\n            EndTurnInDeferral(questId, ai::turnin_defer::End::Gone);")
  count_text("${text}" needle n)
  if(NOT n EQUAL 1)
    set(${out} "a quest that left the log or is no longer finished must end as gone" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

read_source("strategy/actions/ChooseTravelTargetAction.cpp" choose)
read_source("TravelMgr.h" travel_h)
read_source("TravelMgr.cpp" travel)
read_source("PlayerbotAI.cpp" ai_cpp)
read_source("RandomPlayerbotMgr.cpp" mgr)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" dist)
read_source("strategy/actions/ChooseRpgTargetAction.cpp" rpg)
read_source("strategy/actions/QuestAction.cpp" quest_action)

require_text("${config_h}" "uint32 questTurnInDeferCount = 0;" "default off")
require_text("${config_cpp}" "config.GetIntDefault(\"AiPlayerbot.QuestTurnIn.DeferCount\", 0)" "off by default")
require_text("${config_cpp}" "if (questTurnInDeferCount > 1)" "unknown value is off")
require_text("${config_cpp}" "{\"QuestTurnIn.DeferCount\", Value(questTurnInDeferCount)}," "config echo")
require_text("${dist}" "AiPlayerbot.QuestTurnIn.DeferCount = 0" "documented off")
require_text("${dist}" "gone = the quest left the log or is no longer finished" "the meaning of gone")

check_choose("${choose}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "turn-in defer: ${r}")
endif()
check_travel("${travel}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "turn-in defer: ${r}")
endif()

require_text("${ai_cpp}" "if (sPlayerbotAIConfig.questTurnInDeferCount && bot && aiObjectContext && !World::IsStopped())" "the logout end behind the key, open at server stop")
require_text("${mgr}" "if (!sPlayerbotAIConfig.questTurnInDeferCount || now < lastReport + 60)" "the minute line behind the key")

# The two further counts (same key, same minute line).
require_text("${rpg}" "if (sPlayerbotAIConfig.questTurnInDeferCount && isTravelTarget && !debug)\n                travelTarget->NoteTakerSameTargetSkip();" "the same-target skip behind the key")
require_text("${quest_action}" "if (sPlayerbotAIConfig.questTurnInDeferCount)\n        AI_VALUE(TravelTarget*, \"travel target\")->NoteTakerTalk(questGiver->GetEntry());" "the talk mark behind the key")
require_text("${travel}" "if (sPlayerbotAIConfig.questTurnInDeferCount)\n        NoteTakerWork(status);" "the work phase end behind the key")
require_text("${mgr}" "taker_rpg_sametarget=%llu taker_work_no_talk=%llu choices_full=%llu" "the further counts in the minute line")

# Per-bot, bounded state on the travel target.
require_text("${travel_h}" "turnin_defer::Book turnInDeferrals;" "the book")
require_text("${travel}" "[TurnInDefer] start bot=%u level=%u cohort=%c quest=%u reason=%s takers=%u" "start line")
require_text("${travel}" "[TurnInDefer] end bot=%u level=%u cohort=%c quest=%u reason=%s held_s=%u ended=%s" "end line")
require_text("${mgr}" "[TurnInDefer] minute cohort=%c started=%llu" "minute line")

# The existing deferral lines stay.
require_text("${choose}" "[QuestFirstRoute] state=deferred bot=%u level=%u reason=route_danger cross_map=%u target_zone_level=%u selected_other=%u" "route_danger line")
require_text("${choose}" "[QuestFirstRoute] state=deferred bot=%u level=%u reason=route_danger detail=death_cluster deferred=%u cells=%u worst_killer_level=%u selected_other=%u" "death_cluster line")

# ---- negative probes ----------------------------------------------------------------------------------------------------------
function(expect_fail reason what)
  if("${reason}" STREQUAL "")
    message(FATAL_ERROR "turn-in defer: probe not caught: ${what}")
  endif()
endfunction()

# probe_*(from to what): the mutation must change the text and the check must refuse it.
macro(probe check source from to what)
  string(REPLACE "${from}" "${to}" mutated "${${source}}")
  if(mutated STREQUAL "${${source}}")
    message(FATAL_ERROR "turn-in defer: probe changed nothing: ${what}")
  endif()
  cmake_language(CALL ${check} "${mutated}" probe_reason)
  expect_fail("${probe_reason}" "${what}")
endmacro()

if(CMAKE_VERSION VERSION_LESS 3.18)
  message(STATUS "turn-in defer: negative probes need CMake 3.18, skipped")
else()
  probe(check_choose choose "if (sPlayerbotAIConfig.questTurnInDeferCount && deferFullList)" "if (deferFullList)" "the list without the key")
  probe(check_choose choose "if (deferChoice)\n                    NoteTurnInTaker(*deferChoice, bot, destination, deferral);\n" "" "the main-loop note moved away")
  probe(check_choose choose "    if (preferLocalQuest && !target->IsForced() && !resumeSkip)\n" "    if (deferChoice) NoteTurnInTaker(*deferChoice, bot, nullptr, PostActiveDeferral::None);\n    if (preferLocalQuest && !target->IsForced() && !resumeSkip)\n" "a second note at the pre-loop")
  probe(check_choose choose "            bool const planChosen = " "            turnInDeferFullList = true;\n            bool const planChosen = " "the plan attempt counted as a full list")
  probe(check_choose choose "if (deferChoice && !chooseBudgetExceeded && !resumeSkip)" "if (deferChoice)" "the partial-pass guard dropped")
  probe(check_travel travel "            EndTurnInDeferral(questId, ai::turnin_defer::End::Parked);" "            EndTurnInDeferral(questId, ai::turnin_defer::End::Targeted);" "a targeted end in TravelMgr")
  probe(check_travel travel "else if (!inLog || bot->GetQuestStatus(questId) != QUEST_STATUS_COMPLETE)" "else if (!inLog)" "an unfinished quest kept open")
endif()

message(STATUS "turn-in defer source contract passed")
