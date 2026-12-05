cmake_policy(VERSION 3.16)
# twow-repo#561 OB15-PARK-MENU-01 (OB-15 05.12.2026): a player parks or wakes a persistent roster bot on the player's
# friend list by whispering "park", "park here" or "unpark". Switch AiPlayerbot.Park.PlayerCommand.Enable (default 0
# until the GM acceptance). Pins: the key (member, read, dist 0); the hook in the roster-bot whisper loop before the
# master/stranger branch; the queue drained in the world thread (ProcessParkedBots); the gates in order (switch, roster,
# rate gate, friend list, combat, group, then ParkBot with only the inn or "here"); the log line and the whispered reply.
# Follow-up (owner 05.12.2026, OB-10 design (b)): a grouped bot leaves itself (internal "leave", owner = the bot, park after
# leave, 30 s, timeout = no park), never a removal from the park path; while it leaves no invite and no manager pick; the park
# source (1 console / 2 player) in the existing event row; a player unparks only a player park; a console park takes over.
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
read_file("${PB_SOURCE_DIR}/strategy/actions/LeaveGroupAction.cpp" leave)
read_file("${PB_SOURCE_DIR}/strategy/actions/AcceptInvitationAction.h" accept)
read_file("${PB_SOURCE_DIR}/ManagerFacts.cpp" facts)
read_file("${PB_SOURCE_DIR}/QuestGroupWorld.cpp" quest_world)
string(APPEND facts "\n${quest_world}")   # the manager's Busy and the quest groups' Eligible

