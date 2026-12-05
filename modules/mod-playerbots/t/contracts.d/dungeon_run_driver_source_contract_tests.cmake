cmake_policy(VERSION 3.16)
# twow-repo#751 part B (OB-15 05.12.2026, design v1 + v1.1 OK OB-10): the run driver for pure bot DUNGEON groups.
# Switch AiPlayerbot.DungeonRun.Enable (default 0). Pins: the key (member, read, dist 0); the world-thread call in
# UpdateAIInternal; the member report written on the bot's own thread only with the switch on; the v1.1 A3 rule (no
# alive/map/instance reads of a Player in the driver's fact gathering); the A <-> B boxes; the exit order with the disband
# handshake (RunEnd only once all are out, reset only after A's Disbanded ack). Negative probes at the end.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "dungeon run driver: PB_SOURCE_DIR is required")
endif()

set(TAG "dungeon run driver")

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/DungeonRunDriver.cpp" drv)
read_file("${PB_SOURCE_DIR}/DungeonRunDriverPolicy.h" pol)
read_file("${PB_SOURCE_DIR}/DungeonRunBridge.h" bridge)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.cpp" ai)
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

# The body of Driver::Facts (fact gathering), for the A3 rule.
function(facts_body drv out)
  string(FIND "${drv}" "GroupFacts Driver::Facts(" a)
  string(FIND "${drv}" "bool Driver::TakeEnd(" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  math(EXPR len "${b} - ${a}")
  string(SUBSTRING "${drv}" ${a} ${len} body)
  set(${out} "${body}" PARENT_SCOPE)
endfunction()

function(check_all drv pol bridge ai rnd config_h config_cpp conf_dist out)
  set(r "")

  # 1. Key.
  need("${config_h}" "    bool dungeonRunEnable = false;" "member off")
  need("${config_cpp}" "    dungeonRunEnable = config.GetBoolDefault(\"AiPlayerbot.DungeonRun.Enable\", false);" "read default false")
  need("${conf_dist}" "\nAiPlayerbot.DungeonRun.Enable = 0\n" "dist 0")

  # 2. World thread: one plain call in UpdateAIInternal; the switch is read inside Update (off = boxes drained, nothing kept).
  need("${rnd}" "    ai::dungeon_driver::Instance().Update();" "world-thread call")
  need("${drv}" "    if (!sPlayerbotAIConfig.dungeonRunEnable)\n    {" "switch in Update")
  order("${drv}" "dungeon_run::ReadyMailbox().Drain();" "if (!sPlayerbotAIConfig.dungeonRunEnable)" "boxes drained before the switch check")
  need("${drv}" "        if (!dungeon_run::Registered().start)" "no hook = refused up front")

  # 3. Member report: bot thread, switch on, only tracked groups.
  need("${ai}" "        if (sPlayerbotAIConfig.dungeonRunEnable)\n            PostDungeonRunReport(bot);" "report call gated")
  need("${ai}" "    uint32 const dungeonMap = store.Tracked(groupId);\n    if (!dungeonMap)\n        return;" "only tracked groups report")

  # 4. v1.1 A3: the driver's fact gathering reads no alive/map/instance/teleport state of a Player.
  facts_body("${drv}" body)
  if(NOT body)
    set(r "missing Driver::Facts body")
  endif()
  never("${body}" "->IsAlive()" "alive read in Facts")
  never("${body}" "->GetMapId()" "map read in Facts")
  never("${body}" "->GetInstanceId()" "instance read in Facts")
  never("${body}" "->IsBeingTeleported" "teleport read in Facts")
  need("${body}" "dungeon_run::Reports().Read(low, report)" "facts from the reports")
  need("${pol}" "            return { Verdict::Wait, \"report_unknown\" };" "stale report waits")

  # 5. Exit order and handshake.
  need("${pol}" "    if (!state.stopped)\n        return ExitStep::Stop;" "stop first")
  need("${pol}" "    if (!state.released)\n        return ExitStep::Release;\n    if (!state.disbanded)" "release before the ack, reset after")
  need("${drv}" "        case ExitStep::Release:\n            dungeon_run::RunEndMailbox().Post(" "RunEnd posted on release")
  need("${bridge}" "inline BoundedBox<Ready>& ReadyMailbox()" "ready box")
  need("${bridge}" "inline BoundedBox<RunEnd>& RunEndMailbox()" "run end box")
  need("${bridge}" "inline BoundedBox<Disbanded>& DisbandedMailbox()" "disbanded box")
  never("${drv}" "->Disband(" "B never disbands (v1.1 A1)")

  # 6. Log tag.
  need("${drv}" "[DungeonRun] state=%s group=%u serial=%u leader=%u map=%u phase=%s phase_s=%u reason=%s" "log line")

  set(${out} "${r}" PARENT_SCOPE)
endfunction()

check_all("${drv}" "${pol}" "${bridge}" "${ai}" "${rnd}" "${config_h}" "${config_cpp}" "${conf_dist}" e)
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
  foreach(v drv pol bridge ai rnd config_h config_cpp conf_dist)
    set(p_${v} "${${v}}")
  endforeach()
  set(p_${file_var} "${mutated}")
  check_all("${p_drv}" "${p_pol}" "${p_bridge}" "${p_ai}" "${p_rnd}" "${p_config_h}" "${p_config_cpp}" "${p_conf_dist}" e)
  if(NOT e)
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  math(EXPR n "${caught} + 1")
  set(caught ${n} PARENT_SCOPE)
endfunction()
probe("default on" config_h "    bool dungeonRunEnable = false;" "    bool dungeonRunEnable = true;")
probe("dist on" conf_dist "AiPlayerbot.DungeonRun.Enable = 0\n" "AiPlayerbot.DungeonRun.Enable = 1\n")
probe("not called" rnd "    ai::dungeon_driver::Instance().Update();" "")
probe("player read in facts" drv "        m.online = player != nullptr;" "        m.online = player != nullptr; m.alive = player && player->IsAlive();")
probe("reset before ack" pol "    if (!state.disbanded)" "    if (false)")
probe("B disbands" drv "            run.exit.released = true;" "            run.exit.released = true; if (Group* g = sObjectMgr.GetGroupById(run.ready.groupId)) g->Disband(true);")
probe("untracked report" ai "    if (!dungeonMap)\n        return;" "    if (false)\n        return;")
if(NOT caught EQUAL 7)
  message(FATAL_ERROR "${TAG}: ${caught} negative probes caught, 7 expected")
endif()
message(STATUS "${TAG}: all checks passed, 7 negative probes caught")
