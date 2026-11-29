cmake_policy(VERSION 3.16)
# twow-repo#477 (AiPlayerbot.BotLogout.NonInstantFix, default 0): DeleteBot(guid, false) must not delete the rows of a bot that is
# still in the world. With the switch the holder logs the bot out on its session update and deletes the rows only after the bot
# left the holder. Pins the key, the hand-over, the order and the two known non-instant callers.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "bot logout non-instant: PB_SOURCE_DIR is required")
endif()

function(read_source path out_var)
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "bot logout non-instant: missing ${description}: ${needle}")
  endif()
endfunction()

function(require_order text first second description)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "bot logout non-instant: wrong order (${description}): ${first} -> ${second}")
  endif()
endfunction()

read_source("PlayerbotMgr.cpp" mgr)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" dist)

require_text("${config_h}" "bool botLogoutNonInstantFix = false;" "default off")
require_text("${config_cpp}" "config.GetBoolDefault(\"AiPlayerbot.BotLogout.NonInstantFix\", false)" "off by default")
require_text("${config_cpp}" "{\"BotLogout.NonInstantFix\", Value(botLogoutNonInstantFix)}," "config echo")
require_text("${dist}" "AiPlayerbot.BotLogout.NonInstantFix = 0" "documented off")
require_text("${mgr}" "if (!allowInstant && sPlayerbotAIConfig.botLogoutNonInstantFix)" "the switch")
require_order("${mgr}" "pendingBotDeletes[guid.GetCounter()] = botAccount;" "heldAi->SetShouldLogOut(true);" "remember, then hand over")
require_order("${mgr}" "heldAi->SetShouldLogOut(true);" "LogoutPlayerBot(guid, allowInstant, true);" "the hand-over returns before the old path")
require_order("${mgr}" "bool const mayDelete = sRandomPlayerbotMgr.PersistentRosterDestructiveMutationAllowed(guidLow);" "LogoutPlayerBot(bot->GetObjectGuid().GetRawValue(), true, mayDelete, true);" "protection asked before the logout, so a protected bot is saved")
require_order("${mgr}" "LogoutPlayerBot(bot->GetObjectGuid().GetRawValue(), true, mayDelete, true);" "Player::DeleteFromDB(ObjectGuid(HIGHGUID_PLAYER, guidLow), account, true, true);" "rows after the logout")
require_text("${mgr}" "if (mayDelete && !GetPlayerBot(guidLow))" "only a gone, unprotected bot is deleted")

# A pending delete never outlives the bot's stay in the holder: logout, disable, move and a fresh entry drop it.
require_text("${mgr}" "pendingBotDeletes.erase(guid);   // twow-repo#477: every logout path ends a pending delete" "dropped on logout")
require_text("${mgr}" "pendingBotDeletes.erase(bot->GetGUIDLow());   // twow-repo#477: a fresh entry never inherits one\n    playerBots[bot->GetGUIDLow()] = bot;" "dropped on entry")
string(REGEX MATCHALL "pendingBotDeletes[.]erase[(]" erases "${mgr}")
list(LENGTH erases erase_count)
if(NOT erase_count EQUAL 4)
  message(FATAL_ERROR "bot logout non-instant: expected 4 places that drop a pending delete, found ${erase_count}")
endif()

# The only callers that ask for a non-instant delete are in the test harness. A new one needs a look at this path.
file(GLOB_RECURSE sources "${PB_SOURCE_DIR}/*.cpp")
set(callers 0)
foreach(source ${sources})
  file(READ "${source}" text)
  string(REGEX MATCHALL "DeleteBot[(][^;
]*, false[)]" found "${text}")
  list(LENGTH found n)
  math(EXPR callers "${callers} + ${n}")
endforeach()
if(NOT callers EQUAL 2)
  message(FATAL_ERROR "bot logout non-instant: expected 2 non-instant DeleteBot callers (test harness), found ${callers}")
endif()

message(STATUS "bot logout non-instant source contract passed")
