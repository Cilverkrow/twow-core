if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "PB_MODULE_DIR is required")
endif()

file(READ "${PB_MODULE_DIR}/src/playerbot/strategy/actions/MovementActions.cpp" movement)

foreach(required
  "ai::follow::UseDynamicMasterFollow("
  "target == ai->GetMaster()"
  "bot->GetMapId() == target->GetMapId()"
  "if (!useDynamicMasterFollow &&"
  "mm.MoveFollow(target, distance, angle")
  string(FIND "${movement}" "${required}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "Missing player-master follow contract: ${required}")
  endif()
endforeach()

string(FIND "${movement}" "if (!useDynamicMasterFollow &&" guarded_begin)
string(FIND "${movement}" "// Handle water transition" guarded_end)
if(guarded_begin EQUAL -1 OR guarded_end EQUAL -1 OR guarded_end LESS guarded_begin)
  message(FATAL_ERROR "Cannot isolate guarded long-distance fallback")
endif()
math(EXPR guarded_length "${guarded_end} - ${guarded_begin}")
string(SUBSTRING "${movement}" ${guarded_begin} ${guarded_length} guarded_fallback)
string(FIND "${guarded_fallback}" "return MoveTo(target, ai->GetRange(\"follow\"))" fallback_offset)
if(fallback_offset EQUAL -1)
  message(FATAL_ERROR "Legacy travel fallback must remain available for non-master special cases")
endif()

message(STATUS "PLAYER_MASTER_FOLLOW_SOURCE_CONTRACT=PASS")
