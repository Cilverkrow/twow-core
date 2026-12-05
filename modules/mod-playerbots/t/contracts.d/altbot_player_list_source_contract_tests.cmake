# twow-repo#791 BOT-PLAYERLIST-DANGLING-01: AiPlayerbot.AltBot.PlayerListFix (default 0).
# A bot's own logout never removes its entry from RandomPlayerbotMgr::players (no PlayerbotMgr). Pins the key (dist 0,
# member false, [ConfigEcho] sorted), the guarded insert of a moved bot, and that players has only the two known inserts.

cmake_policy(VERSION 3.16)

function(read_source rel out_var)
  file(READ "${PB_SOURCE_DIR}/${rel}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(need text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "AltBot.PlayerListFix: missing ${description}: ${needle}")
  endif()
endfunction()

read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" dist)
read_source("RandomPlayerbotMgr.cpp" mgr)

need("${dist}" "\nAiPlayerbot.AltBot.PlayerListFix = 0\n" "dist default 0")
need("${config_h}" "    bool altBotPlayerListFix = false;" "member default off")
need("${config_cpp}" "config.GetBoolDefault(\"AiPlayerbot.AltBot.PlayerListFix\", false)" "read with default off")
need("${config_cpp}" "            {\"AltBot.PlayerListFix\", Value(altBotPlayerListFix)},\n            {\"BotCheats\", Value(botCheatMask)}," "[ConfigEcho] sorted")

set(GUARDED "    if (!sPlayerbotAIConfig.altBotPlayerListFix)\n        players[guid] = this->GetPlayerBot(guid);\n    PlayerbotHolder::MovePlayerBot(guid, newHolder);")
need("${mgr}" "${GUARDED}" "the guarded insert of a moved bot")

# Only two writes into the list: the moved bot (guarded) and OnPlayerLogin's non-free player.
string(REGEX MATCHALL "players\\[[^]\n]*\\] = " writes "${mgr}")
list(LENGTH writes count)
if(NOT count EQUAL 2)
  message(FATAL_ERROR "AltBot.PlayerListFix: expected 2 writes into players, found ${count}")
endif()
need("${mgr}" "        players[player->GetGUIDLow()] = player;" "the login insert")

# Negative probe: an unguarded insert must not satisfy the check.
string(REPLACE "    if (!sPlayerbotAIConfig.altBotPlayerListFix)\n" "" unguarded "${mgr}")
string(FIND "${unguarded}" "${GUARDED}" at)
if(NOT at EQUAL -1)
  message(FATAL_ERROR "AltBot.PlayerListFix: negative probe not caught")
endif()

message(STATUS "altbot player list source contract passed")
