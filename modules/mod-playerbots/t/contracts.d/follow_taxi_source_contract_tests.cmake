cmake_policy(VERSION 3.16)
# twow-repo#779 OB15-FOLLOW-TAXI (OB-15 05.12.2026; OB-00: normal taxi gold, "free" stays an owner option): when the real master
# takes a flight, a following bot within the core's start reach of the start node (TaxiStartReach 31.6 yd, not the 5 yd
# interaction distance) takes the master's route. Switch AiPlayerbot.FollowTaxi.Enable (default 1 since the owner's direct OK "Mitflug an" in the OB-15 chat 05.12.2026; 0 = the stock 5 yd path only).
# Pins: the key (member true, read default true, echo sorted, dist 1); the gate (switch, master's packet = empty param, a route of
# >= 2 nodes, the master's flight master guid, a real player master who sent the packet); the reach is TaxiStartReach on the raw 3D
# node distance; no combat; dismount; nocheck = true (node knowledge only, the core still charges gold: no free flag, no money
# change); the log line; the block runs before the stock 5 yd loop. Negative probes at the end.

if(NOT DEFINED PB_SOURCE_DIR OR NOT DEFINED CORE_SOURCE_DIR)
  message(FATAL_ERROR "follow taxi: PB_SOURCE_DIR and CORE_SOURCE_DIR are required")
endif()

set(TAG "follow taxi")

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/strategy/actions/TaxiAction.cpp" taxi)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" conf_dist)
read_file("${PB_SOURCE_DIR}/PathFailPolicy.h" pathfail)
read_file("${CORE_SOURCE_DIR}/src/game/Objects/Player.cpp" player)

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

function(check_all taxi config_h config_cpp conf_dist pathfail player out)
  set(r "")

  # 1. Key: member true, read default true, echo sorted between Flee and Food, dist 1.
  need("${config_h}" "    bool followTaxiEnable = true;\n" "member default true")
  need("${config_cpp}" "    followTaxiEnable = config.GetBoolDefault(\"AiPlayerbot.FollowTaxi.Enable\", true);\n" "read default true")
  need("${config_cpp}" "            {\"Flee.RingDistance\", Value(fleeRingDistance)},\n            {\"FollowTaxi.Enable\", Value(followTaxiEnable)},\n            {\"Food.EatAtCritical\", Value(foodEatAtCritical)},\n" "[ConfigEcho] entry, sorted")
  need("${conf_dist}" "\nAiPlayerbot.FollowTaxi.Enable = 1\n" "dist 1")

  # 2. Gate: switch, the master's packet (no chat param), a route, the master's flight master, a real player master who sent it.
  need("${taxi}" "    if (sPlayerbotAIConfig.followTaxiEnable && param.empty() && movement.taxiNodes.size() >= 2 && movement.taxiMaster &&\n        ai->HasRealPlayerMaster() && requester && requester == ai->GetMaster())\n" "gate")
  need("${taxi}" "npc->HasFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_FLIGHTMASTER) && node->map_id == bot->GetMapId()" "flight master and same map")

  # 3. Reach: TaxiStartReach on the raw 3D node distance (the core's own check), mirrored constant and core formula unchanged.
  need("${taxi}" "dist = bot->GetDistance(node->x, node->y, node->z, SizeFactor::None);" "raw 3D node distance")
  need("${taxi}" "if (dist > path_fail::TaxiStartReach)" "reach = TaxiStartReach")
  need("${pathfail}" "constexpr float TaxiStartReach = 31.6f;" "TaxiStartReach 31.6")
  need("${player}" "(2 * INTERACTION_DISTANCE) * (2 * INTERACTION_DISTANCE) * (2 * INTERACTION_DISTANCE))" "core reach formula")

  # 4. Start: no combat, dismount, nocheck = true only (gold still charged in the core: the money check is not behind nocheck).
  need("${taxi}" "            else if (bot->IsInCombat())\n                result = \"combat\";" "no combat")
  need("${taxi}" "                if (bot->IsMounted())\n                    bot->RemoveSpellsCausingAura(SPELL_AURA_MOUNTED);" "dismount")
  need("${taxi}" "result = bot->ActivateTaxiPathTo(movement.taxiNodes, npc, 0, true) ? \"ok\" : \"failed\";" "master route, npc, nocheck")
  need("${player}" "    if (!IsTaxiCheater() && !nocheck)\n" "core: nocheck only skips node knowledge")
  need("${player}" "    if (money < totalcost)\n" "core: gold check")
  never("${taxi}" "ModifyMoney" "money change in TaxiAction")
  never("${taxi}" "SetTaxiCheater" "taxi cheat in TaxiAction")

  # 5. Log line and outcomes; the block sits before the stock 5 yd loop and leaves it unchanged.
  need("${taxi}" "\"[FollowTaxi] bot=%u master=%u from=%u to=%u result=%s dist=%.1f money=%u\"" "log line")
  need("${taxi}" "        if (outcome == \"ok\")\n            return true;" "ok returns")
  order("${taxi}" "sPlayerbotAIConfig.followTaxiEnable" "std::list<ObjectGuid> units = *context->GetValue<std::list<ObjectGuid> >(\"nearest npcs\");" "before the stock loop")
  need("${taxi}" "        Creature *npc = bot->GetNPCIfCanInteractWith(*i, UNIT_NPC_FLAG_FLIGHTMASTER);" "stock 5 yd lookup kept")

  set(${out} "${r}" PARENT_SCOPE)
