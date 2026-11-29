cmake_policy(VERSION 3.16)
# twow-repo#600 (World.ForcedLogoutOnWorldThread, default 0): forced logouts that can run off the world thread must go through
# WorldSession::ForceLogout; with the switch the logout happens inside World::UpdateSessions (ProcessLogout), where the maps are idle.

if(NOT DEFINED CORE_SOURCE_DIR)
  message(FATAL_ERROR "forced logout: CORE_SOURCE_DIR is required")
endif()

function(read_source path out_var)
  file(READ "${CORE_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "forced logout: missing ${description}: ${needle}")
  endif()
endfunction()

function(forbid_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(NOT offset EQUAL -1)
    message(FATAL_ERROR "forced logout: ${description}: ${needle}")
  endif()
endfunction()

read_source("src/game/WorldSession.cpp" session)
read_source("src/game/WorldSession.h" session_h)
read_source("src/game/World.cpp" world)
read_source("src/scripts/miscellaneous/random_scripts_1.cpp" scripts)
read_source("src/mangosd/mangosd.conf.dist.in" dist)

require_text("${world}" "setConfig(CONFIG_BOOL_FORCED_LOGOUT_ON_WORLD_THREAD, \"World.ForcedLogoutOnWorldThread\", false);" "default off")
require_text("${dist}" "World.ForcedLogoutOnWorldThread = 0" "documented off")
require_text("${session_h}" "std::atomic<uint8> m_forcedLogout{0};" "an atomic mark")
require_text("${session}" "if (!sWorld.getConfig(CONFIG_BOOL_FORCED_LOGOUT_ON_WORLD_THREAD))\n    {\n        LogoutPlayer(save);\n        return;\n    }" "off = at once")
require_text("${session}" "if (updater.ProcessLogout())\n    {\n        // twow-repo#600: before the socket handling, so a kicked session logs out now and not after the disconnect delay.\n        if (uint8 const forced = m_forcedLogout.exchange(0))\n            LogoutPlayer(forced == 2);" "the mark is served in the world thread's logout step, first")
require_text("${world}" "sess->ForceLogout(true);" "the ban by account id")
require_text("${scripts}" "pPlayer->GetSession()->ForceLogout(false);" "the failed race change")
forbid_text("${scripts}" "\n        pPlayer->GetSession()->LogoutPlayer(false);" "a map-thread logout in an item script")

message(STATUS "forced logout source contract passed")
