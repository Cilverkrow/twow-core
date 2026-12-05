cmake_policy(VERSION 3.16)
# twow-repo#575 F4-2 (upstream d5fd5877, AiPlayerbot.Path.HearthFromBotNode, default 0; OB-00 05.12.2026 gated form):
# the hearthstone fallback after a failed node route builds a bot node that the node A* dropped at its reach check, so it never
# routed. With the switch the bot node passes that check, each portal stub from it is gated (path_fail::CheckBotNodeStub), a
# found route gets an end leg, and [HearthRoute] / hearth= report it. Off: the same search and line as before.
# This contract is red on release/9.x ed6e6fce (no exception at the reach check, no gate).
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "PB_SOURCE_DIR is required")
endif()

function(read_source path out_var)
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "#575 F4-2: missing ${description}: ${needle}")
  endif()
endfunction()

function(forbid_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(NOT offset EQUAL -1)
    message(FATAL_ERROR "#575 F4-2: forbidden ${description}: ${needle}")
  endif()
endfunction()

function(require_order text first second description)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "#575 F4-2: order ${description}: '${first}' must come before '${second}'")
  endif()
endfunction()

function(region text start_marker end_marker out_var)
  string(FIND "${text}" "${start_marker}" start)
  if(start EQUAL -1)
    message(FATAL_ERROR "#575 F4-2: region start not found: ${start_marker}")
  endif()
  string(SUBSTRING "${text}" ${start} -1 rest)
  string(FIND "${rest}" "${end_marker}" len)
  if(len EQUAL -1)
    message(FATAL_ERROR "#575 F4-2: region end not found: ${end_marker}")
  endif()
  string(SUBSTRING "${rest}" 0 ${len} body)
  set(${out_var} "${body}" PARENT_SCOPE)
endfunction()

read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" conf_dist)
read_source("PathFailPolicy.h" policy)
read_source("TravelNode.h" node_h)
read_source("TravelNode.cpp" node_cpp)
read_source("strategy/actions/MovementActions.cpp" move_cpp)

# The switch: default 0 everywhere, echoed.
require_text("${config_h}" "    bool pathHearthFromBotNode = false;" "member default off")
require_text("${config_cpp}" "pathHearthFromBotNode = config.GetBoolDefault(\"AiPlayerbot.Path.HearthFromBotNode\", false);" "key read, default off")
require_text("${config_cpp}" "{\"Path.HearthFromBotNode\", Value(pathHearthFromBotNode)}," "key echoed")
require_text("${conf_dist}" "\nAiPlayerbot.Path.HearthFromBotNode = 0\n" "conf.dist default 0")

# The node A*: the bot node is a defaulted parameter; only it skips the reach check.
require_text("${node_h}" "TravelNodeRoute getRoute(TravelNode* start, TravelNode* goal, Unit* unit = nullptr, ai::path_fail::HearthTrace* botNode = nullptr);" "bot node parameter, default null")
region("${node_cpp}" "TravelNodeRoute TravelNodeMap::getRoute(TravelNode* start, TravelNode* goal, Unit* unit, ai::path_fail::HearthTrace* botNode)" "    //Basic A* algoritm" head)
require_text("${head}" "    if(!botNode && !start->hasRouteTo(goal))\n        return TravelNodeRoute();" "reach check skipped for the bot node only")
forbid_text("${head}" "    if(!start->hasRouteTo(goal))" "unconditional reach check")
region("${node_cpp}" "    //Basic A* algoritm" "    std::make_heap(open.begin(), open.end()" stubs)
require_text("${stubs}" "if (homeNode && (!botNode || BotNodeStubAllowed(*botNode, start, homeNode, goal, unitSpeed)))" "hearthstone stub gated")
require_text("${stubs}" "            if (botNode && !BotNodeStubAllowed(*botNode, start, homeNode, goal, unitSpeed))   // twow-repo#575 F4-2: same gate\n                continue;" "teleport stubs gated")
require_text("${stubs}" "childNode->m_g = ai::path_fail::UpstreamHearthStubSeconds(AI_VALUE(uint32, \"death count\"));" "stub cost unchanged, named")
# Without stubs the bot node still ends at the second reach check (no A* over an empty open list).
require_text("${stubs}" "    if (open.size() == 0 && !start->hasRouteTo(goal))" "second reach check kept")
region("${node_cpp}" "static bool BotNodeStubAllowed(" "\n}\n" gate)
require_text("${gate}" "ai::path_fail::CheckBotNodeStub(target == goal || target->hasRouteTo(goal), botGoalSameMap," "gate on landing reach")
require_text("${gate}" "trace.Note(gate);" "gate counted")

