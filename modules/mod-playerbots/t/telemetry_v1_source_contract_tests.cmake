# twow-repo#640 (TELE-01) telemetry v1, OB-00 25.10.2026: one switch (AiPlayerbot.Telemetry.Enable, default 0), the hooks only count,
# the sink writes its own dated file. Pins: switch + file name in the config, every hook site, the sink rules (UTC day file, plain name).
# Paths only through PB_SOURCE_DIR (never CMAKE_SOURCE_DIR: twow-repo builds the core under /src/core).
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "PB_SOURCE_DIR is required")
endif()

function(read_source relative out)
  file(READ "${PB_SOURCE_DIR}/${relative}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "Missing ${description}: ${needle}")
  endif()
endfunction()

function(reject_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(NOT offset EQUAL -1)
    message(FATAL_ERROR "Forbidden ${description}: ${needle}")
  endif()
endfunction()

function(count_text text needle expected description)
  string(REPLACE "${needle}" "<HIT>" replaced "${text}")
  string(REGEX MATCHALL "<HIT>" hits "${replaced}")
  list(LENGTH hits found)
  if(NOT found EQUAL ${expected})
    message(FATAL_ERROR "Expected ${expected} x ${description}, found ${found}: ${needle}")
  endif()
endfunction()

read_source("BotLog.cpp" botlog)

read_source("Telemetry.cpp" sink)
read_source("Telemetry.h" header)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAI.cpp" ai_cpp)
read_source("TravelMgr.cpp" travel)
read_source("RandomPlayerbotMgr.cpp" rpm)
read_source("QuestGroupWorld.cpp" s7)
read_source("strategy/actions/UnstuckAction.cpp" unstuck)
read_source("strategy/actions/DropQuestAction.cpp" dropquest)

# the switch: default off, own file name, echoed
require_text("${config_h}" "bool telemetryEnable = false;" "switch default off")
require_text("${config_cpp}" "AiPlayerbot.Telemetry.Enable" "switch key")
require_text("${config_cpp}" "AiPlayerbot.Telemetry.File" "file key")
require_text("${config_cpp}" "ai::telemetry::Configure(" "config reload hands the switch over")

# every hook returns at once with the switch off
foreach(hook OnUnstuck OnDeath OnBotEvent OnQuestAbandoned OnXp OnTrip OnActivity OnLevel)
  require_text("${sink}" "void ${hook}(" "hook ${hook}")
endforeach()
require_text("${sink}" "if (!Enabled()" "switch check in the hooks")

# the sink: one file per UTC day, a plain name only
require_text("${sink}" "DatedFileName" "dated file name")
require_text("${sink}" "IsPlainFileName" "plain file name check")

# T3 [Unstuck]: every source has its call site
count_text("${unstuck}" "ai::telemetry::OnUnstuck(" 8 "M19 unstuck hooks")
require_text("${travel}" "UnstuckSource::PosStuck" "T3 PosStuck")
require_text("${rpm}" "UnstuckSource::QuestRescue" "T3 QuestRescue")
require_text("${ai_cpp}" "UnstuckSource::StuckCombat" "T3 StuckCombat")
require_text("${ai_cpp}" "UnstuckSource::ReachIgnore" "T3 ReachIgnore")
require_text("${s7}" "UnstuckSource::S7LeaderStuck" "T3 S7 leader stuck")
# T6 [Death], T2 [Quest], T5 [Trip], T4 [IdleWhy], T1 [Census]
require_text("${ai_cpp}" "ai::telemetry::OnDeath(" "T6 death hook")
require_text("${config_cpp}" "ai::telemetry::OnBotEvent(" "T2 event hook")
require_text("${dropquest}" "ai::telemetry::OnQuestAbandoned(" "T2 abandon hook")
require_text("${travel}" "ai::telemetry::OnTrip(" "T5 trip hook")
require_text("${ai_cpp}" "ai::telemetry::OnActivity(" "T4 activity hook")
require_text("${rpm}" "ai::telemetry::ReportCensus(" "T1 census")
require_text("${rpm}" "ai::telemetry::ReportMinute(" "minute report")
# BotActivity output stays behind its own switch
require_text("${ai_cpp}" "credited && sPlayerbotAIConfig.activityTrace" "BotActivityMin behind ActivityTrace")
