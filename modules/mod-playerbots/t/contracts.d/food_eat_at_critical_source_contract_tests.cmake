# U1 "deaths / revive" (upstream idea 00131ee2, own code; default 0): AiPlayerbot.Food.EatAtCritical.
# "low health" is [critical, low), so below the critical threshold no food trigger ran out of combat. Pins the key (dist 0,
# member 0, unknown mode off, [ConfigEcho] sorted), the keyed node and the unchanged old food node.

cmake_policy(VERSION 3.16)

function(read_source rel out_var)
  file(READ "${PB_SOURCE_DIR}/${rel}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(need text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "EatAtCritical: missing ${description}: ${needle}")
  endif()
endfunction()

read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" dist)
read_source("strategy/generic/UseFoodStrategy.cpp" food)

need("${dist}" "\nAiPlayerbot.Food.EatAtCritical = 0\n" "dist default 0")
need("${config_h}" "    uint32 foodEatAtCritical = 0;" "member default 0")
need("${config_cpp}" "config.GetIntDefault(\"AiPlayerbot.Food.EatAtCritical\", 0)" "read with default 0")
need("${config_cpp}" "    if (foodEatAtCritical > 3)" "unknown mode is off")
need("${config_cpp}" "            {\"Flee.RingDistance\", Value(fleeRingDistance)},\n            {\"Food.EatAtCritical\", Value(foodEatAtCritical)}," "[ConfigEcho] sorted")
need("${food}" "        \"low health\",\n        NextAction::array(0, new NextAction(\"food\", 6.0f), NULL)));" "old food node unchanged")

set(KEYED "    if (ai::cohort::Applies(sPlayerbotAIConfig.foodEatAtCritical, ai->GetBot()->GetGUIDLow()))\n    {\n        triggers.push_back(new TriggerNode(\n            \"critical health\",\n            NextAction::array(0, new NextAction(\"food\", 6.0f), NULL)));\n    }\n")
need("${food}" "${KEYED}" "the keyed critical-health node")

# Negative probe: a node without the key must not satisfy the check.
string(REPLACE "ai::cohort::Applies(sPlayerbotAIConfig.foodEatAtCritical, ai->GetBot()->GetGUIDLow())" "true" unkeyed "${food}")
string(FIND "${unkeyed}" "${KEYED}" at)
if(NOT at EQUAL -1)
  message(FATAL_ERROR "EatAtCritical: negative probe not caught")
endif()

# The counting line: behind the key only, both cohorts, same condition.
read_source("PlayerbotAI.cpp" ai_cpp)
need("${ai_cpp}" "    if (sPlayerbotAIConfig.foodEatAtCritical)\n        UpdateEatCriticalTrace();" "the count only with the key set")
need("${ai_cpp}" "bool const candidate = alive && currentState == BotState::BOT_STATE_NON_COMBAT && hpPct < sPlayerbotAIConfig.criticalHealth;" "one condition for both cohorts")
need("${ai_cpp}" "applied ? \"start\" : \"would\"" "start / would by cohort")
need("${ai_cpp}" "[EatCritical] state=end bot=%u applied=%u hp_pct_end=%u dead_within_30s=%u ate_ms=%d" "end line")
