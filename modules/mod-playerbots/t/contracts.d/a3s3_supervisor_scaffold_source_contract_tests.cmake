cmake_policy(VERSION 3.16)
# A3 step 3 (ADR-0041 + amendment 2026-11-06, OB-00 06.11.2026): the per-bot supervisor and planner scaffold,
# AiPlayerbot.Supervisor (0 off = default, 1 all, 2 cohort B, 3 cohort A; other = 0 + error line). Design
# ws-00/projekt-durchleuchtung/A3-S3-ENTWURF.md (c98e6ded), section 5. The scaffold decides nothing. This contract pins that:
#   - the switch: member default 0, key read with default 0 and clamped by supervisor::ValidMode, documented = 0, echoed;
#   - one tick: PlayerbotAI::UpdateAI, in the engine pass (after the countdown and the reaction gate), gated by the switch and
#     its cohort; the else branch releases and drops the instance (reload 1 -> 0); no other ->Tick( in the module;
#   - the pure headers (SupervisorPolicy.h, PlannerPolicy.h) name no game header and read no config; <cstdio> only in
#     SupervisorPolicy.h, for std::snprintf in the two pure line formatters (decision F2 a: no log line in the scaffold);
#   - the supervisor writes nothing of the bot: no travel-target writer, no delay setter, no strategy change, no teleport, no
#     log call; Tick starts with the counter; ~Supervisor is out of line. The mailbox pair (agreed with CLI-GRP 09.11.2026)
#     defines the mailbox in SupervisorMail.cpp under its own contract (a3s3_supervisor_mailbox_source_contract_tests.cmake);
#     here Supervisor.cpp only drains its own bot (TakeMail in the tick), never posts, forgets or defines the mailbox.
# Behaviour pair 1 (AiPlayerbot.Supervisor.Arbiter, the arbiter shadow; OB-00 07.11.2026 E1-E4 a, owner OK 08.11.2026) changed
# this check on purpose: Tick takes shadowOn from the gate and hands the pass to the shadow, Release lets the shadow close its
# bundle, ~Supervisor drops the shadow state (no line, no bot access); the shadow itself lives in SupervisorShadow.*, pinned by a3s3_arbiter_shadow_source_contract_tests.cmake. The word
# ban below still holds for Supervisor.h/.cpp: no writer, no config read, no log call there.
# A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0) changed it on purpose: Tick
# calls GroupTick after the shadow hand-over, Release calls GroupRelease first, ~Supervisor also unregisters the mailbox entry;
# the group handler lives in SupervisorGroup.cpp (a3s3_supervisor_group_source_contract_tests.cmake).
# Prepared ratchet (NOT armed here): the count of direct travel-target writer calls (SetTarget|SetStatus|SetNullTravelTarget)
# in the module is printed; the writer-deletion pairs (step 8) arm it at "<= the count of their base".
# Pure rules: t/supervisor_policy_tests.cpp, t/planner_policy_tests.cpp. Every check_* returns "" when it holds, else the
# reason; the negative probes at the end reuse them on mutated text.
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "a3s3: PB_SOURCE_DIR is required")
endif()
if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "a3s3: PB_MODULE_DIR is required")
endif()

set(TAG "a3s3 supervisor scaffold")

function(read_source path out_var)
  if(NOT EXISTS "${PB_SOURCE_DIR}/${path}")
    message(FATAL_ERROR "${TAG}: missing source ${path}")
  endif()
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_source("SupervisorPolicy.h" policy)
read_source("PlannerPolicy.h" planner)
read_source("Supervisor.h" sup_h)
read_source("Supervisor.cpp" sup_cpp)
read_source("PlayerbotAI.h" ai_h)
read_source("PlayerbotAI.cpp" ai_cpp)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" conf_dist)
file(READ "${PB_MODULE_DIR}/tests.cmake" tests_cmake)
string(REPLACE "\r" "" tests_cmake "${tests_cmake}")

