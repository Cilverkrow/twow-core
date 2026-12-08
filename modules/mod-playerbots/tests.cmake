# Test suites for mod-playerbots: the PersistentActiveRoster subsystem and the
# PlayerBot event store.
#
# Included directly from the ROOT CMakeLists under BUILD_TESTING, NOT from
# mod-playerbots.cmake. modules/CMakeLists.txt reads that file only for a module
# whose linkage is not "disabled", and MODULES defaults to "disabled" -- so
# suites declared there would be un-buildable in exactly the configuration a
# test run wants (it is also read twice per configure, once per phase, which
# would declare every target twice). The suites are
# source-level -- they compile the module's own .cpp/.h files directly, not the
# `modules`/`modules_playerbots` library -- so they need the sources on disk and
# nothing about the vendored bot tree's own build.
#
# Registered here, in order:
#
#   persistent_active_roster              unit, always built
#   playerbot_legacy_event_write_guard    source scan, no build step
#   playerbot_level_flag_early_return_guard  source scan, no build step
#   playerbot_config_key_usage            Python source scan, no build step
#   premade_specs_rate2                   Python unit, no DBC dependency
#   playerbot_event_store_contract        unit, always built
#   bot_dialogue_policy                    unit, always built
#   world_thread_command_queue            unit, always built
#   perfmon_collection                    unit, always built
#   perfmon_init_reachable                Python source scan, no build step
#   persistent_active_roster_database_tests       opt-in, needs MariaDB, no add_test
#   playerbot_event_store_database_tests          opt-in, needs MariaDB, no add_test
#
# The two adapter suites take their connection string on argv and so cannot be
# add_test()ed; CI invokes them out of ${CMAKE_BINARY_DIR}/adapter-bin directly.
#
# This mirrors twow-repo's modules/mod-playerbots/tests.cmake, which carried
# these suites before the module moved into core (ADR-0040).

# This file's own directory. CMAKE_CURRENT_LIST_DIR is the directory of the
# file being processed, not of the file that include()d it, so this resolves to
# modules/mod-playerbots even though the include comes from the root
# CMakeLists.txt. The old ${CMAKE_SOURCE_DIR}/modules/mod-playerbots is the same
# path only while the core is the top-level project; under a platform that
# consumes it with add_subdirectory() it names the PLATFORM's modules tree, and
# every add_executable() below would list source files that are not there.
set(PB_MODULE_DIR "${CMAKE_CURRENT_LIST_DIR}")

find_package(Python3 COMPONENTS Interpreter REQUIRED)

option(BUILD_PLAYERBOT_EVENT_STORE_ADAPTER_TESTS
  "Build the isolated PlayerBot event-store database adapter test" OFF)

# --------------------------------------------------------------------------
# persistent_active_roster_tests -- the roster serialiser's unit suite.
#
# Hand-rolled assertions (no gtest): a plain main() returning non-zero on
# failure. Two translation units, no database, no test framework, which makes
# it the cheapest test in the tree.
# --------------------------------------------------------------------------

add_executable(persistent_active_roster_tests
  "${PB_MODULE_DIR}/t/persistent_active_roster_tests.cpp"
  "${PB_MODULE_DIR}/src/playerbot/PersistentActiveRoster.cpp")