function(need text needle what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    set(r "missing ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(never text needle what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    set(r "forbidden ${what}: ${needle}" PARENT_SCOPE)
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

# The player park path: FinishPlayerPark + ProcessPlayerParkRequests (up to the next function).
function(park_path rnd out)
  string(FIND "${rnd}" "void RandomPlayerbotMgr::FinishPlayerPark(" a)
  string(FIND "${rnd}" "void RandomPlayerbotMgr::ReportParkSleep()" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  math(EXPR len "${b} - ${a}")
  string(SUBSTRING "${rnd}" ${a} ${len} body)
  set(${out} "${body}" PARENT_SCOPE)
endfunction()

function(check_all mgr rnd config_h config_cpp conf_dist leave accept facts out)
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
  need("${rnd}" "    if (!sPlayerbotAIConfig.parkPlayerCommand)\n    {" "switch in the world thread")
  order("${rnd}" "        if (!IsPersistentRosterMember(request.bot))" "        if (!gate.Allow(request.bot, request.player, nowMs, ai::player_park::CooldownMs))" "roster before rate gate")
  order("${rnd}" "        if (!gate.Allow(request.bot, request.player, nowMs, ai::player_park::CooldownMs))" "->HasFriend(bot->GetObjectGuid()))\n            result = \"not_friend\";" "rate gate before friend")
  order("${rnd}" "            result = \"not_friend\";" "        else if (bot->IsInCombat())\n            result = \"combat\";\n        else if (Group* const group = bot->GetGroup())\n        {" "friend, combat, group in order")
  order("${rnd}" "        else if (Group* const group = bot->GetGroup())\n        {" "        else if (ParkBot(bot, command == ai::player_park::Command::ParkHere ? \"here\" : \"\", result, ai::park::Source::Player))" "group before ParkBot")

  # 4. Auto-leave (design (b)): the bot's own leave as an internal command, park after leave, never a removal here.
  need("${rnd}" "                botAi->SetParkLeavePending(true);\n                botAi->QueueChatCommand(ChatCommandHolder(\"leave\", bot, CHAT_MSG_WHISPER, 0, ChatCommandKind::DoAction));\n                playerParkAfterLeave.push_back({ request, uint32(time(nullptr)) + ai::player_park::LeaveWaitSeconds });" "internal leave + park after leave")
  need("${rnd}" "            ai::player_park::NextAfterLeave(online, online && bot->GetGroup(), it->deadline, nowSec);" "leave wait decision")
  need("${rnd}" "            FinishPlayerPark(request, player, bot, false, \"group_leave_timeout\");" "timeout = no park")
  park_path("${rnd}" path)
  if(NOT path)
    set(r "missing the player park path")
  endif()
  never("${path}" "RemoveFromGroup" "removal in the park path")
  never("${path}" "RemoveMember" "removal in the park path")
  need("${leave}" "        bool const selfRequested = player == bot && !ai->IsParkLeavePending();" "park leave really leaves")
  need("${leave}" "ShouldStayInGroup(sRandomPlayerbotMgr.IsFreeBot(bot), true, selfRequested, wpSelfLed)" "write path uses the park rule")
  need("${leave}" "ShouldStayInGroup(freeBot, bot->GetGroup() != nullptr, selfRequested, selfLedSingleton)" "direct path uses the park rule")
  need("${accept}" "            if (ai->IsParkLeavePending())\n                return false;" "no invite while leaving")
  need("${facts}" "ai->IsParked() || ai->IsParkLeavePending()" "manager skips a leaving bot")
  need("${facts}" "        !ai->IsParkLeavePending() &&   // twow-repo#561: leaving its group to be parked" "quest groups skip a leaving bot")
  # Before the leave: another real player's group is never left, and ParkBot's refusals run first.
  order("${rnd}" "            else if (otherPlayerInCharge)\n                result = \"group\";" "                botAi->SetParkLeavePending(true);" "other player's group refused before the leave")
  order("${rnd}" "            else if (!bot->IsAlive() || bot->InBattleGround() || bot->GetMap()->Instanceable() || bot->IsTaxiFlying() ||" "                botAi->SetParkLeavePending(true);" "park refusals before the leave")

  # 5. Source (c1): player unpark only of a player park; the player park stores Source::Player.
  order("${rnd}" "            if (parked == parkedBots.end())\n                result = \"not_parked\";\n            else if (!ai::park::PlayerMayUnpark(parked->second.source))\n                result = \"gm_parked\";" "                UnparkBot(bot);\n                ok = true;\n                result = \"unparked\";" "source check before unpark")
  need("${rnd}" "        if (ai::park::TakesOver(source, parked->second.source))" "console takes a player park over")
  need("${rnd}" "        SetEventValue(guid, ai::park::PersistEvent, uint32(source), ai::park::PersistValidSeconds," "source in the event value")
  need("${rnd}" "ai::park::SourceOf(GetEventValue(guid, ai::park::PersistEvent))" "restore keeps the source")

  # 6. Log line and reply.
  need("${rnd}" "sLog.outBasic(\"[Park] state=player_cmd cmd=%s bot=%u by=player:%u result=%s reason=%s\"," "log line")
  need("${rnd}" "ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, ai::player_park::ReplyText(result), LANG_UNIVERSAL," "reply")

  set(${out} "${r}" PARENT_SCOPE)
endfunction()

set(files mgr rnd config_h config_cpp conf_dist leave accept facts)
check_all("${mgr}" "${rnd}" "${config_h}" "${config_cpp}" "${conf_dist}" "${leave}" "${accept}" "${facts}" e)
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
  foreach(v IN LISTS files)
    set(p_${v} "${${v}}")
  endforeach()
  set(p_${file_var} "${mutated}")
  check_all("${p_mgr}" "${p_rnd}" "${p_config_h}" "${p_config_cpp}" "${p_conf_dist}" "${p_leave}" "${p_accept}" "${p_facts}" e)
  if(NOT e)
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  math(EXPR n "${caught} + 1")
  set(caught ${n} PARENT_SCOPE)
endfunction()
probe("default on" config_h "    bool parkPlayerCommand = false;" "    bool parkPlayerCommand = true;")
probe("dist on" conf_dist "AiPlayerbot.Park.PlayerCommand.Enable = 0\n" "AiPlayerbot.Park.PlayerCommand.Enable = 1\n")
probe("no friend check" rnd "->HasFriend(bot->GetObjectGuid()))\n            result = \"not_friend\";" "->HasIgnore(bot->GetObjectGuid()))\n            result = \"not_friend\";")
probe("player text as tele" rnd "ParkBot(bot, command == ai::player_park::Command::ParkHere ? \"here\" : \"\", result, ai::park::Source::Player)" "ParkBot(bot, std::to_string(request.command), result, ai::park::Source::Player)")
probe("no roster gate" mgr "    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))\n        return false;" "")
probe("forced removal" rnd "            FinishPlayerPark(request, player, bot, false, \"group_leave_timeout\");" "            bot->RemoveFromGroup(); FinishPlayerPark(request, player, bot, false, \"group_leave_timeout\");")
probe("self leave stays" leave "        bool const selfRequested = player == bot && !ai->IsParkLeavePending();" "        bool const selfRequested = player == bot;")
probe("invite while leaving" accept "            if (ai->IsParkLeavePending())\n                return false;" "")
probe("player unparks a GM park" rnd "            else if (!ai::park::PlayerMayUnpark(parked->second.source))" "            else if (false)")
probe("source not stored" rnd "SetEventValue(guid, ai::park::PersistEvent, uint32(source)," "SetEventValue(guid, ai::park::PersistEvent, 1,")
probe("pulled out of another player's group" rnd "            else if (otherPlayerInCharge)\n                result = \"group\";\n" "")
probe("quest groups pick a leaving bot" facts "        !ai->IsParkLeavePending() &&   // twow-repo#561: leaving its group to be parked\n" "")
if(NOT caught EQUAL 12)
  message(FATAL_ERROR "${TAG}: ${caught} negative probes caught, 12 expected")
endif()
message(STATUS "${TAG}: all checks passed, 12 negative probes caught")
