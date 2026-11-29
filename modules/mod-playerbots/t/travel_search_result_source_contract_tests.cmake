cmake_policy(VERSION 3.16)
# twow-repo#784: "choose travel target" reads the async destination search only through ReadSearch (ready + try).
set(TAG "Travel search result (#784)")
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "${TAG}: PB_SOURCE_DIR is required")
endif()

file(READ "${PB_SOURCE_DIR}/strategy/actions/ChooseTravelTargetAction.cpp" action)

function(require_text needle what)
  string(FIND "${action}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing ${what}: ${needle}")
  endif()
endfunction()

require_text("ai::travel_search::ReadSearch(*futureDestinations, destinationList, searchError);" "read through the policy")
require_text("haveDestinations = read == ai::travel_search::Read::Done;" "only a finished search has destinations")
require_text("if (!haveDestinations)" "failed or invalid search ends in one branch")
require_text("state=search_failed" "one log line for a failed search")
string(FIND "${action}" "futureDestinations->get()" bad)
if(NOT bad EQUAL -1)
  message(FATAL_ERROR "${TAG}: the search result is read without try: futureDestinations->get()")
endif()

message(STATUS "TRAVEL_SEARCH_RESULT_CONTRACT=PASS")
