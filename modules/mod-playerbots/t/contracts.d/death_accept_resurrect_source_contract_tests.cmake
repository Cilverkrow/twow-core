# U1 "deaths / revive" (upstream idea a2ae599e, own code; default 0): AiPlayerbot.Death.AcceptResurrectFirst.
# An offered resurrection had the relevance of auto release and lost the dead bot's tick to repop (+4 / +5), self resurrect (+3)
# and spirit healer (+2). With the key on it ranks above all of them (+10). Pins the key (dist 0, member 0, unknown mode off,
# [ConfigEcho] sorted), the keyed trigger node, the unchanged rival nodes and the two [ResOffer] lines behind the key.

cmake_policy(VERSION 3.16)

function(read_source rel out_var)
  file(READ "${PB_SOURCE_DIR}/${rel}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(need text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "AcceptResurrectFirst: missing ${description}: ${needle}")
  endif()
endfunction()

read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" dist)
read_source("strategy/generic/DeadStrategy.cpp" dead)
read_source("strategy/actions/AcceptResurrectAction.h" action)
read_source("PlayerbotAI.cpp" ai_cpp)

need("${dist}" "\nAiPlayerbot.Death.AcceptResurrectFirst = 0\n" "dist default 0")
need("${config_h}" "    uint32 deathAcceptResurrectFirst = 0;" "member default 0")
need("${config_cpp}" "config.GetIntDefault(\"AiPlayerbot.Death.AcceptResurrectFirst\", 0)" "read with default 0")
need("${config_cpp}" "    if (deathAcceptResurrectFirst > 3)" "unknown mode is off")
need("${config_cpp}" "            {\"Death.AcceptResurrectFirst\", Value(deathAcceptResurrectFirst)},\n            {\"DeathLoop.Escape\", Value(deathLoopEscape)}," "[ConfigEcho] sorted")

set(KEYED "    bool const acceptFirst = ai::cohort::Applies(sPlayerbotAIConfig.deathAcceptResurrectFirst, ai->GetBot()->GetGUIDLow());\n    triggers.push_back(new TriggerNode(\n        \"resurrect request\",\n        NextAction::array(0, new NextAction(\"accept resurrect\", acceptFirst ? relevance + 10.0f : relevance), NULL)));\n")
need("${dead}" "${KEYED}" "the keyed accept node")

# The rivals keep their relevance; all stay below +10.
foreach(rival "\"repop\", relevance + 5.0f" "\"repop\", relevance + 4.0f" "\"self resurrect\", relevance + 3.0f" "\"spirit healer\", relevance + 2.0f" "\"auto release\", relevance)")
  need("${dead}" "new NextAction(${rival}" "unchanged rival node")
endforeach()
string(REGEX MATCHALL "relevance ?\\+ ?[0-9]+" bumps "${dead}")
foreach(bump IN LISTS bumps)
  string(REGEX REPLACE "[^0-9]" "" value "${bump}")
  if(value GREATER 10)
    message(FATAL_ERROR "AcceptResurrectFirst: a node ranks above the accept node: ${bump}")
  endif()
endforeach()

need("${action}" "bot->GetSession()->HandleResurrectResponseOpcode(packet); // queue the packet to get around race condition\n                ai->NoteResurrectAccepted();" "accept noted after the response")
need("${ai_cpp}" "if (sPlayerbotAIConfig.deathAcceptResurrectFirst && packet.GetOpcode() == SMSG_RESURRECT_REQUEST && bot)" "offer line behind the key")
need("${ai_cpp}" "void PlayerbotAI::NoteResurrectAccepted()\n{\n    if (!sPlayerbotAIConfig.deathAcceptResurrectFirst)\n        return;" "accept line behind the key")

# Negative probe: the old node must not satisfy the check.
string(REPLACE "acceptFirst ? relevance + 10.0f : relevance" "relevance" old "${dead}")
string(FIND "${old}" "${KEYED}" at)
if(NOT at EQUAL -1)
  message(FATAL_ERROR "AcceptResurrectFirst: negative probe not caught")
endif()