endfunction()

check_all("${taxi}" "${config_h}" "${config_cpp}" "${conf_dist}" "${pathfail}" "${player}" e)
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
  foreach(v taxi config_h config_cpp conf_dist pathfail player)
    set(p_${v} "${${v}}")
  endforeach()
  set(p_${file_var} "${mutated}")
  check_all("${p_taxi}" "${p_config_h}" "${p_config_cpp}" "${p_conf_dist}" "${p_pathfail}" "${p_player}" e)
  if(NOT e)
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  math(EXPR n "${caught} + 1")
  set(caught ${n} PARENT_SCOPE)
endfunction()
probe("default off" config_h "    bool followTaxiEnable = true;" "    bool followTaxiEnable = false;")
probe("dist 0" conf_dist "AiPlayerbot.FollowTaxi.Enable = 1\n" "AiPlayerbot.FollowTaxi.Enable = 0\n")
probe("gate without switch" taxi "    if (sPlayerbotAIConfig.followTaxiEnable && param.empty()" "    if (param.empty()")
probe("interaction distance" taxi "if (dist > path_fail::TaxiStartReach)" "if (dist > INTERACTION_DISTANCE)")
probe("bounding radius" taxi "node->z, SizeFactor::None);" "node->z);")
probe("node check kept" taxi "ActivateTaxiPathTo(movement.taxiNodes, npc, 0, true)" "ActivateTaxiPathTo(movement.taxiNodes, npc, 0, false)")
probe("free flight" taxi "        std::string const outcome(result);" "        bot->ModifyMoney(1);\n        std::string const outcome(result);")
probe("combat allowed" taxi "            else if (bot->IsInCombat())" "            else if (false)")
probe("echo unsorted" config_cpp "            {\"Flee.RingDistance\", Value(fleeRingDistance)},\n            {\"FollowTaxi.Enable\", Value(followTaxiEnable)},\n" "            {\"FollowTaxi.Enable\", Value(followTaxiEnable)},\n            {\"Flee.RingDistance\", Value(fleeRingDistance)},\n")
if(NOT caught EQUAL 9)
  message(FATAL_ERROR "${TAG}: ${caught} negative probes caught, 9 expected")
endif()
message(STATUS "${TAG}: all checks passed, 9 negative probes caught")
