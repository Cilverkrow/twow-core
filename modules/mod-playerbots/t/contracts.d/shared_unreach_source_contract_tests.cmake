cmake_policy(VERSION 3.16)
# twow-repo#703 CoA pick 1 (OB-10 COA-PICKS-OB10-20261207.md f9c25d06, OB-00 07.12.2026): the shared "no way" memory,
# AiPlayerbot.Path.SharedUnreach (0 off = default and rollback, 1 all, 2 cohort B, 3 cohort A; other = 0 + error line), .Bots (2..8,
# default 3), .Minutes (5..240, default 30). This contract pins that:
#   - the keys: member defaults, loader defaults and clamps, documented, echoed in byte order between Path.PosStuck.Minutes and
#     Path.TaxiCancelForm;
#   - key 0 is byte-equal behaviour (OB-10): the writer, the reader, the skip and the minute line each test the switch first;
#   - only near_stall marks (OB-10 07.12.): the near-zone give-up feeds with nearStall true, the stage-1 recompute with false, and the
#     stage-1 store is never published;
#   - ADR-0024 / OB-00: the reader takes no lock and never touches the store (atomics, then the published snapshot); the writer publishes
#     under its mutex before it raises the any-mark flag and logs after the lock; the minute line reads atomics only;
#   - the skip: CandidateSkipOf, takers only, after StaleObjective, counted as a suppressed turn-in route (no no_route park), once in
#     [SharedUnreachMin] skips=;
#   - the unit test is registered and keeps the OB-10 probe "the same bot counts only once".
# Every check_* collects "|reason" for each miss ("" when it holds); the negative probes at the end reuse them on mutated text.
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "shared unreach: PB_SOURCE_DIR is required")
endif()
if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "shared unreach: PB_MODULE_DIR is required")
endif()

set(TAG "shared unreach")