# All module sources, for the call-site counts.
file(GLOB_RECURSE all_files "${PB_SOURCE_DIR}/*.cpp" "${PB_SOURCE_DIR}/*.h")
set(all_sources "")
foreach(f IN LISTS all_files)
  file(READ "${f}" t)
  string(APPEND all_sources "${t}\n")
endforeach()

function(count_regex text regex out)
  string(REGEX MATCHALL "${regex}" hits "${text}")
  list(LENGTH hits n)
  set(${out} ${n} PARENT_SCOPE)
endfunction()

# ---- the switch ----------------------------------------------------------------------------------------------------------
function(check_switch config_h config_cpp conf_dist out)
  string(FIND "${config_h}" "uint32 supervisor = 0;" at)
  if(at EQUAL -1)
    set(${out} "PlayerbotAIConfig.h: member not default 0: uint32 supervisor = 0;" PARENT_SCOPE)
    return()
  endif()
  foreach(needle
      "supervisor = uint32(config.GetIntDefault(\"AiPlayerbot.Supervisor\", 0));"
      "if (!ai::supervisor::ValidMode(supervisor))"
      "        supervisor = 0;"
      "            {\"StrangerReply.Seconds\", Value(strangerReplySeconds)},\n            {\"Supervisor\", Value(supervisor)},\n            {\"Supervisor.Arbiter\"")
    string(FIND "${config_cpp}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "PlayerbotAIConfig.cpp: missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  string(REGEX MATCHALL "\nAiPlayerbot\\.Supervisor = [^\n]*" lines "${conf_dist}")
  list(LENGTH lines n)
  if(NOT n EQUAL 1)
    set(${out} "conf.dist: AiPlayerbot.Supervisor documented ${n} times (1 expected)" PARENT_SCOPE)
    return()
  endif()
  if(NOT lines STREQUAL "\nAiPlayerbot.Supervisor = 0")
    set(${out} "conf.dist: AiPlayerbot.Supervisor is not 0" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- the one tick --------------------------------------------------------------------------------------------------------
set(SCPHASE "        SC_PHASE(\"UpdateAI.UpdateAIInternal\", bot ? bot->GetName() : \"(null)\");")
set(GATE "        if (sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, bot->GetGUIDLow()))\n            EnsureSupervisor()->Tick(WorldTimer::getMSTime(), ai::supervisor::ArbiterValue(sPlayerbotAIConfig.supervisorArbiter));\n        else if (supervisor_)\n        {\n            supervisor_->Release();\n            supervisor_.reset();\n        }\n\n${SCPHASE}")
set(COUNTDOWN "        aiInternalUpdateDelay = 0;\n        isWaiting = false;\n    }")
set(REACTION "if(!UpdateAIReaction(elapsed, doMinimalReaction, bot->IsTaxiFlying()) && CanUpdateAIInternal())")
set(PASS "        UpdateAIInternal(elapsed, minimal);")

function(check_tick ai_cpp ai_h all_sources out)
  string(FIND "${ai_cpp}" "${GATE}" gate)
  if(gate EQUAL -1)
    set(${out} "PlayerbotAI.cpp: the gated tick with the release branch right before the UpdateAIInternal phase is missing" PARENT_SCOPE)
    return()
  endif()
  # The engine pass follows the tick with no return in between (the tick counts passes that run).
  string(LENGTH "${GATE}" gate_len)
  math(EXPR after_gate "${gate} + ${gate_len}")
  string(SUBSTRING "${ai_cpp}" ${after_gate} -1 rest)
  string(FIND "${rest}" "${PASS}" pass)
  if(pass EQUAL -1)
    set(${out} "PlayerbotAI.cpp: no UpdateAIInternal after the tick" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${rest}" 0 ${pass} between)
  string(FIND "${between}" "return" ret)
  if(NOT ret EQUAL -1)
    set(${out} "PlayerbotAI.cpp: a return between the tick and UpdateAIInternal" PARENT_SCOPE)
    return()
  endif()
  string(FIND "${ai_cpp}" "${COUNTDOWN}" countdown)
  string(FIND "${ai_cpp}" "${REACTION}" reaction)
  if(countdown EQUAL -1 OR reaction EQUAL -1)
    set(${out} "PlayerbotAI.cpp: the countdown or the reaction gate anchor is gone" PARENT_SCOPE)
    return()
  endif()
  if(NOT countdown LESS reaction OR NOT reaction LESS gate)
    set(${out} "PlayerbotAI.cpp: the tick is not after the countdown and inside the engine pass" PARENT_SCOPE)
    return()
  endif()
  count_regex("${all_sources}" "->Tick\\(" n)
  if(NOT n EQUAL 1)
    set(${out} "->Tick( appears ${n} times in the module (1 expected)" PARENT_SCOPE)
    return()
  endif()
  count_regex("${all_sources}" "EnsureSupervisor\\(\\)->" n)
  if(NOT n EQUAL 1)
    set(${out} "EnsureSupervisor()-> used ${n} times (1 expected)" PARENT_SCOPE)
    return()
  endif()
  count_regex("${all_sources}" "make_unique<ai::supervisor::Supervisor>" n)
  if(NOT n EQUAL 1)
    set(${out} "a Supervisor is made in ${n} places (1 expected: EnsureSupervisor)" PARENT_SCOPE)
    return()
  endif()
  foreach(needle "namespace ai::supervisor { class Supervisor; }" "std::unique_ptr<ai::supervisor::Supervisor> supervisor_;")
    string(FIND "${ai_h}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "PlayerbotAI.h: missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- the pure headers ----------------------------------------------------------------------------------------------------
function(check_pure name text allowed out)
  string(REGEX MATCHALL "#include [<\"][^>\"]+[>\"]" includes "${text}")
  foreach(inc IN LISTS includes)
    if(NOT inc MATCHES "${allowed}")
      set(${out} "${name}: not a pure include: ${inc}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  foreach(word "sPlayerbotAIConfig" "sObjectMgr" "sLog" "Player*" "Group*" "PlayerbotAI" "std::mutex" "WorldTimer")
    string(FIND "${text}" "${word}" at)
    if(NOT at EQUAL -1)
      set(${out} "${name}: names ${word}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()
set(POLICY_INCLUDES "^#include (\"CohortPolicy\\.h\"|<cstddef>|<cstdint>|<cstdio>)$")
set(PLANNER_INCLUDES "^#include (<cstddef>|<cstdint>)$")

# ---- no behaviour yet ----------------------------------------------------------------------------------------------------
function(check_no_behaviour sup_h sup_cpp all_sources out)
  set(code "${sup_h}\n${sup_cpp}")
  foreach(word
      "SetTarget" "SetStatus" "SetForced" "SetExpireIn" "SetConditions" "SetNullTravelTarget" "SetAIInternalUpdateDelay"
      "aiInternalUpdateDelay" "ChangeStrategy" "ResetStrategies" "TeleportTo" "DoSpecificAction" "GetAiObjectContext"
      "sPlayerbotAIConfig" "sLog" "\"travel target\"")
    string(FIND "${code}" "${word}" at)
    if(NOT at EQUAL -1)
      set(${out} "Supervisor: scaffold must not use ${word}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # Behaviour pair 1: the tick is the counter plus the hand-over to the arbiter shadow; the mailbox pair puts the bot's own mail
  # take between them (TakeMail, pinned by a3s3_supervisor_mailbox_source_contract_tests.cmake), nothing else; Release only lets
  # the shadow close its bundle.
  # A3 step 3 T02-a (AiPlayerbot.Supervisor.Arbiter = 2, default 0): the tick takes the gate's value (0, 1, 2). The shadow hand-over
  # stays; below 2 and without an edge the rest is the enforcement edge compare and the probe call (its first statement is the
  # ArbiterProbe key check, pinned by a3s3_arbiter_enforce_source_contract_tests.cmake). The enforcement writes live in
  # ArmEnforce / DisarmEnforce / ProbeTick, not in the tick. twow-repo#726 (AiPlayerbot.Supervisor.ArmLate, default 0): the late
  # arm call right after the edges (ArmLateTick, SupervisorEnforce.cpp; its first statement is the key poll, pinned by
  # a3s3_arm_late_source_contract_tests.cmake). twow-repo#561 yield (AiPlayerbot.Supervisor.YieldPlayerMaster, default 0): the
  # yield edge right after GroupTick, and the planner only while not yielding (pinned by
  # a3s3_supervisor_yield_player_master_source_contract_tests.cmake).
  string(FIND "${sup_cpp}" "void Supervisor::Tick(std::uint32_t nowMs, std::uint32_t arbiter)\n{\n    ++ticks_;\n    TakeMail();\n    ShadowTick(ai_, shadow_, arbiter >= 1);\n    GroupTick(nowMs, arbiter);\n    YieldTick(arbiter);\n    bool const enforce = arbiter == 2;\n    if (enforce != enforce_)\n    {\n        enforce_ = enforce;\n        if (enforce)\n            ArmEnforce();\n        else\n            DisarmEnforce(arbiter);\n    }\n    ArmLateTick(nowMs);\n    if (arbiter >= 1)\n        ProbeTick(nowMs, arbiter);\n    if (!yield_)\n        PlanTick(nowMs, arbiter);\n}" at)
  if(at EQUAL -1)
    set(${out} "Supervisor.cpp: the tick is not the counter, the mail take, the shadow hand-over, GroupTick, the enforcement edges, the late arm, the probe call and the planner (A3 step 3 planner P-2b: PlanTick is the last statement)" PARENT_SCOPE)
    return()
  endif()
  # A3 step 3 T02-GROUP: Release leaves a held group first (GroupRelease does nothing without one); ~Supervisor also drops the
  # bot's mailbox registration (mailbox lock only, never LeaveGroupMode: the logout thread may run the destructor).
  string(FIND "${sup_cpp}" "void Supervisor::Release()\n{\n    GroupRelease();\n    ShadowRelease(ai_, shadow_);\n    owner_ = Lane::None;\n    enforce_ = false;\n}" at)
  if(at EQUAL -1)
    set(${out} "Supervisor.cpp: the release does more than close the shadow's bundle and drop the lane owner and the enforcement state" PARENT_SCOPE)
    return()
  endif()
  string(FIND "${sup_cpp}" "Supervisor::~Supervisor()\n{\n    ShadowDrop(shadow_);\n    UnregisterMail(mailGuid_, mailToken_);\n}" at)
  if(at EQUAL -1)
    set(${out} "Supervisor.cpp: ~Supervisor is not defined out of line (dropping the shadow state and the mailbox registration)" PARENT_SCOPE)
    return()
  endif()
  string(FIND "${sup_h}" "    ~Supervisor();" at)
  if(at EQUAL -1)
    set(${out} "Supervisor.h: ~Supervisor must be declared only (unique_ptr to the incomplete type in PlayerbotAI.h)" PARENT_SCOPE)
    return()
  endif()
  # The mailbox lives in SupervisorMail.cpp (mailbox pair, its own contract). Supervisor.cpp only drains its own bot: no Post, no
  # Forget, and no definition of the mailbox here.
  count_regex("${sup_cpp}" "[^A-Za-z_](Post|Forget)\\(" n)
  if(NOT n EQUAL 0)
    set(${out} "Supervisor.cpp: posts or forgets mail (the tick only drains its own bot)" PARENT_SCOPE)
    return()
  endif()
  count_regex("${sup_cpp}" "std::size_t Drain\\(|bool Post\\(|void Forget\\(" n)
  if(NOT n EQUAL 0)
    set(${out} "Supervisor.cpp: defines the mailbox (it lives in SupervisorMail.cpp)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- the unit tests are registered ---------------------------------------------------------------------------------------
function(check_unit_tests tests_cmake out)
  foreach(needle
      "add_executable(supervisor_policy_tests" "add_test(NAME supervisor_policy\n  COMMAND supervisor_policy_tests"
      "add_executable(planner_policy_tests" "add_test(NAME planner_policy\n  COMMAND planner_policy_tests")
    string(FIND "${tests_cmake}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "tests.cmake: missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- run on the real sources ---------------------------------------------------------------------------------------------
check_switch("${config_h}" "${config_cpp}" "${conf_dist}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "${TAG}: ${r}")
endif()
check_tick("${ai_cpp}" "${ai_h}" "${all_sources}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "${TAG}: ${r}")
endif()
check_pure("SupervisorPolicy.h" "${policy}" "${POLICY_INCLUDES}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "${TAG}: ${r}")
endif()
check_pure("PlannerPolicy.h" "${planner}" "${PLANNER_INCLUDES}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "${TAG}: ${r}")
endif()
check_no_behaviour("${sup_h}" "${sup_cpp}" "${all_sources}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "${TAG}: ${r}")
endif()
check_unit_tests("${tests_cmake}" r)
if(NOT r STREQUAL "")
  message(FATAL_ERROR "${TAG}: ${r}")
endif()

# ---- prepared ratchet (not armed) ----------------------------------------------------------------------------------------
count_regex("${all_sources}" "(SetTarget|SetStatus|SetNullTravelTarget)\\(" writers)
message(STATUS "${TAG}: direct travel-target writer calls in the module: ${writers} (ratchet prepared, not armed)")

# ---- negative probes: each mutation must be caught -----------------------------------------------------------------------
function(expect_caught result description)
  if(result STREQUAL "")
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${description}")
  endif()
endfunction()

string(REPLACE "AiPlayerbot.Supervisor = 0" "AiPlayerbot.Supervisor = 1" m "${conf_dist}")
check_switch("${config_h}" "${config_cpp}" "${m}" r)
expect_caught("${r}" "conf.dist default 1")

string(REPLACE "uint32 supervisor = 0;" "uint32 supervisor = 1;" m "${config_h}")
check_switch("${m}" "${config_cpp}" "${conf_dist}" r)
expect_caught("${r}" "member default 1")

string(REPLACE "\"AiPlayerbot.Supervisor\", 0)" "\"AiPlayerbot.Supervisor\", 1)" m "${config_cpp}")
check_switch("${config_h}" "${m}" "${conf_dist}" r)
expect_caught("${r}" "loader default 1")

string(REPLACE "if (!ai::supervisor::ValidMode(supervisor))" "if (false)" m "${config_cpp}")
check_switch("${config_h}" "${m}" "${conf_dist}" r)
expect_caught("${r}" "no mode clamp")

string(REPLACE "            {\"Supervisor\", Value(supervisor)},\n" "" m "${config_cpp}")
check_switch("${config_h}" "${m}" "${conf_dist}" r)
expect_caught("${r}" "not in [ConfigEcho]")

string(REPLACE "        if (sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, bot->GetGUIDLow()))\n" "        if (true)\n" m "${ai_cpp}")
check_tick("${m}" "${ai_h}" "${all_sources}" r)
expect_caught("${r}" "ungated tick")

string(REPLACE "        else if (supervisor_)\n        {\n            supervisor_->Release();\n            supervisor_.reset();\n        }\n" "" m "${ai_cpp}")
check_tick("${m}" "${ai_h}" "${all_sources}" r)
expect_caught("${r}" "no release on reload 1 -> 0")

string(REPLACE "${GATE}" "${SCPHASE}" m "${ai_cpp}")
string(REPLACE "${COUNTDOWN}" "${COUNTDOWN}\n${GATE}" m "${m}")
check_tick("${m}" "${ai_h}" "${all_sources}" r)
expect_caught("${r}" "tick before the reaction gate (every world tick)")

string(REPLACE "${COUNTDOWN}" "    }" m "${ai_cpp}")
string(REPLACE "${GATE}" "${GATE}\n${COUNTDOWN}" m "${m}")
check_tick("${m}" "${ai_h}" "${all_sources}" r)
expect_caught("${r}" "tick before the countdown")

string(REPLACE "${GATE}" "${GATE}\n        if (!bot)\n            return;" m "${ai_cpp}")
check_tick("${m}" "${ai_h}" "${all_sources}" r)
expect_caught("${r}" "a return between the tick and the engine pass")

check_tick("${ai_cpp}" "${ai_h}" "${all_sources}\nsupervisor_->Tick(0)" r)
expect_caught("${r}" "second tick")

check_tick("${ai_cpp}" "${ai_h}" "${all_sources}\nauto s = std::make_unique<ai::supervisor::Supervisor>(ai)" r)
expect_caught("${r}" "a second place makes a Supervisor")

check_pure("SupervisorPolicy.h" "${policy}\n#include \"playerbot/playerbot.h\"" "${POLICY_INCLUDES}" r)
expect_caught("${r}" "game include in the supervisor policy")

check_pure("SupervisorPolicy.h" "${policy}\nbool x = sPlayerbotAIConfig.enabled" "${POLICY_INCLUDES}" r)
expect_caught("${r}" "config read in the supervisor policy")

check_pure("PlannerPolicy.h" "${planner}\n#include <cstdio>" "${PLANNER_INCLUDES}" r)
expect_caught("${r}" "<cstdio> in the planner policy")

check_pure("PlannerPolicy.h" "${planner}\n#include <algorithm>" "${PLANNER_INCLUDES}" r)
expect_caught("${r}" "a std include beyond cstddef/cstdint in the planner policy")

string(REPLACE "    ++ticks_;\n" "    ++ticks_;\n    target->SetStatus(TravelStatus::TRAVEL_STATUS_EXPIRED);\n" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "a travel-target writer in the supervisor")

string(REPLACE "    ++ticks_;\n" "    ++ticks_;\n    ai_->SetAIInternalUpdateDelay(1000);\n" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "a delay setter in the supervisor")

string(REPLACE "    ++ticks_;\n" "    ++ticks_;\n    sLog.outString(\"[SupervisorMin]\");\n" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "a log line in the scaffold")

string(REPLACE "    ++ticks_;\n" "    ticks_ += 2;\n" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "the tick is not the bare counter")

string(REPLACE "Supervisor::~Supervisor()\n{\n    ShadowDrop(shadow_);\n    UnregisterMail(mailGuid_, mailToken_);\n}" "" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "no out-of-line destructor")

string(REPLACE "    UnregisterMail(mailGuid_, mailToken_);\n" "" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "the destructor without the mailbox unregister")

string(REPLACE "    ShadowDrop(shadow_);\n    UnregisterMail(mailGuid_, mailToken_);\n" "    ShadowDrop(shadow_);\n    UnregisterMail(mailGuid_, mailToken_);\n    LeaveGroupMode(\"dtor\");\n" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "the destructor leaving the group mode")

string(REPLACE "    GroupTick(nowMs, arbiter);\n" "" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "the tick without GroupTick")

string(REPLACE "    GroupRelease();\n" "" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "the release without GroupRelease")

check_no_behaviour("${sup_h}" "${sup_cpp}\nvoid Supervisor::Other()\n{\n    Forget(1);\n}" "${all_sources}" r)
expect_caught("${r}" "a mail forget in Supervisor.cpp")

check_no_behaviour("${sup_h}" "${sup_cpp}\nbool Post(std::uint32_t guidLow, Event const& event)\n{\n    return false;\n}" "${all_sources}" r)
expect_caught("${r}" "the mailbox defined in Supervisor.cpp")

string(REPLACE "    ++ticks_;\n    TakeMail();\n" "    ++ticks_;\n" m "${sup_cpp}")
check_no_behaviour("${sup_h}" "${m}" "${all_sources}" r)
expect_caught("${r}" "the tick without the mail take")

string(REPLACE "add_test(NAME supervisor_policy\n" "add_test(NAME other\n" m "${tests_cmake}")
check_unit_tests("${m}" r)
expect_caught("${r}" "supervisor unit test not registered")

string(REPLACE "add_executable(planner_policy_tests" "add_executable(other_tests" m "${tests_cmake}")
check_unit_tests("${m}" r)
expect_caught("${r}" "planner unit test not built")

message(STATUS "${TAG}: OK")