target_include_directories(persistent_active_roster_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

if(WIN32)
  target_include_directories(persistent_active_roster_tests PRIVATE
    "${TW_CORE_ROOT}/dep/windows/include")
endif()

target_compile_definitions(persistent_active_roster_tests PRIVATE
  ROSTER_TEST_FIXTURE_DIR="${PB_MODULE_DIR}/t/fixtures")

# Variables rather than the OpenSSL::Crypto imported target: this repository's
# cmake/FindOpenSSL.cmake sits ahead of CMake's own module on CMAKE_MODULE_PATH.
# It sets OPENSSL_INCLUDE_DIR and OPENSSL_LIBRARIES but defines no imported
# targets, so OpenSSL::Crypto does not exist here. find_package(OpenSSL
# REQUIRED) has already run at the top level, so it is not repeated.
target_include_directories(persistent_active_roster_tests PRIVATE ${OPENSSL_INCLUDE_DIR})
target_link_libraries(persistent_active_roster_tests PRIVATE ${OPENSSL_LIBRARIES})

# ...and libcrypto by name, because OPENSSL_LIBRARIES is not enough here: this
# repository's FindOpenSSL.cmake searches only for "ssl", so on UNIX that
# variable resolves to libssl alone, and PersistentActiveRoster.cpp calls
# SHA256(), which lives in libcrypto. Without this the link fails with
# undefined references to SHA256.
if(UNIX)
  find_library(TW_OPENSSL_CRYPTO_LIBRARY NAMES crypto)
  if(NOT TW_OPENSSL_CRYPTO_LIBRARY)
    message(FATAL_ERROR
      "persistent_active_roster_tests needs libcrypto (SHA256) but it was not found; "
      "install the OpenSSL development package or set TW_OPENSSL_CRYPTO_LIBRARY.")
  endif()
  target_link_libraries(persistent_active_roster_tests PRIVATE ${TW_OPENSSL_CRYPTO_LIBRARY})
endif()

set_target_properties(persistent_active_roster_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME persistent_active_roster
  COMMAND persistent_active_roster_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# --------------------------------------------------------------------------
# playerbot_legacy_event_write_guard -- a source scan, not a compiled target.
#
# It greps every .cpp/.h under the module for a write statement naming the
# event-store table literally instead of going through
# ai::PlayerbotDatabaseContract. Nothing else in the tree catches that: a
# hardcoded table name compiles cleanly, links cleanly, and then quietly
# ignores AiPlayerbot.EventStoreTable forever.
#
# Registered with `cmake -P` rather than an executable so it costs no build
# time and runs on every ctest invocation, including a configure-only checkout.
# The script FATAL_ERRORs on a hit, and cmake -P exits non-zero on
# FATAL_ERROR, which is what ctest reads. See t/check_playerbot_legacy_writes.cmake
# for what it deliberately does not scan and why.
# --------------------------------------------------------------------------

add_test(NAME playerbot_legacy_event_write_guard
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/check_playerbot_legacy_writes.cmake")

# --------------------------------------------------------------------------
# playerbot_level_flag_early_return_guard -- also a source scan.
#
# AiPlayerbot.DisableRandomLevels was implemented as three blanket early
# returns that skipped spells, skills, professions, talents, mounts,
# reputations, repair and money along with the level roll. Bots were created
# unable to fight, so they never levelled, so the setting defeated the exact
# behaviour it exists to enable -- 5,021 of 5,039 characters at level 1 on the
# realm where it was found.
#
# Nothing else catches that shape: a blanket return compiles, links, runs, and
# produces a population that looks alive from everywhere except a database
# query. Same `cmake -P` form as the guard above, and for the same reason: it
# costs no build time and runs on a configure-only checkout.
# --------------------------------------------------------------------------

add_test(NAME playerbot_level_flag_early_return_guard
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/check_level_flag_early_returns.cmake")

# --------------------------------------------------------------------------
# premade_specs_rate2 -- deterministic unit coverage for the generated
# higher-rate talent paths. The live Turtle DBC verification remains an
# explicit generator invocation because DBC assets are not a source artifact.
# --------------------------------------------------------------------------

add_test(NAME premade_specs_rate2
  COMMAND "${Python3_EXECUTABLE}"
    "${PB_MODULE_DIR}/t/premade_specs_rate2_tests.py")

set_tests_properties(premade_specs_rate2 PROPERTIES
  ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")

# --------------------------------------------------------------------------
# playerbot_config_key_usage -- fails when a config key is loaded into a member
# that nothing ever reads.
#
# ~283 keys are loaded in PlayerbotAIConfig::Initialize. A member that is
# assigned and never read is a setting an operator can change to no effect, with
# no compile error (the assignment IS a use), no warning and no test. The only
# symptom is someone concluding the feature is broken.
#
# Python rather than `cmake -P` because the check has to distinguish a member
# assignment from a local's initialisation and a declaration from an assignment
# -- CMake's regex engine is not the tool for that, and getting it wrong makes a
# guard that reports false positives and then gets switched off.
#
# Six known-dead keys are allowlisted with reasons rather than deleted: they are
# upstream's, ADR-0040 keeps our delta upstream-shaped, and resolving them is
# twow-repo#8's decision. The allowlist is checked in both directions, so an
# entry that stops being dead is also an error.
# --------------------------------------------------------------------------

add_test(NAME playerbot_config_key_usage
  COMMAND "${Python3_EXECUTABLE}"
    "${PB_MODULE_DIR}/t/config_key_usage_tests.py"
    --module-dir "${PB_MODULE_DIR}")

set_tests_properties(playerbot_config_key_usage PROPERTIES
  ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")

# Quest-first policy is deliberately small and pure: the policy fixture locks
# the roster/default-off, level-boundary, reservation and safe-retirement
# contract, while the source scan pins the production hooks that apply it.
add_executable(quest_first_progression_policy_tests
  "${PB_MODULE_DIR}/t/quest_first_progression_policy_tests.cpp")

set_target_properties(quest_first_progression_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_first_progression_policy
  COMMAND quest_first_progression_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_first_progression_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/check_quest_first_progression_source_contract.cmake")

add_executable(progress_aware_turnin_recovery_policy_tests
  "${PB_MODULE_DIR}/t/progress_aware_turnin_recovery_policy_tests.cpp")

target_include_directories(progress_aware_turnin_recovery_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src")

set_target_properties(progress_aware_turnin_recovery_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME progress_aware_turnin_recovery_policy
  COMMAND progress_aware_turnin_recovery_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#726 W4 (QuestTurnIn.DeferCount): QuestTurnInDeferPolicy.h; source contract in t/contracts.d.
add_executable(quest_turnin_defer_policy_tests
  "${PB_MODULE_DIR}/t/quest_turnin_defer_policy_tests.cpp")

target_include_directories(quest_turnin_defer_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_turnin_defer_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_turnin_defer_policy
  COMMAND quest_turnin_defer_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# U1 (Food.EatAtCritical): EatCriticalPolicy.h, the [EatCritical] counting episode.
add_executable(eat_critical_policy_tests
  "${PB_MODULE_DIR}/t/eat_critical_policy_tests.cpp")

target_include_directories(eat_critical_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(eat_critical_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME eat_critical_policy
  COMMAND eat_critical_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#485: turn-ins that keep failing are parked - the park book (policy) and the
# hooks that count failures, skip parked turn-ins and refuse a parked taker (contract).
add_executable(quest_turnin_park_policy_tests
  "${PB_MODULE_DIR}/t/quest_turnin_park_policy_tests.cpp")

target_include_directories(quest_turnin_park_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_turnin_park_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_turnin_park_policy
  COMMAND quest_turnin_park_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_turnin_park_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_turnin_park_source_contract_tests.cmake")

# twow-repo#601 S1 (AiPlayerbot.QuestFirstProgression.FailureClasses / ResetOnProgressEvents /
# AbandonStructuralParked, default 0): failure classes, taker pre-validation, grind yield, resets and the
# structural park (policy).
add_executable(quest_failure_class_policy_tests
  "${PB_MODULE_DIR}/t/quest_failure_class_policy_tests.cpp")

target_include_directories(quest_failure_class_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_failure_class_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_failure_class_policy
  COMMAND quest_failure_class_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_failure_class_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_failure_class_source_contract_tests.cmake")

# twow-repo#601 GrindMode (AiPlayerbot.QuestFirstProgression.GrindMode, default 0; owner 17.10.2026): with 2 no grind as
# a substitute activity for quest-first roster bots on their own below the max level, [QuestIdle] (policy).
add_executable(quest_grind_mode_policy_tests
  "${PB_MODULE_DIR}/t/quest_grind_mode_policy_tests.cpp")

target_include_directories(quest_grind_mode_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_grind_mode_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_grind_mode_policy
  COMMAND quest_grind_mode_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_grind_mode_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_grind_mode_source_contract_tests.cmake")

# twow-repo#601 S2 / S4 (GrindMode 1 = gap filler, default 0; OB-10 rev. 2 18.10.2026): grind only inside the quest route
# backoff (R1, before the S0 lines), the grind trip ends with the backoff and its end counts as no failure (R2). Commit 2:
# R3 window via the snapshot scope bit, own map, R4, R5, [GrindWindow] minute line. Review fixes: inactive gap trip ends at
# once (no COOLDOWN), cooldown cap, no refresh / money / group grind copy, window only for the gap grind fetch / choice / trip.
add_test(NAME grind_gap_window_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_gap_window_source_contract_tests.cmake")

# twow-repo#601 S5a (AiPlayerbot.QuestFirstProgression.BandLadder, default 0 / BandLadderFile ""; OB-00 D9 19.10.2026): the
# band step to the next quest hub of hub-ladder.tsv with a fixed-end trip, the band giver filter, giver_done, log_full, the
# second-expiry forward rescue (policy) and the hooks, inert at 0 (source contract).
add_executable(quest_band_policy_tests
  "${PB_MODULE_DIR}/t/quest_band_policy_tests.cpp")

target_include_directories(quest_band_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_band_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_band_policy
  COMMAND quest_band_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_band_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_band_source_contract_tests.cmake")

# twow-repo#601 S3a (AiPlayerbot.QuestFeasibility.*, default 0 / empty; OB-10 / OB-00 18.10.2026): feasibility at accept
# time - quest id lists, the solo group rule, the giver relation and the drop of open infeasible quests (policy).
add_executable(quest_feasibility_policy_tests
  "${PB_MODULE_DIR}/t/quest_feasibility_policy_tests.cpp")

target_include_directories(quest_feasibility_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_feasibility_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_feasibility_policy
  COMMAND quest_feasibility_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_feasibility_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_feasibility_source_contract_tests.cmake")

# AiPlayerbot.Grind.LowLevelWindow (OB-10 22.11.2026, default 0): the GrindMode 1 window for L1-10 quest-first bots - mode,
# population, window per level and the minute line (LowLevelWindowPolicy.h). The call sites are pinned by
# t/contracts.d/low_level_window_source_contract_tests.cmake.
add_executable(low_level_window_policy_tests
  "${PB_MODULE_DIR}/t/low_level_window_policy_tests.cpp")

target_include_directories(low_level_window_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(low_level_window_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME low_level_window_policy
  COMMAND low_level_window_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# WS30-ELITE-QUEST-01 (AiPlayerbot.QuestElite.Defer, default 0): mode and clamps, population, scope, the 1a / 1b rule, the wish
# and form floors and the minute line (EliteQuestPolicy.h).
add_executable(elite_quest_policy_tests
  "${PB_MODULE_DIR}/t/elite_quest_policy_tests.cpp")

target_include_directories(elite_quest_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(elite_quest_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME elite_quest_policy
  COMMAND elite_quest_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 (AiPlayerbot.ActivityTrace.TurnIn, log only, default 0): the [QuestTurnIn] line, labels and the XP / money change
# around a mark (TurnInTracePolicy.h).
add_executable(turnin_trace_policy_tests
  "${PB_MODULE_DIR}/t/turnin_trace_policy_tests.cpp")

target_include_directories(turnin_trace_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(turnin_trace_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME turnin_trace_policy
  COMMAND turnin_trace_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# AiPlayerbot.QuestScriptCredit (bug fix, default 0): the table lookup, the caps, the WORK re-assert bound and the line formats
# (QuestScriptCreditPolicy.h); source contract in t/contracts.d.
add_executable(quest_script_credit_policy_tests
  "${PB_MODULE_DIR}/t/quest_script_credit_policy_tests.cpp")

target_include_directories(quest_script_credit_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_script_credit_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_script_credit_policy
  COMMAND quest_script_credit_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 R01 v4: S1Cohort / S3Cohort - for which bots the S1 / S3 key groups act (cohort mode in one realm).
add_executable(r01_cohort_policy_tests
  "${PB_MODULE_DIR}/t/r01_cohort_policy_tests.cpp")

target_include_directories(r01_cohort_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(r01_cohort_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME r01_cohort_policy
  COMMAND r01_cohort_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME r01_cohort_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/r01_cohort_source_contract_tests.cmake")

# twow-repo#601 S3b (AiPlayerbot.QuestFirstProgression.HubPreloopSameFilters, default 0, only with FailureClasses; OB-10
# 18.10.2026): the local quest hub pre-loop and the main loop of SetBestTarget share the post-IsActive deferrals.
add_test(NAME hub_preloop_same_filters_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/hub_preloop_same_filters_source_contract_tests.cmake")

# #354/#292: who may direct a bot without GM rank, and which `.bot`/`.rndbot`
# commands stay GM tools. Decision table plus the call sites that use it.
add_executable(roster_control_policy_tests
  "${PB_MODULE_DIR}/t/roster_control_policy_tests.cpp")

target_include_directories(roster_control_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(roster_control_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_control_policy
  COMMAND roster_control_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_control_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/roster_control_source_contract_tests.cmake")

# twow-repo#419 variant B: `.bot roster`, the roster bot list without the /who
# cap. Filters, visibility, paging, rate limit and the BL1 addon wire format
# (golden file t/fixtures/roster_list_v1.txt), plus the call site.
add_executable(roster_list_policy_tests
  "${PB_MODULE_DIR}/t/roster_list_policy_tests.cpp")

target_include_directories(roster_list_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_compile_definitions(roster_list_policy_tests PRIVATE
  ROSTER_LIST_FIXTURE="${PB_MODULE_DIR}/t/fixtures/roster_list_v1.txt")

set_target_properties(roster_list_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_list_policy
  COMMAND roster_list_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#778 OB15-CMD-STRANGER-REPLY: command match, reply texts, Seconds clamp and the per-(bot, player) gate
# (StrangerReplyPolicy.h); the call site in PlayerbotMgr.cpp is pinned by t/contracts.d/stranger_reply_source_contract_tests.cmake.
add_executable(stranger_reply_policy_tests
  "${PB_MODULE_DIR}/t/stranger_reply_policy_tests.cpp")

target_include_directories(stranger_reply_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(stranger_reply_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stranger_reply_policy
  COMMAND stranger_reply_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#561 OB15-PARK-MENU-01: player park commands, log names and reply texts (PlayerParkPolicy.h); the call sites
# are pinned by t/contracts.d/player_park_source_contract_tests.cmake.
add_executable(player_park_policy_tests
  "${PB_MODULE_DIR}/t/player_park_policy_tests.cpp")

target_include_directories(player_park_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(player_park_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME player_park_policy
  COMMAND player_park_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_list_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/roster_list_source_contract_tests.cmake")

# twow-repo#698: role/group snapshot a bot publishes from its own thread for the roster list (pure packing + refresh timing).
add_executable(roster_snapshot_policy_tests
  "${PB_MODULE_DIR}/t/roster_snapshot_policy_tests.cpp")

target_include_directories(roster_snapshot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(roster_snapshot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_snapshot_policy
  COMMAND roster_snapshot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#698: the roster list builder (command thread) reads no strategy map / Group of a bot; negative probe inside.
add_test(NAME roster_snapshot_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/roster_snapshot_source_contract_tests.cmake")

# twow-repo#563 part 4: chat commands that read the owner's containers are restricted for an owner on another Map object (pure string list).
add_executable(owner_container_command_policy_tests
  "${PB_MODULE_DIR}/t/owner_container_command_policy_tests.cpp")

target_include_directories(owner_container_command_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(owner_container_command_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME owner_container_command_policy
  COMMAND owner_container_command_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#563 part 4: LevelFor from the bot's side + fail closed gear score, command gate, AddQuest giver; negative probes inside.
add_test(NAME cross_region_owner_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/cross_region_owner_source_contract_tests.cmake")

# #276: a dead bot waits for an active real-player master only for
# AiPlayerbot.DeadWaitForRealMasterSeconds, never indefinitely.
add_executable(master_wait_policy_tests
  "${PB_MODULE_DIR}/t/master_wait_policy_tests.cpp")

target_include_directories(master_wait_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(master_wait_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME master_wait_policy
  COMMAND master_wait_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME master_wait_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/master_wait_source_contract_tests.cmake")

# #303: a stale transport GUID must not freeze follow; far follow is logged.
add_test(NAME follow_transport_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/follow_transport_source_contract_tests.cmake")

# #303 part 2: no continental walk to a real-player master; far walks re-plan.
add_executable(far_follow_policy_tests
  "${PB_MODULE_DIR}/t/far_follow_policy_tests.cpp")

target_include_directories(far_follow_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(far_follow_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME far_follow_policy
  COMMAND far_follow_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME far_follow_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/far_follow_source_contract_tests.cmake")

# #308: every equip decision carries a reason code and the bagged-item
# decisions can be logged (default off) for the live equipment audit.
add_test(NAME equip_diagnostics_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/equip_diagnostics_source_contract_tests.cmake")

# #329 step 2: roster quest objectives travel on observed progress instead of
# the generic travel time budget.
add_test(NAME quest_objective_progress_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_objective_progress_source_contract_tests.cmake")

# --------------------------------------------------------------------------
# playerbot_event_store_contract_tests -- the unit suite for the three SQL
# builders in PlayerbotDatabaseContract.h. Same hand-rolled-assertion shape as
# the roster unit suite, and like it, cheap enough to be unconditional: one
# translation unit, header-only code under test, no database, no OpenSSL.
#
# t/stubs comes FIRST on the include path and ${PB_MODULE_DIR}/src is
# deliberately absent. PlayerbotDatabaseContract.h includes
# "playerbot/PlayerbotAIConfig.h", which is reachable only through
# ${PB_MODULE_DIR}/src -- so with src/playerbot alone on the path the real
# config header cannot be found at all, and t/stubs/playerbot supplies the
# minimal test double instead. That is not shadowing: there is exactly one
# candidate. Compiling the real one would mean compiling PlayerbotAIConfig.cpp
# and the whole module behind it.
# --------------------------------------------------------------------------

add_executable(playerbot_event_store_contract_tests
  "${PB_MODULE_DIR}/t/playerbot_event_store_contract_tests.cpp")

target_include_directories(playerbot_event_store_contract_tests PRIVATE
  "${PB_MODULE_DIR}/t/stubs"
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(playerbot_event_store_contract_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME playerbot_event_store_contract
  COMMAND playerbot_event_store_contract_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_executable(profession_pair_policy_tests
  "${PB_MODULE_DIR}/t/profession_pair_policy_tests.cpp")

target_include_directories(profession_pair_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(profession_pair_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME profession_pair_policy
  COMMAND profession_pair_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #276: alternate and travel graveyards stay within a bounded distance of the
# corpse, so a low-level bot is never revived in a far zone.
add_executable(graveyard_selection_policy_tests
  "${PB_MODULE_DIR}/t/graveyard_selection_policy_tests.cpp")

target_include_directories(graveyard_selection_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(graveyard_selection_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME graveyard_selection_policy
  COMMAND graveyard_selection_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME graveyard_selection_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/graveyard_selection_source_contract_tests.cmake")

# #389: formations v2 - filled slot grids for up to 40 bots (circle, half ring,
# wedge, triangle, block, column) with their own spacing and a radius cap.
add_executable(formation_grid_policy_tests
  "${PB_MODULE_DIR}/t/formation_grid_policy_tests.cpp")

target_include_directories(formation_grid_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(formation_grid_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME formation_grid_policy
  COMMAND formation_grid_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME formation_v2_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/formation_v2_source_contract_tests.cmake")

# #307: roster bots neither bind nor hearth to a zone clearly above their
# level (the Southshore trap).
add_executable(home_bind_policy_tests
  "${PB_MODULE_DIR}/t/home_bind_policy_tests.cpp")

target_include_directories(home_bind_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(home_bind_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME home_bind_policy
  COMMAND home_bind_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME home_bind_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/home_bind_source_contract_tests.cmake")

# #308: AiPlayerbot.AuctionHouse.Enabled = 0 removes the AH item usage and the
# AH sell/buy visits, and leaves vendor selling untouched.
add_test(NAME auction_house_switch_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/auction_house_switch_source_contract_tests.cmake")

# #307: quest targets across a continent below a minimum level, or in a zone
# clearly above the bot, are deferred instead of discovered by dying.
add_executable(route_danger_policy_tests
  "${PB_MODULE_DIR}/t/route_danger_policy_tests.cpp")

target_include_directories(route_danger_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(route_danger_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME route_danger_policy
  COMMAND route_danger_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_executable(persistent_roster_profession_training_policy_tests
  "${PB_MODULE_DIR}/t/persistent_roster_profession_training_policy_tests.cpp")

target_include_directories(persistent_roster_profession_training_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(persistent_roster_profession_training_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME persistent_roster_profession_training_policy
  COMMAND persistent_roster_profession_training_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# The roster bag policy is intentionally independent from game objects. It
# verifies slot selection and hunter reserve semantics while the paired source
# contract below pins the only permitted runtime hook and Core equip sequence.
add_executable(persistent_roster_bag_policy_tests
  "${PB_MODULE_DIR}/t/persistent_roster_bag_policy_tests.cpp")

target_include_directories(persistent_roster_bag_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(persistent_roster_bag_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME persistent_roster_bag_policy
  COMMAND persistent_roster_bag_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_executable(persistent_roster_starter_outfit_policy_tests
  "${PB_MODULE_DIR}/t/persistent_roster_starter_outfit_policy_tests.cpp")

target_include_directories(persistent_roster_starter_outfit_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(persistent_roster_starter_outfit_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME persistent_roster_starter_outfit_policy
  COMMAND persistent_roster_starter_outfit_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_executable(persistent_roster_talent_spec_policy_tests
  "${PB_MODULE_DIR}/t/persistent_roster_talent_spec_policy_tests.cpp")

target_include_directories(persistent_roster_talent_spec_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(persistent_roster_talent_spec_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME persistent_roster_talent_spec_policy
  COMMAND persistent_roster_talent_spec_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# The remaining PR-1 trainer boundaries depend on game objects and cannot be
# exercised without a running world. Keep a narrow source-contract regression
# beside the policy unit test: it fails if a future generic trainer, autolearn
# or factory edit reintroduces a direct profession grant or removal.
add_test(NAME profession_pair_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/profession_pair_source_contract_tests.cmake")

add_test(NAME persistent_roster_profession_training_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/persistent_roster_profession_training_source_contract_tests.cmake")

# #335: quest givers/objectives use a quest tolerance (bot level + margin), not
# the grind gate that kept low-level bots without any quest route.
add_executable(quest_area_level_policy_tests
  "${PB_MODULE_DIR}/t/quest_area_level_policy_tests.cpp")

target_include_directories(quest_area_level_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_area_level_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_area_level_policy
  COMMAND quest_area_level_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_area_level_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_area_level_source_contract_tests.cmake")

# #307: any destination a roster bot keeps dying at is skipped for a cooldown.
add_executable(destination_death_policy_tests
  "${PB_MODULE_DIR}/t/destination_death_policy_tests.cpp")

target_include_directories(destination_death_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(destination_death_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME destination_death_policy
  COMMAND destination_death_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME destination_death_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/destination_death_source_contract_tests.cmake")

# G4: death loop guard and death cooldown on the travel refresh path.
add_executable(death_loop_policy_tests
  "${PB_MODULE_DIR}/t/death_loop_policy_tests.cpp")

target_include_directories(death_loop_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(death_loop_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_loop_policy
  COMMAND death_loop_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_loop_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/death_loop_source_contract_tests.cmake")

# #307: shared danger map; roster bots avoid cells where other bots died to
# mobs clearly above their level.
find_package(Threads REQUIRED)

add_executable(danger_map_policy_tests
  "${PB_MODULE_DIR}/t/danger_map_policy_tests.cpp")

target_include_directories(danger_map_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(danger_map_policy_tests PRIVATE Threads::Threads)

set_target_properties(danger_map_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME danger_map_policy
  COMMAND danger_map_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME danger_map_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/danger_map_source_contract_tests.cmake")

# #307: roster bots leave zones clearly above their level.
add_executable(zone_escape_policy_tests
  "${PB_MODULE_DIR}/t/zone_escape_policy_tests.cpp")

target_include_directories(zone_escape_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(zone_escape_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME zone_escape_policy
  COMMAND zone_escape_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME zone_escape_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/zone_escape_source_contract_tests.cmake")

# #307: low-level roster bots grind within their reach and avoid repeated killers.
add_executable(grind_cap_policy_tests
  "${PB_MODULE_DIR}/t/grind_cap_policy_tests.cpp")

target_include_directories(grind_cap_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(grind_cap_policy_tests PRIVATE Threads::Threads)

set_target_properties(grind_cap_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_cap_policy
  COMMAND grind_cap_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_cap_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_cap_source_contract_tests.cmake")

# #308: druid bear path 11.3 (tank), chosen by premade spec, not Primal Fury.
add_test(NAME bear_path_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/bear_path_source_contract_tests.cmake")

# #351: trainer and class-quest scans cached per class (level-up cost).
add_test(NAME trainer_cache_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/trainer_cache_source_contract_tests.cmake")
# #356: class quest tools the quest path misses (shaman totems), [ClassGrant].
add_executable(class_grant_policy_tests
  "${PB_MODULE_DIR}/t/class_grant_policy_tests.cpp")

target_include_directories(class_grant_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(class_grant_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME class_grant_policy
  COMMAND class_grant_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME class_grant_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/class_grant_source_contract_tests.cmake")

# #333: gathering targets open world only, plain level, no chat announcements.
add_test(NAME gather_level_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/gather_level_source_contract_tests.cmake")

add_test(NAME persistent_roster_bag_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/persistent_roster_bag_source_contract_tests.cmake")

# #357 / #367: a bot on a known premade path is not re-rolled onto another path.
add_test(NAME talent_path_hold_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/talent_path_hold_source_contract_tests.cmake")

# #333: roster bots gather and craft with their professions while levelling.
add_executable(profession_use_policy_tests
  "${PB_MODULE_DIR}/t/profession_use_policy_tests.cpp")

target_include_directories(profession_use_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(profession_use_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME profession_use_policy
  COMMAND profession_use_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #333 M2 shadow counter: how often the item cheat stood in for an item ([CheatItem], CheatItem.Trace).
add_executable(cheat_item_policy_tests
  "${PB_MODULE_DIR}/t/cheat_item_policy_tests.cpp")

target_include_directories(cheat_item_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(cheat_item_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cheat_item_policy
  COMMAND cheat_item_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# Hotfix 8.29: Blackstone Island flying machine.
add_test(NAME goblin_island_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/goblin_island_contract_tests.cmake")

# Hotfix 8.28: no self cast without the item it names.
add_test(NAME self_cast_item_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/self_cast_item_contract_tests.cmake")

# twow-repo#540: start-phase spread of journeys (jitter after login, long-move budget).
add_executable(startup_travel_policy_tests
  "${PB_MODULE_DIR}/t/startup_travel_policy_tests.cpp")

target_include_directories(startup_travel_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(startup_travel_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME startup_travel_policy
  COMMAND startup_travel_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME startup_travel_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/startup_travel_source_contract_tests.cmake")

# Hotfix 8.32: grind fallback for quest-first bots after empty quest route searches.
add_test(NAME grind_fallback_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_fallback_contract_tests.cmake")

# Hotfix 8.33: cost side - needed quest entries index, roster far move.
add_executable(far_move_policy_tests
  "${PB_MODULE_DIR}/t/far_move_policy_tests.cpp")

target_include_directories(far_move_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(far_move_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME far_move_policy
  COMMAND far_move_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#786 (AiPlayerbot.QuestTurnIn.BagSpaceGuard): the hold book of turn-ins without bag space (QuestRewardBagPolicy.h);
# source contract in t/contracts.d.
add_executable(quest_reward_bag_policy_tests
  "${PB_MODULE_DIR}/t/quest_reward_bag_policy_tests.cpp")

target_include_directories(quest_reward_bag_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_reward_bag_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_reward_bag_policy
  COMMAND quest_reward_bag_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 owner rule R1: StaleKeepZone / StartZoneMinLevel (ZoneKeepPolicy.h); source contract in t/contracts.d.
add_executable(zone_keep_policy_tests
  "${PB_MODULE_DIR}/t/zone_keep_policy_tests.cpp")

target_include_directories(zone_keep_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(zone_keep_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME zone_keep_policy
  COMMAND zone_keep_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cost_833_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/cost_833_contract_tests.cmake")

# Hotfix 8.34: corpse run before the spirit-healer shortcuts.
add_executable(revive_choice_policy_tests
  "${PB_MODULE_DIR}/t/revive_choice_policy_tests.cpp")

target_include_directories(revive_choice_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(revive_choice_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME revive_choice_policy
  COMMAND revive_choice_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME revive_choice_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/revive_choice_contract_tests.cmake")

# Hotfix 8.35: environment deaths feed the danger map.
add_test(NAME env_death_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/env_death_contract_tests.cmake")

# Hotfix 8.26: the quest rescue binds the hearthstone at the rescue target.
add_test(NAME rescue_rebind_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/rescue_rebind_contract_tests.cmake")

# twow-repo#524: material reservation, one place.
add_executable(material_reserve_policy_tests
  "${PB_MODULE_DIR}/t/material_reserve_policy_tests.cpp")

target_include_directories(material_reserve_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(material_reserve_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME material_reserve_policy
  COMMAND material_reserve_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME material_reserve_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/material_reserve_source_contract_tests.cmake")

# Hotfix 8.16a: no per-query walk over every recipe in ItemUsageValue.
add_test(NAME craft_reagent_index_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/craft_reagent_index_contract_tests.cmake")

add_test(NAME profession_use_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/profession_use_source_contract_tests.cmake")

# twow-repo#485 (#471): skinners clear their own skinnable corpse, skin loot is always kept,
# no skinning target under foreign loot. The contract pins the core skinning rule too
# (core root from PB_MODULE_DIR, so both the core and the twow-repo layout work).
add_executable(skin_loot_policy_tests
  "${PB_MODULE_DIR}/t/skin_loot_policy_tests.cpp")

target_include_directories(skin_loot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(skin_loot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME skin_loot_policy
  COMMAND skin_loot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME skin_loot_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/skin_loot_source_contract_tests.cmake")

# #301: a self-led one-member group is left (disbanded) on leave instead of
# stranding the roster bot as "already grouped".
add_executable(singleton_group_policy_tests
  "${PB_MODULE_DIR}/t/singleton_group_policy_tests.cpp")

target_include_directories(singleton_group_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(singleton_group_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME singleton_group_policy
  COMMAND singleton_group_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME singleton_group_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DTW_CORE_ROOT=${TW_CORE_ROOT}"
    -P "${PB_MODULE_DIR}/t/singleton_group_source_contract_tests.cmake")

# twow-repo#485: roster guild founding - target per faction, charter stop, signatures only to a
# fuller charter, approved names, no founding beyond the target.
add_executable(roster_guild_policy_tests
  "${PB_MODULE_DIR}/t/roster_guild_policy_tests.cpp")

target_include_directories(roster_guild_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(roster_guild_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_guild_policy
  COMMAND roster_guild_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_guild_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/roster_guild_source_contract_tests.cmake")

# Owner 05.10.2026: bot guilds only from AiPlayerbot.RosterGuild.MinLevel.
add_test(NAME guild_min_level_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/guild_min_level_contract_tests.cmake")

# twow-repo#485 / #518: fill roster guilds by role (Tanks/Healers/Dps, spread switches, PlanFile) -
# the deal of OB-40's guild_plan.py in memory; invites, accepts and signatures follow it.
add_executable(roster_guild_role_policy_tests
  "${PB_MODULE_DIR}/t/roster_guild_role_policy_tests.cpp")

target_include_directories(roster_guild_role_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(roster_guild_role_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_guild_role_policy
  COMMAND roster_guild_role_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME roster_guild_role_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/roster_guild_role_source_contract_tests.cmake")

# twow-repo#485 (owner decision 5): poaching - a roster bot of a bot guild takes a real player's guild
# invitation or charter; one rule for the core hook and both bot actions, switch via GuildMgr.
add_executable(guild_poach_policy_tests
  "${PB_MODULE_DIR}/t/guild_poach_policy_tests.cpp")

target_include_directories(guild_poach_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(guild_poach_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME guild_poach_policy
  COMMAND guild_poach_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME guild_poach_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/guild_poach_source_contract_tests.cmake")

# twow-repo#485 (owner decision 9): bandages, healing and mana potions of roster bots from the bags,
# stock kept instead of sold, optional purchase, cloth reserve for Tailoring (RosterConsumables.*).
add_executable(consumables_policy_tests
  "${PB_MODULE_DIR}/t/consumables_policy_tests.cpp")

target_include_directories(consumables_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(consumables_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME consumables_policy
  COMMAND consumables_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME consumables_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/consumables_source_contract_tests.cmake")

# twow-repo#333 T24 CLSFIX (Consumables.KindFromSpell, bug fix): the derived subclass of a subclass-0 consumable from its item
# spells (ConsumableKindPolicy.h); source contract in t/contracts.d.
add_executable(consumable_kind_policy_tests
  "${PB_MODULE_DIR}/t/consumable_kind_policy_tests.cpp")

target_include_directories(consumable_kind_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(consumable_kind_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME consumable_kind_policy
  COMMAND consumable_kind_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#610 BOT-REST-01 item 1 (bug fix): eating / drinking no longer leaves a melee-attacking unit state behind.
add_test(NAME rest_sit_state_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/rest_sit_state_source_contract_tests.cmake")

# #357 O-12: route B talent auras for 7.1 / 7.3 and the premade budget.
add_executable(spec_aura_policy_tests
  "${PB_MODULE_DIR}/t/spec_aura_policy_tests.cpp")

target_include_directories(spec_aura_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(spec_aura_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spec_aura_policy
  COMMAND spec_aura_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spec_aura_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/spec_aura_source_contract_tests.cmake")

# #365 step 1: bot-bot group config keys and the [BotGroup] diagnostic,
# default off, no behaviour change.
add_executable(bot_group_policy_tests
  "${PB_MODULE_DIR}/t/bot_group_policy_tests.cpp")

target_include_directories(bot_group_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(bot_group_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_group_policy
  COMMAND bot_group_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_group_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bot_group_source_contract_tests.cmake")

# #277: "corpse run" on a dead, unreleased bot releases first instead of
# answering "I am not dead".
add_executable(corpse_run_policy_tests
  "${PB_MODULE_DIR}/t/corpse_run_policy_tests.cpp")

target_include_directories(corpse_run_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(corpse_run_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME corpse_run_policy
  COMMAND corpse_run_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME corpse_run_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/corpse_run_source_contract_tests.cmake")

# #405: quest objectives whose work phase keeps running out are skipped.
add_test(NAME quest_work_timeout_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_work_timeout_source_contract_tests.cmake")

# twow-repo#485: quest givers and takers bots cannot use are no travel targets
# (instance hand-in check, script-only game objects, cross-map stall key, death
# cooldown slot, continents-only cross-map rule).
add_test(NAME quest_taker_usable_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_taker_usable_source_contract_tests.cmake")

# #414: gather destinations are real herb/ore nodes only.
add_executable(gather_node_policy_tests
  "${PB_MODULE_DIR}/t/gather_node_policy_tests.cpp")

target_include_directories(gather_node_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(gather_node_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME gather_node_policy
  COMMAND gather_node_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME gather_node_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/gather_node_source_contract_tests.cmake")

# #422: death series and environmental gathering deaths.
add_executable(death_series_policy_tests
  "${PB_MODULE_DIR}/t/death_series_policy_tests.cpp")

target_include_directories(death_series_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(death_series_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_series_policy
  COMMAND death_series_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_series_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/death_series_source_contract_tests.cmake")

# #421: active quest search and the rescue teleport.
add_executable(quest_search_policy_tests
  "${PB_MODULE_DIR}/t/quest_search_policy_tests.cpp")

target_include_directories(quest_search_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_search_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_search_policy
  COMMAND quest_search_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_search_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_search_source_contract_tests.cmake")

# twow-repo#594 / P3 (AiPlayerbot.DirectTargets.*, default 0): fresh-bot backoff and grind threshold, not_active reasons.
add_test(NAME direct_targets_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/direct_targets_source_contract_tests.cmake")

# twow-repo#594 / P3-b (AiPlayerbot.DirectTargets.Station / Cooking / Fishing / Dungeon / Raid, default 0): stations, cooking fires,
# fishing-hole shore points and instance entrances as direct travel targets, built once at boot.
add_executable(direct_target_policy_tests
  "${PB_MODULE_DIR}/t/direct_target_policy_tests.cpp")

target_include_directories(direct_target_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(direct_target_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME direct_target_policy
  COMMAND direct_target_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME direct_targets_p3b_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/direct_targets_p3b_source_contract_tests.cmake")

# #416 (7.5): value-cache eviction and prefix search.
add_executable(value_evict_policy_tests
  "${PB_MODULE_DIR}/t/value_evict_policy_tests.cpp")

target_include_directories(value_evict_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(value_evict_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME value_evict_policy
  COMMAND value_evict_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME value_evict_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/value_evict_source_contract_tests.cmake")

# twow-repo#357 S2-7: swords for shaman bots with the sword skills.
add_executable(shaman_weapon_policy_tests
  "${PB_MODULE_DIR}/t/shaman_weapon_policy_tests.cpp")

target_include_directories(shaman_weapon_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(shaman_weapon_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shaman_weapon_policy
  COMMAND shaman_weapon_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shaman_weapon_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/shaman_weapon_source_contract_tests.cmake")

# OB-00 08.11.2026: loot chance of a game object - a game object guid without high guid overflow, and the quest relation lever.
add_executable(loot_chance_policy_tests
  "${PB_MODULE_DIR}/t/loot_chance_policy_tests.cpp")

target_include_directories(loot_chance_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_chance_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_chance_policy
  COMMAND loot_chance_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 H1 (A3-HARM-UPSTREAM, bug fix, default 0 until acceptance): AiPlayerbot.Loot.HoldTravelWhileLootable, loot
# ping-pong (LootHoldPolicy.h); source contract in t/contracts.d.
add_executable(loot_hold_policy_tests
  "${PB_MODULE_DIR}/t/loot_hold_policy_tests.cpp")

target_include_directories(loot_hold_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_hold_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_hold_policy
  COMMAND loot_hold_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#703 item 3 (A3-PLAN-ZIEL, default 0 until its A/B): AiPlayerbot.Loot.MoveGiveUp, move-to-loot loop give-up
# (LootGiveUpPolicy.h); source contract in t/contracts.d.
add_executable(loot_giveup_policy_tests
  "${PB_MODULE_DIR}/t/loot_giveup_policy_tests.cpp")

target_include_directories(loot_giveup_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_giveup_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_giveup_policy
  COMMAND loot_giveup_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#780 (bug fix, code default 0 until the owner group test): AiPlayerbot.Loot.GroupQuestLoot, group bots with a player
# master loot their own quest items (GroupQuestLootPolicy.h); source contract in t/contracts.d.
add_executable(group_quest_loot_policy_tests
  "${PB_MODULE_DIR}/t/group_quest_loot_policy_tests.cpp")

target_include_directories(group_quest_loot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(group_quest_loot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_quest_loot_policy
  COMMAND group_quest_loot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#627 GRP2030 dose levers 1 and 2 (QuestGroups.Manager.WishScope / DeadQuestEnds): the wish order and the dead-quest store.
add_executable(grp2030_dose_policy_tests
  "${PB_MODULE_DIR}/t/grp2030_dose_policy_tests.cpp")

target_include_directories(grp2030_dose_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

# twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1): the test now runs quest_groups::QueueStore (std::mutex).
target_link_libraries(grp2030_dose_policy_tests PRIVATE Threads::Threads)

set_target_properties(grp2030_dose_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grp2030_dose_policy
  COMMAND grp2030_dose_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#627 keep-together lever (QuestGroups.Manager.KeepTogether, default 0; OB-10 7b38e913): KeepTogetherPolicy.h (hold rule,
# leash step, counters); source contract in t/contracts.d.
add_executable(keep_together_policy_tests
  "${PB_MODULE_DIR}/t/keep_together_policy_tests.cpp")

target_include_directories(keep_together_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(keep_together_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME keep_together_policy
  COMMAND keep_together_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 H3: Revive.DelayResurrectRequest mode (guid bit 1, orthogonal to the cohort parity).
add_executable(resurrect_delay_policy_tests
  "${PB_MODULE_DIR}/t/resurrect_delay_policy_tests.cpp")

target_include_directories(resurrect_delay_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(resurrect_delay_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME resurrect_delay_policy
  COMMAND resurrect_delay_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #416 (7.3): area levels without a world creature scan at runtime.
add_executable(area_level_policy_tests
  "${PB_MODULE_DIR}/t/area_level_policy_tests.cpp")

target_include_directories(area_level_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(area_level_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME area_level_policy
  COMMAND area_level_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#333 GrantOnInit: mode, starter tools, apprentice resolver and retry rule of the profession grant.
add_executable(profession_grant_policy_tests
  "${PB_MODULE_DIR}/t/profession_grant_policy_tests.cpp")

target_include_directories(profession_grant_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(profession_grant_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME profession_grant_policy
  COMMAND profession_grant_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME area_level_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/area_level_source_contract_tests.cmake")

# #541 (deep dive R2b): solo bots skip the shared-targets lookup in AttackersValue.
add_test(NAME solo_attackers_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/solo_attackers_source_contract_tests.cmake")

# twow-repo#563 (X4a): shared value context locked, SingleCalculatedValue computed once.
add_test(NAME shared_context_lock_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/shared_context_lock_source_contract_tests.cmake")

# #416 (7.3): hourly [MemStores] diagnostic.
add_executable(mem_stores_policy_tests
  "${PB_MODULE_DIR}/t/mem_stores_policy_tests.cpp")

target_include_directories(mem_stores_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot"
  "${PB_MODULE_DIR}/../../src/game")

set_target_properties(mem_stores_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME mem_stores_policy
  COMMAND mem_stores_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME mem_stores_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/mem_stores_source_contract_tests.cmake")

add_test(NAME hotfix81_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/hotfix81_source_contract_tests.cmake")

# #452: discarded route candidates free their temporary (portal) nodes.
add_test(NAME route_temp_nodes_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/route_temp_nodes_contract_tests.cmake")

# Hotfix 8.9 (twow-repo#474): [ItemUse] trace window.
add_executable(item_use_trace_tests
  "${PB_MODULE_DIR}/t/item_use_trace_tests.cpp")

target_include_directories(item_use_trace_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(item_use_trace_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME item_use_trace
  COMMAND item_use_trace_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# Hotfix 8.12: combat without progress stopped, rescue allowed.
add_executable(stuck_combat_policy_tests
  "${PB_MODULE_DIR}/t/stuck_combat_policy_tests.cpp")

target_include_directories(stuck_combat_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(stuck_combat_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stuck_combat_policy
  COMMAND stuck_combat_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stuck_combat_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/stuck_combat_source_contract_tests.cmake")

# Hotfix 8.8 (twow-repo#474): no queued bot packets for game objects, allowlist for the rest.
add_test(NAME bot_queuepacket_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bot_queuepacket_contract_tests.cmake")

# Hotfix 8.5 (twow-repo#329): declared profession purpose.
add_executable(gather_purpose_policy_tests
  "${PB_MODULE_DIR}/t/gather_purpose_policy_tests.cpp")

target_include_directories(gather_purpose_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(gather_purpose_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME gather_purpose_policy
  COMMAND gather_purpose_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# Hotfix 8.5 (twow-repo#329): turn-ins before gathering, grey quests dropped.
add_test(NAME hotfix85_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/hotfix85_source_contract_tests.cmake")

# Hotfix 8.3: fishing without recast loops.
add_executable(fishing_policy_tests
  "${PB_MODULE_DIR}/t/fishing_policy_tests.cpp")

target_include_directories(fishing_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(fishing_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME fishing_policy
  COMMAND fishing_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME fishing_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/fishing_source_contract_tests.cmake")

# Hotfix 8.2: unreachable targets.
add_executable(unreachable_policy_tests
  "${PB_MODULE_DIR}/t/unreachable_policy_tests.cpp")

target_include_directories(unreachable_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(unreachable_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME unreachable_policy
  COMMAND unreachable_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME unreachable_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/unreachable_source_contract_tests.cmake")

# twow-repo#703 item 4 (A3-PLAN-ZIEL, default 1 since the UGL-C ADOPT 06.12.2026): AiPlayerbot.Rotation.UnreachableGiveUp, the give-up of a target
# that stays unreachable (UnreachableGiveUpPolicy.h); source contract in t/contracts.d.
add_executable(unreachable_giveup_policy_tests
  "${PB_MODULE_DIR}/t/unreachable_giveup_policy_tests.cpp")

target_include_directories(unreachable_giveup_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(unreachable_giveup_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME unreachable_giveup_policy
  COMMAND unreachable_giveup_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 F4-3 (AiPlayerbot.Path.MoveFailSuppress, default 0): a destination whose move retries ran out Max times is suppressed for
# the roster bot (MoveFailSuppressPolicy.h); source contract in t/contracts.d.
add_executable(move_fail_suppress_policy_tests
  "${PB_MODULE_DIR}/t/move_fail_suppress_policy_tests.cpp")

target_include_directories(move_fail_suppress_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(move_fail_suppress_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME move_fail_suppress_policy
  COMMAND move_fail_suppress_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#703 CoA pick 1 (AiPlayerbot.Path.SharedUnreach, default 0): a quest taker point several roster bots gave up on is skipped
# for a while (SharedUnreachPolicy.h); source contract in t/contracts.d.
add_executable(shared_unreach_policy_tests
  "${PB_MODULE_DIR}/t/shared_unreach_policy_tests.cpp")

target_include_directories(shared_unreach_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(shared_unreach_policy_tests PRIVATE Threads::Threads)

set_target_properties(shared_unreach_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shared_unreach_policy
  COMMAND shared_unreach_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#630 follow-up: the drop under a real player clears the whole engagement, a following rogue drops stealth.
add_executable(reach_drop_policy_tests
  "${PB_MODULE_DIR}/t/reach_drop_policy_tests.cpp")

target_include_directories(reach_drop_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(reach_drop_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME reach_drop_policy
  COMMAND reach_drop_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME reach_drop_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/reach_drop_source_contract_tests.cmake")

# Hotfix 8.1: [TankPath] diagnostic for bots on a tank path.
add_executable(tank_path_diag_policy_tests
  "${PB_MODULE_DIR}/t/tank_path_diag_policy_tests.cpp")

target_include_directories(tank_path_diag_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(tank_path_diag_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_path_diag_policy
  COMMAND tank_path_diag_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_path_diag_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/tank_path_diag_source_contract_tests.cmake")

# Train 8b: roster bots on their own skip red quests (accept/drop loops).
add_executable(quest_accept_policy_tests
  "${PB_MODULE_DIR}/t/quest_accept_policy_tests.cpp")

target_include_directories(quest_accept_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_accept_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_accept_policy
  COMMAND quest_accept_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_accept_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_accept_source_contract_tests.cmake")

# #420: group bots buff their group only and drink late while following.
add_executable(group_buff_policy_tests
  "${PB_MODULE_DIR}/t/group_buff_policy_tests.cpp")

target_include_directories(group_buff_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(group_buff_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_buff_policy
  COMMAND group_buff_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_buff_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/group_buff_source_contract_tests.cmake")
# #416: no map thread waits for a destination job; time budget for the choice.
add_executable(travel_choose_policy_tests
  "${PB_MODULE_DIR}/t/travel_choose_policy_tests.cpp")

target_include_directories(travel_choose_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(travel_choose_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME travel_choose_policy
  COMMAND travel_choose_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME travel_choose_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/travel_choose_source_contract_tests.cmake")

# #416: slow bot updates are visible, route searches have a time budget.
add_executable(stall_guard_policy_tests
  "${PB_MODULE_DIR}/t/stall_guard_policy_tests.cpp")

target_include_directories(stall_guard_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(stall_guard_policy_tests PRIVATE Threads::Threads)

set_target_properties(stall_guard_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stall_guard_policy
  COMMAND stall_guard_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stall_guard_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/stall_guard_source_contract_tests.cmake")

# #405 (c): quest-only loot slots are the player's own.
add_executable(loot_slot_policy_tests
  "${PB_MODULE_DIR}/t/loot_slot_policy_tests.cpp")

target_include_directories(loot_slot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_slot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_slot_policy
  COMMAND loot_slot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #357 / #367: shaman and rogue tank paths (phase 1 skeleton, weight 0).
add_executable(tank_path_policy_tests
  "${PB_MODULE_DIR}/t/tank_path_policy_tests.cpp")

target_include_directories(tank_path_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(tank_path_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_path_policy
  COMMAND tank_path_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_path_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/tank_path_source_contract_tests.cmake")

# #341: role- and profession-aware group rolls for roster bots.
add_executable(loot_roll_policy_tests
  "${PB_MODULE_DIR}/t/loot_roll_policy_tests.cpp")

target_include_directories(loot_roll_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_roll_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_roll_policy
  COMMAND loot_roll_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_roll_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/loot_roll_source_contract_tests.cmake")

# #365 step 2: ad-hoc quest groups.
add_executable(adhoc_group_policy_tests
  "${PB_MODULE_DIR}/t/adhoc_group_policy_tests.cpp")

target_include_directories(adhoc_group_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(adhoc_group_policy_tests PRIVATE Threads::Threads)

set_target_properties(adhoc_group_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME adhoc_group_policy
  COMMAND adhoc_group_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME adhoc_group_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/adhoc_group_source_contract_tests.cmake")

# T30 v1.1 V2 (OB-00 19.11.2026): the pure [GroupHook] membership line (GroupHookLine.h; no game header). The game side is
# pinned by t/contracts.d/t30v2_group_hook_source_contract_tests.cmake.
add_executable(group_hook_line_tests
  "${PB_MODULE_DIR}/t/group_hook_line_tests.cpp")

target_include_directories(group_hook_line_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(group_hook_line_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_hook_line
  COMMAND group_hook_line_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# BOT-12 (twow-repo#677, #628; AiPlayerbot.BotGroups.OpQueue): the world-thread group-operation queue and its pure rules
# (GroupOpQueue.h, GroupOpPolicy.h; no game header). The game side is pinned by
# t/contracts.d/bot12_group_op_queue_source_contract_tests.cmake.
add_executable(group_op_queue_tests
  "${PB_MODULE_DIR}/t/group_op_queue_tests.cpp")

target_include_directories(group_op_queue_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(group_op_queue_tests PRIVATE Threads::Threads)

set_target_properties(group_op_queue_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_op_queue
  COMMAND group_op_queue_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 6 (ADR-0041, OB-00 06.11.2026; AiPlayerbot.BotGroups.Manager): the pure rules of the group manager scaffold
# (GroupManagerPolicy.h; no game header). The game side is pinned by
# t/contracts.d/a3s6_group_manager_scaffold_source_contract_tests.cmake.
add_executable(group_manager_policy_tests
  "${PB_MODULE_DIR}/t/group_manager_policy_tests.cpp")

target_include_directories(group_manager_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(group_manager_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_manager_policy
  COMMAND group_manager_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#751 part A (T34, Manager.Types bit 4, default 0): the pure rules of the manager's DUNGEON groups
# (DungeonGroupPolicy.h; no game header). The game side is pinned by
# t/contracts.d/t34_dungeon_groups_source_contract_tests.cmake.
add_executable(dungeon_group_policy_tests
  "${PB_MODULE_DIR}/t/dungeon_group_policy_tests.cpp")

target_include_directories(dungeon_group_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(dungeon_group_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME dungeon_group_policy
  COMMAND dungeon_group_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 6 T30-1 (AiPlayerbot.BotGroups.Manager.Types, default 0): the directive engine of the group manager
# (GroupDirectivePolicy.h; no game header). The game side is pinned by
# t/contracts.d/a3s6_t30_directives_source_contract_tests.cmake.
add_executable(group_directive_policy_tests
  "${PB_MODULE_DIR}/t/group_directive_policy_tests.cpp")

target_include_directories(group_directive_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

# The read view's mutex (std::mutex).
target_link_libraries(group_directive_policy_tests PRIVATE Threads::Threads)

set_target_properties(group_directive_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_directive_policy
  COMMAND group_directive_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3-GERUEST-L60 7.2.11 (AiPlayerbot.BotGroups.Manager.StatusSeconds, default 0): the pure rules of the manager inbox
# (ManagerInboxPolicy.h; no game header). The game side is pinned by
# t/contracts.d/a3s6_manager_inbox_source_contract_tests.cmake.
add_executable(manager_inbox_policy_tests
  "${PB_MODULE_DIR}/t/manager_inbox_policy_tests.cpp")

target_include_directories(manager_inbox_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(manager_inbox_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME manager_inbox_policy
  COMMAND manager_inbox_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 6 T33-0 (AiPlayerbot.BotGroups.Manager.Gather, default 0; measurement only): the meeting facts and rules
# (GroupGatherPolicy.h) and the meeting shadow (GroupGatherShadow.h; no game header). The game side is pinned by
# t/contracts.d/a3s6_t33_gather_facts_source_contract_tests.cmake.
add_executable(group_gather_policy_tests
  "${PB_MODULE_DIR}/t/group_gather_policy_tests.cpp")

target_include_directories(group_gather_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

# GroupDirectivePolicy.h (the registry types) holds the read view's mutex (std::mutex).
target_link_libraries(group_gather_policy_tests PRIVATE Threads::Threads)

set_target_properties(group_gather_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME group_gather_policy
  COMMAND group_gather_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 (ADR-0041 + amendment 2026-11-06, OB-00 06.11.2026; AiPlayerbot.Supervisor): the pure rules of the supervisor and
# the planner scaffold (SupervisorPolicy.h, PlannerPolicy.h; no game header). The game side is pinned by
# t/contracts.d/a3s3_supervisor_scaffold_source_contract_tests.cmake.
add_executable(supervisor_policy_tests
  "${PB_MODULE_DIR}/t/supervisor_policy_tests.cpp")

target_include_directories(supervisor_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(supervisor_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME supervisor_policy
  COMMAND supervisor_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3, mailbox pair (agreed with CLI-GRP 09.11.2026): the pure rules of the supervisor's mailbox (SupervisorMailPolicy.h; no
# game header). The game side is pinned by t/contracts.d/a3s3_supervisor_mailbox_source_contract_tests.cmake.
add_executable(supervisor_mail_policy_tests
  "${PB_MODULE_DIR}/t/supervisor_mail_policy_tests.cpp")

target_include_directories(supervisor_mail_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(supervisor_mail_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME supervisor_mail_policy
  COMMAND supervisor_mail_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 T02-GROUP (AiPlayerbot.Supervisor.Arbiter = 2, BotGroups.Manager.Types > 0; default 0): the pure rules of the bot side
# of the group manager (SupervisorGroupPolicy.h; no game header). The game side is pinned by
# t/contracts.d/a3s3_supervisor_group_source_contract_tests.cmake.
add_executable(supervisor_group_policy_tests
  "${PB_MODULE_DIR}/t/supervisor_group_policy_tests.cpp")

target_include_directories(supervisor_group_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

# GroupDirectivePolicy.h (included for the directive bits) holds the read view's mutex (std::mutex).
target_link_libraries(supervisor_group_policy_tests PRIVATE Threads::Threads)

set_target_properties(supervisor_group_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME supervisor_group_policy
  COMMAND supervisor_group_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 2 quest book core QB-K (QuestBookPolicy.h, AiPlayerbot.QuestBook); source contract in t/contracts.d.
add_executable(questbook_policy_tests
  "${PB_MODULE_DIR}/t/questbook_policy_tests.cpp")

target_include_directories(questbook_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(questbook_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME questbook_policy
  COMMAND questbook_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 2 quest book source choice and order QB-S (QuestSourcePolicy.h, AiPlayerbot.QuestBook.SourceChoice).
add_executable(questsource_policy_tests
  "${PB_MODULE_DIR}/t/questsource_policy_tests.cpp")

target_include_directories(questsource_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(questsource_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME questsource_policy
  COMMAND questsource_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 2 quest book bundle scoring QB-B (QuestBundlePolicy.h, AiPlayerbot.QuestBook.Bundle).
add_executable(questbundle_policy_tests
  "${PB_MODULE_DIR}/t/questbundle_policy_tests.cpp")

target_include_directories(questbundle_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(questbundle_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME questbundle_policy
  COMMAND questbundle_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 2 H5 need per open objective + quest item use by need (QuestNeedPolicy.h, AiPlayerbot.QuestBook.NeedPerObjective).
add_executable(questneed_policy_tests
  "${PB_MODULE_DIR}/t/questneed_policy_tests.cpp")

target_include_directories(questneed_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(questneed_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME questneed_policy
  COMMAND questneed_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_executable(planner_policy_tests
  "${PB_MODULE_DIR}/t/planner_policy_tests.cpp")

target_include_directories(planner_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(planner_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME planner_policy
  COMMAND planner_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 planner P-1 (AiPlayerbot.Planner.BandTable, default ""): the pure rules of the band table (BandTablePolicy.h).
add_executable(band_table_policy_tests
  "${PB_MODULE_DIR}/t/band_table_policy_tests.cpp")

target_include_directories(band_table_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(band_table_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME band_table_policy
  COMMAND band_table_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 planner P-2a (AiPlayerbot.Planner, default 0): the pure rules of the planner in the supervisor tick (PlannerShadowPolicy.h).
add_executable(planner_shadow_policy_tests
  "${PB_MODULE_DIR}/t/planner_shadow_policy_tests.cpp")

target_include_directories(planner_shadow_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot"
  "${PB_MODULE_DIR}/src")   # P-2b: PlannerShadow.h (the reward note, the complete marks) includes "playerbot/..."

set_target_properties(planner_shadow_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME planner_shadow_policy
  COMMAND planner_shadow_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 planner S5 (twow-repo#726; AiPlayerbot.Planner.TimeTrace, default 0): the [PlanTime] line (PlannerTimePolicy.h).
add_executable(planner_time_policy_tests
  "${PB_MODULE_DIR}/t/planner_time_policy_tests.cpp")

target_include_directories(planner_time_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(planner_time_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME planner_time_policy
  COMMAND planner_time_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 planner S5 F1 (twow-repo#726, F1-ENTWURF-v0.2; AiPlayerbot.Planner.GiverPrefilter, default 0): the giver prefilter's
# minimum, portal term, radius edge and verify line (GiverPrefilterPolicy.h); source contract in t/contracts.d.
add_executable(giver_prefilter_policy_tests
  "${PB_MODULE_DIR}/t/giver_prefilter_policy_tests.cpp")

target_include_directories(giver_prefilter_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(giver_prefilter_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME giver_prefilter_policy
  COMMAND giver_prefilter_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 planner S5 F1-IX (twow-repo#726, IX-ENTWURF-v0.2; AiPlayerbot.Planner.GiverIndex, default 0): the giver index's bucket
# function, axes, superset (radius 300 / 1500 / 20000), wide list, dedupe and verify line (GiverIndexPolicy.h); source contract in
# t/contracts.d.
add_executable(giver_index_policy_tests
  "${PB_MODULE_DIR}/t/giver_index_policy_tests.cpp")

target_include_directories(giver_index_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(giver_index_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME giver_index_policy
  COMMAND giver_index_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 3 planner PLAN-COST-01 C1 (twow-repo#776; AiPlayerbot.Planner.QuestFetchByKey, default 0): the fetch by key returns the
# same lists in the same order as the key walk on synthetic purpose maps (0 / 1 / 2 / many asked quests, absent and repeated ids,
# several purposes), refuses the other call shapes, and sees a stale walk order (QuestFetchKeyPolicy.h); source contract in
# t/contracts.d.
add_executable(quest_fetch_key_policy_tests
  "${PB_MODULE_DIR}/t/quest_fetch_key_policy_tests.cpp")

target_include_directories(quest_fetch_key_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_fetch_key_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_fetch_key_policy
  COMMAND quest_fetch_key_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 R9 / R2 producer, pair R9-1 (R9-REPLAN-INTERFACE v5): the pure progress meter (ReplanPolicy.h); the planner tick calls it
# since R9-2.
add_executable(replan_policy_tests
  "${PB_MODULE_DIR}/t/replan_policy_tests.cpp")

target_include_directories(replan_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(replan_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME replan_policy
  COMMAND replan_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 R9 / R2 wiring pair R9-2 (twow-repo#575, AiPlayerbot.Replan / Replan.Shadow): the pure rules between the planner tick and the
# meter (ReplanWirePolicy.h: relocation latch, sample clock, switch and scope, sink view); the wiring is pinned in
# t/contracts.d/r9_replan_wiring_source_contract_tests.cmake.
add_executable(replan_wire_policy_tests
  "${PB_MODULE_DIR}/t/replan_wire_policy_tests.cpp")

target_include_directories(replan_wire_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(replan_wire_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME replan_wire_policy
  COMMAND replan_wire_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #628: ad-hoc groups form and leave on the world thread (AdHoc.WorldThread).
add_test(NAME adhoc_group_world_thread_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/adhoc_group_world_thread_source_contract_tests.cmake")

# #391: roster login waves after an L1 reset.
add_executable(login_wave_policy_tests
  "${PB_MODULE_DIR}/t/login_wave_policy_tests.cpp")

target_include_directories(login_wave_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(login_wave_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME login_wave_policy
  COMMAND login_wave_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME login_wave_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/login_wave_source_contract_tests.cmake")

# twow-repo#363: roster bots buy vendor gear upgrades up to a level cap.
add_executable(vendor_gear_policy_tests
  "${PB_MODULE_DIR}/t/vendor_gear_policy_tests.cpp")

target_include_directories(vendor_gear_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(vendor_gear_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME vendor_gear_policy
  COMMAND vendor_gear_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME vendor_gear_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/vendor_gear_source_contract_tests.cmake")

# OB-10 26.10.2026: smart destroy (grey only) keeps one stack per item id - no use after free.
add_executable(destroy_item_policy_tests
  "${PB_MODULE_DIR}/t/destroy_item_policy_tests.cpp")

target_include_directories(destroy_item_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(destroy_item_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME destroy_item_policy
  COMMAND destroy_item_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# OB-10 train 6: capped ammo / thrown weapon stock (142 Crude Throwing Axes).
add_executable(ammo_stock_policy_tests
  "${PB_MODULE_DIR}/t/ammo_stock_policy_tests.cpp")

target_include_directories(ammo_stock_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(ammo_stock_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME ammo_stock_policy
  COMMAND ammo_stock_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME ammo_stock_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/ammo_stock_source_contract_tests.cmake")

# twow-repo#333 T24 POTFIX (AiPlayerbot.PotionFind.BySpell, bug fix): subclass-0 potions by spell (PotionFindPolicy.h);
# source contract in t/contracts.d.
add_executable(potion_find_policy_tests
  "${PB_MODULE_DIR}/t/potion_find_policy_tests.cpp")

target_include_directories(potion_find_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(potion_find_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME potion_find_policy
  COMMAND potion_find_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#295: riding in four stages - bots train riding and buy their mounts with
# gold like players (mount budget, vendor trip, mount choice, travel budget). The rules
# are the core's FunserverRidingStages.h, hence the core's src/game on the path.
add_executable(riding_stages_bot_policy_tests
  "${PB_MODULE_DIR}/t/riding_stages_bot_policy_tests.cpp")

target_include_directories(riding_stages_bot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot"
  "${TW_CORE_ROOT}/src/game")

set_target_properties(riding_stages_bot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME riding_stages_bot_policy
  COMMAND riding_stages_bot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME riding_stages_bot_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/riding_stages_bot_source_contract_tests.cmake")

add_test(NAME persistent_roster_starter_outfit_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/persistent_roster_starter_outfit_source_contract_tests.cmake")

add_test(NAME persistent_roster_talent_spec_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/persistent_roster_talent_spec_source_contract_tests.cmake")

# Explicit player-requested catch-up is deliberately a narrow Core plus
# PlayerBot boundary. This source-level regression locks the exact live
# validator and action path without requiring a world database or a server.
add_test(NAME quest_catchup_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    "-DTW_CORE_ROOT=${TW_CORE_ROOT}"
    -P "${PB_MODULE_DIR}/t/quest_catchup_source_contract_tests.cmake")

# #340 owner 26.11.2026: catch-up share window - up to 8 below the master, above him
# while the quest is not grey for the bot (grey edge from GM check 3).
add_executable(catchup_level_policy_tests
  "${PB_MODULE_DIR}/t/catchup_level_policy_tests.cpp")

target_include_directories(catchup_level_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(catchup_level_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME catchup_level_policy
  COMMAND catchup_level_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #379: the factory's race/class allow-list (incl. dwarf shaman, undead paladin),
# backed by playercreateinfo data, and a group fill that asks the factory.
add_test(NAME race_class_availability_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    "-DTW_CORE_ROOT=${TW_CORE_ROOT}"
    -P "${PB_MODULE_DIR}/t/race_class_availability_source_contract_tests.cmake")

# #275: `talk N` runs exactly the displayed gossip option (innkeeper bind via
# the client's Core handler) and never falls back to another option.
add_test(NAME gossip_select_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    "-DTW_CORE_ROOT=${TW_CORE_ROOT}"
    -P "${PB_MODULE_DIR}/t/gossip_select_source_contract_tests.cmake")

# #290 (owner 2026-09-26): every quest sharable behind a key; a roster bot
# admitted by the catch-up gets no "not eligible" first.
add_test(NAME quest_share_all_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    "-DTW_CORE_ROOT=${TW_CORE_ROOT}"
    -P "${PB_MODULE_DIR}/t/quest_share_all_source_contract_tests.cmake")

add_executable(bot_dialogue_policy_tests
  "${PB_MODULE_DIR}/t/bot_dialogue_policy_tests.cpp")

target_include_directories(bot_dialogue_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(bot_dialogue_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_dialogue_policy
  COMMAND bot_dialogue_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# --------------------------------------------------------------------------
# world_thread_command_queue_tests -- the unit suite for the hand-off that
# keeps PlayerbotCommandServer connection threads out of the world's object
# graph (twow-repo issue #202). Same hand-rolled-assertion shape as the two
# suites above: a plain main() returning non-zero on failure, no gtest, no
# database, no OpenSSL.
#
# Two translation units and no stubs directory, which is the whole point of
# the design: WorldThreadCommandQueue.{h,cpp} name no game header and no
# playerbot header, so they compile standalone with src/playerbot on the path
# and nothing of the bot tree behind them. If a future edit reaches for a
# Player* or a PlayerbotAI* in there, this target stops building -- which is
# exactly the guard wanted, because that pointer is the bug.
# --------------------------------------------------------------------------

add_executable(world_thread_command_queue_tests
  "${PB_MODULE_DIR}/t/world_thread_command_queue_tests.cpp"
  "${PB_MODULE_DIR}/src/playerbot/WorldThreadCommandQueue.cpp")

target_include_directories(world_thread_command_queue_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

# std::thread and std::promise. Unlike the other unit suites this one starts
# threads, and on GCC/libstdc++ that needs -pthread at both compile and link
# time or std::thread's constructor throws system_error at runtime. The two
# suites above link no threading library because they start no threads.
find_package(Threads REQUIRED)
target_link_libraries(world_thread_command_queue_tests PRIVATE Threads::Threads)

set_target_properties(world_thread_command_queue_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME world_thread_command_queue
  COMMAND world_thread_command_queue_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# Bot dialogue replies are generated asynchronously but delivered on the
# bot's world-thread tick. Random-bot sessions have no socket, so feeding a
# generated CMSG_MESSAGECHAT into WorldSession::_recvQueue silently strands
# it behind CanProcessPackets(). Keep the direct chat-handler dispatch and
# the non-chat QueuePacket fallback explicit.
add_test(NAME bot_dialogue_delivery_source_contract
  COMMAND ${CMAKE_COMMAND}
    -DPLAYERBOT_AI_SOURCE=${PB_MODULE_DIR}/src/playerbot/PlayerbotAI.cpp
    -P ${PB_MODULE_DIR}/t/bot_dialogue_delivery_source_contract_tests.cmake)

# --------------------------------------------------------------------------
# persistent_active_roster_database_tests -- the same serialiser against a
# live MariaDB. Opt-in: it needs a running database, so it is not part of a
# plain testing build.
# --------------------------------------------------------------------------

if(BUILD_PERSISTENT_ROSTER_ADAPTER_TESTS)

add_executable(persistent_active_roster_database_tests
  "${PB_MODULE_DIR}/t/persistent_active_roster_database_tests.cpp"
  "${PB_MODULE_DIR}/src/playerbot/PersistentActiveRoster.cpp"
  "${PB_MODULE_DIR}/src/playerbot/PersistentActiveRosterDatabase.cpp")

target_include_directories(persistent_active_roster_database_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot"
  "${TW_CORE_ROOT}/src/shared"
  "${TW_CORE_ROOT}/src/framework"
  "${TW_CORE_BINARY_ROOT}/src/shared"
  "${CMAKE_BINARY_DIR}"
  ${ACE_INCLUDE_DIR}
  ${MYSQL_INCLUDE_DIR}
  ${OPENSSL_INCLUDE_DIR})

# The bundled Windows headers must not be on the include path elsewhere: they
# shadow the system OpenSSL and MySQL headers that ${OPENSSL_INCLUDE_DIR} and
# ${MYSQL_INCLUDE_DIR} already point at.
if(WIN32)
  target_include_directories(persistent_active_roster_database_tests PRIVATE
    "${TW_CORE_ROOT}/dep/include-windows"
    "${TW_CORE_ROOT}/dep/windows/include")
endif()

target_compile_definitions(persistent_active_roster_database_tests PRIVATE
  ROSTER_DATABASE_INJECTED_ONLY)

target_link_libraries(persistent_active_roster_database_tests PRIVATE
  shared
  framework
  ${ACE_LIBRARIES})

if(WIN32)
  # Separate debug/release import libraries are a Windows arrangement.
  # Elsewhere MYSQL_DEBUG_LIBRARY and OPENSSL_DEBUG_LIBRARIES are empty, and a
  # `debug` keyword followed by nothing is a hard CMake error:
  #   The "debug" argument must be followed by a library.
  target_link_libraries(persistent_active_roster_database_tests PRIVATE
    optimized ${MYSQL_LIBRARY}
    optimized ${OPENSSL_LIBRARIES}
    debug ${MYSQL_DEBUG_LIBRARY}
    debug ${OPENSSL_DEBUG_LIBRARIES}
    ws2_32)
else()
  # libcrypto by name, for the same reason the unit suite above needs it.
  # Linking `shared` does not reliably drag it in: with --as-needed (the
  # default on Debian/Ubuntu) a static library contributes nothing the final
  # link has not already asked for.
  target_link_libraries(persistent_active_roster_database_tests PRIVATE
    ${MYSQL_LIBRARY}
    ${OPENSSL_LIBRARIES}
    ${TW_OPENSSL_CRYPTO_LIBRARY})
endif()

set_target_properties(persistent_active_roster_database_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/adapter-bin")

endif()

# --------------------------------------------------------------------------
# playerbot_event_store_database_tests -- the event-store contract against a
# live MariaDB: 4000 queued writes to one row, 6400 across 64 rows, one precise
# delete, and InnoDB's deadlock counter checked before and after. Opt-in behind
# its own option for the same reason the roster adapter suite is: a plain
# BUILD_TESTING build must never require a running database.
#
# Separate from BUILD_PERSISTENT_ROSTER_ADAPTER_TESTS on purpose. The two
# suites need different schemas -- the roster one needs the roster migration,
# this one needs ai_playerbot_random_bots with a UNIQUE key over
# (owner, bot, event) -- so a CI job can enable one without being forced to
# provision the other. See the SCHEMA PRECONDITION note at the top of
# t/playerbot_event_store_database_tests.cpp: core's shipped schema declares
# that index NON-unique, and the suite refuses to run rather than reporting a
# meaningless failure.
#
# Its connection string arrives on argv, exactly as the roster adapter suite's
# does, which is why neither is registered with add_test(): ctest has no way to
# pass a disposable port to an add_test() command without baking it into the
# CMake cache. Both land in adapter-bin/ for a CI step to invoke directly.
# --------------------------------------------------------------------------

if(BUILD_PLAYERBOT_EVENT_STORE_ADAPTER_TESTS)

add_executable(playerbot_event_store_database_tests
  "${PB_MODULE_DIR}/t/playerbot_event_store_database_tests.cpp")

# t/stubs first, and no ${PB_MODULE_DIR}/src -- the same arrangement as the
# contract suite above, and for the same reason.
target_include_directories(playerbot_event_store_database_tests PRIVATE
  "${PB_MODULE_DIR}/t/stubs"
  "${PB_MODULE_DIR}/src/playerbot"
  "${TW_CORE_ROOT}/src/shared"
  "${TW_CORE_ROOT}/src/framework"
  "${TW_CORE_BINARY_ROOT}/src/shared"
  "${CMAKE_BINARY_DIR}"
  ${ACE_INCLUDE_DIR}
  ${MYSQL_INCLUDE_DIR}
  ${OPENSSL_INCLUDE_DIR})

# The bundled Windows headers must not be on the include path elsewhere: they
# shadow the system OpenSSL and MySQL headers that ${OPENSSL_INCLUDE_DIR} and
# ${MYSQL_INCLUDE_DIR} already point at.
if(WIN32)
  target_include_directories(playerbot_event_store_database_tests PRIVATE
    "${TW_CORE_ROOT}/dep/include-windows"
    "${TW_CORE_ROOT}/dep/windows/include")
endif()

target_link_libraries(playerbot_event_store_database_tests PRIVATE
  shared
  framework
  ${ACE_LIBRARIES})

if(WIN32)
  # Separate debug/release import libraries are a Windows arrangement.
  # Elsewhere MYSQL_DEBUG_LIBRARY and OPENSSL_DEBUG_LIBRARIES are empty, and a
  # `debug` keyword followed by nothing is a hard CMake error:
  #   The "debug" argument must be followed by a library.
  target_link_libraries(playerbot_event_store_database_tests PRIVATE
    optimized ${MYSQL_LIBRARY}
    optimized ${OPENSSL_LIBRARIES}
    debug ${MYSQL_DEBUG_LIBRARY}
    debug ${OPENSSL_DEBUG_LIBRARIES}
    ws2_32)
else()
  # libcrypto by name, for the same reason the two suites above need it:
  # `shared` calls into it, and with --as-needed a static library contributes
  # nothing the final link has not already asked for.
  target_link_libraries(playerbot_event_store_database_tests PRIVATE
    ${MYSQL_LIBRARY}
    ${OPENSSL_LIBRARIES}
    ${TW_OPENSSL_CRYPTO_LIBRARY})
endif()

set_target_properties(playerbot_event_store_database_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/adapter-bin")

endif()

# twow-repo#290: the BotMenu client addon (addon/BotMenu-1.12). The contract
# checks every menu command against the chat triggers and the 1.12 Lua 5.0
# rules; the harness runs the addon against stand-ins of the 1.12 menu API
# where a Lua interpreter is available (not part of the CI image).
add_test(NAME botmenu_addon_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/botmenu_addon_contract_tests.cmake")

find_program(TW_LUA_EXECUTABLE NAMES lua5.1 lua5.0 lua)
if(TW_LUA_EXECUTABLE)
  add_test(NAME botmenu_addon_harness
    COMMAND "${TW_LUA_EXECUTABLE}" "${PB_MODULE_DIR}/t/botmenu_addon_harness.lua"
      "${PB_MODULE_DIR}/addon/BotMenu-1.12")
endif()

# --------------------------------------------------------------------------
# perfmon_collection / perfmon_init_reachable -- does the bot performance
# monitor actually collect anything?
#
# It did not. `.perfmon toggle` reported "Performance monitor enabled" and
# `.perfmon tick` then printed nothing, because PerformanceMonitor::Init() is the
# only writer of mapsData, start() returns nullptr for an unregistered
# (mapId, instanceId), and the single call to Init() sat near the bottom of
# RandomPlayerbotMgr::UpdateAIInternal -- below the randomBotAutologin/enabled
# gate and below both returns of the persistent-roster branch. On a persistent
# roster the call was unreachable and the instrument was inert. The platform's
# tick-latency roster gate depends on this monitor, so a dead monitor is a dead
# safety net.
#
# Two suites, because the bug had two halves and neither test catches the other:
#
#   perfmon_collection      the collector's contract: no bucket means no
#                           collection, a bucket plus a probe means a real
#                           elapsed time comes out and a report is printed.
#                           Compiles the REAL PerformanceMonitor.cpp.
#   perfmon_init_reachable  the call site: Init() is reached before the first
#                           return of RandomPlayerbotMgr::UpdateAIInternal, and
#                           the map-less (0, 0) bucket is registered explicitly.
#
# The relocated copy below is the awkward part, and it is not avoidable. A
# quote-include is searched in the directory of the file containing the directive
# before any -I path, so while PerformanceMonitor.cpp sits next to the real
# playerbot.h, `#include "playerbot.h"` finds that -- and the real one is
# Spell.h, World.h, ObjectMgr.h, Chat.h and the whole game library behind them.
# configure_file(COPYONLY) puts the unmodified .cpp somewhere with no sibling
# headers, where t/stubs-perfmon is the only candidate, and re-runs CMake when
# the original changes. The translation unit compiled is still the shipping one,
# byte for byte; only its neighbours change.
# --------------------------------------------------------------------------

find_package(Threads REQUIRED)

configure_file(
  "${PB_MODULE_DIR}/src/playerbot/PerformanceMonitor.cpp"
  "${CMAKE_BINARY_DIR}/perfmon-test-src/PerformanceMonitor.cpp"
  COPYONLY)

add_executable(perfmon_collection_tests
  "${PB_MODULE_DIR}/t/perfmon_collection_tests.cpp"
  "${CMAKE_BINARY_DIR}/perfmon-test-src/PerformanceMonitor.cpp")

# t/stubs-perfmon FIRST, and no ${PB_MODULE_DIR}/src: the same arrangement the
# event-store suites use with t/stubs, for the same reason. src/playerbot is on
# the path because the header under test, PerformanceMonitor.h, is the real one.
target_include_directories(perfmon_collection_tests PRIVATE
  "${PB_MODULE_DIR}/t/stubs-perfmon"
  "${PB_MODULE_DIR}/src/playerbot")

# The vendor's three feature macros, as mod-playerbots.cmake sets them on the
# module target. CMANGOS is load-bearing here and not cosmetic:
# PerformanceMonitorOperation declares its `started` timestamp under
# `#ifdef CMANGOS` while the constructor assigns it unconditionally, so without
# the macro the real .cpp does not compile.
target_compile_definitions(perfmon_collection_tests PRIVATE
  CMANGOS MANGOSBOT_ZERO ENABLE_PLAYERBOTS)

# The suite holds probes open with std::this_thread::sleep_for, because the
# monitor records whole milliseconds and drops a zero-length measurement.
target_link_libraries(perfmon_collection_tests PRIVATE Threads::Threads)

set_target_properties(perfmon_collection_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME perfmon_collection
  COMMAND perfmon_collection_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME perfmon_init_reachable
  COMMAND "${Python3_EXECUTABLE}"
    "${PB_MODULE_DIR}/t/perfmon_init_reachable_tests.py"
    --module-dir "${PB_MODULE_DIR}")

set_tests_properties(perfmon_init_reachable PROPERTIES
  ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")

# Hotfix 8.13 (twow-repo#497, #474): transport stall on cross-map quest routes; self-given cast
# errors only logged, craft "started" only after the cast began.
add_executable(transport_stall_policy_tests
  "${PB_MODULE_DIR}/t/transport_stall_policy_tests.cpp")

target_include_directories(transport_stall_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(transport_stall_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME transport_stall_policy
  COMMAND transport_stall_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME hotfix813_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/hotfix813_source_contract_tests.cmake")

# twow-repo#541: [WorldBots] per-minute world-thread cost of the bot manager (pure window + hooks).
add_executable(world_bots_trace_policy_tests
  "${PB_MODULE_DIR}/t/world_bots_trace_policy_tests.cpp")

target_include_directories(world_bots_trace_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(world_bots_trace_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME world_bots_trace_policy
  COMMAND world_bots_trace_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME world_bots_trace_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/world_bots_trace_source_contract_tests.cmake")

# twow-repo#597 (TICK-01): [BotUpdateSlow] tick=/region= (AiPlayerbot.BotUpdateTraceTick) and [WorldBots]
# hook_ms=/remote_ms=/ahbot_ms=/dungeonclear_ms= (AiPlayerbot.WorldBotsHookTrace), both default 0.
add_executable(tick_diag_597_tests
  "${PB_MODULE_DIR}/t/tick_diag_597_tests.cpp")

target_include_directories(tick_diag_597_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(tick_diag_597_tests PRIVATE Threads::Threads)

set_target_properties(tick_diag_597_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tick_diag_597
  COMMAND tick_diag_597_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tick_diag_597_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DDC_SOURCE_FILE=${PB_MODULE_DIR}/../mod-dungeon-clear/src/DungeonClearModule.cpp"
    -P "${PB_MODULE_DIR}/t/tick_diag_597_source_contract_tests.cmake")

# twow-repo#541/#551: rndbot park / unpark (inn of the own faction and level band, verified bind,
# reduced AI tick).
add_executable(park_policy_tests
  "${PB_MODULE_DIR}/t/park_policy_tests.cpp")

target_include_directories(park_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(park_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME park_policy
  COMMAND park_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME park_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/park_source_contract_tests.cmake")

# twow-repo#541 (deep dive R1): choose rpg target builds its rpg trigger list once per call.
add_test(NAME rpg_target_cache_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/rpg_target_cache_source_contract_tests.cmake")

# twow-repo#563: packets for a bot are queued (any thread) and handled in its own UpdateAI;
# ListSpellsAction's shared tables are filled once.
add_executable(bot_packet_inbox_tests
  "${PB_MODULE_DIR}/t/bot_packet_inbox_tests.cpp")

target_include_directories(bot_packet_inbox_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(bot_packet_inbox_tests PRIVATE Threads::Threads)

set_target_properties(bot_packet_inbox_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_packet_inbox
  COMMAND bot_packet_inbox_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cross_thread_bot_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/cross_thread_bot_source_contract_tests.cmake")

# twow-repo#541: [BotUpdate] - distribution of PlayerbotAI::UpdateAI wall time (AiPlayerbot.BotUpdateTrace).
add_executable(bot_update_trace_tests
  "${PB_MODULE_DIR}/t/bot_update_trace_tests.cpp")

target_include_directories(bot_update_trace_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(bot_update_trace_tests PRIVATE Threads::Threads)

set_target_properties(bot_update_trace_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_update_trace
  COMMAND bot_update_trace_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_update_trace_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bot_update_trace_source_contract_tests.cmake")

# BOT-COST-01 (twow-repo#808, AiPlayerbot.BotCostTrace, default 0): the per-bot cost record, the bucket table, the loop counter,
# the sampling rotation, the bounded top list and the lines (BotCostPolicy.h). The source contract self-registers (contracts.d).
add_executable(bot_cost_policy_tests
  "${PB_MODULE_DIR}/t/bot_cost_policy_tests.cpp")

target_include_directories(bot_cost_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(bot_cost_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_cost_policy
  COMMAND bot_cost_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#697 (BOT-05b, HARM): another bot's AI is read only on the same Map object; negative probe inside.
add_test(NAME same_map_guard_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/same_map_guard_source_contract_tests.cmake")

# twow-repo#563 (HARM): HandleCommand queues do/reset/logout cancel; the bot thread runs them.
add_test(NAME chat_directive_queue_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/chat_directive_queue_source_contract_tests.cmake")

# twow-repo#563 part 2 (HARM): the queued command keeps the owner as ObjectGuid; wait/logout/queue-walk run on the bot thread; negative probe inside.
add_test(NAME chat_command_owner_guid_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/chat_command_owner_guid_source_contract_tests.cmake")

# twow-repo#563 part 3 (HARM): HandleCommand only handles the text; security check, chat filter and dispatch run on the bot thread; negative probe inside.
add_test(NAME chat_handler_bot_thread_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/chat_handler_bot_thread_source_contract_tests.cmake")

# twow-repo#601 S2 diagnostic: [GrindPick] grind-target sources (BotUpdateTrace).
add_executable(grind_pick_policy_tests
  "${PB_MODULE_DIR}/t/grind_pick_policy_tests.cpp")

target_include_directories(grind_pick_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(grind_pick_policy_tests PRIVATE Threads::Threads)

set_target_properties(grind_pick_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_pick_policy
  COMMAND grind_pick_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_pick_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_pick_source_contract_tests.cmake")

# twow-repo#784: CleanQuestLogAction's quest counter (no wrap when a failed quest is dropped).
add_executable(quest_log_count_policy_tests
  "${PB_MODULE_DIR}/t/quest_log_count_policy_tests.cpp")

target_include_directories(quest_log_count_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_log_count_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_log_count_policy
  COMMAND quest_log_count_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_log_count_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_log_count_source_contract_tests.cmake")

# twow-repo#602 ROT-01 #2 (AiPlayerbot.Grind.NeighbourAware, default 0; 3 = shadow only): the stage-2 grind pick of solo free bots
# prefers a candidate with fewer neighbours that would join the fight (assist, on sight, AGGRO_TOGETHER group, call for help).
add_executable(grind_neighbour_policy_tests
  "${PB_MODULE_DIR}/t/grind_neighbour_policy_tests.cpp")

target_include_directories(grind_neighbour_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(grind_neighbour_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_neighbour_policy
  COMMAND grind_neighbour_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_neighbour_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_neighbour_source_contract_tests.cmake")

# AiPlayerbot.Grind.CrowdPenalty (default 0): the crowded-candidate penalty of the grind pick is added, not assigned.
add_executable(grind_crowd_policy_tests
  "${PB_MODULE_DIR}/t/grind_crowd_policy_tests.cpp")

target_include_directories(grind_crowd_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(grind_crowd_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_crowd_policy
  COMMAND grind_crowd_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_crowd_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_crowd_source_contract_tests.cmake")

# twow-repo#656 BOT-PULL-01-L1 (AiPlayerbot.Grind.SafePull, default 0; 2 cohort B, 3 cohort A, 4 = shadow only; #653 lever 1): the stage-2 grind pick of
# solo free bots orders its candidates by the creatures that would join the fight at the target, the fight spot or on the approach.
add_executable(grind_safe_pull_policy_tests
  "${PB_MODULE_DIR}/t/grind_safe_pull_policy_tests.cpp")

target_include_directories(grind_safe_pull_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(grind_safe_pull_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_safe_pull_policy
  COMMAND grind_safe_pull_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_safe_pull_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grind_safe_pull_source_contract_tests.cmake")

# twow-repo#726 PULL-SELF (AiPlayerbot.Grind.PullToSelf, default 0; 2 cohort B, 3 cohort A, 4 = shadow only; owner 27.11.2026 via
# OB-00): a warrior's Charge only on an isolated creature, one step back after it, the dungeon pack order counted in shadow, adds per
# pull; plus the CLI-ROT [RotPull] near= suffix behind Rotation.CastTrace. Source contract in t/contracts.d.
add_executable(pull_self_policy_tests
  "${PB_MODULE_DIR}/t/pull_self_policy_tests.cpp")

target_include_directories(pull_self_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(pull_self_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME pull_self_policy
  COMMAND pull_self_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#607 point 1: the (still unassigned) ads strategy asks for the registered "possible adds" trigger.
add_test(NAME possible_adds_trigger_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/possible_adds_trigger_source_contract_tests.cmake")

# twow-repo#563 X5 (AiPlayerbot.ThreadSafeTeleportAck, default 1 since 06.11.2026; CLI-ROT 02.11.2026): a master's bot holder no longer acks the
# near teleport of a bot in world on another thread - the bot's own UpdateAI does (crash 02.11.2026, MotionMaster::DirectClean);
# contract in t/contracts.d.
add_executable(teleport_ack_thread_policy_tests
  "${PB_MODULE_DIR}/t/teleport_ack_thread_policy_tests.cpp")

target_include_directories(teleport_ack_thread_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(teleport_ack_thread_policy_tests PRIVATE Threads::Threads)

set_target_properties(teleport_ack_thread_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME teleport_ack_thread_policy
  COMMAND teleport_ack_thread_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 (AiPlayerbot.Rotation.KnownSpellNodes, default 0; owner 04.11.2026): a trigger node whose every handler
# is an unknown spell without alternatives is not checked; contract in t/contracts.d.
add_executable(known_spell_nodes_policy_tests
  "${PB_MODULE_DIR}/t/known_spell_nodes_policy_tests.cpp")

target_include_directories(known_spell_nodes_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(known_spell_nodes_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME known_spell_nodes_policy
  COMMAND known_spell_nodes_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3 step 5 (ADR-0041; OB-00 07.11.2026): the combat rule, pure parts (CombatRulePolicy.h; part HealerStart, default 0);
# contract in t/contracts.d.
add_executable(combat_rule_policy_tests
  "${PB_MODULE_DIR}/t/combat_rule_policy_tests.cpp")

target_include_directories(combat_rule_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(combat_rule_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME combat_rule_policy
  COMMAND combat_rule_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# CLI-Deep 05911ee7 (OB-10 go 05.12.2026): feral stealth idle drop, pure parts (FeralStealthIdlePolicy.h); contract in t/contracts.d.
add_executable(feral_stealth_idle_policy_tests
  "${PB_MODULE_DIR}/t/feral_stealth_idle_policy_tests.cpp")
target_include_directories(feral_stealth_idle_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")
set_target_properties(feral_stealth_idle_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME feral_stealth_idle_policy
  COMMAND feral_stealth_idle_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 (design v0.4 after the OB-10 review 05.12.2026): Arcane Power mana guard, pure parts (ArcanePowerGuardPolicy.h);
# contract in t/contracts.d.
add_executable(arcane_power_guard_policy_tests
  "${PB_MODULE_DIR}/t/arcane_power_guard_policy_tests.cpp")
target_include_directories(arcane_power_guard_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")
set_target_properties(arcane_power_guard_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME arcane_power_guard_policy
  COMMAND arcane_power_guard_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 B1/B2 (design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 §4): mage/warlock trigger fixes, pure parts
# (MageWarlockTriggerFixPolicy.h); contract in t/contracts.d.
add_executable(mage_warlock_trigger_fix_policy_tests
  "${PB_MODULE_DIR}/t/mage_warlock_trigger_fix_policy_tests.cpp")
target_include_directories(mage_warlock_trigger_fix_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")
set_target_properties(mage_warlock_trigger_fix_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME mage_warlock_trigger_fix_policy
  COMMAND mage_warlock_trigger_fix_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 U2 retest (AiPlayerbot.Rotation.CastFunnel, OB-10 07.12.2026): per-spell cast funnel, pure parts
# (CastFunnelPolicy.h); contract in t/contracts.d.
add_executable(cast_funnel_policy_tests
  "${PB_MODULE_DIR}/t/cast_funnel_policy_tests.cpp")
target_include_directories(cast_funnel_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")
set_target_properties(cast_funnel_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME cast_funnel_policy
  COMMAND cast_funnel_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 R01 L1 (AiPlayerbot.ActivityTrace, owner decision D1 19.10.2026): [BotActivity] / [BotActivityMin].
add_executable(bot_activity_policy_tests
  "${PB_MODULE_DIR}/t/bot_activity_policy_tests.cpp")

target_include_directories(bot_activity_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(bot_activity_policy_tests PRIVATE Threads::Threads)

set_target_properties(bot_activity_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_activity_policy
  COMMAND bot_activity_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 (AiPlayerbot.ActivityTrace.GrindIdleDetail, OB-00 20.11.2026): the [GrindIdleDetail] cause (GrindIdlePolicy.h);
# source contract in t/contracts.d.
add_executable(grind_idle_policy_tests
  "${PB_MODULE_DIR}/t/grind_idle_policy_tests.cpp")

target_include_directories(grind_idle_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(grind_idle_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grind_idle_policy
  COMMAND grind_idle_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_activity_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bot_activity_source_contract_tests.cmake")

# twow-repo#541: AI delay jitter (AiPlayerbot.AiDelayJitterPct, default 0).
add_executable(ai_jitter_policy_tests
  "${PB_MODULE_DIR}/t/ai_jitter_policy_tests.cpp")

target_include_directories(ai_jitter_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(ai_jitter_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME ai_jitter_policy
  COMMAND ai_jitter_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME ai_jitter_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/ai_jitter_source_contract_tests.cmake")

# twow-repo#541: "check values" without its forced searches (AiPlayerbot.CheckValues.SkipSearches).
add_test(NAME check_values_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/check_values_source_contract_tests.cmake")

# twow-repo#541: "initialize pet" with a static tameable list, cache and cooldown (AiPlayerbot.InitPet.Cache).
add_executable(init_pet_policy_tests
  "${PB_MODULE_DIR}/t/init_pet_policy_tests.cpp")

target_include_directories(init_pet_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(init_pet_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME init_pet_policy
  COMMAND init_pet_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME init_pet_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/init_pet_source_contract_tests.cmake")


# twow-repo#563 (X3a + X3c): per-context lock on the value maps, cross-bot value writes via the inbox.
add_test(NAME x3_context_lock_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/x3_context_lock_source_contract_tests.cmake")

# twow-repo#563 audit A28/A29/A31/A51/A52: shared statics, chat queue, event cache, account lists.
add_test(NAME audit_statics_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/audit_statics_source_contract_tests.cmake")

add_executable(x3_context_lock_tests
  "${PB_MODULE_DIR}/t/x3_context_lock_tests.cpp")

target_include_directories(x3_context_lock_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot"
  "${PB_MODULE_DIR}/src")

target_link_libraries(x3_context_lock_tests PRIVATE Threads::Threads)

set_target_properties(x3_context_lock_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME x3_context_lock
  COMMAND x3_context_lock_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME unknown_name_warning_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/unknown_name_warning_source_contract_tests.cmake")

# twow-repo#541 P2 D0 (AiPlayerbot.Park.CellSourceStats, default 0): continent cells by source, diagnostics only.
add_test(NAME park_cell_source_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/park_cell_source_source_contract_tests.cmake")

# twow-repo#541 P2 D5 (AiPlayerbot.Park.CellSourceKinds, default 0): active non-players by kind, diagnostics only.
add_test(NAME park_cell_source_kinds_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/park_cell_source_kinds_source_contract_tests.cmake")

# twow-repo#541 (audit A01): FleeManager call-local candidate memo (AiPlayerbot.Perf.FleeMemo, default 0).
add_test(NAME flee_memo_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/flee_memo_source_contract_tests.cmake")

# twow-repo#784 (AiPlayerbot.Flee.RingDistance, default 0): the flee candidate lies on its distance ring.
add_executable(flee_ring_policy_tests
  "${PB_MODULE_DIR}/t/flee_ring_policy_tests.cpp")

target_include_directories(flee_ring_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(flee_ring_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME flee_ring_policy
  COMMAND flee_ring_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541 (audit A02): find corpse skips the unused safe revive spot (AiPlayerbot.FindCorpseLazySpot, default 0).
add_test(NAME find_corpse_lazy_spot_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/find_corpse_lazy_spot_source_contract_tests.cmake")

# twow-repo#541 (audit A03): nearest-units values run the pure filter before the LOS raycast (AiPlayerbot.Perf.NearestUnitsAcceptFirst, default 0).
add_test(NAME nearest_units_accept_first_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/nearest_units_accept_first_source_contract_tests.cmake")

# twow-repo#541 (audit A04+A05): add gathering loot fast path (AiPlayerbot.Perf.GatherLootFastPath, default 0).
add_test(NAME gather_loot_fast_path_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/gather_loot_fast_path_source_contract_tests.cmake")

# twow-repo#541 (audit A06): lazy checks in AttackersValue::IsValid (AiPlayerbot.Perf.AttackersLazyChecks, default 0).
add_test(NAME attackers_lazy_checks_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/attackers_lazy_checks_source_contract_tests.cmake")

# twow-repo#541 (audit A08): action node owner cache on the AI tick (AiPlayerbot.Perf.ActionNodeOwnerCache, default 0).
add_test(NAME action_node_owner_cache_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/action_node_owner_cache_source_contract_tests.cmake")

# twow-repo#541 (audit A09): battlemaster cache by const reference (AiPlayerbot.Perf.BgMasterCacheRef, default 0).
add_executable(bg_master_cache_policy_tests
  "${PB_MODULE_DIR}/t/bg_master_cache_policy_tests.cpp")

target_include_directories(bg_master_cache_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(bg_master_cache_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bg_master_cache_policy
  COMMAND bg_master_cache_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bg_master_cache_ref_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bg_master_cache_ref_source_contract_tests.cmake")

# twow-repo#517 stage a: rules of the manager's battleground fill (AiPlayerbot.BG.Enable + AiPlayerbot.BG.PlayerFill).
add_executable(bg_fill_policy_tests
  "${PB_MODULE_DIR}/t/bg_fill_policy_tests.cpp")

target_include_directories(bg_fill_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(bg_fill_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bg_fill_policy
  COMMAND bg_fill_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bg_fill_517_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bg_fill_517_source_contract_tests.cmake")

# twow-repo#517 stage b: pair option, slot release with reservation, bot-only cleanup, R5 leave map id
# (AiPlayerbot.BG.Enable + AiPlayerbot.BG.SlotRelease).
add_test(NAME bg_slot_release_517_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/bg_slot_release_517_source_contract_tests.cmake")

# twow-repo#517 stage c: announced bot-own battlegrounds (AiPlayerbot.BG.Announce, MaxBotBGPerBracket) and the bot-only
# honor rate (AiPlayerbot.BG.BotOnlyHonorRate, core PlayerScript::OnHonorGain).
add_test(NAME bg_announce_517_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/bg_announce_517_source_contract_tests.cmake")

# twow-repo#541 (audit A10): one PlayerTravelInfo per travel choice and keyed destination lookup (AiPlayerbot.Perf.TravelInfoReuse, default 0).
add_test(NAME travel_info_reuse_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/travel_info_reuse_source_contract_tests.cmake")

# twow-repo#541 (audit A11): Engine::LogAction fast path and last-action trail (AiPlayerbot.Perf.LogActionFastPath,
# AiPlayerbot.BotUpdateTraceTailFix; both default 0).
add_executable(action_trail_tests
  "${PB_MODULE_DIR}/t/action_trail_tests.cpp")

target_include_directories(action_trail_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(action_trail_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME action_trail
  COMMAND action_trail_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME log_action_fast_path_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/log_action_fast_path_source_contract_tests.cmake")

# twow-repo#541 (audit A12): exact RED skill pre-check and lazy roster read in "trainable spells"
# (AiPlayerbot.Perf.TrainableSpellsPrecheck, default 0).
add_executable(trainable_spells_precheck_policy_tests
  "${PB_MODULE_DIR}/t/trainable_spells_precheck_policy_tests.cpp")

target_include_directories(trainable_spells_precheck_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(trainable_spells_precheck_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME trainable_spells_precheck_policy
  COMMAND trainable_spells_precheck_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME trainable_spells_precheck_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/trainable_spells_precheck_source_contract_tests.cmake")

# twow-repo#541 (audit A13): racials skip the three nodes without an action in this build
# (AiPlayerbot.Perf.RacialsSkipUnbuildable, default 0; not strictly neutral, see conf.dist).
add_test(NAME racials_skip_unbuildable_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/racials_skip_unbuildable_source_contract_tests.cmake")

# twow-repo#541 (audit A14): ChaseTo skips the hazard path / LOS checks while the hazards list is empty
# (AiPlayerbot.Movement.ChaseSkipHazardPathWhenNoHazards, default 0).
add_test(NAME chase_hazard_skip_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/chase_hazard_skip_source_contract_tests.cmake")

# twow-repo#541 (audit A15): give water / food / item value of a bot without group skips the
# out-of-group scan (AiPlayerbot.Perf.GiveItemGroupOnlyScan, default 0).
add_executable(party_scan_policy_tests
  "${PB_MODULE_DIR}/t/party_scan_policy_tests.cpp")

target_include_directories(party_scan_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(party_scan_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME party_scan_policy
  COMMAND party_scan_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#750 (QuestFeasibility.CraftOnlySkip): craft-only item classification and the held-count rule.
add_executable(quest_craft_only_policy_tests
  "${PB_MODULE_DIR}/t/quest_craft_only_policy_tests.cpp")

target_include_directories(quest_craft_only_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_craft_only_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_craft_only_policy
  COMMAND quest_craft_only_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#742 (AUDIT-L03-6): AllowableClass is a class mask; -1 / all-class masks are not class items, 0 is nobody.
add_executable(class_mask_policy_tests
  "${PB_MODULE_DIR}/t/class_mask_policy_tests.cpp")

target_include_directories(class_mask_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(class_mask_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME class_mask_policy
  COMMAND class_mask_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# AUDIT-L03 B7: trainable spell map bucket key per trainer spell (all trainer types, reqSkill 0).
add_executable(trainer_spell_key_policy_tests
  "${PB_MODULE_DIR}/t/trainer_spell_key_policy_tests.cpp")

target_include_directories(trainer_spell_key_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(trainer_spell_key_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME trainer_spell_key_policy
  COMMAND trainer_spell_key_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME give_item_group_scan_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/give_item_group_scan_source_contract_tests.cmake")

# twow-repo#541 (audit A16): castability checks take the neutral / out-of-control spell ids from
# constant arrays instead of a per-call std::list (AiPlayerbot.Perf.StaticSpellLists, default 0).
add_executable(static_spell_lists_policy_tests
  "${PB_MODULE_DIR}/t/static_spell_lists_policy_tests.cpp")

target_include_directories(static_spell_lists_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(static_spell_lists_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME static_spell_lists_policy
  COMMAND static_spell_lists_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME static_spell_lists_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/static_spell_lists_source_contract_tests.cmake")

# twow-repo#541 (audit A07): hunter "no world pet => no dead pet" behind AiPlayerbot.PetDeadNoWorldPetFalse (default 0).
add_test(NAME pet_dead_no_world_pet_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/pet_dead_no_world_pet_source_contract_tests.cmake")

# twow-repo#541 (audit A33): CanCastSpell power gate behind AiPlayerbot.CanCastSpell.CheckPower (default 0).
add_executable(spell_power_gate_policy_tests
  "${PB_MODULE_DIR}/t/spell_power_gate_policy_tests.cpp")

target_include_directories(spell_power_gate_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(spell_power_gate_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spell_power_gate_policy
  COMMAND spell_power_gate_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cancast_power_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/cancast_power_gate_source_contract_tests.cmake")

# twow-repo#541 (audit A27): spell id/range refresh on learn behind AiPlayerbot.CastSpell.RefreshOnLearn (default 0).
add_executable(spell_refresh_on_learn_policy_tests
  "${PB_MODULE_DIR}/t/spell_refresh_on_learn_policy_tests.cpp")

target_include_directories(spell_refresh_on_learn_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(spell_refresh_on_learn_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spell_refresh_on_learn_policy
  COMMAND spell_refresh_on_learn_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spell_refresh_on_learn_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/spell_refresh_on_learn_source_contract_tests.cmake")

# twow-repo#541 (audit A17): combat-idle yield behind AiPlayerbot.Perf.CombatIdleYield (default 0, behaviour-changing).
add_executable(combat_idle_policy_tests
  "${PB_MODULE_DIR}/t/combat_idle_policy_tests.cpp")

target_include_directories(combat_idle_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(combat_idle_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME combat_idle_policy
  COMMAND combat_idle_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME combat_idle_yield_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/combat_idle_yield_source_contract_tests.cmake")

# twow-repo#541 (audit A18): travel request gate behind AiPlayerbot.Perf.TravelRequestGate (default 0, behaviour-changing).
add_executable(travel_request_policy_tests
  "${PB_MODULE_DIR}/t/travel_request_policy_tests.cpp")

target_include_directories(travel_request_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(travel_request_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME travel_request_policy
  COMMAND travel_request_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME travel_request_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/travel_request_gate_source_contract_tests.cmake")

# twow-repo#541 (audit A22): party buff/cure known-spell gate behind AiPlayerbot.Perf.PartyBuffKnownSpellGate (default 0, behaviour-changing).
add_executable(known_spell_gate_policy_tests
  "${PB_MODULE_DIR}/t/known_spell_gate_policy_tests.cpp")

target_include_directories(known_spell_gate_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(known_spell_gate_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME known_spell_gate_policy
  COMMAND known_spell_gate_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME party_buff_spell_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/party_buff_spell_gate_source_contract_tests.cmake")

# twow-repo#541 (audit A21): lazy rebuild of inactive engines behind AiPlayerbot.Perf.LazyEngineInit (default 0).
add_test(NAME lazy_engine_init_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/lazy_engine_init_source_contract_tests.cmake")

# twow-repo#541 (audit A23): "has attackers" / "possible attack targets::1" read the full "attackers" list behind AiPlayerbot.Perf.AttackersSingleList (default 0, behaviour-changing within the 1 s cache granularity).
add_test(NAME attackers_single_list_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/attackers_single_list_source_contract_tests.cmake")

# twow-repo#541 (audit A25): party-target memo window behind AiPlayerbot.Perf.PartyTargetMemo (default 0, behaviour-changing in timing).
add_executable(value_memo_window_tests
  "${PB_MODULE_DIR}/t/value_memo_window_tests.cpp")

target_include_directories(value_memo_window_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

find_package(Threads REQUIRED)
target_link_libraries(value_memo_window_tests PRIVATE Threads::Threads)

set_target_properties(value_memo_window_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME value_memo_window
  COMMAND value_memo_window_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME party_target_memo_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/party_target_memo_source_contract_tests.cmake")

# twow-repo#541 (audit A32): unqualified "possible targets" variants of a bot without a group re-check its own snapshot behind AiPlayerbot.PossibleTargetsSharedSearch (default 0, behaviour-changing).
add_test(NAME possible_targets_shared_search_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/possible_targets_shared_search_source_contract_tests.cmake")

# twow-repo#551 (owner 10.10.2026): park caps per inn and per city.
add_test(NAME park_caps_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/park_caps_source_contract_tests.cmake")

add_executable(park_caps_policy_tests
  "${PB_MODULE_DIR}/t/park_caps_policy_tests.cpp")

target_include_directories(park_caps_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(park_caps_policy_tests PRIVATE Threads::Threads)

set_target_properties(park_caps_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME park_caps_policy
  COMMAND park_caps_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541 A39: death loop escape (AiPlayerbot.DeathLoop.Escape).
add_test(NAME deathloop_escape_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/deathloop_escape_source_contract_tests.cmake")

add_executable(deathloop_escape_policy_tests
  "${PB_MODULE_DIR}/t/deathloop_escape_policy_tests.cpp")

target_include_directories(deathloop_escape_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(deathloop_escape_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME deathloop_escape_policy
  COMMAND deathloop_escape_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#563 (X3b variant 2): published target snapshots instead of cross-bot value reads.
add_test(NAME x3b_published_targets_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/x3b_published_targets_source_contract_tests.cmake")

add_executable(x3b_snapshot_policy_tests
  "${PB_MODULE_DIR}/t/x3b_snapshot_policy_tests.cpp")

target_include_directories(x3b_snapshot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(x3b_snapshot_policy_tests PRIVATE Threads::Threads)

set_target_properties(x3b_snapshot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME x3b_snapshot_policy
  COMMAND x3b_snapshot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541: shaman weapon imbue per spec (AiPlayerbot.Shaman.ImbueBySpec).
add_test(NAME shaman_imbue_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/shaman_imbue_source_contract_tests.cmake")

add_executable(shaman_imbue_policy_tests
  "${PB_MODULE_DIR}/t/shaman_imbue_policy_tests.cpp")

target_include_directories(shaman_imbue_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(shaman_imbue_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shaman_imbue_policy
  COMMAND shaman_imbue_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541: microseconds per action and for the trigger phase in the engine trace (BotUpdateTrace).
add_test(NAME trace_action_us_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/trace_action_us_source_contract_tests.cmake")

# twow-repo#541 (owner 11.10.2026): budget for expensive bot actions (AiPlayerbot.Perf.ActionBudget).
add_test(NAME action_budget_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/action_budget_source_contract_tests.cmake")

add_executable(action_budget_policy_tests
  "${PB_MODULE_DIR}/t/action_budget_policy_tests.cpp")

target_include_directories(action_budget_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(action_budget_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME action_budget_policy
  COMMAND action_budget_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541 (owner 11.10.2026): [BotPackets] packet counter (AiPlayerbot.PacketTrace).
add_test(NAME packet_trace_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/packet_trace_source_contract_tests.cmake")

add_executable(packet_trace_policy_tests
  "${PB_MODULE_DIR}/t/packet_trace_policy_tests.cpp")

target_include_directories(packet_trace_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(packet_trace_policy_tests PRIVATE Threads::Threads)

set_target_properties(packet_trace_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME packet_trace_policy
  COMMAND packet_trace_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541 (CLI-541 tail analysis): getFullPath holds the node map lock with RAII (empty-route leak fixed).
add_test(NAME travel_node_lock_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/travel_node_lock_source_contract_tests.cmake")

# twow-repo#568 strategy diet g1 (warrior + rogue): each fix behind its own AiPlayerbot.Diet.* switch, default off.
add_test(NAME diet_g1_warrior_rogue_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_g1_warrior_rogue_source_contract_tests.cmake")

# twow-repo#568 strategy diet g2 (priest, mage, warlock): dead class nodes behind AiPlayerbot.Diet.* switches (default 0).
add_test(NAME diet_g2_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/diet_g2_source_contract_tests.cmake")

# twow-repo#568 strategy diet g3 (shaman, paladin, druid): every fix behind its own AiPlayerbot.Diet.<Key>, default 0.
add_test(NAME diet_g3_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/diet_g3_source_contract_tests.cmake")

# twow-repo#568 strategy diet g4 (hunter + generic): dead hunter/generic nodes behind AiPlayerbot.Diet.* switches (default 0).
add_test(NAME diet_g4_hunter_generic_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_g4_hunter_generic_source_contract_tests.cmake")

# twow-repo#568 strategy diet D63: event-only trigger poll skip behind AiPlayerbot.Perf.EventTriggerSkip (default 0).
add_test(NAME diet_d63_event_trigger_skip_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_d63_event_trigger_skip_source_contract_tests.cmake")

# twow-repo#568 strategy diet D65: vanilla Aspect of the Hawk trigger waits for the known spell behind AiPlayerbot.Diet.HunterAspectGate (default 0).
add_test(NAME diet_d65_hunter_aspect_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_d65_hunter_aspect_gate_source_contract_tests.cmake")

# twow-repo#568 strategy diet D66: vanilla Rapid Fire trigger waits for the known, ready spell, node without Readiness behind AiPlayerbot.Diet.HunterRapidFireGate (default 0).
add_test(NAME diet_d66_hunter_rapid_fire_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_d66_hunter_rapid_fire_gate_source_contract_tests.cmake")

# twow-repo#568 strategy diet D67: "wander near" without a follow target only on a FOLLOW motion behind AiPlayerbot.Diet.WanderSoloGuard (default 0).
add_test(NAME diet_d67_wander_solo_guard_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_d67_wander_solo_guard_source_contract_tests.cmake")

# twow-repo#568 strategy diet D68: rpg ai chat / rpg wander / rpg quest use answer from their first condition behind AiPlayerbot.Diet.RpgDeadTriggers (default 0).
add_test(NAME diet_d68_rpg_dead_triggers_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_d68_rpg_dead_triggers_source_contract_tests.cmake")

# twow-repo#568 strategy diet D69: duel strategy on "duel no attackers" (only with a duel) behind AiPlayerbot.Diet.DuelTriggerGate (default 0).
add_test(NAME diet_d69_duel_trigger_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/diet_d69_duel_trigger_gate_source_contract_tests.cmake")


# twow-repo#541 (L0): path sub-phases (M:cache/M:route/M:mmap/M:keep last) and S:engine init in the engine trace (BotUpdateTrace).
add_test(NAME path_trace_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/path_trace_source_contract_tests.cmake")

# twow-repo#541 (L1): MoveTo reuses the path last built for an unchanged destination behind AiPlayerbot.Perf.PartialPathReuse (default 0, timing change).
add_executable(path_reuse_policy_tests
  "${PB_MODULE_DIR}/t/path_reuse_policy_tests.cpp")

target_include_directories(path_reuse_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(path_reuse_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME path_reuse_policy
  COMMAND path_reuse_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME partial_path_reuse_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/partial_path_reuse_source_contract_tests.cmake")

add_test(NAME route_fail_cooldown_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/route_fail_cooldown_source_contract_tests.cmake")

# twow-repo#592 (PATH-02): runtime route guard, map-mode transport check (T2), AiPlayerbot.Perf.PathGenUnitless gate
# for generateAll and the GetFishLocations route part (default 0).
add_executable(path_unitless_592_policy_tests
  "${PB_MODULE_DIR}/t/path_unitless_592_policy_tests.cpp")

target_include_directories(path_unitless_592_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(path_unitless_592_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME path_unitless_592_policy
  COMMAND path_unitless_592_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME path_unitless_592_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/path_unitless_592_source_contract_tests.cmake")
# twow-repo#541 A47: bots save themselves on their own schedule (AiPlayerbot.BotSave.IntervalSeconds).
add_test(NAME bot_save_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bot_save_source_contract_tests.cmake")

add_executable(bot_save_policy_tests
  "${PB_MODULE_DIR}/t/bot_save_policy_tests.cpp")

target_include_directories(bot_save_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(bot_save_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME bot_save_policy
  COMMAND bot_save_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#578 (b) (owner 11.10.2026): teaching quest RewSpells (AiPlayerbot.AutoLearnQuestTeachEffects).
add_test(NAME quest_teach_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_teach_source_contract_tests.cmake")

add_executable(quest_teach_policy_tests
  "${PB_MODULE_DIR}/t/quest_teach_policy_tests.cpp")

target_include_directories(quest_teach_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_teach_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_teach_policy
  COMMAND quest_teach_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#581 (owner 11.10.2026): quest loops on emptied camps (AiPlayerbot.QuestLoop.*).
add_test(NAME quest_loop_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_loop_source_contract_tests.cmake")

add_executable(quest_loop_policy_tests
  "${PB_MODULE_DIR}/t/quest_loop_policy_tests.cpp")

target_include_directories(quest_loop_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_loop_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_loop_policy
  COMMAND quest_loop_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#551 (owner 11.10.2026): quiet parked bots (AiPlayerbot.Park.Quiet).
add_test(NAME park_quiet_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/park_quiet_source_contract_tests.cmake")

add_executable(park_quiet_policy_tests
  "${PB_MODULE_DIR}/t/park_quiet_policy_tests.cpp")

target_include_directories(park_quiet_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(park_quiet_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME park_quiet_policy
  COMMAND park_quiet_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#551 (owner 11.10.2026): park state survives restarts (AiPlayerbot.Park.Persist).
add_test(NAME park_persist_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/park_persist_source_contract_tests.cmake")

add_executable(park_persist_policy_tests
  "${PB_MODULE_DIR}/t/park_persist_policy_tests.cpp")

target_include_directories(park_persist_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(park_persist_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME park_persist_policy
  COMMAND park_persist_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#541 (owner 11.10.2026): no object update packets for bot sessions (AiPlayerbot.Perf.SkipBotUpdatePackets).
add_test(NAME skip_bot_updates_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/skip_bot_updates_source_contract_tests.cmake")

# twow-repo#575 (PATH-01 phase 2): route-fail detail trace, honest route fail, start-zone boxes, rpg target snap.
add_executable(path_fail_policy_tests
  "${PB_MODULE_DIR}/t/path_fail_policy_tests.cpp")

target_include_directories(path_fail_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(path_fail_policy_tests PRIVATE Threads::Threads)

set_target_properties(path_fail_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME path_fail_policy
  COMMAND path_fail_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME path_fail_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/path_fail_source_contract_tests.cmake")

# twow-repo#575 (QFO 41747): a partial path whose end the bot already stands at fails (AiPlayerbot.Path.PartialNoop).
add_test(NAME path_partial_noop_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/path_partial_noop_source_contract_tests.cmake")

# twow-repo#594 (OB-00 23.10.2026): the position guard - a travel target the bot gets no closer to (AiPlayerbot.Path.PosStuck).
add_executable(pos_stuck_policy_tests
  "${PB_MODULE_DIR}/t/pos_stuck_policy_tests.cpp")

target_include_directories(pos_stuck_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(pos_stuck_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME pos_stuck_policy
  COMMAND pos_stuck_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME pos_stuck_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/pos_stuck_source_contract_tests.cmake")

# twow-repo#575 / #601 (AiPlayerbot.Unstuck.CombatFightClock, OB-00 04.11.2026): the fight clock of "combat stuck" /
# "combat long stuck" (CombatStuckClockPolicy.h); source contract in t/contracts.d.
add_executable(combat_stuck_clock_policy_tests
  "${PB_MODULE_DIR}/t/combat_stuck_clock_policy_tests.cpp")

target_include_directories(combat_stuck_clock_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(combat_stuck_clock_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME combat_stuck_clock_policy
  COMMAND combat_stuck_clock_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 A3 step 4 M-c (AiPlayerbot.Path.IslandGuard, OB-00 06.11.2026): no far-move arrival on a navmesh micro-island,
# step-off as the fallback (IslandGuardPolicy.h rules + the PublishOnceCache thread model under 8 threads); source contract in
# t/contracts.d.
find_package(Threads REQUIRED)

add_executable(island_guard_policy_tests
  "${PB_MODULE_DIR}/t/island_guard_policy_tests.cpp")

target_include_directories(island_guard_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(island_guard_policy_tests PRIVATE Threads::Threads)

set_target_properties(island_guard_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME island_guard_policy
  COMMAND island_guard_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 A3 step 4 S4-1 (AiPlayerbot.Revive.CorpseRunFirst, OB-00 07.11.2026): corpse run before the spirit healer
# (CorpseRunFirstPolicy.h rules: reasons, own deaths near the corpse, counters); source contract in t/contracts.d.
add_executable(corpse_run_first_policy_tests
  "${PB_MODULE_DIR}/t/corpse_run_first_policy_tests.cpp")

target_include_directories(corpse_run_first_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(corpse_run_first_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME corpse_run_first_policy
  COMMAND corpse_run_first_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 A3 step 4 S4-2 (AiPlayerbot.Rescue.RepopDeadOnly, OB-00 07.11.2026): repop only when dead
# (RepopDeadOnlyPolicy.h rules: the gate, the alive step, counters); source contract in t/contracts.d.
add_executable(repop_dead_only_policy_tests
  "${PB_MODULE_DIR}/t/repop_dead_only_policy_tests.cpp")

target_include_directories(repop_dead_only_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(repop_dead_only_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME repop_dead_only_policy
  COMMAND repop_dead_only_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#752 fix A (AiPlayerbot.Rescue.StayInInstance, OB-00 08.12.2026): an alive bot stays in its instance on "move/combat long
# stuck" (InstanceStayPolicy.h rules: clamp, gate); source contract in t/contracts.d.
add_executable(instance_stay_policy_tests
  "${PB_MODULE_DIR}/t/instance_stay_policy_tests.cpp")

target_include_directories(instance_stay_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(instance_stay_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME instance_stay_policy
  COMMAND instance_stay_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 A3 step 4 S4-4 (AiPlayerbot.Danger.Memory, OB-00 07.11.2026): danger memory per place (DangerMemoryPolicy.h rules,
# DangerMap::QueryAt - design F4, real killer); source contract in t/contracts.d.
add_executable(danger_memory_policy_tests
  "${PB_MODULE_DIR}/t/danger_memory_policy_tests.cpp")

target_include_directories(danger_memory_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(danger_memory_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME danger_memory_policy
  COMMAND danger_memory_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#591 (PERF-AB-01): budget exemption for bots without a travel target, configurable limit.
add_test(NAME budget_start_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/budget_start_source_contract_tests.cmake")

add_executable(budget_start_policy_tests
  "${PB_MODULE_DIR}/t/budget_start_policy_tests.cpp")

target_include_directories(budget_start_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(budget_start_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME budget_start_policy
  COMMAND budget_start_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#587 Z4 (owner 14.10.2026): stuck turn-ins drop out of the recovery loop (AiPlayerbot.ZoneExit.TurnInStallCounts).
add_test(NAME turnin_stall_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/turnin_stall_source_contract_tests.cmake")

add_executable(turnin_stall_policy_tests
  "${PB_MODULE_DIR}/t/turnin_stall_policy_tests.cpp")

target_include_directories(turnin_stall_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(turnin_stall_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME turnin_stall_policy
  COMMAND turnin_stall_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#588 (owner 14.10.2026): buff targets like a real player (AiPlayerbot.Buff.RealPlayerStyle).
add_test(NAME buff_target_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/buff_target_source_contract_tests.cmake")

add_executable(buff_target_policy_tests
  "${PB_MODULE_DIR}/t/buff_target_policy_tests.cpp")

target_include_directories(buff_target_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(buff_target_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME buff_target_policy
  COMMAND buff_target_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#551 (owner 11.10.2026): parked bots on inn chairs (AiPlayerbot.Park.Seats).
add_test(NAME park_seats_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/park_seats_source_contract_tests.cmake")

add_executable(park_seats_policy_tests
  "${PB_MODULE_DIR}/t/park_seats_policy_tests.cpp")

target_include_directories(park_seats_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(park_seats_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME park_seats_policy
  COMMAND park_seats_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#587 (owner 14.10.2026): bots leave start zones / the wrong continent (AiPlayerbot.ZoneExit.*).
add_test(NAME zone_exit_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/zone_exit_source_contract_tests.cmake")

add_executable(zone_exit_policy_tests
  "${PB_MODULE_DIR}/t/zone_exit_policy_tests.cpp")

target_include_directories(zone_exit_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(zone_exit_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME zone_exit_policy
  COMMAND zone_exit_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 (PATH-01 wave 0): goblin / high-elf real start zones behind AiPlayerbot.CustomRaceStartZones.
add_executable(start_zone_policy_tests
  "${PB_MODULE_DIR}/t/start_zone_policy_tests.cpp")

target_include_directories(start_zone_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(start_zone_policy_tests PRIVATE Threads::Threads)

set_target_properties(start_zone_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME start_zone_policy
  COMMAND start_zone_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME start_zone_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/start_zone_source_contract_tests.cmake")

# twow-repo#308 LOOT-ROLE-01 (owner 15.10.2026): quest reward and weight scale by the roster role.
add_test(NAME loot_role_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/loot_role_source_contract_tests.cmake")

add_executable(loot_role_policy_tests
  "${PB_MODULE_DIR}/t/loot_role_policy_tests.cpp")

target_include_directories(loot_role_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_role_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_role_policy
  COMMAND loot_role_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#592 (PATH-02 phase 2): phase times of every node route build, [RouteTime] once a minute (AiPlayerbot.Perf.RouteTimeTrace).
add_test(NAME route_time_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/route_time_source_contract_tests.cmake")

add_executable(route_time_policy_tests
  "${PB_MODULE_DIR}/t/route_time_policy_tests.cpp")

target_include_directories(route_time_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(route_time_policy_tests PRIVATE Threads::Threads)

set_target_properties(route_time_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME route_time_policy
  COMMAND route_time_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#592 (PATH-02 A20 + diag): DispatchMovement hands its built path to MovePoint (AiPlayerbot.Perf.DispatchPrecomputedPath,
# default 0); [RouteTime] dispatches=/reasons and level bands (log-only, AiPlayerbot.Perf.RouteTimeTrace).
add_test(NAME dispatch_path_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/dispatch_path_source_contract_tests.cmake")

# twow-repo#592 (PATH-02 phase 2): the travel node graph read path under the shared node map lock (getNodes with find()),
# [TravelNodes] walk_links_without_points= at load.
add_test(NAME travel_node_graph_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/travel_node_graph_source_contract_tests.cmake")

# twow-repo#592 (PATH-02 phase 2): end point pre-check of node route searches (AiPlayerbot.Perf.RoutePrecheck, 0 off, 1 shadow).
add_test(NAME route_precheck_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/route_precheck_source_contract_tests.cmake")

add_executable(route_precheck_policy_tests
  "${PB_MODULE_DIR}/t/route_precheck_policy_tests.cpp")

target_include_directories(route_precheck_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(route_precheck_policy_tests PRIVATE Threads::Threads)

set_target_properties(route_precheck_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME route_precheck_policy
  COMMAND route_precheck_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#592 (PATH-02 phase 2): a repeated route failure is left out before its direct attempt (AiPlayerbot.Perf.RouteFailEarlySkip, 0 off, 1 shadow).
add_test(NAME route_fail_early_skip_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/route_fail_early_skip_source_contract_tests.cmake")

add_executable(route_fail_early_skip_policy_tests
  "${PB_MODULE_DIR}/t/route_fail_early_skip_policy_tests.cpp")

target_include_directories(route_fail_early_skip_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(route_fail_early_skip_policy_tests PRIVATE Threads::Threads)

set_target_properties(route_fail_early_skip_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME route_fail_early_skip_policy
  COMMAND route_fail_early_skip_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#595 (4): .bot add login callback safe against a master logout before it runs.
add_test(NAME pending_bot_login_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/pending_bot_login_source_contract_tests.cmake")

add_executable(pending_bot_login_policy_tests
  "${PB_MODULE_DIR}/t/pending_bot_login_policy_tests.cpp")

target_include_directories(pending_bot_login_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(pending_bot_login_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME pending_bot_login_policy
  COMMAND pending_bot_login_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#597 (TICK-01): AhBot guard - AhBot::Update idle without a loaded, enabled ahbot.conf
# (AiPlayerbot.AhBot.RequireConfig, default 0 = as before).
add_test(NAME ahbot_guard_597_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/ahbot_guard_597_source_contract_tests.cmake")

add_executable(ahbot_guard_597_policy_tests
  "${PB_MODULE_DIR}/t/ahbot_guard_597_policy_tests.cpp")

target_include_directories(ahbot_guard_597_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/ahbot")

set_target_properties(ahbot_guard_597_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME ahbot_guard_597_policy
  COMMAND ahbot_guard_597_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#596 D (AiPlayerbot.BotUpdateTraceTriggers): the slowest trigger checks of a slow trigger pass.
add_test(NAME slow_triggers_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/slow_triggers_source_contract_tests.cmake")

add_executable(trigger_time_policy_tests
  "${PB_MODULE_DIR}/t/trigger_time_policy_tests.cpp")

target_include_directories(trigger_time_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(trigger_time_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME trigger_time_policy
  COMMAND trigger_time_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#308 LOOT-ROLE-01 v2 (owner 17.10.2026): the owner stat table as weight scales (AiPlayerbot.Loot.RoleWeights = 2).
add_test(NAME loot_role_v2_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/loot_role_v2_source_contract_tests.cmake")

add_executable(loot_role_v2_tests
  "${PB_MODULE_DIR}/t/loot_role_v2_tests.cpp")

target_include_directories(loot_role_v2_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(loot_role_v2_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME loot_role_v2
  COMMAND loot_role_v2_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#308 EQUIP-FLIP-01 (AiPlayerbot.Equip.KeepWeaponsUnlessUpgrade): no weapon unequip/re-equip on every loot.
add_test(NAME keep_weapons_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/keep_weapons_source_contract_tests.cmake")

add_executable(keep_weapons_policy_tests
  "${PB_MODULE_DIR}/t/keep_weapons_policy_tests.cpp")

target_include_directories(keep_weapons_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(keep_weapons_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME keep_weapons_policy
  COMMAND keep_weapons_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#341 (AiPlayerbot.Equip.AfterRollWon): gear won by roll is equipped like looted gear.
add_test(NAME equip_after_roll_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/equip_after_roll_source_contract_tests.cmake")

add_executable(equip_after_roll_policy_tests
  "${PB_MODULE_DIR}/t/equip_after_roll_policy_tests.cpp")

target_include_directories(equip_after_roll_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(equip_after_roll_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME equip_after_roll_policy
  COMMAND equip_after_roll_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#596 D (AiPlayerbot.Perf.BindAreaFromHomebind): no terrain lookup at the far home bind position.
add_test(NAME bind_area_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/bind_area_source_contract_tests.cmake")


# twow-repo#595 P4 S0 + B1 (AiPlayerbot.Shortcut.*): real-player snapshot, ShortcutNear, [Shortcut] counters, group-loop fix.
add_executable(shortcut_policy_tests
  "${PB_MODULE_DIR}/t/shortcut_policy_tests.cpp")

target_include_directories(shortcut_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(shortcut_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shortcut_policy
  COMMAND shortcut_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shortcut_s0_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/shortcut_s0_source_contract_tests.cmake")

# twow-repo#587 (AiPlayerbot.QuestRescue.KeepRequestWhenFull): a rescue request is not dropped while the limit is used up.
add_test(NAME rescue_keep_request_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/rescue_keep_request_source_contract_tests.cmake")

add_executable(rescue_limiter_capacity_tests
  "${PB_MODULE_DIR}/t/rescue_limiter_capacity_tests.cpp")

target_include_directories(rescue_limiter_capacity_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rescue_limiter_capacity_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rescue_limiter_capacity
  COMMAND rescue_limiter_capacity_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 (bot cohorts for in-realm A/B: 0 off / 1 all / 2 only cohort B) and D0
# (AiPlayerbot.Rotation.CastTrace, default 0): [RotCast]/[RotCastTotal]/[RotCastUnknown]/[RotRole]/[RotPull] diagnostics.
add_executable(cohort_policy_tests
  "${PB_MODULE_DIR}/t/cohort_policy_tests.cpp")

target_include_directories(cohort_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(cohort_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cohort_policy
  COMMAND cohort_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_executable(rot_cast_policy_tests
  "${PB_MODULE_DIR}/t/rot_cast_policy_tests.cpp")

target_include_directories(rot_cast_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rot_cast_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rot_cast_policy
  COMMAND rot_cast_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rot_cast_trace_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/rot_cast_trace_source_contract_tests.cmake")

# twow-repo#602 ROT-01 R06a (AiPlayerbot.Rotation.SpecFromPath, cohort mode, default 0): spec identity from the premade
# path (AiPlayerbot.PremadeSpecTab) from level 10, never from the talent point majority (owner decision 18.10.2026).
add_executable(spec_path_policy_tests
  "${PB_MODULE_DIR}/t/spec_path_policy_tests.cpp")

target_include_directories(spec_path_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(spec_path_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spec_path_policy
  COMMAND spec_path_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spec_path_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/spec_path_source_contract_tests.cmake")

# twow-repo#602 ROT-01 P1 (AiPlayerbot.Rotation.SpecMage / Rotation.SpecWarlock, default 0): spec rotations mage/warlock, pure parts
# (SpecRotationPolicy.h); contract in t/contracts.d.
add_executable(spec_rotation_policy_tests
  "${PB_MODULE_DIR}/t/spec_rotation_policy_tests.cpp")
target_include_directories(spec_rotation_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")
set_target_properties(spec_rotation_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME spec_rotation_policy
  COMMAND spec_rotation_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 X1 (AiPlayerbot.Rotation.RestGate, cohort mode, default 0): rest before the next pull for solo free bots - no pull
# and no travel while a rest episode runs, eat / drink up to 90 / 85 % at the auras' 2 %/s (OB-00 go 18.10.2026, E1-E6; OB-10 conditions).
add_executable(rest_gate_policy_tests
  "${PB_MODULE_DIR}/t/rest_gate_policy_tests.cpp")

target_include_directories(rest_gate_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rest_gate_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rest_gate_policy
  COMMAND rest_gate_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rest_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/rest_gate_source_contract_tests.cmake")

# twow-repo#602 ROT-01 hunter LoS (AiPlayerbot.Rotation.CastLosGate, default 0, behaviour change): a LINE_OF_SIGHT verdict makes the
# cast IMPOSSIBLE, 8.2-unreachable targets are dropped and skipped by target selection.
add_test(NAME cast_los_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/cast_los_gate_source_contract_tests.cmake")

add_executable(cast_los_gate_policy_tests
  "${PB_MODULE_DIR}/t/cast_los_gate_policy_tests.cpp")

target_include_directories(cast_los_gate_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(cast_los_gate_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cast_los_gate_policy
  COMMAND cast_los_gate_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#741 (AUDIT-L03-5): the custom cast targets the bot only for item-target spells and caster-source-only spells.
add_executable(custom_cast_target_policy_tests
  "${PB_MODULE_DIR}/t/custom_cast_target_policy_tests.cpp")

target_include_directories(custom_cast_target_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(custom_cast_target_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME custom_cast_target_policy
  COMMAND custom_cast_target_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 (AiPlayerbot.Rotation.InvalidTargetQuiet): "invalid target" stays quiet for an empty target while nothing attacks the bot.
add_executable(invalid_target_policy_tests
  "${PB_MODULE_DIR}/t/invalid_target_policy_tests.cpp")

target_include_directories(invalid_target_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(invalid_target_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME invalid_target_policy
  COMMAND invalid_target_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 W24 pattern B (AiPlayerbot.Rotation.RetargetEmptyTrace, log only): the first failing filter of "possible attack targets".
add_executable(retarget_empty_policy_tests
  "${PB_MODULE_DIR}/t/retarget_empty_policy_tests.cpp")

target_include_directories(retarget_empty_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(retarget_empty_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME retarget_empty_policy
  COMMAND retarget_empty_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 W24 duel hang (AiPlayerbot.Rotation.DuelRule): group duel skip, initiator accept skip, engage, cancel clock.
add_executable(duel_rule_policy_tests
  "${PB_MODULE_DIR}/t/duel_rule_policy_tests.cpp")

target_include_directories(duel_rule_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(duel_rule_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME duel_rule_policy
  COMMAND duel_rule_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3-HARM-UPSTREAM H6 (T40) (AiPlayerbot.Rotation.ReleaseStaleTarget, default 0): modes and shadow, Reset, holds, the still / stopped
# clocks, due, release, once-per-episode counts and the re_same / moved_on follow-up.
add_executable(stale_target_policy_tests
  "${PB_MODULE_DIR}/t/stale_target_policy_tests.cpp")

target_include_directories(stale_target_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(stale_target_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stale_target_policy
  COMMAND stale_target_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# A3-HARM-UPSTREAM T40 follow-up (OB-00 (a) 16.11.; AiPlayerbot.ActivityTrace.StuckReason, log only, default 0): the "attack anything"
# note, the gate -> result mapping, the ages, the old "no target" rule, the leader, nc_mult, the [StuckReason] text and the tokens.
# Source contract in t/contracts.d.
add_executable(stuck_reason_policy_tests
  "${PB_MODULE_DIR}/t/stuck_reason_policy_tests.cpp")

target_include_directories(stuck_reason_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(stuck_reason_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME stuck_reason_policy
  COMMAND stuck_reason_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 (spell-name audit): the names that resolve in the image's spell data, the warlock stone ranks.
add_executable(spell_name_policy_tests
  "${PB_MODULE_DIR}/t/spell_name_policy_tests.cpp")

target_include_directories(spell_name_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(spell_name_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spell_name_policy
  COMMAND spell_name_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 X3 (AiPlayerbot.Rotation.EmergencyLadder, cohort mode, default 0): fight on / class escape / flee for solo free bots
# below critical health, solo CC on an add; FightTargetHp and SoloCcSpells configurable (OB-00 18.10.2026).
add_executable(emergency_ladder_policy_tests
  "${PB_MODULE_DIR}/t/emergency_ladder_policy_tests.cpp")

target_include_directories(emergency_ladder_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(emergency_ladder_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME emergency_ladder_policy
  COMMAND emergency_ladder_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME emergency_ladder_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/emergency_ladder_source_contract_tests.cmake")

# twow-repo#602 ROT-01 F6 (log fix, no switch): the adds column of deaths.csv from an attacker snapshot taken while the bot fights
# (the death clears every victim before OnDeath runs); OB-10: before the X3 A/B.
add_executable(death_adds_policy_tests
  "${PB_MODULE_DIR}/t/death_adds_policy_tests.cpp")

target_include_directories(death_adds_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(death_adds_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_adds_policy
  COMMAND death_adds_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_adds_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/death_adds_source_contract_tests.cmake")

# P2 planner review 282711fa section 3 (OB-10 e8ed76b9; AiPlayerbot.ActivityTrace.DeathContext, default 0): the killer rule and the
# [DeathContext] line format, no truncation at the widest values (DeathContextPolicy.h). The source contract self-registers (contracts.d).
add_executable(death_context_policy_tests
  "${PB_MODULE_DIR}/t/death_context_policy_tests.cpp")

target_include_directories(death_context_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(death_context_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME death_context_policy
  COMMAND death_context_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#342 (S1, AiPlayerbot.Path.TransportEdgeTrace, default 0): [TransportWait] state= lines per transport edge
# episode (attempt / board / arrive / fail) and a summary; measurement only, the old [TransportWait] bot= line unchanged.
add_executable(transport_edge_policy_tests
  "${PB_MODULE_DIR}/t/transport_edge_policy_tests.cpp")

target_include_directories(transport_edge_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(transport_edge_policy_tests PRIVATE Threads::Threads)

set_target_properties(transport_edge_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME transport_edge_policy
  COMMAND transport_edge_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME transport_edge_trace_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/transport_edge_trace_source_contract_tests.cmake")
# twow-repo#596 / P3-b review (AiPlayerbot.Gather.FishingSkillCheck): the fishing skill check is no longer shadowed.
add_test(NAME fishing_skill_check_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/fishing_skill_check_source_contract_tests.cmake")


# twow-repo#575 H4 (A3-HARM-UPSTREAM, bug fix, default 0 until acceptance): AiPlayerbot.Path.TransportSameMapGuard, UseTransport scans a
# dock's vessels only on the bot's map (TransportSameMapPolicy.h); source contract in t/contracts.d.
add_executable(transport_samemap_policy_tests
  "${PB_MODULE_DIR}/t/transport_samemap_policy_tests.cpp")

target_include_directories(transport_samemap_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(transport_samemap_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME transport_samemap_policy
  COMMAND transport_samemap_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#342 (S3b-0, no behaviour change): AiPlayerbot.Path.TransportWaitTimeoutMin is the S1 wait threshold the callers
# pass (default 15 = 900 s), and AiPlayerbot.Path.TransportDeckProbe (default 0) probes the vessel deck once per dock wait:
# one [TransportDeck] line (30 a minute, own budget) and a [TransportBoard] summary; the boarding answer is unchanged.
add_executable(transport_board_policy_tests
  "${PB_MODULE_DIR}/t/transport_board_policy_tests.cpp")

target_include_directories(transport_board_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(transport_board_policy_tests PRIVATE Threads::Threads)

set_target_properties(transport_board_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME transport_board_policy
  COMMAND transport_board_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME transport_board_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/transport_board_source_contract_tests.cmake")

# twow-repo#342 (S3b-1, BEHAVIOUR CHANGE behind AiPlayerbot.Path.TransportBoardFix, default 1 since DS6 bundle B 21.11.2026): bots board ships and
# zeppelins (deck hit, paced stop gate, dock-hop entry inside the route, ride record, exit only at the stored arrival dock,
# OB-10 #1 lost-ride recovery only with a ride record). The unit cases live in transport_board_policy_tests; this contract
# pins that every behaviour sits behind the switch and that the legacy flow stays textually unchanged.
add_test(NAME transport_board_fix_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/transport_board_fix_source_contract_tests.cmake")

# twow-repo#601 / #614 (AiPlayerbot.ActionLog.Guids, owner 18.10.2026): EnableActionLog for a fixed sample of bots; empty = every bot.
add_test(NAME action_log_sample_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/action_log_sample_source_contract_tests.cmake")

add_executable(action_log_sample_tests
  "${PB_MODULE_DIR}/t/action_log_sample_tests.cpp")

target_include_directories(action_log_sample_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot"
  "${PB_MODULE_DIR}/src")

set_target_properties(action_log_sample_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME action_log_sample
  COMMAND action_log_sample_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#653 (AiPlayerbot.ActionLog.DamageSampleEvery, default 5, log only): DMG lines every Nth event with separate dealt / taken
# counters, and a bot's pet / totem / guardian damage in the owner's log with via=.
add_executable(damage_log_policy_tests
  "${PB_MODULE_DIR}/t/damage_log_policy_tests.cpp")

target_include_directories(damage_log_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(damage_log_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME damage_log_policy
  COMMAND damage_log_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME damage_log_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/damage_log_source_contract_tests.cmake")

# twow-repo#602 ROT-01 (L1-b finding 19.10.2026): the action log's CAST_FAIL line names the reason (SpellCastResult + spell state)
# instead of only result=1. Diagnostics only.
add_test(NAME cast_result_reason_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/cast_result_reason_source_contract_tests.cmake")

add_executable(cast_result_names_tests
  "${PB_MODULE_DIR}/t/cast_result_names_tests.cpp")

target_include_directories(cast_result_names_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(cast_result_names_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cast_result_names
  COMMAND cast_result_names_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 (L1-b finding 19.10.2026, AiPlayerbot.CastWait.Preparing, default 1 since DS6 bundle B 21.11.2026, behaviour change): hold the internal AI
# until the real end of the bot's own PREPARING cast (deadline once per spell, never shorten, release at the end).
add_test(NAME cast_wait_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/cast_wait_source_contract_tests.cmake")

add_executable(cast_wait_policy_tests
  "${PB_MODULE_DIR}/t/cast_wait_policy_tests.cpp")

target_include_directories(cast_wait_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(cast_wait_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cast_wait_policy
  COMMAND cast_wait_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 hunter deaths (AiPlayerbot.Rotation.HunterMeleeStart, default 0, behaviour change): the hunter's switch to
# melee really starts the swing (Player::MeleeAttackStart is a no-op stub), an attack in close mode starts melee.
add_test(NAME hunter_melee_start_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
    -P "${PB_MODULE_DIR}/t/hunter_melee_start_source_contract_tests.cmake")

add_executable(hunter_melee_start_policy_tests
  "${PB_MODULE_DIR}/t/hunter_melee_start_policy_tests.cpp")

target_include_directories(hunter_melee_start_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(hunter_melee_start_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME hunter_melee_start_policy
  COMMAND hunter_melee_start_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 (death analysis 21.10.2026, AiPlayerbot.Rotation.MeleeFleeBreak, default 0, behaviour change): "outnumbered"
# stays quiet for a melee bot while its flee loop holds (FleeMultiplier's loop test), so it fights; ranged and panic unchanged.
add_test(NAME melee_flee_break_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/melee_flee_break_source_contract_tests.cmake")

add_executable(melee_flee_break_policy_tests
  "${PB_MODULE_DIR}/t/melee_flee_break_policy_tests.cpp")

target_include_directories(melee_flee_break_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(melee_flee_break_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME melee_flee_break_policy
  COMMAND melee_flee_break_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 (c) (AiPlayerbot.Rotation.FleeAway, default 0, behaviour change): the flee chase angle relative to the enemy's
# facing, a kept chase (ReissueMs), the hunter dead zone while the pet holds the enemy.
add_executable(flee_away_policy_tests
  "${PB_MODULE_DIR}/t/flee_away_policy_tests.cpp")

target_include_directories(flee_away_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(flee_away_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME flee_away_policy
  COMMAND flee_away_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME flee_away_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/flee_away_source_contract_tests.cmake")

# twow-repo#602 ROT-01 3c-B (AiPlayerbot.Rotation.OomBackoff, default 0, behaviour change): an out-of-mana priest/mage/warlock
# without a wand fights in melee; an idle out-of-mana combat pass waits DelayMs.
add_test(NAME oom_backoff_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/oom_backoff_source_contract_tests.cmake")

# twow-repo#602 ROT-01 I-1 (AiPlayerbot.Rotation.PriestOomMelee, default 0, behaviour change; owner via OB-00 25.11.2026): the
# melee fallback alone for out-of-mana priests without a wand; no backoff wait. Unit cases in oom_backoff_policy_tests.cpp.
add_test(NAME priest_oom_melee_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/priest_oom_melee_source_contract_tests.cmake")

add_executable(oom_backoff_policy_tests
  "${PB_MODULE_DIR}/t/oom_backoff_policy_tests.cpp")

target_include_directories(oom_backoff_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(oom_backoff_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME oom_backoff_policy
  COMMAND oom_backoff_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 R01-A/B (owner rule 18.10.2026, twow-repo#615): numbered "[ConfigEcho] <full key>=<parsed value> ... part=<i>/<n>"
# lines (each <= kMaxLine, OB-00 29.10.2026) at the end of PlayerbotAIConfig::Initialize, so every test arm proves its A/B
# switches in the running process; no key, no state.
add_executable(config_echo_policy_tests
  "${PB_MODULE_DIR}/t/config_echo_policy_tests.cpp")

target_include_directories(config_echo_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(config_echo_policy_tests PRIVATE Threads::Threads)

set_target_properties(config_echo_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME config_echo_policy
  COMMAND config_echo_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME config_echo_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/config_echo_source_contract_tests.cmake")

# twow-repo#601 / #614 (AiPlayerbot.Grind.GreyByLevel, L1 observation 19.10.2026): grey by the mob's level, not by XP::Gain.
add_test(NAME grey_by_level_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/grey_by_level_source_contract_tests.cmake")

add_executable(grey_by_level_tests
  "${PB_MODULE_DIR}/t/grey_by_level_tests.cpp")

target_include_directories(grey_by_level_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(grey_by_level_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME grey_by_level
  COMMAND grey_by_level_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#601 decision order (AiPlayerbot.Grind.QuestFirstOrder, owner 20.10.2026): "attack anything" of quest-first roster
# bots only on quest objectives, attackers and creatures in the way.
add_test(NAME quest_first_order_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_first_order_source_contract_tests.cmake")

add_executable(quest_first_order_tests
  "${PB_MODULE_DIR}/t/quest_first_order_tests.cpp")

target_include_directories(quest_first_order_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_first_order_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_first_order
  COMMAND quest_first_order_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#594 (AiPlayerbot.Rotation.ReachLosClose): a hostile reach target out of sight is chased closer.
add_test(NAME reach_los_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/reach_los_source_contract_tests.cmake")

add_executable(reach_los_tests
  "${PB_MODULE_DIR}/t/reach_los_tests.cpp")

target_include_directories(reach_los_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(reach_los_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME reach_los
  COMMAND reach_los_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 ROT-01 3c (AiPlayerbot.Rotation.DarkRuneGate, default 0, behaviour change): "dark rune" is pushed only while the
# rune or its alternative "mana potion" is usable; a failed check waits RecheckSeconds.
add_test(NAME dark_rune_gate_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/dark_rune_gate_source_contract_tests.cmake")

add_executable(dark_rune_gate_policy_tests
  "${PB_MODULE_DIR}/t/dark_rune_gate_policy_tests.cpp")

target_include_directories(dark_rune_gate_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(dark_rune_gate_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME dark_rune_gate_policy
  COMMAND dark_rune_gate_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# #627 S7: help groups for elite and group quests (QuestGroups.Enable).
add_executable(quest_group_policy_tests
  "${PB_MODULE_DIR}/t/quest_group_policy_tests.cpp")

target_include_directories(quest_group_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(quest_group_policy_tests PRIVATE Threads::Threads)

set_target_properties(quest_group_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_group_policy
  COMMAND quest_group_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_group_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/quest_group_source_contract_tests.cmake")

# twow-repo#628 fix: the world-thread group managers post the AI part of a group change to the bot (GroupAiRefresh.h).
add_test(NAME group_ai_refresh_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/group_ai_refresh_source_contract_tests.cmake")

# twow-repo#510 (part A + A2): AiPlayerbot.Shim.IdSets / Shim.FactionIdSet - creature/GO scans over the template id sets,
# faction loops over the reputation list (both default 0 = the old caps).
add_executable(shim_id_range_tests
  "${PB_MODULE_DIR}/t/shim_id_range_tests.cpp")

target_include_directories(shim_id_range_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(shim_id_range_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shim_id_range
  COMMAND shim_id_range_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME shim_id_sets_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
    -P "${PB_MODULE_DIR}/t/shim_id_sets_source_contract_tests.cmake")

# Re-deaths at camps (AiPlayerbot.DestinationDeaths.CampBlock, AiPlayerbot.DangerMap.CountAddDeaths, both default 0): the death
# position of a roster bot blocks nearby destinations for a while; add deaths count in the shared danger map for the bot's cohort.
add_executable(camp_block_policy_tests
  "${PB_MODULE_DIR}/t/camp_block_policy_tests.cpp")

target_include_directories(camp_block_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(camp_block_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME camp_block_policy
  COMMAND camp_block_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME camp_block_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/camp_block_source_contract_tests.cmake")

# twow-repo#601 F5 (AiPlayerbot.QuestFirstProgression.ContestedObjectiveWait, default 0): contested objective timeouts held back
# briefly; the death_suppressed skips of the rejected line split by suppression source (diagnostic).
add_executable(contested_objective_policy_tests
  "${PB_MODULE_DIR}/t/contested_objective_policy_tests.cpp")

target_include_directories(contested_objective_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(contested_objective_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME contested_objective_policy
  COMMAND contested_objective_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME contested_objective_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/contested_objective_source_contract_tests.cmake")

# twow-repo#333 Berufe P1-a / P1-b (AiPlayerbot.ProfessionTraining.Travel / ProfessionUse.ToolBuy, modes 0/1/2, default 0):
# gap-filler trips of a roster bot to a phase-one profession trainer and to the vendor of its missing pick / knife.
add_executable(profession_travel_policy_tests
  "${PB_MODULE_DIR}/t/profession_travel_policy_tests.cpp")

target_include_directories(profession_travel_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(profession_travel_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME profession_travel_policy
  COMMAND profession_travel_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#333 T28-M (AiPlayerbot.Gathering.Trace, default 0, log only): the [Gathering] event=share window - left-point time
# accounting, the trip-over-purpose overlap rule, the hour rollover and the line's field order (GatheringTracePolicy.h); source
# contract in t/contracts.d.
add_executable(gathering_trace_policy_tests
  "${PB_MODULE_DIR}/t/gathering_trace_policy_tests.cpp")

target_include_directories(gathering_trace_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(gathering_trace_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME gathering_trace_policy
  COMMAND gathering_trace_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#333 T28b (AiPlayerbot.Gathering.PaceReach, default 0): the mining / herbalism reach - lag rule, colour, skills,
# reach clamp, hostile cache, far-pick clock from the pick, timeout -> miss list, hourly budget, the appended far counters of
# the [Gathering] event=share line (GatheringPacePolicy.h); source contract in t/contracts.d.
add_executable(gathering_pace_policy_tests
  "${PB_MODULE_DIR}/t/gathering_pace_policy_tests.cpp")

target_include_directories(gathering_pace_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(gathering_pace_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME gathering_pace_policy
  COMMAND gathering_pace_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#333 P1-v (AiPlayerbot.Travel.RpgAreaLevelFromSpawn): the area level of an RPG target from its spawn nearest to the bot.
add_executable(rpg_area_level_policy_tests
  "${PB_MODULE_DIR}/t/rpg_area_level_policy_tests.cpp")

target_include_directories(rpg_area_level_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rpg_area_level_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rpg_area_level_policy
  COMMAND rpg_area_level_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#333 P1-w: a loot cast of a moving bot casts after StopMoving (skinning, mining, herbs, chests, quest objects).
add_executable(cast_while_moving_policy_tests
  "${PB_MODULE_DIR}/t/cast_while_moving_policy_tests.cpp")

target_include_directories(cast_while_moving_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(cast_while_moving_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME cast_while_moving_policy
  COMMAND cast_while_moving_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 (AiPlayerbot.Rotation.NeverPossibleSkip): a spell action whose spell the bot does not know skips its checks.
add_executable(never_possible_policy_tests
  "${PB_MODULE_DIR}/t/never_possible_policy_tests.cpp")

target_include_directories(never_possible_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(never_possible_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME never_possible_policy
  COMMAND never_possible_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 (AiPlayerbot.Rotation.LosCacheMs): one line-of-sight verdict per bot and target for the cast checks and the reach.
add_executable(los_cache_policy_tests
  "${PB_MODULE_DIR}/t/los_cache_policy_tests.cpp")

target_include_directories(los_cache_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(los_cache_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME los_cache_policy
  COMMAND los_cache_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#654 (AiPlayerbot.Rotation.TankRoguePoison): the rogue tank keeps every main-hand poison but its threat poison off.
add_executable(tank_rogue_poison_policy_tests
  "${PB_MODULE_DIR}/t/tank_rogue_poison_policy_tests.cpp")

target_include_directories(tank_rogue_poison_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(tank_rogue_poison_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_rogue_poison_policy
  COMMAND tank_rogue_poison_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 (AiPlayerbot.Rotation.MeleeSkipAttacking): the default "melee" action is USELESS while the bot already attacks its target.
add_executable(melee_skip_policy_tests
  "${PB_MODULE_DIR}/t/melee_skip_policy_tests.cpp")

target_include_directories(melee_skip_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(melee_skip_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME melee_skip_policy
  COMMAND melee_skip_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#654 (AiPlayerbot.Rotation.RogueTankStance): the rogue tank learns, keeps up and drops the Shadow Dance stance.
add_executable(rogue_tank_stance_policy_tests
  "${PB_MODULE_DIR}/t/rogue_tank_stance_policy_tests.cpp")

target_include_directories(rogue_tank_stance_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rogue_tank_stance_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rogue_tank_stance_policy
  COMMAND rogue_tank_stance_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#602 (AiPlayerbot.Rotation.TankKitFromLevel): the tank kit only from the level of the tank spells (warrior 10, paladin 16).
add_executable(tank_kit_policy_tests
  "${PB_MODULE_DIR}/t/tank_kit_policy_tests.cpp")

target_include_directories(tank_kit_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(tank_kit_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_kit_policy
  COMMAND tank_kit_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#333 finding 4: a travel step keeps the hearthstone / teleport cast wait and waits for a prepared one.
add_executable(teleport_cast_policy_tests
  "${PB_MODULE_DIR}/t/teleport_cast_policy_tests.cpp")

target_include_directories(teleport_cast_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(teleport_cast_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME teleport_cast_policy
  COMMAND teleport_cast_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# Owner order 27.10.2026 (AiPlayerbot.Revive.SpiritHealerFull): a bot's spirit healer revive at full health and mana, no sickness.
add_executable(spirit_healer_revive_policy_tests
  "${PB_MODULE_DIR}/t/spirit_healer_revive_policy_tests.cpp")

target_include_directories(spirit_healer_revive_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(spirit_healer_revive_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME spirit_healer_revive_policy
  COMMAND spirit_healer_revive_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#575 RG-a (AiPlayerbot.QuestRescue.HomeHubs, OB-00 08.11.2026): the quest rescue's anchor table (RescueHubPolicy.h:
# rows per race and level band, R1 gate for next_zone, counters); source contract in t/contracts.d.
add_executable(rescue_hub_policy_tests
  "${PB_MODULE_DIR}/t/rescue_hub_policy_tests.cpp")

target_include_directories(rescue_hub_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rescue_hub_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rescue_hub_policy
  COMMAND rescue_hub_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#784: reading the async destination search (ready only, a job exception caught).
add_executable(travel_search_result_policy_tests
  "${PB_MODULE_DIR}/t/travel_search_result_policy_tests.cpp")

target_include_directories(travel_search_result_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

target_link_libraries(travel_search_result_policy_tests PRIVATE Threads::Threads)

set_target_properties(travel_search_result_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME travel_search_result_policy
  COMMAND travel_search_result_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME travel_search_result_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/travel_search_result_source_contract_tests.cmake")

# twow-repo#575 R2 (AiPlayerbot.QuestRescue.StartValleyFix, OB-10 22.11.2026): the rescue start-valley candidates (RescueValleyPolicy.h:
# own race only, dedupe, last target without progress, rescue distance; human / dwarf / gnome / goblin); source contract in t/contracts.d.
add_executable(rescue_valley_policy_tests
  "${PB_MODULE_DIR}/t/rescue_valley_policy_tests.cpp")

target_include_directories(rescue_valley_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(rescue_valley_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME rescue_valley_policy
  COMMAND rescue_valley_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#703 item 1 (AiPlayerbot.QuestRescue.NoTargetFreeSlot, default 1 since 703G 18.11.2026): the rescue targets before the global limiter, no
# slot for a no_target (QuestRescueSlotPolicy.h); source contract in t/contracts.d.
add_executable(quest_rescue_slot_policy_tests
  "${PB_MODULE_DIR}/t/quest_rescue_slot_policy_tests.cpp")

target_include_directories(quest_rescue_slot_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(quest_rescue_slot_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME quest_rescue_slot_policy
  COMMAND quest_rescue_slot_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME profession_travel_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/profession_travel_source_contract_tests.cmake")

# twow-repo#601 (AiPlayerbot.QuestLoop.InactiveAfterProgress, default 0): an inactive objective or an objective work timeout after
# new credit is progress, not an emptied camp (the policy cases are in quest_loop_policy_tests).
add_test(NAME inactive_after_progress_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/inactive_after_progress_source_contract_tests.cmake")

# twow-repo#628 ScanSlices: the managers' pass over all bots spread over several updates (default 0 = one update).
add_test(NAME scan_slices_source_contract
  COMMAND "${CMAKE_COMMAND}"
    "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
    -P "${PB_MODULE_DIR}/t/scan_slices_source_contract_tests.cmake")

# twow-repo#629 G1: the out-of-line release veto (a module keeps a dead run member a corpse); contract in t/contracts.d.
add_executable(release_veto_tests
  "${PB_MODULE_DIR}/t/release_veto_tests.cpp"
  "${PB_MODULE_DIR}/src/playerbot/ReleaseVeto.cpp")

target_include_directories(release_veto_tests PRIVATE
  "${PB_MODULE_DIR}/src"
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(release_veto_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME release_veto
  COMMAND release_veto_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# L1 (owner 07.11.2026, AiPlayerbot.BotGroups.ResetRaidsRealInviterOnly): the pure lockout rules (LockoutPolicy.h; no game
# header) - I0 perm-first invariant, LockSplit, ResetRaidsOnJoin, the switch parse, the minute line. The game side is pinned
# by t/contracts.d/l1_lockout_source_contract_tests.cmake.
add_executable(lockout_policy_tests
  "${PB_MODULE_DIR}/t/lockout_policy_tests.cpp")

target_include_directories(lockout_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(lockout_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME lockout_policy
  COMMAND lockout_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#716 BOT-16 (AiPlayerbot.QuestTurnIn.RepeatableAutoComplete, default 0): a held complete repeatable auto-complete quest
# gives its taker a turn-in (RepeatableTurnInPolicy.h; no game header). The game side is pinned by
# t/contracts.d/bot16_repeatable_turnin_source_contract_tests.cmake.
add_executable(repeatable_turnin_policy_tests
  "${PB_MODULE_DIR}/t/repeatable_turnin_policy_tests.cpp")

target_include_directories(repeatable_turnin_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(repeatable_turnin_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME repeatable_turnin_policy
  COMMAND repeatable_turnin_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#640 TELE-01 Stage B (AiPlayerbot.Telemetry.Enable, default 0): the [BotHour] clock, gear diff, skill rises and line
# format (pure header). The source contract is in t/contracts.d.
add_executable(tele_hour_policy_tests
  "${PB_MODULE_DIR}/t/tele_hour_policy_tests.cpp")

target_include_directories(tele_hour_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(tele_hour_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tele_hour_policy
  COMMAND tele_hour_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# --------------------------------------------------------------------------
# t/contracts.d -- source contracts that register themselves (OB-00 25.10.2026).
#
# Every PR used to append its add_test() at the end of this file, so each merge
# broke the next PR at the same anchor. A new source contract (a cmake -P
# script) goes into t/contracts.d/ as its own file instead: <name>_tests.cmake
# becomes the ctest test <name> and runs with the variables the blocks above
# pass, so this file does not change for it. A suite that needs a compiled
# target still gets its own block above. The blocks above stay where they are.
#
# Sorted, so the registration order does not depend on the filesystem.
# CONFIGURE_DEPENDS re-runs the glob on a rebuild of an existing build tree,
# so a new file needs no manual re-configure. A name that is already taken
# stops the configure (add_test refuses a duplicate NAME).
# --------------------------------------------------------------------------
file(GLOB pb_contracts_d CONFIGURE_DEPENDS "${PB_MODULE_DIR}/t/contracts.d/*.cmake")
list(SORT pb_contracts_d)
foreach(pb_contract IN LISTS pb_contracts_d)
  get_filename_component(pb_contract_name "${pb_contract}" NAME)
  string(REGEX REPLACE "(_tests)?\\.cmake$" "" pb_contract_name "${pb_contract_name}")
  add_test(NAME "${pb_contract_name}"
    COMMAND "${CMAKE_COMMAND}"
      "-DPB_SOURCE_DIR=${PB_MODULE_DIR}/src/playerbot"
      "-DPB_MODULE_DIR=${PB_MODULE_DIR}"
      "-DCORE_SOURCE_DIR=${PB_MODULE_DIR}/../.."
      -P "${pb_contract}")
endforeach()

# twow-repo#602 T3 (AiPlayerbot.CombatRule.TankTargetTrace, log only): the pure parts of the group-fight trace (snapshot, lost
# tracker, fight line, cohort attribution, bounded claims).
add_executable(tank_target_trace_policy_tests
  "${PB_MODULE_DIR}/t/tank_target_trace_policy_tests.cpp")

target_link_libraries(tank_target_trace_policy_tests PRIVATE Threads::Threads)

target_include_directories(tank_target_trace_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(tank_target_trace_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME tank_target_trace_policy
  COMMAND tank_target_trace_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

# twow-repo#751 part B (OB-15, design v1 + v1.1): run driver decisions (DungeonRunDriverPolicy.h) and the A <-> B boxes and
# member report store (DungeonRunBridge.h); the wiring is pinned by t/contracts.d/dungeon_run_driver_source_contract_tests.cmake.
add_executable(dungeon_run_driver_policy_tests
  "${PB_MODULE_DIR}/t/dungeon_run_driver_policy_tests.cpp")

target_link_libraries(dungeon_run_driver_policy_tests PRIVATE Threads::Threads)

target_include_directories(dungeon_run_driver_policy_tests PRIVATE
  "${PB_MODULE_DIR}/src/playerbot")

set_target_properties(dungeon_run_driver_policy_tests PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_test(NAME dungeon_run_driver_policy
  COMMAND dungeon_run_driver_policy_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
