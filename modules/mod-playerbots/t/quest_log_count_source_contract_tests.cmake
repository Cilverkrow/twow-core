cmake_policy(VERSION 3.16)
# twow-repo#784: CleanQuestLogAction must lower its uint8 quest counter only through the policy (no failed quest, no wrap).
set(TAG "Quest log counter (#784)")
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "${TAG}: PB_SOURCE_DIR is required")
endif()

file(READ "${PB_SOURCE_DIR}/strategy/actions/DropQuestAction.cpp" drop)

function(require_text needle what)
  string(FIND "${drop}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing ${what}: ${needle}")
  endif()
endfunction()

require_text("bool const wasFailed = bot->GetQuestStatus(questId) == QUEST_STATUS_FAILED;" "status read before the drop")
require_text("ai::quest_log_count::AfterDrop(numQuest, wasFailed);" "counter through the policy")
foreach(bad "numQuest--;" "--numQuest;" "numQuest -= ")
  string(FIND "${drop}" "${bad}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "${TAG}: unguarded counter decrement is back: ${bad}")
  endif()
endforeach()

message(STATUS "QUEST_LOG_COUNT_CONTRACT=PASS")
