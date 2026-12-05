cmake_policy(VERSION 3.16)
# twow-repo#561 OB15-PARK-MENU-01 (OB-15 05.12.2026): a player parks or wakes a persistent roster bot on the player's
# friend list by whispering "park", "park here" or "unpark". Switch AiPlayerbot.Park.PlayerCommand.Enable (default 0
# until the GM acceptance). Pins: the key (member, read, dist 0); the hook in the roster-bot whisper loop before the
# master/stranger branch; the queue drained in the world thread (ProcessParkedBots); the gates in order (switch, roster,
# rate gate, friend list, combat, group, then ParkBot with only the inn or "here"); the log line and the whispered reply.
# Negative probes at the end.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "player park: PB_SOURCE_DIR is required")
endif()

set(TAG "player park")

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/PlayerbotMgr.cpp" mgr)
read_file("${PB_SOURCE_DIR}/RandomPlayerbotMgr.cpp" rnd)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" conf_dist)

function(need text needle what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    set(r "missing ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(order text first second what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(r "order: ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(check_all mgr rnd config_h config_cpp conf_dist out)
  set(r "")

  # 1. Key.
  need("${config_h}" "    bool parkPlayerCommand = false;" "member off")
  need("${config_cpp}" "    parkPlayerCommand = config.GetBoolDefault(\"AiPlayerbot.Park.PlayerCommand.Enable\", false);\n" "read default false")
  need("${conf_dist}" "\nAiPlayerbot.Park.PlayerCommand.Enable = 0\n" "dist 0")

  # 2. Hook: before the master/stranger branch of the roster loop, whispers only, switch and roster first.
  need("${mgr}" "        if (type == CHAT_MSG_WHISPER && !to.empty() && QueuePlayerParkCommand(bot, master, text))\n            return;" "hook")
  order("${mgr}" "QueuePlayerParkCommand(bot, master, text))" "        if (GetBotAI(bot)->GetMaster() == master)\n            GetBotAI(bot)->HandleCommand(type, text, *master, lang);\n        else if" "hook before the master branch")
  need("${mgr}" "    if (!sPlayerbotAIConfig.parkPlayerCommand || !bot || !player || bot == player)\n        return false;\n    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))\n        return false;" "hook gate")

  # 3. World thread: drained from ProcessParkedBots; gates in order before ParkBot.
  need("${rnd}" "void RandomPlayerbotMgr::ProcessParkedBots()\n{\n    ProcessPlayerParkRequests();" "drained in ProcessParkedBots")
  need("${rnd}" "    if (requests.empty() || !sPlayerbotAIConfig.parkPlayerCommand)\n        return;" "switch in the world thread")
  order("${rnd}" "        if (!IsPersistentRosterMember(request.bot))" "        if (!gate.Allow(request.bot, request.player, nowMs, ai::player_park::CooldownMs))" "roster before rate gate")
  order("${rnd}" "        if (!gate.Allow(request.bot, request.player, nowMs, ai::player_park::CooldownMs))" "->HasFriend(bot->GetObjectGuid()))\n            result = \"not_friend\";" "rate gate before friend")
  order("${rnd}" "            result = \"not_friend\";" "        else if (bot->IsInCombat())\n            result = \"combat\";\n        else if (bot->GetGroup())\n            result = \"group\";\n        else if (ParkBot(bot, command == ai::player_park::Command::ParkHere ? \"here\" : \"\", result))" "friend, combat, group before ParkBot")

  # 4. Log line and reply.
  need("${rnd}" "sLog.outBasic(\"[Park] state=player_cmd cmd=%s bot=%u by=player:%u result=%s reason=%s\"," "log line")
  need("${rnd}" "ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, ai::player_park::ReplyText(result), LANG_UNIVERSAL," "reply")

  set(${out} "${r}" PARENT_SCOPE)
endfunction()

check_all("${mgr}" "${rnd}" "${config_h}" "${config_cpp}" "${conf_dist}" e)
if(e)
  message(FATAL_ERROR "${TAG}: ${e}")
endif()

set(caught 0)
function(probe what file_var good broken)
  string(FIND "${${file_var}}" "${good}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${TAG}: probe anchor missing: ${what}")
  endif()
  string(REPLACE "${good}" "${broken}" mutated "${${file_var}}")
  foreach(v mgr rnd config_h config_cpp conf_dist)
    set(p_${v} "${${v}}")
  endforeach()
  set(p_${file_var} "${mutated}")
  check_all("${p_mgr}" "${p_rnd}" "${p_config_h}" "${p_config_cpp}" "${p_conf_dist}" e)
  if(NOT e)
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  math(EXPR n "${caught} + 1")
  set(caught ${n} PARENT_SCOPE)
endfunction()
probe("default on" config_h "    bool parkPlayerCommand = false;" "    bool parkPlayerCommand = true;")
probe("dist on" conf_dist "AiPlayerbot.Park.PlayerCommand.Enable = 0\n" "AiPlayerbot.Park.PlayerCommand.Enable = 1\n")
probe("no friend check" rnd "->HasFriend(bot->GetObjectGuid()))\n            result = \"not_friend\";" "->HasIgnore(bot->GetObjectGuid()))\n            result = \"not_friend\";")
probe("no group check" rnd "        else if (bot->GetGroup())\n            result = \"group\";\n" "")
probe("player text as tele" rnd "ParkBot(bot, command == ai::player_park::Command::ParkHere ? \"here\" : \"\", result)" "ParkBot(bot, std::to_string(request.command), result)")
probe("no roster gate" mgr "    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))\n        return false;" "")
if(NOT caught EQUAL 6)
  message(FATAL_ERROR "${TAG}: ${caught} negative probes caught, 6 expected")
endif()
message(STATUS "${TAG}: all checks passed, 6 negative probes caught")
