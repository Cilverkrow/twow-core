cmake_policy(VERSION 3.16)
# twow-repo#778 OB15-CMD-STRANGER-REPLY (OB-15 05.12.2026): a persistent roster bot answers a whispered command from a player
# who is not its master once per player and window instead of staying silent. Switch AiPlayerbot.StrangerReply.Enable
# (default 0 until the GM acceptance), AiPlayerbot.StrangerReply.Seconds (60, clamp 10..3600).
# Pins: keys (members, reads, clamp log, echo sorted, dist 0 / 60); the hook only in the stranger branch of the roster-bot
# loop for direct whispers (the master branch unchanged, no new dispatch = who may command a bot does not change); the gate
# (switch, persistent roster, command prefix, chat command keys from ChatTriggerContext, the shared rate gate); the log line
# carries the matched key, never the player's text; the reply is a whisper from the bot. Negative probes at the end.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "stranger reply: PB_SOURCE_DIR is required")
endif()

set(TAG "stranger reply")

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/PlayerbotMgr.cpp" mgr)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" conf_dist)
read_file("${PB_SOURCE_DIR}/StrangerReplyPolicy.h" policy)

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

function(check_all mgr config_h config_cpp conf_dist policy out)
  set(r "")

  # 1. Keys.
  need("${config_h}" "    bool strangerReplyEnable = false;\n    uint32 strangerReplySeconds = 60;\n" "members (off, 60)")
  need("${config_cpp}" "    strangerReplyEnable = config.GetBoolDefault(\"AiPlayerbot.StrangerReply.Enable\", false);\n" "read Enable default false")
  need("${config_cpp}" "    strangerReplySeconds = config.GetIntDefault(\"AiPlayerbot.StrangerReply.Seconds\", ai::stranger_reply::DefaultSeconds);\n    {\n        int32 const strangerReplySecondsRaw = int32(strangerReplySeconds);\n        strangerReplySeconds = ai::stranger_reply::ClampSeconds(strangerReplySecondsRaw);" "read Seconds clamped")
  need("${config_cpp}" "[BotCtl] config key=StrangerReply.Seconds value=%d result=%u (valid 10..3600)" "clamp log")
  need("${config_cpp}" "            {\"Rpg.TurnInFirst\", Value(rpgTurnInFirst)},\n            {\"StrangerReply.Enable\", Value(strangerReplyEnable)},\n            {\"StrangerReply.Seconds\", Value(strangerReplySeconds)},\n            {\"Supervisor\", Value(supervisor)},\n" "[ConfigEcho] sorted")
  need("${conf_dist}" "\nAiPlayerbot.StrangerReply.Enable = 0\nAiPlayerbot.StrangerReply.Seconds = 60\n" "dist 0 / 60")
  need("${policy}" "constexpr int32_t DefaultSeconds = 60;\nconstexpr int32_t MinSeconds = 10;\nconstexpr int32_t MaxSeconds = 3600;" "policy bounds")

  # 2. Hook: only the stranger branch of the roster loop, direct whispers; the master branch stays the only dispatch.
  need("${mgr}" "        if (GetBotAI(bot)->GetMaster() == master)\n            GetBotAI(bot)->HandleCommand(type, text, *master, lang);\n        else if (type == CHAT_MSG_WHISPER && !to.empty())\n            ReplyToStranger(bot, master, text);\n" "stranger branch")
  never("${mgr}" "ReplyToStranger(bot, master, text);\n        GetBotAI(bot)" "dispatch after the reply")

  # 3. Gate inside ReplyToStranger.
  need("${mgr}" "    if (!sPlayerbotAIConfig.strangerReplyEnable || !bot || !player || !player->GetSession() || bot == player)\n        return;\n    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))\n        return;" "switch + roster gate")
  need("${mgr}" "        ai::ChatTriggerContext context;\n        context.GetSupportedKeys(supported);" "chat command keys")
  need("${mgr}" "    std::string const key = ai::stranger_reply::MatchCommand(command, keys);\n    if (key.empty())\n        return;" "no reply for plain chat")
  need("${mgr}" "    if (!ai::stranger_reply::SharedGate().Allow(bot->GetGUIDLow(), player->GetGUIDLow(), nowMs,\n        uint64(sPlayerbotAIConfig.strangerReplySeconds) * 1000))\n        return;" "rate gate")
  order("${mgr}" "SharedGate().Allow(" "ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, ai::stranger_reply::ReplyText(sameGroup)" "gate before the reply")

  # 4. Log line (key only) and the whisper reply.
  need("${mgr}" "sLog.outBasic(\"[BotCtl] cmd=%s issuer=%u bot=%u result=deny reason=not_master same_group=%d reply=1\", key.c_str()," "log line with the key")
  never("${mgr}" "reason=not_master same_group=%d reply=1\", text.c_str()" "player text in the log")
  never("${mgr}" "reason=not_master same_group=%d reply=1\", command.c_str()" "player text in the log 2")
  need("${mgr}" "    player->GetSession()->SendPacket(&data);\n}" "reply sent to the issuer")

  set(${out} "${r}" PARENT_SCOPE)
endfunction()

check_all("${mgr}" "${config_h}" "${config_cpp}" "${conf_dist}" "${policy}" e)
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
  foreach(v mgr config_h config_cpp conf_dist policy)
    set(p_${v} "${${v}}")
  endforeach()
  set(p_${file_var} "${mutated}")
  check_all("${p_mgr}" "${p_config_h}" "${p_config_cpp}" "${p_conf_dist}" "${p_policy}" e)
  if(NOT e)
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  math(EXPR n "${caught} + 1")
  set(caught ${n} PARENT_SCOPE)
endfunction()
probe("default on" config_h "    bool strangerReplyEnable = false;" "    bool strangerReplyEnable = true;")
probe("dist on" conf_dist "AiPlayerbot.StrangerReply.Enable = 0\n" "AiPlayerbot.StrangerReply.Enable = 1\n")
probe("dispatch to stranger" mgr "        else if (type == CHAT_MSG_WHISPER && !to.empty())\n            ReplyToStranger(bot, master, text);" "        else if (type == CHAT_MSG_WHISPER && !to.empty())\n            ReplyToStranger(bot, master, text);\n        GetBotAI(bot)->HandleCommand(type, text, *master, lang);")
probe("no roster gate" mgr "    if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()))\n        return;" "")
probe("reply to plain chat" mgr "    if (key.empty())\n        return;" "    if (false)\n        return;")
probe("no rate gate" mgr "    if (!ai::stranger_reply::SharedGate().Allow(" "    if (false && !ai::stranger_reply::SharedGate().Allow(")
probe("player text logged" mgr "reply=1\", key.c_str()," "reply=1\", text.c_str(),")
probe("echo unsorted" config_cpp "            {\"StrangerReply.Enable\", Value(strangerReplyEnable)},\n            {\"StrangerReply.Seconds\", Value(strangerReplySeconds)},\n" "            {\"StrangerReply.Seconds\", Value(strangerReplySeconds)},\n            {\"StrangerReply.Enable\", Value(strangerReplyEnable)},\n")
if(NOT caught EQUAL 8)
  message(FATAL_ERROR "${TAG}: ${caught} negative probes caught, 8 expected")
endif()
message(STATUS "${TAG}: all checks passed, 8 negative probes caught")
