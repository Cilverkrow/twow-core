cmake_policy(VERSION 3.16)
# twow-repo#726 W10 (AiPlayerbot.TravelTarget.LeaderWaitClockFix, default 0): the leader wait in MoveToTravelTargetAction must not
# give a travel target without a status clock an expiry when the switch applies. Pins the key (default 0, clamp, echo, dist), the
# clock test, the single guarded extension and the count line.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "leader wait clock: PB_SOURCE_DIR is required")
endif()

function(read_source path out_var)
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "leader wait clock: missing ${description}: ${needle}")
  endif()
endfunction()

read_source("strategy/actions/MoveToTravelTargetAction.cpp" action)
read_source("TravelMgr.h" travel_h)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" dist)

require_text("${travel_h}" "bool HasStatusClock() const { return statusTime != 0; }" "the clock test")
require_text("${config_h}" "uint32 travelTargetLeaderWaitClockFix = 0;" "default off")
require_text("${config_cpp}" "config.GetIntDefault(\"AiPlayerbot.TravelTarget.LeaderWaitClockFix\", 0)" "off by default")
require_text("${config_cpp}" "if (travelTargetLeaderWaitClockFix > 3)" "clamp")
require_text("${config_cpp}" "{\"TravelTarget.LeaderWaitClockFix\", Value(travelTargetLeaderWaitClockFix)}," "config echo")
require_text("${dist}" "AiPlayerbot.TravelTarget.LeaderWaitClockFix = 0" "documented off")
require_text("${action}" "bool const clockless = !target->HasStatusClock();" "clock-less test")
require_text("${action}" "ai::cohort::Applies(sPlayerbotAIConfig.travelTargetLeaderWaitClockFix, bot->GetGUIDLow());" "the switch per bot")
require_text("${action}" "if (!keepClockless)\n                target->SetExpireIn(target->GetTimeLeft() + randomDelay);" "guarded extension")
require_text("${action}" "[LeaderWait] state=clockless bot=%u level=%u applied=%u" "count line")
require_text("${action}" "SetDuration(randomDelay);" "the wait itself stays")

# Exactly one extension in the action: no second, unguarded one.
string(REGEX MATCHALL "SetExpireIn[(]" extensions "${action}")
list(LENGTH extensions count)
if(NOT count EQUAL 1)
  message(FATAL_ERROR "leader wait clock: expected 1 SetExpireIn in the action, found ${count}")
endif()

message(STATUS "leader wait clock source contract passed")