function(read_source path out_var)
  if(NOT EXISTS "${PB_SOURCE_DIR}/${path}")
    message(FATAL_ERROR "${TAG}: missing source ${path}")
  endif()
  file(READ "${PB_SOURCE_DIR}/${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_source("SharedUnreachPolicy.h" policy)
read_source("PlayerbotAIConfig.h" config_h)
read_source("PlayerbotAIConfig.cpp" config_cpp)
read_source("aiplayerbot.conf.dist.in" conf_dist)
read_source("TravelMgr.h" travel_h)
read_source("TravelMgr.cpp" travel_cpp)
read_source("RandomPlayerbotMgr.cpp" mgr_cpp)
read_source("strategy/actions/ChooseTravelTargetAction.cpp" choose)
file(READ "${PB_MODULE_DIR}/tests.cmake" tests)
string(REPLACE "\r" "" tests "${tests}")
file(READ "${PB_MODULE_DIR}/t/shared_unreach_policy_tests.cpp" unit_test)
string(REPLACE "\r" "" unit_test "${unit_test}")

# The text from first up to (not including) second; "" when either is missing.
function(region text first second out_var)
  set(${out_var} "" PARENT_SCOPE)
  string(FIND "${text}" "${first}" a)
  if(a EQUAL -1)
    return()
  endif()
  string(SUBSTRING "${text}" ${a} -1 rest)
  string(FIND "${rest}" "${second}" b)
  if(b EQUAL -1)
    return()
  endif()
  string(SUBSTRING "${rest}" 0 ${b} part)
  set(${out_var} "${part}" PARENT_SCOPE)
endfunction()

# Collectors: append "|why" to the caller's variable out on a miss.
function(need text what why out)
  string(FIND "${text}" "${what}" at)
  if(at EQUAL -1)
    set(${out} "${${out}}|${why}" PARENT_SCOPE)
  endif()
endfunction()

function(ban text what why out)
  string(FIND "${text}" "${what}" at)
  if(NOT at EQUAL -1)
    set(${out} "${${out}}|${why}" PARENT_SCOPE)
  endif()
endfunction()

function(before text first second why out)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(${out} "${${out}}|${why}" PARENT_SCOPE)
  endif()
endfunction()

function(count_is text what expected why out)
  set(n 0)
  set(rest "${text}")
  string(LENGTH "${what}" len)
  while(TRUE)
    string(FIND "${rest}" "${what}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR n "${n} + 1")
    math(EXPR from "${at} + ${len}")
    string(SUBSTRING "${rest}" ${from} -1 rest)
  endwhile()
  if(NOT n EQUAL expected)
    set(${out} "${${out}}|${why} (found ${n}, expected ${expected})" PARENT_SCOPE)
  endif()
endfunction()

# 1. The keys.
function(check_switch config_h config_cpp conf_dist out)
  set(r "")
  need("${config_h}" "    uint32 pathSharedUnreach = 0;" "member default 0" r)
  need("${config_h}" "    uint32 pathSharedUnreachBots = 3;" "member Bots 3" r)
  need("${config_h}" "    uint32 pathSharedUnreachMinutes = 30;" "member Minutes 30" r)
  need("${config_cpp}" "    pathSharedUnreach = uint32(config.GetIntDefault(\"AiPlayerbot.Path.SharedUnreach\", 0));\n    if (pathSharedUnreach > 3)\n    {\n        sLog.outError(\"[SharedUnreach] config key=Path.SharedUnreach value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)\", pathSharedUnreach);\n        pathSharedUnreach = 0;\n    }" "loader default 0, unknown mode off" r)
  need("${config_cpp}" "pathSharedUnreachBots = ai::shared_unreach::ClampBots(config.GetIntDefault(\"AiPlayerbot.Path.SharedUnreach.Bots\", int(ai::shared_unreach::DefaultBots)));" "Bots clamped" r)
  need("${config_cpp}" "pathSharedUnreachMinutes = ai::shared_unreach::ClampMinutes(config.GetIntDefault(\"AiPlayerbot.Path.SharedUnreach.Minutes\", int(ai::shared_unreach::DefaultMinutes)));" "Minutes clamped" r)
  need("${config_cpp}" "            {\"Path.PosStuck.Minutes\", Value(pathPosStuckMinutes)},\n            {\"Path.SharedUnreach\", Value(pathSharedUnreach)},\n            {\"Path.SharedUnreach.Bots\", Value(pathSharedUnreachBots)},\n            {\"Path.SharedUnreach.Minutes\", Value(pathSharedUnreachMinutes)},\n            {\"Path.TaxiCancelForm\", Value(pathTaxiCancelForm)}," "[ConfigEcho] in byte order" r)
  need("${conf_dist}" "\nAiPlayerbot.Path.SharedUnreach = 0\nAiPlayerbot.Path.SharedUnreach.Bots = 3\nAiPlayerbot.Path.SharedUnreach.Minutes = 30\n" "documented 0 / 3 / 30" r)
  count_is("${conf_dist}" "AiPlayerbot.Path.SharedUnreach =" 1 "one switch line in the dist" r)
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 2. The policy: pure (std only), Bots fits the ring, a running mark is not extended, the key is the [UnreachableTop] key.
function(check_policy policy out)
  set(r "")
  need("${policy}" "using Key = ai::unreachable_target::Key;" "the [UnreachableTop] key" r)
  need("${policy}" "constexpr std::uint32_t MaxBots = 8;" "Bots at most 8" r)
  need("${policy}" "constexpr std::size_t KeptGiveUps = 8;" "the ring keeps 8" r)
  need("${policy}" "    if (IsMarked(entry, nowMs) || botsOut < params.bots)\n        return false;" "distinct bots decide; a running mark is not extended" r)
  foreach(game "Player*" "Player const" "WorldTimer::" "sPlayerbotAIConfig" "std::mutex" "lock_guard" "#include \"playerbot/")
    ban("${policy}" "${game}" "policy is pure: ${game}" r)
  endforeach()
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 3. The writer: switch first (key 0 = nothing), roster only, the publish before the any-mark flag, the line after the lock; stage 1
#    goes to its own store and is never published.
function(check_writer travel out)
  set(r "")
  region("${travel}" "void ai::shared_unreach::NoteTurnInStall(" "\n}\n" fn)
  if(fn STREQUAL "")
    set(${out} "|writer missing" PARENT_SCOPE)
    return()
  endif()
  need("${fn}" "{\n    if (!sPlayerbotAIConfig.pathSharedUnreach || !bot)\n        return;\n" "key 0: the writer returns first" r)
  need("${fn}" "if (!sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) || bot->GetMap()->IsDungeon() || bot->InBattleGround())" "roster bots in the open world" r)
  need("${fn}" "std::unique_lock<std::mutex> lock(sharedUnreachMutex, std::try_to_lock);" "writer lock with wait count" r)
  region("${fn}" "        if (!nearStall)" "        else" stage1)
  need("${stage1}" "RecordGiveUp(sharedUnreachStage1Store," "stage 1 into its own store" r)
  ban("${stage1}" "Publish" "stage 1 never published" r)
  ban("${stage1}" "sharedUnreachAnyMark" "stage 1 never marks" r)
  before("${fn}" "PublishSharedUnreachSnapshot(nowMs);" "sharedUnreachAnyMark.store(true, std::memory_order_release);" "snapshot before the any-mark flag" r)
  before("${fn}" "compare_exchange_weak" "sLog.outBasic(\"[SharedUnreach] state=mark" "the mark line after the lock" r)
  count_is("${travel}" "RecordGiveUp(sharedUnreachStore," 1 "one writer of the mark store" r)
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 4. The feeds: near_stall marks, stage 1 only counts (OB-10 07.12.).
function(check_feeds travel out)
  set(r "")
  region("${travel}" "void TravelTarget::OnNearTurnInStall(uint32 questId)" "\n}\n" near)
  before("${near}" "unreachable_target::LongWindow().Add(key, questId, bot->GetGUIDLow());" "ai::shared_unreach::NoteTurnInStall(bot, tDestination->GetEntry(), dmap, dx, dy, questId, true);" "near_stall feeds as a give-up" r)
  region("${travel}" "case turnin_recovery::RecoveryAction::RecomputeRoute:" "case turnin_recovery::RecoveryAction::SuppressRouteAndCooldown:" stage1)
  before("${stage1}" "unreachable_target::LongWindow().Add(key, questId, bot->GetGUIDLow());" "ai::shared_unreach::NoteTurnInStall(bot, tDestination->GetEntry(), dmap, dx, dy, questId, false);" "stage 1 feeds as a count" r)
  ban("${stage1}" "questId, true);" "stage 1 never marks" r)
  count_is("${travel}" "ai::shared_unreach::NoteTurnInStall(bot, " 2 "exactly the two turn-in stall sites" r)
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 5. The reader: switch first, two atomics, then the published snapshot - never the mutex, never the store.
function(check_reader travel out)
  set(r "")
  region("${travel}" "bool ai::shared_unreach::IsMarked(" "\n}\n" fn)
  if(fn STREQUAL "")
    set(${out} "|reader missing" PARENT_SCOPE)
    return()
  endif()
  need("${fn}" "{\n    if (!sPlayerbotAIConfig.pathSharedUnreach)\n        return false;\n" "key 0: the reader returns first" r)
  before("${fn}" "if (!sharedUnreachAnyMark.load(std::memory_order_acquire) ||" "thread_local std::shared_ptr<ai::shared_unreach::Snapshot const> published;" "no-mark fast path first" r)
  need("${fn}" "published = std::atomic_load_explicit(&sharedUnreachPublished, std::memory_order_acquire);" "pointer only through atomic_load" r)
  foreach(lock "sharedUnreachMutex" "lock_guard" "unique_lock" "sharedUnreachStore" "sharedUnreachStage1Store" "fetch_add")
    ban("${fn}" "${lock}" "reader is lock-free and writes nothing shared: ${lock}" r)
  endforeach()
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 6. The minute line: switch first, atomics only, called once from the world-thread report pass.
function(check_minute travel mgr out)
  set(r "")
  region("${travel}" "void ai::shared_unreach::ReportMinute()" "\n}\n" fn)
  need("${fn}" "if (!sPlayerbotAIConfig.pathSharedUnreach || now < lastReport + 60)\n        return;" "key 0: no line" r)
  need("${fn}" "[SharedUnreachMin] switch=%u bots=%u minutes=%u keys=%u marked=%u giveups=%llu marks=%llu skips=%llu stage1_keys=%u " "line fields" r)
  need("${fn}" "\"stage1_seen=%llu would_mark_stage1=%llu writer_lock_waits=%llu writer_wait_us=%llu hold_us=%llu hold_us_max=%llu publishes=%llu \"" "lock time fields (OB-00)" r)
  ban("${fn}" "sharedUnreachMutex" "the world thread never takes the store mutex" r)
  ban("${fn}" "sharedUnreachStore" "the world thread never reads the store" r)
  count_is("${mgr}" "    ai::shared_unreach::ReportMinute();" 1 "minute line called once" r)
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 7. The skip: takers only, switch first, after StaleObjective, a suppressed turn-in route; counted once.
function(check_skip choose out)
  set(r "")
  region("${choose}" "bool SharedUnreachSkips(" "\n}\n" gate)
  need("${gate}" "{\n    return sPlayerbotAIConfig.pathSharedUnreach && position && destination->GetPurpose() == TravelDestinationPurpose::QuestTaker &&\n        ai::cohort::Applies(sPlayerbotAIConfig.pathSharedUnreach, bot->GetGUIDLow()) &&\n        ai::shared_unreach::IsMarked(destination->GetEntry(), position->getMapId(), position->getX(), position->getY()) &&\n        sRandomPlayerbotMgr.IsPersistentRosterMember(bot->GetGUIDLow()) && !ai->HasRealPlayerMaster();" "gate: switch first, takers, cohort, roster bot on its own" r)
  region("${choose}" "CandidateSkip CandidateSkipOf(" "\n}\n" skip_of)
  need("${skip_of}" "    if (SharedUnreachSkips(ai, bot, destination, position))\n        return CandidateSkip::SharedUnreach;" "the main loop asks the gate" r)
  # Review 07.12. (behaviour finding): the taker pre-check knows the mark - not now, never parked - or a marked taker makes every
  # request turn-in-only with no target for the whole mark. Right after the suppressions, before IsActive (the main loop's order).
  region("${choose}" "std::set<uint32> PreValidateTurnIns(" "\n}\n" prevalidate)
  need("${prevalidate}" "                if (SharedUnreachSkips(ai, bot, destination, point))\n                {\n                    notNowPoint = true;\n                    continue;\n                }" "the taker pre-check: a marked point is not now" r)
  before("${prevalidate}" "travelTarget->IsTurnInRouteSuppressed(destination, point))" "SharedUnreachSkips(ai, bot, destination, point)" "pre-check: after the suppressions" r)
  before("${prevalidate}" "SharedUnreachSkips(ai, bot, destination, point)" "if (!destination->IsActive(bot, info)" "pre-check: before IsActive" r)
  count_is("${choose}" "SharedUnreachSkips(" 3 "one gate, two askers" r)
  before("${skip_of}" "return CandidateSkip::StaleObjective;" "return CandidateSkip::SharedUnreach;" "after StaleObjective" r)
  need("${choose}" "                case CandidateSkip::SharedUnreach:\n                    // twow-repo#703 CoA pick 1: as a suppressed turn-in route (OB-10): a suppressed route, never a no_route park.\n                    ai->TellDebug(requester, \"Skipping quest taker that several bots could not reach.\", \"debug travel\");\n                    ++lastRejects.turnInSuppressed;\n                    ai::shared_unreach::NoteSkip();\n                    continue;" "counted as a suppressed turn-in route" r)
  count_is("${choose}" "ai::shared_unreach::NoteSkip();" 1 "skips counted in the main loop only (not the hub pre-loop)" r)
  count_is("${choose}" "ai::shared_unreach::IsMarked(" 1 "one read site" r)
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# 8. The unit test.
function(check_unit tests unit_test out)
  set(r "")
  need("${tests}" "add_test(NAME shared_unreach_policy\n  COMMAND shared_unreach_policy_tests" "unit test registered" r)
  need("${unit_test}" "\"one bot never marks\"" "OB-10 probe: the same bot counts only once" r)
  need("${unit_test}" "\"a running mark is not extended\"" "no extension tested" r)
  need("${unit_test}" "\"snapshot == store\"" "snapshot answers as the store" r)
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

set(failures "")
check_switch("${config_h}" "${config_cpp}" "${conf_dist}" r)
string(APPEND failures "${r}")
check_policy("${policy}" r)
string(APPEND failures "${r}")
check_writer("${travel_cpp}" r)
string(APPEND failures "${r}")
check_feeds("${travel_cpp}" r)
string(APPEND failures "${r}")
check_reader("${travel_cpp}" r)
string(APPEND failures "${r}")
check_minute("${travel_cpp}" "${mgr_cpp}" r)
string(APPEND failures "${r}")
check_skip("${choose}" r)
string(APPEND failures "${r}")
check_unit("${tests}" "${unit_test}" r)
string(APPEND failures "${r}")
need("${travel_h}" "void NoteTurnInStall(Player* bot, int32 entry, uint32 mapId, float x, float y, uint32 questId, bool nearStall);" "declared" failures)
if(NOT failures STREQUAL "")
  string(REPLACE "|" "\n  " text "${failures}")
  message(FATAL_ERROR "${TAG}:${text}")
endif()

# ---- negative probes: each mutation must be caught -----------------------------------------------------------------------
set(probes 0)
function(expect_caught reason what)
  if(reason STREQUAL "")
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  math(EXPR n "${probes} + 1")
  set(probes ${n} PARENT_SCOPE)
endfunction()

string(REPLACE "    uint32 pathSharedUnreach = 0;" "    uint32 pathSharedUnreach = 1;" m "${config_h}")
check_switch("${m}" "${config_cpp}" "${conf_dist}" r)
expect_caught("${r}" "member default 1")

string(REPLACE "\"AiPlayerbot.Path.SharedUnreach\", 0)" "\"AiPlayerbot.Path.SharedUnreach\", 1)" m "${config_cpp}")
check_switch("${config_h}" "${m}" "${conf_dist}" r)
expect_caught("${r}" "loader default 1")

string(REPLACE "    if (pathSharedUnreach > 3)\n" "    if (false)\n" m "${config_cpp}")
check_switch("${config_h}" "${m}" "${conf_dist}" r)
expect_caught("${r}" "no clamp of an unknown mode")

string(REPLACE "            {\"Path.SharedUnreach.Bots\", Value(pathSharedUnreachBots)},\n" "" m "${config_cpp}")
check_switch("${config_h}" "${m}" "${conf_dist}" r)
expect_caught("${r}" "not in [ConfigEcho]")

string(REPLACE "\nAiPlayerbot.Path.SharedUnreach = 0\n" "\nAiPlayerbot.Path.SharedUnreach = 1\n" m "${conf_dist}")
check_switch("${config_h}" "${config_cpp}" "${m}" r)
expect_caught("${r}" "documented 1")

# Key 0 = byte-equal behaviour (OB-10): every new path must test the switch first.
string(REPLACE "    if (!sPlayerbotAIConfig.pathSharedUnreach || !bot)\n        return;\n" "    if (!bot)\n        return;\n" m "${travel_cpp}")
check_writer("${m}" r)
expect_caught("${r}" "key 0: writer runs")

string(REPLACE "{\n    if (!sPlayerbotAIConfig.pathSharedUnreach)\n        return false;\n" "{\n" m "${travel_cpp}")
check_reader("${m}" r)
expect_caught("${r}" "key 0: reader runs")

string(REPLACE "    return sPlayerbotAIConfig.pathSharedUnreach && position && destination->GetPurpose()" "    return position && destination->GetPurpose()" m "${choose}")
check_skip("${m}" r)
expect_caught("${r}" "key 0: skip asked")

string(REPLACE "if (!sPlayerbotAIConfig.pathSharedUnreach || now < lastReport + 60)" "if (now < lastReport + 60)" m "${travel_cpp}")
check_minute("${m}" "${mgr_cpp}" r)
expect_caught("${r}" "key 0: minute line written")

# Only near_stall marks.
string(REPLACE "questId, false);" "questId, true);" m "${travel_cpp}")
check_feeds("${m}" r)
expect_caught("${r}" "stage 1 marks")

string(REPLACE "RecordGiveUp(sharedUnreachStage1Store," "RecordGiveUp(sharedUnreachStore," m "${travel_cpp}")
check_writer("${m}" r)
expect_caught("${r}" "stage 1 into the mark store")

# Lock-free reader, ordered publish, world thread without the mutex.
string(REPLACE "    thread_local std::shared_ptr<ai::shared_unreach::Snapshot const> published;\n" "    std::lock_guard<std::mutex> lock(sharedUnreachMutex);\n    thread_local std::shared_ptr<ai::shared_unreach::Snapshot const> published;\n" m "${travel_cpp}")
check_reader("${m}" r)
expect_caught("${r}" "reader takes the store mutex")

string(REPLACE "            if (marked || evictedMark)\n                PublishSharedUnreachSnapshot(nowMs);\n            if (marked)\n                sharedUnreachAnyMark.store(true, std::memory_order_release);\n"
  "            if (marked)\n                sharedUnreachAnyMark.store(true, std::memory_order_release);\n            if (marked || evictedMark)\n                PublishSharedUnreachSnapshot(nowMs);\n" m "${travel_cpp}")
check_writer("${m}" r)
expect_caught("${r}" "any-mark flag before the snapshot")

string(REPLACE "    std::shared_ptr<ai::shared_unreach::Snapshot const> const published = std::atomic_load(&sharedUnreachPublished);\n" "    std::lock_guard<std::mutex> lock(sharedUnreachMutex);\n    std::shared_ptr<ai::shared_unreach::Snapshot const> const published = std::atomic_load(&sharedUnreachPublished);\n" m "${travel_cpp}")
check_minute("${m}" "${mgr_cpp}" r)
expect_caught("${r}" "world thread takes the store mutex")

string(REPLACE "    ai::shared_unreach::ReportMinute();" "    // gone" m "${mgr_cpp}")
check_minute("${travel_cpp}" "${m}" r)
expect_caught("${r}" "minute line not called")

# The skip.
string(REPLACE " && destination->GetPurpose() == TravelDestinationPurpose::QuestTaker &&" " &&" m "${choose}")
check_skip("${m}" r)
expect_caught("${r}" "skip for every purpose")

string(REPLACE "                    ++lastRejects.turnInSuppressed;\n                    ai::shared_unreach::NoteSkip();\n" "                    ai::shared_unreach::NoteSkip();\n" m "${choose}")
check_skip("${m}" r)
expect_caught("${r}" "skip not counted as a suppressed route (no_route park)")

string(REPLACE "                if (SharedUnreachSkips(ai, bot, destination, point))\n                {\n                    notNowPoint = true;\n                    continue;\n                }\n" "" m "${choose}")
check_skip("${m}" r)
expect_caught("${r}" "the taker pre-check does not know the mark (turn-in-only request without a target)")

string(REPLACE "    if (IsMarked(entry, nowMs) || botsOut < params.bots)\n" "    if (botsOut < params.bots)\n" m "${policy}")
check_policy("${m}" r)
expect_caught("${r}" "a running mark is extended")

if(NOT probes EQUAL 19)
  message(FATAL_ERROR "${TAG}: expected 19 negative probes, ran ${probes}")
endif()
message(STATUS "${TAG}: contract OK, ${probes} negative probes caught")