# The fallback: the trace (= the bot node mode) only with the switch; bad end nodes skipped; end leg checked; lines.
region("${node_cpp}" "        if (AI_VALUE2(bool, \"action useful\", \"hearthstone\"))" "    // twow-repo#541 (L1b" fallback)
require_text("${fallback}" "bool const hearthFromBot = sPlayerbotAIConfig.pathHearthFromBotNode;" "switch read once")
require_text("${fallback}" "TravelNodeRoute route = getRoute(botNode, endNode, bot, hearthFromBot ? &hearthTrace : nullptr);" "bot node mode only with the switch")
require_order("${fallback}" "if (hearthFromBot && std::find(badEndNodes.begin(), badEndNodes.end(), endNode) != badEndNodes.end())" "TravelNodeRoute route = getRoute(botNode" "bad end nodes skipped before the search")
require_order("${fallback}" "if (hearthFromBot && !route.isEmpty() && !HearthEndLeg(*endNode->getPosition(), endPos, unit, endPath))" "route.addTempNodes({botNode});" "end leg before a route is returned")
require_text("${fallback}" "LogHearthRoute(bot, startPos, endPos, &route, hearthTrace);" "line for a found route")
require_text("${fallback}" "LogHearthRoute(bot, startPos, endPos, nullptr, hearthTrace);" "line for no route")
require_text("${fallback}" "outDetail->hearth = 1;" "hearth=1 when the fallback found nothing")
require_text("${fallback}" "else if (outDetail && sPlayerbotAIConfig.pathHearthFromBotNode)   // twow-repo#575 F4-2: hearthstone not usable, no fallback\n            outDetail->hearth = 0;" "hearth=0 only with the switch")
# The fallback still runs after the pair loop (every node pair, transports included, failed first).
require_order("${node_cpp}" "    //Cycle over the combinations of these 5 nodes." "TravelNode* botNode = new TravelNode(startPos, \"Bot Pos\", false);" "fallback after the pair loop")
region("${node_cpp}" "static void LogHearthRoute(" "\n}\n" logfn)
require_text("${logfn}" "if (!counters.Take(ai::path_fail::DefaultLinesPerMinute))\n        return;" "line budget")
require_text("${logfn}" "transport_legs=%u%s" "transport legs apart from the stub")

# twow-repo#575 F4-2 follow-up (OB-10 05.12.): the fallback's cost in the minute summary only - A* runs from the bot node, the
# gated ones, the wall time (sum, max). Every fallback counts (cost added before the line budget); clock and count only with the switch.
require_text("${logfn}" "sLog.outBasic(\"[HearthRoute] summary%s\", ai::path_fail::FormatHearthSummary(fallbacks, logged, cost.Take()).c_str());" "summary with the cost")
require_order("${logfn}" "cost.Add(trace);" "if (!counters.Take(ai::path_fail::DefaultLinesPerMinute))" "cost of every fallback, also beyond the budget")
require_text("${policy}" "\" fallbacks=%u logged=%u astar=%u astar_gated=%u us_sum=%llu us_max=%u\"" "summary fields: the old two first")
require_text("${fallback}" "hearthFromBot ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();" "clock only with the switch")
require_text("${fallback}" "if (hearthFromBot)\n                    hearthTrace.NoteAStar(gatedBefore);" "A* run counted only with the switch")
require_order("${fallback}" "uint32 const gatedBefore = hearthTrace.Gated();" "TravelNodeRoute route = getRoute(botNode" "gated count read before the run")
require_order("${fallback}" "hearthTrace.us = HearthElapsedUs(hearthStart);\n                        LogHearthRoute(bot, startPos, endPos, &route, hearthTrace);" "route.addTempNodes({botNode});" "time taken before the found route's line")
require_text("${fallback}" "hearthTrace.us = HearthElapsedUs(hearthStart);\n                LogHearthRoute(bot, startPos, endPos, nullptr, hearthTrace);" "time taken before the no-route line")
forbid_text("${policy}" "astar=%u astar_gated=%u us_sum=%llu us_max=%u bad_end" "cost not on the per-fallback line")

# The detail field: last, empty with the switch off.
require_text("${policy}" "    std::int8_t hearth = -1;" "field default off")
require_text("${move_cpp}" "path_fail::FormatDiag(d, destKind, destEntry, destDist) + path_fail::FormatHearthField(d);" "hearth field last")
require_text("${policy}" "constexpr float HearthMinWalkSeconds = 600.0f;" "fixed walk floor")
