cmake_policy(VERSION 3.16)
# A3 step 6 T30-1 "Direktiven ADHOC/QUEST" (design ws-10/cli-grp/a3-schritt6/DESIGN-T30-MANAGER-DIREKTIVEN-20261109.md v1.1,
# owner decisions F1-F16 = (a); interface A3-S3-T30-SCHNITTSTELLE.md R10). Everything new sits behind
# AiPlayerbot.BotGroups.Manager.Types (default 0) and BotGroups.Manager. This contract pins:
#   (a) the switch: default 0 in the member, the loader (read straight into the member, as config_echo wants; the sign check
#       derived from it), the dist file and the echo (sorted); negative and reserved bits masked; Types acts as 0 without
#       StatusSeconds (F9 (a));
#   (b) Types 0 is a no-op: the directive pass returns before any work, the call site runs only with Manager or held groups,
#       the read view answers from one atomic without a lock while it is empty, Blocks = OwnsBot || IsManaged, the minute
#       line only with a type on or a held group, RunJoin's manager branch only for manager joins;
#   (c) the one directive post: exactly one ai::supervisor::Post( in the module, in GroupManager.cpp, behind the R10 gate
#       (supervisor on and Applies), a false return counted as dir_dropped / directive_dropped; PostDirectiveAck has one caller
#       (T02-GROUP SupervisorGroup.cpp SendAck; declaration, definition, caller = 3);
#   (d) the manager's ops: QueueManagerJoin / QueueManagerLeave / TakeManagerOutcomes called only from GroupManager.cpp; the
#       manager reads map keys only (no Player* dereference); the engine header and the view header are pure;
#   (e) the gates G1-G12 (design 4; G9 = no gate by F15 (a)) in their places, with a census of every Blocks / IsManaged call;
#   (f) the S7 mirrors (design 3.6) at every listed place;
#   (g) the pass order (design 2.2, M15/M16) and the op budget;
#   (h) the [GroupMgr] minute lines with fixed fields and the line cap, and the 5.2 formed / gap event fields;
#   (h2) the cohort filter (Owns) in front of the candidates and the foreign leaves;
#   (h3) after a resume the inbox pass drains the whole ring (bounded by its capacity) and stores none of it (OB-10 10.11.);
#   (h4) the directive seq and the group serial: process-wide monotonic, never reset (only NextSeq / NextSerial move them,
#       the engine is never re-made), the seq never 0, the serial's low 16 bits never 0 nor those of a group still held; an
#       ack matches only its own directive, any other is ack_stale and nothing else;
#   (h5) the T02-GROUP read IsManaged(guid, serial): a live member under that wire serial, the atomic fast path, no log, no
#       allocation, the lock only for the lookup (both IsManaged overloads); one caller of the two-argument overload (T02-GROUP
#       ManagedNow, 3 mentions: declaration, definition, caller); kOrphanGraceMs;
#   (h6) T30-1b (agreed with CLI-Projekt, OB-00 10.11.): ack state 4 "left" (kAckLeft, the serial in b16-31 of the state
#       word) handled before the seq match, only with seq 0 and the serial of the bot's current group; the end reasons
#       bot_left_done/lost/off appended before Count; the ack reason names 21-27; osc (kOscSec 900) and self_left at the end
#       of minute2 (the minute line's loop stops at lines_dropped), skip_unknown_30m last on minute2; the dist text;
#   (h8) T30-1d (OB-10 review of R9, B4; CLI-Projekt 11.11.): a QUEST follower on another map than its leader - the counters
#       appended after left_stale, the minute2 tail (max, open and open age last), the base accrued for acked followers only,
#       an episode opened / closed only on fresh snapshots of both in QuestRules and counted only once confirmed (else
#       follow_other_map_short), closed as end=ended in EndMember and MarkLeft (so switch_off and disarm close it), end=gone in
#       ForgetGone, end=resume at the last pass before a gap, the write census, kOtherMapLongMs 600000, the line, the dist text;
#   (i) the unit tests registered and run.
# Pure rules: t/group_directive_policy_tests.cpp, t/group_manager_policy_tests.cpp, t/adhoc_group_policy_tests.cpp. Every
# check_* reads the source texts from the variables below and returns "" when it holds, else the reason; the negative probes
# at the end mutate one variable, rerun the check and restore it.
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "a3s6 t30 directives: PB_SOURCE_DIR is required")
endif()
if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "a3s6 t30 directives: PB_MODULE_DIR is required")
endif()

set(TAG "a3s6 t30 directives")

function(read_file path out_var)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "${TAG}: missing file ${path}")
  endif()
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(fail_if reason)
  if(NOT "${reason}" STREQUAL "")
    message(FATAL_ERROR "${TAG}: ${reason}")
  endif()
endfunction()

# A probe must be caught by the check it aims at, not by a needle it broke on the way.
function(expect_reason what reason pattern)
  if("${reason}" STREQUAL "")
    message(FATAL_ERROR "${TAG}: negative probe not caught: ${what}")
  endif()
  if(NOT "${reason}" MATCHES "${pattern}")
    message(FATAL_ERROR "${TAG}: negative probe ${what} caught by another check: ${reason}")
  endif()
endfunction()

function(count_text text needle out)
  set(n 0)
  set(rest "${text}")
  string(LENGTH "${needle}" nl)
  while(TRUE)
    string(FIND "${rest}" "${needle}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR n "${n} + 1")
    math(EXPR at "${at} + ${nl}")
    string(SUBSTRING "${rest}" ${at} -1 rest)
  endwhile()
  set(${out} ${n} PARENT_SCOPE)
endfunction()

# The text from the first `start` up to and including the first `stop` after it ("" when start or stop is missing).
function(region text start stop out)
  set(${out} "" PARENT_SCOPE)
  string(FIND "${text}" "${start}" at)
  if(at EQUAL -1)
    return()
  endif()
  string(SUBSTRING "${text}" ${at} -1 rest)
  string(FIND "${rest}" "${stop}" end)
  if(end EQUAL -1)
    return()
  endif()
  string(LENGTH "${stop}" sl)
  math(EXPR end "${end} + ${sl}")
  string(SUBSTRING "${rest}" 0 ${end} body)
  set(${out} "${body}" PARENT_SCOPE)
endfunction()

# Code without // comments (the comments name what the code must not do).
function(strip_comments text out)
  string(REGEX REPLACE "//[^\n]*" "" code "${text}")
  set(${out} "${code}" PARENT_SCOPE)
endfunction()

set(SRC "${PB_SOURCE_DIR}")
set(ACT "${PB_SOURCE_DIR}/strategy/actions")
read_file("${SRC}/PlayerbotAIConfig.h" config_h)
read_file("${SRC}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${SRC}/aiplayerbot.conf.dist.in" conf_dist)
read_file("${SRC}/GroupManagerPolicy.h" gm_policy)
read_file("${SRC}/GroupDirectivePolicy.h" dpol)
read_file("${SRC}/ManagerInboxPolicy.h" inbox_h)
read_file("${SRC}/GroupManagerView.h" view_h)
read_file("${SRC}/GroupManager.h" mgr_h)
read_file("${SRC}/GroupManager.cpp" mgr_cpp)
read_file("${SRC}/GroupOps.cpp" ops_cpp)
read_file("${SRC}/RandomPlayerbotMgr.cpp" rpm)
read_file("${SRC}/PlayerbotAI.cpp" ai_cpp)
read_file("${SRC}/AdhocGroupPolicy.h" adhoc_policy)
read_file("${SRC}/AdhocGroupWorld.cpp" adhoc_world)
read_file("${SRC}/QuestGroupWorld.cpp" s7_world)
read_file("${SRC}/QuestBand.cpp" questband)
read_file("${SRC}/TravelMgr.cpp" travel)
read_file("${SRC}/strategy/triggers/StuckTriggers.h" stuck)
read_file("${ACT}/AdhocGroupAction.cpp" adhoc_action)
read_file("${ACT}/LeaveGroupAction.cpp" leave)
read_file("${ACT}/InviteToGroupAction.cpp" invite)
read_file("${ACT}/AcceptInvitationAction.h" accept)
read_file("${ACT}/BattleGroundJoinAction.cpp" bgjoin)
read_file("${ACT}/ReleaseSpiritAction.h" repop)
read_file("${ACT}/ChooseTravelTargetAction.cpp" choose_travel)
read_file("${ACT}/ShareQuestAction.cpp" share)
read_file("${PB_MODULE_DIR}/tests.cmake" tests_cmake)
read_file("${PB_MODULE_DIR}/t/group_directive_policy_tests.cpp" unit_test)
read_file("${PB_MODULE_DIR}/t/group_manager_policy_tests.cpp" gm_test)
read_file("${PB_MODULE_DIR}/t/adhoc_group_policy_tests.cpp" adhoc_test)

file(GLOB_RECURSE all_files "${PB_SOURCE_DIR}/*.cpp" "${PB_SOURCE_DIR}/*.h")
list(SORT all_files)
set(all_sources "")
set(other_sources "")   # every file but GroupManager.cpp, GroupOps.{h,cpp}
foreach(f IN LISTS all_files)
  file(READ "${f}" t)
  string(REPLACE "\r" "" t "${t}")
  string(APPEND all_sources "${t}\n")
  get_filename_component(fname "${f}" NAME)
  if(NOT fname MATCHES "^(GroupManager\\.cpp|GroupOps\\.h|GroupOps\\.cpp)$")
    string(APPEND other_sources "${t}\n")
  endif()
endforeach()
set(extra "")   # probes add a use here

# ---- (a) the switch ---------------------------------------------------------------------------------------------------------
function(check_switch out)
  foreach(pair "config_h|    uint32 botGroupsManagerTypes = 0;"
      "config_cpp|    botGroupsManagerTypes = uint32(config.GetIntDefault(\"AiPlayerbot.BotGroups.Manager.Types\", 0));\n    int32 const typesRaw = int32(botGroupsManagerTypes);"
      "config_cpp|        uint32 const masked = typesRaw < 0 ? 0u : ai::group_mgr::SanitizeTypes(botGroupsManagerTypes);"
      "config_cpp|        botGroupsManagerTypes = ai::group_mgr::EffectiveTypes(botGroupsManagerTypes, botGroupsManagerStatusSeconds);"
      "conf_dist|\nAiPlayerbot.BotGroups.Manager.Types = 0\n"
      "gm_policy|    return statusSeconds ? SanitizeTypes(types) : 0u;"
      "gm_policy|    return SanitizeTypes(types) != 0 && Applies(mode, guidLow);"
      "gm_policy|constexpr std::uint32_t kTypesActive = kTypeAdhoc | kTypeQuest | kTypeDungeon;")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "switch: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The echo: one entry, sorted between StatusSeconds and OpQueue.
  string(FIND "${config_cpp}" "            {\"BotGroups.Manager.StatusSeconds\", Value(botGroupsManagerStatusSeconds)},\n            {\"BotGroups.Manager.Types\", Value(botGroupsManagerTypes)},\n            {\"BotGroups.OpQueue\", Value(botGroupsOpQueue)}," at)
  count_text("${config_cpp}" "\"BotGroups.Manager.Types\"" n)
  if(at EQUAL -1 OR NOT n EQUAL 1)
    set(${out} "switch: the echo entry BotGroups.Manager.Types is missing, doubled or out of order" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (b) Types 0 is a no-op -------------------------------------------------------------------------------------------------
function(check_noop out)
  region("${mgr_cpp}" "void WorldThreadManager::RunDirectives(" "\n}\n" run)
  # T30-1c: types = LiveTypesNow() (Types after the StatusSeconds rule, 0 below arbiter 2; pinned in check_t30_1c).
  string(FIND "${run}" "    std::uint32_t const types = LiveTypesNow();\n    if (!types && !engine_.HasGroups())\n    {\n        acks_.clear();\n        return;\n    }\n" early)
  string(FIND "${run}" "group_ops::TakeManagerOutcomes(" take)
  if(early EQUAL -1 OR take EQUAL -1 OR NOT early LESS take)
    set(${out} "no-op: RunDirectives does not return before any work while Types is 0 and nothing is held" PARENT_SCOPE)
    return()
  endif()
  string(FIND "${rpm}" "        if (sPlayerbotAIConfig.botGroupsManager || ai::group_mgr::WorldManager().HasGroups())\n            ai::group_mgr::WorldManager().Update(GetAllBots(), uint32(time(nullptr)));" at)
  if(at EQUAL -1)
    set(${out} "no-op: the call site is not gated on Manager || HasGroups()" PARENT_SCOPE)
    return()
  endif()
  foreach(needle "    bool Any() const { return any_.load(std::memory_order_acquire); }"
      "        if (!Any())\n            return false;\n        std::lock_guard<std::mutex> lock(mutex_);\n        auto const it = bots_.find(low);"
      "        if (!Any() || !coreGroupId)\n            return false;"
      "        bool const any = !bots.empty();"
      "    std::atomic<bool> any_{ false };"
      "        return queueUsed_.load(std::memory_order_acquire) ? questQueue_.QueuedAge(low, questId, nowSec) : 0u;"
      "        if (r.types || HasGroups() || finalFlush)"
      # T30-1e (R9 P5): the one extra print is the pass that empties the registry with Types 0 (nothing held = no line).
      "        bool const finalFlush = !r.types && heldAtPassStart_ && !HasGroups();\n        if (!finalFlush && in.nowMs - minuteStartMs_ < 60000)\n            return;"
      "        heldAtPassStart_ = HasGroups();"
      "        minute_ = MinuteCounts();\n        if (finalFlush)\n            minuteStarted_ = false;")
    string(FIND "${dpol}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "no-op: GroupDirectivePolicy.h fast path missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  count_text("${dpol}" "        heldAtPassStart_ = " n)
  if(NOT n EQUAL 1)
    set(${out} "no-op: heldAtPassStart_ is set ${n} times (1 expected: the start of Pass)" PARENT_SCOPE)
    return()
  endif()
  region("${dpol}" "    void Pass(PassInput const& in, Rules const& r, Io& io)" "        ApplyOutcomes(in, io);" pass)
  string(FIND "${pass}" "        heldAtPassStart_ = HasGroups();" at)
  if(at EQUAL -1)
    set(${out} "no-op: heldAtPassStart_ is not taken before the pass changes the registry" PARENT_SCOPE)
    return()
  endif()
  foreach(needle
      "bool OwnsBot(std::uint32_t guidLow)\n{\n    // T30-1c: below arbiter 2 the manager owns no bot (Types acts like 0), so the legacy paths stay open for the cohort.\n    // SupervisorOn trap: a bot without the supervisor gets no directive, so the manager does not own it either.\n    return OwnsLive(sPlayerbotAIConfig.botGroupsManager, LiveTypesNow(), sPlayerbotAIConfig.supervisor, guidLow);\n}"
      "bool IsManaged(std::uint32_t guidLow)\n{\n    ViewEntry v;\n    return WorldManager().Directives().View().Find(guidLow, v);\n}"
      "bool Blocks(std::uint32_t guidLow)\n{\n    return OwnsBot(guidLow) || IsManaged(guidLow);\n}"
      "    return WorldManager().Directives().View().Find(guidLow, v) ? v.questRole : std::uint8_t(0);"
      "    if (!WorldManager().Directives().View().KeyOf(coreGroupId, v))\n        return false;")
    string(FIND "${mgr_cpp}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "no-op: GroupManager.cpp read view missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # RunJoin: the manager branch only for a manager join (the ad-hoc action's joins keep reason 0).
  foreach(needle "        bool const questJoin = (op.reason & kJoinManager) && (op.reason & kJoinQuest);"
      "    if (op.reason & kJoinManager)\n    {\n        if (group->GetMembersCount() == 2)")
    string(FIND "${ops_cpp}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "no-op: RunJoin missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (c) the one directive post (R10) -----------------------------------------------------------------------------------------
set(R10_POST "        if (sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, low))\n            return ai::supervisor::Post(low, event);\n        return false;")
function(check_post out)
  strip_comments("${all_sources}${extra}" code)
  count_text("${code}" "supervisor::Post(" n_all)
  count_text("${mgr_cpp}" "${R10_POST}" n_r10)
  if(NOT n_all EQUAL 1 OR NOT n_r10 EQUAL 1)
    set(${out} "post: supervisor::Post( called ${n_all} times in the module, the R10-gated post ${n_r10} times in GroupManager.cpp (1 and 1 expected)" PARENT_SCOPE)
    return()
  endif()
  # A dropped post fails closed: counted and the member ended with directive_dropped.
  foreach(needle "Cnt::DirDropped" "EndReason::DirectiveDropped" "io.PostDirective(")
    string(FIND "${dpol}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "post: GroupDirectivePolicy.h missing ${needle} (fail closed on a dropped post)" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # PostDirectiveAck: declaration, definition and the one T02-GROUP caller (SupervisorGroup.cpp SendAck).
  count_text("${code}" "PostDirectiveAck(" n_ack)
  if(NOT n_ack EQUAL 3)
    set(${out} "post: PostDirectiveAck( appears ${n_ack} times (3 expected: declaration, definition, the T02-GROUP caller SendAck)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (d) the manager's ops and the pure headers ----------------------------------------------------------------------------------
function(check_ops out)
  strip_comments("${other_sources}${extra}" others)
  foreach(fn "QueueManagerJoin(" "QueueManagerLeave(" "TakeManagerOutcomes(")
    count_text("${others}" "${fn}" n_other)
    count_text("${mgr_cpp}" "group_ops::${fn}" n_mgr)
    if(NOT n_other EQUAL 0 OR NOT n_mgr EQUAL 1)
      set(${out} "ops: ${fn} called ${n_other} times outside GroupManager.cpp / GroupOps, ${n_mgr} in GroupManager.cpp (0 and 1 expected)" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # Map keys only: no Player* is dereferenced, no map value read (m2: the op path looks the bots up itself).
  foreach(bad "->second" ".second" "Player*>::" "bot->" "player->" "->Get" "->Is" "FindPlayer" "GetBotAI(" "ObjectAccessor")
    string(FIND "${mgr_cpp}" "${bad}" at)
    if(NOT at EQUAL -1)
      set(${out} "ops: GroupManager.cpp reads beyond the map keys (${bad})" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

function(check_pure out)
  string(REGEX MATCHALL "#include [<\"][^>\"]+[>\"]" includes "${dpol}")
  foreach(inc IN LISTS includes)
    if(NOT inc MATCHES "^#include (\"(GroupManagerPolicy|ManagerInboxPolicy|GroupGatherPolicy|AdhocGroupPolicy|QuestGroupPolicy|SupervisorPolicy|GroupOpPolicy|GroupDeadQuestPolicy|LeadProbePolicy|KeepTogetherPolicy|DungeonGroupPolicy)\\.h\"|<(algorithm|atomic|cstddef|cstdint|cstdio|cstring|iterator|mutex|unordered_map|vector)>)$")
      set(${out} "pure: GroupDirectivePolicy.h has a non-pure include: ${inc}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  strip_comments("${dpol}" dcode)
  string(REPLACE "ManagedGroup*" "" dcode "${dcode}")   # the engine's own record, not the game's Group*
  foreach(word "sPlayerbotAIConfig" "sObjectMgr" "sLog" "Player*" "Group*" "PlayerbotAI" "ObjectAccessor" "WorldTimer" "time(")
    string(FIND "${dcode}" "${word}" at)
    if(NOT at EQUAL -1)
      set(${out} "pure: GroupDirectivePolicy.h names ${word}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  string(REGEX MATCHALL "#include [<\"][^>\"]+[>\"]" vincludes "${view_h}")
  if(NOT "${vincludes}" STREQUAL "#include <cstdint>")
    set(${out} "pure: GroupManagerView.h includes more than <cstdint> (${vincludes})" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (e) the gates G1-G12 ----------------------------------------------------------------------------------------------------
# Each gate: the source variable, the function it sits in (searched after it), the gate text.
set(G1_VAR adhoc_action)
set(G1_AT "bool AdhocGroupAction::isUseful()")
set(G1 "        !group_mgr::Blocks(bot->GetGUIDLow());   // G1 (T30-1)")
set(G2_VAR adhoc_world)
set(G2_AT "bool IsCandidateBot(Player* player)\n{")
set(G2 "    return CandidateFacts(player) && !group_mgr::Blocks(player->GetGUIDLow());")
set(G3_VAR adhoc_world)
set(G3_AT "bool Eligible(Player* bot)\n{")
set(G3 "!bot->InBattleGround() && !bot->InBattleGroundQueue() && !group_mgr::Blocks(bot->GetGUIDLow());   // G3 (T30-1)")
set(G4_VAR adhoc_world)
set(G4_AT "void WorldThreadManager::SweepHelpers(")
set(G4 "        facts.managerOwns = group_mgr::Blocks(it->first);   // G4 (T30-1)\n        HelperExit const exit = DecideHelperExit(facts);")
set(G4P_VAR adhoc_policy)
set(G4P_AT "inline HelperExit DecideHelperExit(")
set(G4P "    if (f.transient || (f.helping && !f.managerOwns))")
set(G5_VAR s7_world)
set(G5_AT "bool Eligible(Player* bot)\n{")
set(G5 "        !group_mgr::Blocks(bot->GetGUIDLow());   // G5 (T30-1)")
set(G6_VAR leave)
set(G6_AT "    bool LeaveFarAwayAction::isUseful()")
set(G6 "        if (group_mgr::Blocks(bot->GetGUIDLow()))\n            return false;")
set(G7_VAR invite)
set(G7_AT "    bool InviteNearbyToGroupAction::isUseful()")
set(G7 "        if (group_mgr::Blocks(bot->GetGUIDLow()) && !ai->HasRealPlayerMaster())\n            return false;")
set(G8_VAR accept)
set(G8_AT "            Player* inviter = sObjectMgr.GetPlayer(grp->GetLeaderGuid());")
set(G8 "            if (event.getSource() != group_ai_refresh::GroupOpSource && group_mgr::Blocks(bot->GetGUIDLow()) && !::IsRealPlayer(inviter))\n            {")
# M5: G8 declines through the op queue whatever BotGroups.WritePath says; the direct decline only when the push is refused.
set(G8Q_VAR accept)
set(G8Q_AT "            if (event.getSource() != group_ai_refresh::GroupOpSource && group_mgr::Blocks(bot->GetGUIDLow()) && !::IsRealPlayer(inviter))")
set(G8Q "                if (!group_ai_refresh::IsWorldManagerSource(event.getSource()) && group_ops::QueueAccept(ai, inviter->GetGUIDLow(), true))\n                    return false;\n                WorldPacket data(SMSG_GROUP_DECLINE, 10);")
set(G10_VAR invite)
set(G10_AT "    bool JoinGroupAction::Execute(Event& event)")
set(G10 "        if (master && group_mgr::Blocks(bot->GetGUIDLow()) && GetBotAI(master) && !GetBotAI(master)->IsRealPlayer())\n            return false;")
set(G10L_VAR invite)
set(G10L_AT "    bool LfgAction::Execute(Event& event)")
set(G10L "        if (requester && group_mgr::Blocks(bot->GetGUIDLow()) && GetBotAI(requester) && !GetBotAI(requester)->IsRealPlayer())\n            return false;")
set(G11_VAR leave)
set(G11_AT "    bool LeaveGroupAction::Execute(Event& event)")
set(G11 "        if (master && master != bot && group_mgr::IsManaged(bot->GetGUIDLow()))\n        {\n            PlayerbotAI* const masterAi = GetBotAI(master);\n            if (masterAi && !masterAi->IsRealPlayer())\n                return false;")
set(G12_VAR bgjoin)
set(G12_AT "bool BGJoinAction::gatherArenaTeam(ArenaType type)\n{")
set(G12 "    if (ai::group_mgr::IsManaged(bot->GetGUIDLow()))\n        return false;")
set(G12M_VAR bgjoin)
set(G12M_AT "bool BGJoinAction::gatherArenaTeam(ArenaType type)\n{")
set(G12M "            if (ai::group_mgr::IsManaged(member->GetGUIDLow()))\n                continue;")
# V4 D1/D2 (twow-repo#517, drift note DRIFT-517-20261205: OB-10 + CLI-GRP 05.12.2026): the battleground fill on the world
# thread. G13: a bot the manager owns or holds is no fill candidate; G13Q: a queued fill bot it takes meanwhile leaves the
# queue; G13A: nor is it an announcer; G14: an invited fill bot the manager holds declines ("managed", bg_decline_managed=).
set(G13_VAR rpm)
set(G13_AT "bool RandomPlayerbotMgr::IsBgFillCandidate(Player* bot) const\n{")
set(G13 "    if (ai::group_mgr::Blocks(guid))\n        return false;\n    // Not in a dungeon, raid, battleground or arena map.")
set(G13Q_VAR rpm)
set(G13Q_AT "bool RandomPlayerbotMgr::IsBgFillStillFree(Player* bot, PlayerbotAI* ai) const\n{")
set(G13Q "    if (ai::group_mgr::Blocks(guid))\n        return false;\n    if (OnForcedTravel(ai))\n        return false;\n    return !bot->InBattleGround() && !bot->GetMap()->Instanceable();\n}")
set(G13A_VAR rpm)
set(G13A_AT "bool RandomPlayerbotMgr::IsBgAnnouncerFit(Player* bot) const\n{")
set(G13A "    if (ai::group_mgr::Blocks(bot->GetGUIDLow()))\n        return false;\n    PlayerbotAI* ai = GetBotAI(bot);\n    if (!ai || ai->HasRealPlayerMaster())")
set(G14_VAR rpm)
set(G14_AT "void RandomPlayerbotMgr::UpdateBgFillMembers()")
set(G14 "        else if (invited && ai::group_mgr::IsManaged(guid))\n        {\n            leaveReason = \"managed\";\n            managedDecline = true;\n        }\n        else if (invited && !IsBgFillInviteStillFit(bot, ai))")
set(GATES G1 G2 G3 G4 G4P G5 G6 G7 G8 G8Q G10 G10L G11 G12 G12M G13 G13Q G13A G14)
# The census: every Blocks / IsManaged call in the module (code only). A new or a dropped caller changes the count: add it to
# the gate list above (design 4) or explain it here. Blocks: G1, G2, G3, G4, G5, G6, G7, G8, G10 x2, G13, G13Q, G13A = 13.
# IsManaged: the status hook, G11, G12 x2, T02-GROUP's ManagedNow (SupervisorGroup.cpp, the two-argument read: serial) and
# G14 = 6.
set(N_BLOCKS 13)
set(N_MANAGED 6)

function(check_gates out)
  foreach(g IN LISTS GATES)
    set(text "${${${g}_VAR}}")
    string(FIND "${text}" "${${g}_AT}" fn_at)
    if(fn_at EQUAL -1)
      set(${out} "gates: ${g}: ${${g}_VAR} lacks ${${g}_AT}" PARENT_SCOPE)
      return()
    endif()
    string(SUBSTRING "${text}" ${fn_at} -1 rest)
    string(FIND "${rest}" "${${g}}" at)
    if(at EQUAL -1)
      set(${out} "gates: ${g} missing in ${${g}_VAR} after ${${g}_AT}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # G9 (F15 (a)): the repop leave stays as it is, no gate.
  string(FIND "${repop}" "group_mgr::" at)
  if(NOT at EQUAL -1)
    set(${out} "gates: G9 is no gate by F15 (a); ReleaseSpiritAction.h must not ask the group manager" PARENT_SCOPE)
    return()
  endif()
  strip_comments("${all_sources}${extra}" code)
  count_text("${code}" "group_mgr::Blocks(" nb)
  count_text("${code}" "group_mgr::IsManaged(" nm)
  if(NOT nb EQUAL N_BLOCKS OR NOT nm EQUAL N_MANAGED)
    set(${out} "gates: census: group_mgr::Blocks( ${nb} times, group_mgr::IsManaged( ${nm} times (${N_BLOCKS} and ${N_MANAGED} expected)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (f) the S7 mirrors (design 3.6) -------------------------------------------------------------------------------------------
set(MIRROR_LEADER_S7 "        quest_groups::NoteLeaderStuck(ai);\n        posStuck.Reset();\n        return false;\n    }")
set(MIRROR_LEADER "    if (group_mgr::QuestRoleOf(bot->GetGUIDLow()) == 2)\n    {\n        ai->NoteManagerLeaderStuck();\n        posStuck.Reset();\n        return false;\n    }")
function(check_mirrors out)
  foreach(pair
      "questband|qb::QueuedFree(std::max(ai::quest_groups::QueuedAge(bot->GetGUIDLow(), questId),\n                    ai::group_mgr::QueuedAge(bot->GetGUIDLow(), questId)), queuedFreeMinutes))"
      "choose_travel|(ai::quest_groups::QueuedAge(bot->GetGUIDLow(), questId) ||\n                                ai::group_mgr::QueuedAge(bot->GetGUIDLow(), questId)))"
      "travel|    if (quest_groups::IsMember(ai) || group_mgr::IsQuestMember(ai->GetBot()->GetGUIDLow()))"
      "travel|!quest_groups::IsMember(ai) &&\n            !group_mgr::IsQuestMember(bot->GetGUIDLow()))"
      "travel|        quest_groups::IsFollower(ai) ||   // twow-repo#627 S7: a follower goes where its leader goes (the leader stays watched)\n        group_mgr::IsQuestFollower(bot->GetGUIDLow());"
      "share|!quest_groups::IsMember(ai) &&\n        !group_mgr::IsQuestMember(bot->GetGUIDLow());"
      "stuck|        uint8 const role = std::max<uint8>(ai->GetQuestGroupRole(), group_mgr::QuestRoleOf(bot->GetGUIDLow()));"
      "ai_cpp|    if (managerPosStuck && ai::group_mgr::QuestRoleOf(bot->GetGUIDLow()) != 2)\n        managerPosStuck = false;\n    edge.posStuck = managerPosStuck;")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "mirrors: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The manager QUEST leader's PosStuck mark: right after the S7 leader block, before the episode logic.
  string(FIND "${travel}" "${MIRROR_LEADER_S7}" s7)
  string(FIND "${travel}" "${MIRROR_LEADER}" mgr)
  if(s7 EQUAL -1 OR mgr EQUAL -1 OR NOT s7 LESS mgr)
    set(${out} "mirrors: TravelMgr.cpp: the manager leader-stuck block is missing or not after the S7 one" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (g) the pass order (2.2, M15/M16) and the op budget -------------------------------------------------------------------------
function(check_order out)
  string(FIND "${mgr_cpp}" "void WorldThreadManager::Update(std::map<std::uint32_t, Player*> const& bots, std::uint32_t now)\n{\n    ++passes_;\n    std::uint32_t const nowMs = WorldTimer::getMSTime();\n    mgrMs_ = AdvanceClock(mgrMs_, clockLastMs_, nowMs, sPlayerbotAIConfig.randomBotUpdateInterval);\n    DrainInbox(bots, nowMs);\n    RunDirectives(bots, nowMs, now);\n    RunGather(nowMs);\n}" at)
  if(at EQUAL -1)
    # T33-0 (design T33 v1.1 2.5): the manager clock before the drain, the measurement-only meeting shadow after the directive pass.
    set(${out} "order: Update is not clock, drain, the directive pass, then the T33-0 meeting shadow" PARENT_SCOPE)
    return()
  endif()
  region("${mgr_cpp}" "void WorldThreadManager::RunDirectives(" "\n}\n" run)
  string(FIND "${run}" "    group_ops::TakeManagerOutcomes(outcomes_);" take)
  string(FIND "${run}" "    if (!resumedPass_)\n        engine_.ForgetGone(" forget)
  string(FIND "${run}" "    engine_.Pass(in, rules, io);" pass)
  if(take EQUAL -1 OR forget EQUAL -1 OR pass EQUAL -1 OR NOT take LESS pass OR NOT forget LESS pass)
    set(${out} "order: RunDirectives does not take the outcomes and forget (not after a resume) before the pass" PARENT_SCOPE)
    return()
  endif()
  region("${dpol}" "    void Pass(PassInput const& in, Rules const& r, Io& io)\n    {" "\n    }\n" body)
  set(last -1)
  foreach(step "        ApplyOutcomes(in, io);" "        ApplyAcks(in, r, io);" "        GapRule(in, r, io);" "        ConfirmEdges(in, r, io);"
      "        if (!in.resumed)\n            Deadlines(r, io);" "        if (!in.resumed)\n            EndRules(in, r, io);" "        Form(in, r, io);"
      "        RunOps(in, io);" "        Sweep(in);" "        MinuteLine(in, r, io);")
    string(FIND "${body}" "${step}" at)
    if(at EQUAL -1 OR NOT at GREATER last)
      set(${out} "order: Engine::Pass step missing or out of order: ${step}" PARENT_SCOPE)
      return()
    endif()
    set(last ${at})
  endforeach()
  foreach(needle "constexpr std::uint32_t kOpsPerPass = 1;" "constexpr std::uint32_t kMaxManagerOpsInFlight = 8;"
      "constexpr std::uint32_t kExitTries = 2;" "constexpr std::uint32_t kAckTimeoutMs = 10000;" "constexpr std::uint32_t kJoinConfirmMs = 20000;")
    string(FIND "${dpol}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "order: GroupDirectivePolicy.h missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h) the minute lines --------------------------------------------------------------------------------------------------------
function(check_minute out)
  foreach(needle
      "\"[GroupMgr] minute types=%u passes=%llu cand_adhoc=%llu cand_quest=%llu cand_busy=%llu\"\n        \" cand_zone_hold=%llu wishes=%llu no_supervisor=%llu stale_snap=%llu key_overflow=%llu\""
      "\" gap_ms_max=%u pass_us_max=%u groups=%llu members=%llu silent=%llu owned=%llu\""
      "    int n = std::snprintf(buf, size, \"[GroupMgr] minute2\");"
      "\" leave_%s=%llu\""
      "constexpr std::uint32_t kLinesPerMinute = 300;"
      "        case Cnt::DirDropped: return \"dir_dropped\";"
      "        case Cnt::LinesDropped: return \"lines_dropped\";"
      "        case EndReason::DirectiveDropped: return \"directive_dropped\";"
      # 5.2 event lines the A/B evaluation reads per arm and per hitch.
      "\" levels=%u-%u map=%u cohort=%c\""
      "\"[GroupMgr] event=gap ms=%u action=%s\""
      "        GapLine(io, gap, \"suspend\");"
      "            GapLine(io, passed_ ? now_ - lastPassMs_ : 0u, \"resume\");")
    string(FIND "${dpol}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "minute: GroupDirectivePolicy.h missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The line text lives in the pure header; GroupManager.cpp only hands it to the log.
  string(FIND "${mgr_cpp}" "[GroupMgr]" at)
  if(NOT at EQUAL -1)
    set(${out} "minute: GroupManager.cpp formats a [GroupMgr] line itself" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h2) the cohort (2.1, A/B with Manager 2/3): only owned bots become candidates or get a foreign leave ----------------------
function(check_cohort out)
  region("${dpol}" "    void Form(PassInput const& in, Rules const& r, Io& io)" "\n    }\n" form)
  region("${dpol}" "    void Strays(PassInput const& in, Rules const& r, Io& io)" "\n    }\n" strays)
  set(own "            if (!Owns(r.mode, r.types, low))\n                continue;")
  string(FIND "${form}" "${own}\n            ++stands_.owned;" a)
  string(FIND "${strays}" "${own}" b)
  if(a EQUAL -1 OR b EQUAL -1)
    set(${out} "cohort: Form or Strays lacks the Owns(r.mode, r.types, low) filter" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h3) the resume drain (OB-10 10.11.) --------------------------------------------------------------------------------------
# One kDrainMaxPerPass pass would leave up to 3072 old events that a later pass stores with receivedMs = now (fresh). After a
# resume the pass loops Drain until it returns 0, at most Capacity events (no spin while bots post), and stores none.
set(RESUME_DRAIN "    inboxBuf_.clear();\n    for (;;)\n    {\n        std::size_t const taken = manager_inbox::Drain(inboxBuf_, manager_inbox::kDrainMaxPerPass);\n        if (!resumed || !taken || inboxBuf_.size() >= manager_inbox::Capacity)\n            break;\n    }\n    for (manager_inbox::Event const& event : inboxBuf_)\n    {\n        ++kindTotals_[manager_inbox::KindIndex(event.kind)];")
function(check_resume_drain out)
  region("${mgr_cpp}" "void WorldThreadManager::DrainInbox(" "\n}\n" body)
  count_text("${body}" "${RESUME_DRAIN}" n)
  string(FIND "${body}" "        if (!resumed)\n            StoreEvent(event, nowMs);" store)
  if(NOT n EQUAL 1 OR store EQUAL -1)
    set(${out} "resume drain: DrainInbox does not drain the whole ring after a resume (bounded by Capacity) or stores it" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h3b) the wish of the latest period (OB-10 note on #984) -----------------------------------------------------------------
# A Status lost to a full ring leaves the old wish behind until the next Status. The manager uses a wish only while it is
# younger than WishFreshMs (1.5 status periods), with the stale-anchor credit, and drops it before the candidate test.
function(check_wish out)
  foreach(needle "    std::uint64_t const ms = std::uint64_t(statusSeconds) * 1500u;" "        wishMs_ = WishFreshMs(r.statusSeconds);"
      "        return AgeMs(receivedMs) <= wishMs_;"
      "            manager_inbox::WishSnapshot const* w = FindWish(in.wishes, low);
            if (w && !FreshWish(w->receivedMs))
                w = nullptr;")
    string(FIND "${dpol}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "wish: GroupDirectivePolicy.h missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  count_text("${dpol}" "FindWish(in.wishes, " n)
  if(NOT n EQUAL 1)
    set(${out} "wish: FindWish(in.wishes, ...) appears ${n} times (one lookup, filtered by FreshWish)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h4) seq, serial and the ack match (9b R3/R4) --------------------------------------------------------------------------------
function(check_serial out)
  foreach(needle
      "    std::uint32_t NextSeq()\n    {\n        if (!++nextSeq_)\n            ++nextSeq_;   // the wrap skips 0\n        return nextSeq_;\n    }"
      "        nextSerial_ = NextGroupSerial(nextSerial_, [this](std::uint16_t low16) { return Low16InUse(low16); });"
      "        ++last;\n        std::uint16_t const low16 = std::uint16_t(last);\n        if (low16 && !inUse(low16))\n            return last;"
      "        for (auto const& entry : groups_)\n            if (std::uint16_t(entry.first) == low16)\n                return true;"
      "            if (!exitAck && !enterAck)\n            {\n                Count(Cnt::AckStale);   // superseded or unknown (R4), any state: counted, nothing else\n                continue;\n            }\n            if (a.state == manager_inbox::kAckReceived)\n            {\n                Count(Cnt::AckRcv);")
    string(FIND "${dpol}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "serial: GroupDirectivePolicy.h missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # Only NextSeq / NextSerial move the counters: one assignment each besides the declaration, nothing resets them.
  strip_comments("${dpol}" dcode)
  count_text("${dcode}" "nextSeq_ =" n_seq)
  count_text("${dcode}" "nextSerial_ =" n_serial)
  count_text("${dcode}" "std::uint32_t const seq = NextSeq();" n_next)
  # twow-repo#751 part A (T34, design note v0.3 section 2): the third NextSeq user is SendLeg, the DUNGEON leg Update (verb 2).
  if(NOT n_seq EQUAL 1 OR NOT n_serial EQUAL 2 OR NOT n_next EQUAL 3)
    set(${out} "serial: a reset or another writer of the counters (nextSeq_ = ${n_seq}, nextSerial_ = ${n_serial}, NextSeq() users ${n_next}; 1, 2 and 3 expected)" PARENT_SCOPE)
    return()
  endif()
  # The engine lives as long as the process: one static manager, never assigned or re-made.
  strip_comments("${mgr_h}\n${mgr_cpp}" mcode)
  string(FIND "${mcode}" "engine_ =" assign)
  string(FIND "${mcode}" "Engine()" remake)
  count_text("${mcode}" "    static WorldThreadManager manager;" n_static)
  if(NOT assign EQUAL -1 OR NOT remake EQUAL -1 OR NOT n_static EQUAL 1)
    set(${out} "serial: the engine is re-made or assigned (its counters would restart)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h5) the T02-GROUP read view -----------------------------------------------------------------------------------------------
# The fast path first (one atomic, no lock while the registry is empty), then the lock for the lookup only (the body ends with
# the lookup's return; the body checks below catch a log or an allocation anywhere in it).
set(VIEW_MEMBER "    bool IsMember(std::uint32_t low, std::uint16_t serial) const\n    {\n        if (!Any() || !serial)\n            return false;\n        std::lock_guard<std::mutex> lock(mutex_);\n        auto const it = bots_.find(low);")
set(VIEW_MEMBER_END "        return it != bots_.end() && it->second.serial == serial;\n    }")
set(VIEW_FIND "    bool Find(std::uint32_t low, ViewEntry& out) const\n    {\n        if (!Any())\n            return false;\n        std::lock_guard<std::mutex> lock(mutex_);")
function(check_view out)
  foreach(pair "view_h|bool IsManaged(std::uint32_t guidLow);" "view_h|bool IsManaged(std::uint32_t guidLow, std::uint16_t serial);"
      "mgr_cpp|bool IsManaged(std::uint32_t guidLow, std::uint16_t serial)\n{\n    return WorldManager().Directives().View().IsMember(guidLow, serial);"
      "dpol|${VIEW_MEMBER}" "dpol|${VIEW_MEMBER_END}" "dpol|${VIEW_FIND}"
      "dpol|                if (m.state != MemberState::Leaving)\n                    mv.serial = std::uint16_t(g.serial);"
      "gm_policy|constexpr std::uint32_t kOrphanGraceMs = 60000;")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "view: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # No log, no allocation in the bodies a map thread runs (both overloads and the view lookups behind them).
  region("${mgr_cpp}" "bool IsManaged(std::uint32_t guidLow)\n{" "\n}\n" b1)
  region("${mgr_cpp}" "bool IsManaged(std::uint32_t guidLow, std::uint16_t serial)\n{" "\n}\n" b2)
  region("${dpol}" "    bool Find(std::uint32_t low, ViewEntry& out) const\n    {" "\n    }\n" b3)
  region("${dpol}" "    bool IsMember(std::uint32_t low, std::uint16_t serial) const\n    {" "\n    }\n" b4)
  foreach(b b1 b2 b3 b4)
    strip_comments("${${b}}" code)
    if("${code}" STREQUAL "")
      set(${out} "view: a read body not found (${b})" PARENT_SCOPE)
      return()
    endif()
    foreach(bad "sLog" "push_back" "std::string" "emplace" "insert(" "[")
      string(FIND "${code}" "${bad}" at)
      if(NOT at EQUAL -1)
        set(${out} "view: a read body logs or allocates (${b}: ${bad})" PARENT_SCOPE)
        return()
      endif()
    endforeach()
    if("${code}" MATCHES "(^|[^A-Za-z0-9_])new([^A-Za-z0-9_]|$)")
      set(${out} "view: a read body logs or allocates (${b}: new)" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The two-argument overload: declaration, definition and the one T02-GROUP caller (SupervisorGroup.cpp ManagedNow).
  strip_comments("${all_sources}${extra}" code)
  string(REGEX MATCHALL "IsManaged\\(([^(),]|\\([^()]*\\))*," calls "${code}")
  list(LENGTH calls n)
  if(NOT n EQUAL 3)
    set(${out} "view: IsManaged(guid, serial) appears ${n} times (3 expected: declaration, definition, the T02-GROUP caller ManagedNow)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h5b) T02-GROUP (Q8 (a)): the gather bits b13-15 of the directive word -------------------------------------------------------
# DirectiveBits carries gatherKind (b13-14) and gatherFlag (b15), each named once in the struct; Pack and Unpack touch them only
# outside Exit (an Exit keeps its reason in b9-15); b9-12 stay 0 (T34).
function(check_gather_bits policy out)
  region("${policy}" "struct DirectiveBits\n{" "\n};\n" bits)
  count_text("${bits}" "gatherKind" nk)
  count_text("${bits}" "gatherFlag" nf)
  if(bits STREQUAL "" OR NOT nk EQUAL 1 OR NOT nf EQUAL 1)
    set(${out} "gather: DirectiveBits names gatherKind ${nk} times and gatherFlag ${nf} times (1 and 1 expected)" PARENT_SCOPE)
    return()
  endif()
  region("${policy}" "inline std::uint32_t PackDirective(DirectiveBits const& d)\n{" "\n}\n" pack)
  region("${policy}" "inline DirectiveBits UnpackDirective(std::uint32_t b)\n{" "\n}\n" unpack)
  foreach(b pack unpack)
    count_text("${${b}}" "d.verb != Verb::Exit" nx)
    count_text("${${b}}" "gatherKind" nk)
    count_text("${${b}}" "gatherFlag" nf)
    if(${b} STREQUAL "" OR NOT nx EQUAL 1 OR nk LESS 1 OR nf LESS 1)
      set(${out} "gather: ${b} does not touch the gather bits exactly behind d.verb != Verb::Exit" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  string(FIND "${pack}" "(reason << 9)" at)
  if(at EQUAL -1)
    set(${out} "gather: PackDirective lost the Exit reason in b9-15" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h6) T30-1b: the left ack, the bot_left reasons, the ack reason names, osc, skip_unknown_30m ------------------------------
set(LEFT_BRANCH "            if (a.state == manager_inbox::kAckLeft)\n            {\n                ApplyLeftAck(a, io);\n                continue;\n            }")
set(LEFT_MATCH "        ManagedGroup* g = a.seq == 0 ? GroupOf(a.low, &m) : nullptr;\n        if (!g || std::uint16_t(g->serial) != a.serial || m->state != MemberState::Acked || (entry && entry->exitOpen))\n        {\n            Count(Cnt::LeftStale);\n            return;\n        }\n        Count(Cnt::SelfLeft);")
function(check_t30_1b out)
  foreach(pair "inbox_h|constexpr std::uint8_t kAckLeft = 4;"
      "dpol|    a.state = std::uint8_t(e.mapOrDungeon & 0xFFu);\n    a.serial = std::uint16_t(e.mapOrDungeon >> 16);"
      "dpol|${LEFT_MATCH}"
      "dpol|\"[GroupMgr] event=self_left group=%u bot=%u reason=%s\""
      "dpol|        EndMember(*g, *m, FromLeftReason(a.reason), io, true);"
      "dpol|        case manager_inbox::kAckLeft: return \"left\";"
      "dpol|    BotLeftDone,   // left reason 26 goal_done: a natural end\n    BotLeftLost,   // left reason 27 goal_lost: the manager's own (retry cooldown only)\n    BotLeftOff,    // left reason 22 arbiter_off (or any other): the manager's own (retry cooldown only)\n"
      "dpol|static_assert(kEndReasons <= 128,"
      "dpol|        case EndReason::BotLeftDone: return \"bot_left_done\";"
      "dpol|        case EndReason::BotLeftLost: return \"bot_left_lost\";"
      "dpol|        case EndReason::BotLeftOff: return \"bot_left_off\";"
      "dpol|    return reason == kAckReasonGoalDone ? EndReason::BotLeftDone :\n        reason == kAckReasonGoalLost ? EndReason::BotLeftLost : EndReason::BotLeftOff;"
      "dpol|            if (why == EndReason::TurnedIn || why == EndReason::BotLeftDone || m.turnedIn)"
      "dpol|constexpr std::uint8_t kAckReasonLegacyGroupRole = 21;" "dpol|        case kAckReasonLegacyGroupRole: return \"legacy_group_role\";"
      "dpol|constexpr std::uint8_t kAckReasonArbiterOff = 22;" "dpol|        case kAckReasonArbiterOff: return \"arbiter_off\";"
      "dpol|constexpr std::uint8_t kAckReasonLaneBusy = 23;" "dpol|        case kAckReasonLaneBusy: return \"lane_busy\";"
      "dpol|constexpr std::uint8_t kAckReasonGoalNotInLog = 24;" "dpol|        case kAckReasonGoalNotInLog: return \"goal_not_in_log\";"
      "dpol|constexpr std::uint8_t kAckReasonFocusConflict = 25;" "dpol|        case kAckReasonFocusConflict: return \"focus_conflict\";"
      "dpol|constexpr std::uint8_t kAckReasonGoalDone = 26;" "dpol|        case kAckReasonGoalDone: return \"goal_done\";"
      "dpol|constexpr std::uint8_t kAckReasonGoalLost = 27;" "dpol|        case kAckReasonGoalLost: return \"goal_lost\";"
      "dpol|constexpr std::uint32_t kOscSec = 900;"
      "dpol|    return acked && nowSec - ackSec < kOscSec && !IsNaturalEnd(why) && why != EndReason::TooSmall && why != EndReason::SwitchOff;"
      "dpol|    return r == EndReason::QuestTurnedIn || r == EndReason::ObjectiveDone || r == EndReason::GroupDone || r == EndReason::TurnedIn ||\n        r == EndReason::BotLeftDone;"
      "dpol|        if (CountsAsOsc(m.ackKnown, m.ackSec, nowSec_, why))\n            Count(Cnt::Osc);"
      "dpol|                m->ackKnown = true;\n                m->ackSec = nowSec_;"
      "dpol|    LinesDropped,\n"
      "dpol|    Osc,\n    SelfLeft,\n"
      "dpol|        case Cnt::Osc: return \"osc\";"
      "dpol|        case Cnt::SelfLeft: return \"self_left\";"
      "dpol|constexpr std::size_t kCountsMinuteLoop = std::size_t(Cnt::LinesDropped) + 1;"
      "dpol|    for (std::size_t i = std::size_t(Cnt::OpJoinQ); i < kCountsMinuteLoop && n > 0"
      "dpol|constexpr std::uint32_t kSkipUnknownLongSec = 1800;"
      "dpol|                minute_.skipUnknown30m += nowSec_ - entry.second.sinceSec >= kSkipUnknownLongSec ? 1 : 0;"
      "conf_dist|\"[GroupMgr] event=self_left group= bot= reason=\""
      "conf_dist|osc=" "conf_dist|self_left=" "conf_dist|skip_unknown_30m= (a level, not an increment")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "t30-1b: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The left ack is handled before the seq match (its seq is 0, it names no directive).
  region("${dpol}" "    void ApplyAcks(PassInput const& in, Rules const& r, Io& io)" "        (void)r;\n    }" acks)
  string(FIND "${acks}" "${LEFT_BRANCH}" left)
  string(FIND "${acks}" "            BotEntry* entry = FindBot(a.low);" match)
  if(left EQUAL -1 OR match EQUAL -1 OR NOT left LESS match)
    set(${out} "t30-1b: ApplyAcks does not handle the left ack before the seq match" PARENT_SCOPE)
    return()
  endif()
  # minute2: the leave reasons, then osc / self_left, skip_unknown_30m, then the T30-1c counters (left_stale) last.
  region("${dpol}" "inline int FormatMinute2(" "\n}\n" m2)
  string(FIND "${m2}" "\" leave_%s=%llu\"" leave)
  string(FIND "${m2}" "    for (std::size_t i = kCountsMinuteLoop; i < kCountsMinute2Loop && n > 0" cnt)
  string(FIND "${m2}" "\" skip_unknown_30m=%llu\", (unsigned long long)m.skipUnknown30m);\n" skip)
  string(FIND "${m2}" "    for (std::size_t i = kCountsMinute2Loop; i < kCounts && n > 0 && std::size_t(n) < size; ++i)\n        n += std::snprintf(buf + n, size - std::size_t(n), \" %s=%llu\", CntName(Cnt(i)), (unsigned long long)m.c[i]);\n" last)
  if(leave EQUAL -1 OR cnt EQUAL -1 OR skip EQUAL -1 OR last EQUAL -1 OR NOT leave LESS cnt OR NOT cnt LESS skip OR NOT skip LESS last)
    set(${out} "t30-1b: minute2 does not end with osc, self_left, skip_unknown_30m and then the T30-1c counters" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h7) T30-1c: the arbiter gate (Types acts like 0 below arbiter 2) and left_stale ----------------------------------------
set(LIVE_NOW "std::uint32_t LiveTypesNow()\n{\n    return LiveTypes(sPlayerbotAIConfig.botGroupsManagerTypes, sPlayerbotAIConfig.botGroupsManagerStatusSeconds,\n        ai::supervisor::ArbiterValue(sPlayerbotAIConfig.supervisorArbiter), sPlayerbotAIConfig.supervisor);\n}")
function(check_t30_1c out)
  foreach(pair "gm_policy|constexpr std::uint32_t kManagerArbiter = 2;"
      "gm_policy|    return (arbiter == kManagerArbiter && SupervisorAny(supervisorMode)) ? EffectiveTypes(types, statusSeconds) : 0u;"
      "mgr_cpp|#include \"playerbot/SupervisorShadow.h\""
      "mgr_cpp|${LIVE_NOW}"
      "dpol|    SelfLeft,\n    // T30-1c (OB-10 note on #992): appended after skip_unknown_30m, at the very end of minute2 (kCountsMinute2Loop).\n    LeftStale,\n"
      "dpol|        case Cnt::LeftStale: return \"left_stale\";"
      "dpol|constexpr std::size_t kCountsMinute2Loop = std::size_t(Cnt::SelfLeft) + 1;"
      "gm_test|    TestLiveTypes();"
      "conf_dist|left_stale="
      "conf_dist|AiPlayerbot.Supervisor.Arbiter = 2")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "t30-1c: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The live switch is the one Types source of the manager pass and the bot-thread view: no EffectiveTypes( left in
  # GroupManager.cpp outside LiveTypes (GroupManagerPolicy.h).
  string(FIND "${mgr_cpp}" "EffectiveTypes(" at)
  if(NOT at EQUAL -1)
    set(${out} "t30-1c: GroupManager.cpp reads Types without the arbiter gate (EffectiveTypes)" PARENT_SCOPE)
    return()
  endif()
  count_text("${mgr_cpp}" "LiveTypesNow()" n)
  if(NOT n EQUAL 3)
    set(${out} "t30-1c: LiveTypesNow() appears ${n} times in GroupManager.cpp (3 expected: definition, RunDirectives, OwnsBot)" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h8) T30-1d: a QUEST follower on another map than its leader (follow_other_map) ---------------------------------------------
set(OM_ENUM "    LeftStale,\n    // T30-1d (OB-10 review of R9, B4): a QUEST follower on another map than its leader, appended after left_stale.\n    FollowOtherMap,\n    FollowOtherMap600,\n    FollowOtherMapMs,\n    FollowQuestMs,\n    FollowOtherMapShort,\n    Count,\n};")
set(OM_TAIL "(unsigned long long)m.c[i]);\n    if (n > 0 && std::size_t(n) < size)\n        n += std::snprintf(buf + n, size - std::size_t(n), \" follow_other_map_max_ms=%llu follow_other_map_open=%llu\"\n            \" follow_other_map_open_max_ms=%llu\", (unsigned long long)m.otherMapMaxMs, (unsigned long long)m.otherMapOpen,\n            (unsigned long long)m.otherMapOpenMaxMs);\n    return n;\n}")
set(OM_BASE "            if (m.state == MemberState::Acked && m.low != g.leaderLow)\n                Count(Cnt::FollowQuestMs, passDeltaMs_);\n            if (m.state != MemberState::Acked || m.silent || m.bgWait)\n                continue;")
set(OM_CALL "            TrackProgress(g, m, k);\n            // T30-1d: an episode opens or closes only on fresh snapshots of the follower and its leader (no old map after a\n            // teleport); without them it stays as it is.\n            if (m.low != g.leaderLow && ls && Fresh(ls->receivedMs) && Fresh(s->receivedMs))\n                OtherMapEpisode(g, m, ls->mapId != s->mapId, ls->receivedMs, s->receivedMs, io);")
set(OM_EPISODE "        if (otherMap && !m.otherMapSinceMs)\n        {\n            m.otherMapSinceMs = manager_inbox::PostStamp(now_);\n            m.otherMapConfirmed = false;\n        }\n        else if (otherMap && !m.otherMapConfirmed && !After(m.otherMapSinceMs, leaderRcvMs) && !After(m.otherMapSinceMs, memberRcvMs))\n            m.otherMapConfirmed = true;\n        else if (!otherMap && m.otherMapSinceMs)\n            CloseOtherMap(g, m, \"back\", \"-\", now_, &io);")
set(OM_CLOSE "        if (!m.otherMapSinceMs)\n            return;\n        std::uint32_t const ms = After(atMs, m.otherMapSinceMs) ? atMs - m.otherMapSinceMs : 0u;\n        bool const confirmed = m.otherMapConfirmed;\n        m.otherMapSinceMs = 0;\n        m.otherMapConfirmed = false;\n        if (!confirmed)\n        {\n            Count(Cnt::FollowOtherMapShort);\n            return;\n        }\n        Count(Cnt::FollowOtherMap);\n        Count(Cnt::FollowOtherMapMs, ms);\n        if (ms >= kOtherMapLongMs)\n            Count(Cnt::FollowOtherMap600);\n        minute_.otherMapMaxMs = std::max<std::uint64_t>(minute_.otherMapMaxMs, ms);\n        if (io)\n            OtherMapLine(*io, g.serial, m.low, ms, end, reason);\n        else\n            goneEpisodes_.push_back(GoneEpisode{ g.serial, m.low, ms });")
set(OM_OPEN "                    if (m.otherMapSinceMs)\n                    {\n                        ++minute_.otherMapOpen;\n                        minute_.otherMapOpenMaxMs = std::max<std::uint64_t>(minute_.otherMapOpenMaxMs,\n                            After(now_, m.otherMapSinceMs) ? now_ - m.otherMapSinceMs : 0u);\n                    }")
set(OM_GONE_LINES "        for (GoneEpisode const& ge : goneEpisodes_)          // T30-1d: the episodes ForgetGone closed before this pass\n            OtherMapLine(io, ge.serial, ge.low, ge.ms, \"gone\", \"-\");\n        goneEpisodes_.clear();")
function(check_t30_1d out)
  foreach(pair "dpol|constexpr std::uint32_t kOtherMapLongMs = 600000;"
      "dpol|${OM_ENUM}"
      "dpol|        case Cnt::FollowOtherMap: return \"follow_other_map\";"
      "dpol|        case Cnt::FollowOtherMap600: return \"follow_other_map_600\";"
      "dpol|        case Cnt::FollowOtherMapMs: return \"follow_other_map_ms\";"
      "dpol|        case Cnt::FollowQuestMs: return \"follow_quest_ms\";"
      "dpol|        case Cnt::FollowOtherMapShort: return \"follow_other_map_short\";"
      "dpol|    std::uint32_t otherMapSinceMs = 0;"
      "dpol|    bool otherMapConfirmed = false;"
      "dpol|        passDeltaMs_ = passed_ ? now_ - lastPassMs_ : 0u;"
      "dpol|${OM_GONE_LINES}"
      "dpol|${OM_EPISODE}"
      "dpol|${OM_CLOSE}"
      "dpol|\"[GroupMgr] event=other_map group=%u bot=%u ms=%u end=%s reason=%s\", serial, low, ms, end,\n            reason);\n        Emit(io, line);"
      "dpol|${OM_OPEN}"
      "conf_dist|\"[GroupMgr] event=other_map group= bot= ms= end= reason=\""
      "conf_dist|follow_other_map_short= (episodes closed before they"
      "conf_dist|follow_other_map_open_max_ms= (the oldest open one's age), levels."
      "unit_test|    TestFollowOtherMap();")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "t30-1d: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # minute2 ends with the T30-1d levels (max, open, open age), after the counter loop (left_stale, then the T30-1d counters).
  region("${dpol}" "inline int FormatMinute2(" "\n}\n" m2)
  string(FIND "${m2}" "${OM_TAIL}" tail)
  if(tail EQUAL -1)
    set(${out} "t30-1d: minute2 does not end with follow_other_map_max_ms, follow_other_map_open and follow_other_map_open_max_ms" PARENT_SCOPE)
    return()
  endif()
  # QuestRules: the base before the acked filter (silent and bg_wait followers count), the one episode call after it.
  region("${dpol}" "    void QuestRules(ManagedGroup& g, PassInput const& in, Rules const& r, Io& io)" "        f.members = members;" qr)
  string(FIND "${qr}" "${OM_BASE}" base)
  string(FIND "${qr}" "${OM_CALL}" call)
  if(base EQUAL -1 OR call EQUAL -1 OR NOT base LESS call)
    set(${out} "t30-1d: QuestRules does not accrue the base and then open/close on fresh snapshots" PARENT_SCOPE)
    return()
  endif()
  # The census: one episode call, one base count, the open and close writes only in OtherMapEpisode / CloseOtherMap, and the
  # closes: back (OtherMapEpisode), ended (EndMember, MarkLeft), gone (ForgetGone), resume (GapRule).
  foreach(pair "OtherMapEpisode(@2" "Count(Cnt::FollowQuestMs@1" "m.otherMapSinceMs = @2" "m.otherMapConfirmed = @3"
      "CloseOtherMap(@6" "CloseOtherMap(g, m, \"ended\", @2" "goneEpisodes_.push_back(@1")
    string(FIND "${pair}" "@" at)
    string(SUBSTRING "${pair}" 0 ${at} needle)
    math(EXPR at "${at} + 1")
    string(SUBSTRING "${pair}" ${at} -1 want)
    count_text("${dpol}" "${needle}" n)
    if(NOT n EQUAL want)
      set(${out} "t30-1d: ${needle} appears ${n} times (${want} expected)" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # Every end closes the episode first: EndMember (its reason), MarkLeft (the member's reason), ForgetGone (gone, the line at
  # the next pass), the resume (at the last pass before the gap).
  region("${dpol}" "    void EndMember(ManagedGroup& g, Member& m, EndReason why, Io& io, bool mayBeGrouped)" "        m.reason = why;" em)
  string(FIND "${em}" "            return;\n        CloseOtherMap(g, m, \"ended\", EndReasonName(why), now_, &io);\n        m.reason = why;" emc)
  region("${dpol}" "    void MarkLeft(ManagedGroup& g, Member& m, Io& io)" "        m.state = MemberState::Left;" ml)
  string(FIND "${ml}" "            return;\n        CloseOtherMap(g, m, \"ended\", EndReasonName(m.reason), now_, &io);\n        m.state = MemberState::Left;" mlc)
  region("${dpol}" "    void ForgetGone(Present const& present)" "                    m.state = MemberState::Left;" fg)
  string(FIND "${fg}" "                    CloseOtherMap(entry.second, m, \"gone\", \"-\", now_, nullptr);" fgc)
  region("${dpol}" "        if (in.resumed)\n        {" "                    m.lastProgressSec = nowSec_;" rs)
  string(FIND "${rs}" "                    CloseOtherMap(g, m, \"resume\", \"-\", lastPassMs_, &io);" rsc)
  if(emc EQUAL -1 OR mlc EQUAL -1 OR fgc EQUAL -1 OR rsc EQUAL -1)
    set(${out} "t30-1d: EndMember, MarkLeft, ForgetGone or the resume does not close the episode" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (h9) T30-1f (R9 V3, OB-10 12.11.2026): BotGroups.Manager.AckTimeoutSeconds, default 10 = the old fixed deadline, 10..20 --
set(AT_CLAMP "inline std::uint32_t ClampAckTimeoutSeconds(std::int64_t seconds)\n{\n    if (seconds < std::int64_t(kAckTimeoutSecondsMin))\n        return kAckTimeoutSecondsMin;\n    if (seconds > std::int64_t(kAckTimeoutSecondsMax))\n        return kAckTimeoutSecondsMax;\n    return std::uint32_t(seconds);\n}")
set(AT_READ "    botGroupsManagerAckTimeoutSeconds = uint32(config.GetIntDefault(\"AiPlayerbot.BotGroups.Manager.AckTimeoutSeconds\",\n        int32(ai::group_mgr::kAckTimeoutSecondsDefault)));\n    int32 const ackTimeoutRaw = int32(botGroupsManagerAckTimeoutSeconds);   // the configured value, sign included\n    botGroupsManagerAckTimeoutSeconds = ai::group_mgr::ClampAckTimeoutSeconds(ackTimeoutRaw);\n    if (int64(ackTimeoutRaw) != int64(botGroupsManagerAckTimeoutSeconds))")
function(check_t30_1f out)
  foreach(pair "gm_policy|constexpr std::uint32_t kAckTimeoutSecondsDefault = 10;"
      "gm_policy|constexpr std::uint32_t kAckTimeoutSecondsMin = 10;"
      "gm_policy|constexpr std::uint32_t kAckTimeoutSecondsMax = 20;"
      "gm_policy|static_assert(2u * kAckTimeoutSecondsMax * 1000u + 20000u <= kOrphanGraceMs, "
      "gm_policy|constexpr std::uint32_t kOrphanGraceMs = 60000;"
      "gm_policy|${AT_CLAMP}"
      "gm_policy|    return ClampAckTimeoutSeconds(std::int64_t(seconds)) * 1000u;"
      "dpol|static_assert(kAckTimeoutMs == kAckTimeoutSecondsDefault * 1000u, "
      "dpol|    std::uint32_t ackTimeoutSeconds = kAckTimeoutSecondsDefault;"
      "dpol|    std::uint32_t ackTimeoutMs_ = kAckTimeoutMs;"
      "dpol|                else if (m.state == MemberState::Directed && now_ - m.sentMs > ackTimeoutMs_)"
      "dpol|            else if (entry.second.exitOpen && now_ - entry.second.exitSentMs > ackTimeoutMs_)"
      "config_h|    uint32 botGroupsManagerAckTimeoutSeconds = 10;"
      "config_cpp|${AT_READ}"
      "config_cpp|            {\"BotGroups.Manager\", Value(botGroupsManager)},\n            {\"BotGroups.Manager.AckTimeoutSeconds\", Value(botGroupsManagerAckTimeoutSeconds)},\n            {\"BotGroups.Manager.Gather\", "
      "mgr_cpp|    rules.ackTimeoutSeconds = sPlayerbotAIConfig.botGroupsManagerAckTimeoutSeconds;"
      "conf_dist|AiPlayerbot.BotGroups.Manager.AckTimeoutSeconds = 10\n"
      "unit_test|    TestAckTimeoutKey();\n    TestAckTimeoutOrphanGrace();")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "t30-1f: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  # The deadline of the pass is set once, at the start of Pass, before the deadlines run; the fixed constant is only the default
  # (its definition, the static_assert, the member's initial value) and no deadline reads it.
  region("${dpol}" "    void Pass(PassInput const& in, Rules const& r, Io& io)\n    {" "\n    }\n" body)
  string(FIND "${body}" "        ackTimeoutMs_ = AckTimeoutMs(r.ackTimeoutSeconds);" set_at)
  string(FIND "${body}" "            Deadlines(r, io);" dl_at)
  if(set_at EQUAL -1 OR dl_at EQUAL -1 OR NOT set_at LESS dl_at)
    set(${out} "t30-1f: Pass does not set ackTimeoutMs_ before the deadlines" PARENT_SCOPE)
    return()
  endif()
  foreach(pair "dpol|kAckTimeoutMs@3" "dpol|ackTimeoutMs_ = @2" "dpol|> ackTimeoutMs_)@2" "dpol|AckTimeoutMs(r.@1"
      "config_cpp|AiPlayerbot.BotGroups.Manager.AckTimeoutSeconds@1" "config_cpp|botGroupsManagerAckTimeoutSeconds = @2")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 rest)
    string(FIND "${rest}" "@" at)
    string(SUBSTRING "${rest}" 0 ${at} needle)
    math(EXPR at "${at} + 1")
    string(SUBSTRING "${rest}" ${at} -1 want)
    count_text("${${var}}" "${needle}" n)
    if(NOT n EQUAL want)
      set(${out} "t30-1f: ${var} ${needle} appears ${n} times (${want} expected)" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (i) the unit tests ----------------------------------------------------------------------------------------------------------
function(check_unit out)
  foreach(needle "add_executable(group_directive_policy_tests\n  \"\${PB_MODULE_DIR}/t/group_directive_policy_tests.cpp\")"
      "add_test(NAME group_directive_policy\n  COMMAND group_directive_policy_tests")
    string(FIND "${tests_cmake}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "unit: tests.cmake missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  foreach(needle "    TestDirectiveBits();" "    TestTypesZero();" "    TestAckTimeoutFailClosed();" "    TestJoinClock();" "    TestGapRule();"
      "    TestResume();" "    TestDirectiveDropped();" "    TestExitRetry();" "    TestSwitchOff();" "    TestForeignGroup();"
      "    TestQuestAttempts();" "    TestWishLeftover();" "    TestMinuteLine();" "    TestWrap();" "    TestFormingNoAttempt();" "    TestQuestViewKey();"
      "    TestLeaveEdgeLag();" "    TestGapSameMs();" "    TestGapStaleAnchor();" "    TestExitNoSupervisor();" "    TestEndWhileJoinQueued();"
      "    TestCohort();" "    TestSilentMember();" "    TestRealPlayerLeaving();" "    TestSerialAcrossOffOn();" "    TestSerialLow16();"
      "    TestAckStale();" "    TestSwitchOffExits();" "    TestFinalFlush();" "    TestManagedSerialView();" "    TestLeftReasons();" "    TestAckWord();"
      "    TestSelfLeft();" "    TestLeftAckStale();" "    TestOsc();" "    TestLeftQuest();" "    TestSkipUnknownLong();")
    string(FIND "${unit_test}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "unit: t/group_directive_policy_tests.cpp does not run ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  foreach(pair "gm_test|\"Types 0: the manager owns nobody (the default)\"" "gm_test|\"StatusSeconds 0: Types acts as 0\""
      "adhoc_test|managed.managerOwns = true;")
    string(FIND "${pair}" "|" bar)
    string(SUBSTRING "${pair}" 0 ${bar} var)
    math(EXPR bar "${bar} + 1")
    string(SUBSTRING "${pair}" ${bar} -1 needle)
    string(FIND "${${var}}" "${needle}" at)
    if(at EQUAL -1)
      set(${out} "unit: ${var} missing ${needle}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# By name (no cmake_language: the contract stays at the 3.16 feature set).
function(run_check check out)
  if(check STREQUAL "check_switch")
    check_switch(r)
  elseif(check STREQUAL "check_noop")
    check_noop(r)
  elseif(check STREQUAL "check_post")
    check_post(r)
  elseif(check STREQUAL "check_ops")
    check_ops(r)
  elseif(check STREQUAL "check_pure")
    check_pure(r)
  elseif(check STREQUAL "check_gates")
    check_gates(r)
  elseif(check STREQUAL "check_mirrors")
    check_mirrors(r)
  elseif(check STREQUAL "check_order")
    check_order(r)
  elseif(check STREQUAL "check_minute")
    check_minute(r)
  elseif(check STREQUAL "check_cohort")
    check_cohort(r)
  elseif(check STREQUAL "check_resume_drain")
    check_resume_drain(r)
  elseif(check STREQUAL "check_wish")
    check_wish(r)
  elseif(check STREQUAL "check_serial")
    check_serial(r)
  elseif(check STREQUAL "check_view")
    check_view(r)
  elseif(check STREQUAL "check_t30_1b")
    check_t30_1b(r)
  elseif(check STREQUAL "check_t30_1c")
    check_t30_1c(r)
  elseif(check STREQUAL "check_t30_1d")
    check_t30_1d(r)
  elseif(check STREQUAL "check_t30_1f")
    check_t30_1f(r)
  elseif(check STREQUAL "check_unit")
    check_unit(r)
  else()
    message(FATAL_ERROR "${TAG}: unknown check ${check}")
  endif()
  set(${out} "${r}" PARENT_SCOPE)
endfunction()

# ---- the real sources ----------------------------------------------------------------------------------------------------------
foreach(check check_switch check_noop check_post check_ops check_pure check_gates check_mirrors check_order check_minute check_cohort
    check_resume_drain check_wish check_serial check_view check_t30_1b check_t30_1c check_t30_1d check_t30_1f check_unit)
  run_check(${check} r)
  fail_if("${r}")
endforeach()

# ---- negative probes -----------------------------------------------------------------------------------------------------------
# probe(var old new check pattern what): replace old by new in the variable, rerun the check, restore the variable.
function(probe var old new check pattern what)
  string(FIND "${${var}}" "${old}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${TAG}: probe ${what}: anchor not found in ${var}")
  endif()
  string(REPLACE "${old}" "${new}" mutated "${${var}}")
  set(${var} "${mutated}")
  run_check(${check} r)
  expect_reason("${what}" "${r}" "${pattern}")
endfunction()

# (a) the switch.
probe(config_h "    uint32 botGroupsManagerTypes = 0;" "    uint32 botGroupsManagerTypes = 3;" check_switch "switch: config_h" "member default 3")
probe(config_cpp "\"AiPlayerbot.BotGroups.Manager.Types\", 0)" "\"AiPlayerbot.BotGroups.Manager.Types\", 1)" check_switch "switch: config_cpp" "loader default 1")
probe(conf_dist "AiPlayerbot.BotGroups.Manager.Types = 0" "AiPlayerbot.BotGroups.Manager.Types = 2" check_switch "switch: conf_dist" "dist default 2")
probe(config_cpp "            {\"BotGroups.Manager.Types\", Value(botGroupsManagerTypes)},\n" "" check_switch "echo entry" "echo entry dropped")
probe(config_cpp "            {\"BotGroups.Manager.StatusSeconds\", Value(botGroupsManagerStatusSeconds)},\n            {\"BotGroups.Manager.Types\", Value(botGroupsManagerTypes)},\n"
  "            {\"BotGroups.Manager.Types\", Value(botGroupsManagerTypes)},\n            {\"BotGroups.Manager.StatusSeconds\", Value(botGroupsManagerStatusSeconds)},\n" check_switch "echo entry" "echo out of order")
probe(gm_policy "    return statusSeconds ? SanitizeTypes(types) : 0u;" "    return SanitizeTypes(types);" check_switch "switch: gm_policy" "Types without StatusSeconds (F9)")
probe(config_cpp "        uint32 const masked = typesRaw < 0 ? 0u : ai::group_mgr::SanitizeTypes(botGroupsManagerTypes);"
  "        uint32 const masked = ai::group_mgr::SanitizeTypes(botGroupsManagerTypes);" check_switch "switch: config_cpp" "a negative Types masked to 7 instead of 0")
probe(config_cpp "    botGroupsManagerTypes = uint32(config.GetIntDefault(\"AiPlayerbot.BotGroups.Manager.Types\", 0));\n    int32 const typesRaw = int32(botGroupsManagerTypes);"
  "    int32 const typesRaw = int32(config.GetIntDefault(\"AiPlayerbot.BotGroups.Manager.Types\", 0));\n    botGroupsManagerTypes = typesRaw > 0 ? uint32(typesRaw) : 0u;" check_switch "switch: config_cpp" "the member not read straight from the key (config_echo)")
# (b) the no-op.
probe(mgr_cpp "    if (!types && !engine_.HasGroups())\n" "    if (false)\n" check_noop "no-op: RunDirectives" "the directive pass runs with Types 0")
probe(rpm "        if (sPlayerbotAIConfig.botGroupsManager || ai::group_mgr::WorldManager().HasGroups())\n" "        if (true)\n" check_noop "no-op: the call site" "the call site ungated")
probe(dpol "        if (!Any())\n            return false;\n        std::lock_guard<std::mutex> lock(mutex_);\n        auto const it = bots_.find(low);"
  "        std::lock_guard<std::mutex> lock(mutex_);\n        auto const it = bots_.find(low);" check_noop "no-op: GroupDirectivePolicy.h fast path" "a lock on every gate read")
probe(mgr_cpp "    return OwnsBot(guidLow) || IsManaged(guidLow);" "    return IsManaged(guidLow);" check_noop "no-op: GroupManager.cpp read view" "Blocks without OwnsBot")
probe(dpol "        if (r.types || HasGroups() || finalFlush)" "        if (true)" check_noop "no-op: GroupDirectivePolicy.h fast path" "the minute line with Types 0")
# T30-1e (R9 P5): the final flush only in the pass that empties the registry with Types 0, and once.
probe(dpol "        bool const finalFlush = !r.types && heldAtPassStart_ && !HasGroups();" "        bool const finalFlush = !r.types && !HasGroups();"
  check_noop "no-op: GroupDirectivePolicy.h fast path" "a minute line on every idle pass with Types 0")
probe(dpol "        bool const finalFlush = !r.types && heldAtPassStart_ && !HasGroups();" "        bool const finalFlush = heldAtPassStart_ && !HasGroups();"
  check_noop "no-op: GroupDirectivePolicy.h fast path" "the flush with Types on")
probe(dpol "        heldAtPassStart_ = HasGroups();   // T30-1e" "        // T30-1e" check_noop "no-op: GroupDirectivePolicy.h fast path missing +heldAtPassStart_" "the flag never taken")
probe(dpol "        if (finalFlush)\n            minuteStarted_ = false;" "" check_noop "no-op: GroupDirectivePolicy.h fast path" "a restart counts its first minute from the flush")
probe(unit_test "    TestFinalFlush();\n" "" check_unit "unit: t/group_directive_policy_tests.cpp does not run" "the final flush test not run")
probe(ops_cpp "    if (op.reason & kJoinManager)\n    {\n        if (group->GetMembersCount() == 2)" "    if (true)\n    {\n        if (group->GetMembersCount() == 2)" check_noop "no-op: RunJoin" "every join takes the manager branch")
# (c) the post.
probe(mgr_cpp "        if (sPlayerbotAIConfig.supervisor && ai::supervisor::Applies(sPlayerbotAIConfig.supervisor, low))\n            return ai::supervisor::Post(" "            return ai::supervisor::Post(" check_post "post: supervisor::Post" "the post without the R10 gate")
set(extra "\n    ai::supervisor::Post(low, ev);")
check_post(r)
expect_reason("a second directive post" "${r}" "post: supervisor::Post\\( called 2 times")
set(extra "\n    ai::manager_inbox::PostDirectiveAck(low, 1, 2, 0);")
check_post(r)
expect_reason("a second caller of PostDirectiveAck" "${r}" "post: PostDirectiveAck\\( appears 4 times")
set(extra "")
string(REGEX REPLACE "manager_inbox::PostDirectiveAck\\(" "manager_inbox::PostDirectiveAckGone(" gone_sources "${all_sources}")
set(all_saved "${all_sources}")
set(all_sources "${gone_sources}")
check_post(r)
expect_reason("the T02-GROUP caller of PostDirectiveAck removed" "${r}" "post: PostDirectiveAck\\( appears 2 times")
set(all_sources "${all_saved}")
probe(dpol "Cnt::DirDropped" "Cnt::DirSent" check_post "post: GroupDirectivePolicy.h" "a dropped post not counted")
# (d) the ops and the pure headers.
set(extra "\n    ai::group_ops::QueueManagerJoin(1, 2, 0, ai::group_mgr::GroupType::Adhoc, 0, 0);")
check_ops(r)
expect_reason("a manager join from another file" "${r}" "ops: QueueManagerJoin\\( called 1 times outside")
set(extra "")
probe(mgr_cpp "    void Line(char const* line) override { sLog.outBasic(\"%s\", line); }" "    void Line(char const* line) override { sLog.outBasic(\"%s\", line); }\n    bool Alive(Player* p) { return p->IsAlive(); }" check_ops "ops: GroupManager.cpp reads beyond" "a Player* dereference in the manager")
probe(dpol "#include \"GroupOpPolicy.h\"" "#include \"GroupOpPolicy.h\"\n#include \"playerbot/playerbot.h\"" check_pure "pure: GroupDirectivePolicy.h has a non-pure include" "a game include in the engine header")
probe(dpol "constexpr std::uint32_t kOpsPerPass = 1;" "constexpr std::uint32_t kOpsPerPass = sPlayerbotAIConfig.x;" check_pure "pure: GroupDirectivePolicy.h names" "a config read in the engine header")
probe(view_h "#include <cstdint>" "#include <cstdint>\n#include \"Player.h\"" check_pure "pure: GroupManagerView.h" "a game include in the view header")
# (e) the gates.
probe(adhoc_action "        !group_mgr::Blocks(bot->GetGUIDLow());   // G1 (T30-1)" "        true;   // G1 (T30-1)" check_gates "gates: G1 missing" "G1 dropped")
probe(adhoc_world "    return CandidateFacts(player) && !group_mgr::Blocks(player->GetGUIDLow());" "    return CandidateFacts(player);" check_gates "gates: G2 missing" "G2 dropped")
probe(adhoc_policy "    if (f.transient || (f.helping && !f.managerOwns))" "    if (f.transient || f.helping)" check_gates "gates: G4P missing" "G4 policy keeps an owned helper")
probe(leave "        // G6 (T30-1, F14 (a)): a manager group is left by the manager's end rules; LeaveFarAway stays off for its bots.\n        if (group_mgr::Blocks(bot->GetGUIDLow()))\n            return false;\n" "" check_gates "gates: G6 missing" "G6 dropped")
probe(accept " && group_mgr::Blocks(bot->GetGUIDLow()) && !::IsRealPlayer(inviter))" " && !::IsRealPlayer(inviter))" check_gates "gates: G8 missing" "G8 dropped")
probe(accept "                if (!group_ai_refresh::IsWorldManagerSource(event.getSource()) && group_ops::QueueAccept(ai, inviter->GetGUIDLow(), true))"
  "                if (group_ops::WritePathRoutes(ai) && !group_ai_refresh::IsWorldManagerSource(event.getSource()) && group_ops::QueueAccept(ai, inviter->GetGUIDLow(), true))"
  check_gates "gates: G8Q missing" "G8 queues its decline only with WritePath (M5)")
probe(invite "        if (group_mgr::Blocks(bot->GetGUIDLow()) && !ai->HasRealPlayerMaster())\n            return false;" "        if (group_mgr::Blocks(bot->GetGUIDLow()))\n            return false;" check_gates "gates: G7 missing" "G7 without the real-player-master exception")
probe(invite "        if (requester && group_mgr::Blocks(bot->GetGUIDLow()) && GetBotAI(requester) && !GetBotAI(requester)->IsRealPlayer())\n            return false;\n" "" check_gates "gates: G10L missing" "G10 (LFG) dropped")
probe(leave "        if (master && master != bot && group_mgr::IsManaged(bot->GetGUIDLow()))" "        if (master && master != bot && false)" check_gates "gates: G11 missing" "G11 dropped")
probe(bgjoin "            if (ai::group_mgr::IsManaged(member->GetGUIDLow()))\n                continue;\n" "" check_gates "gates: G12M missing" "G12 (members) dropped")
probe(repop "#pragma once" "#pragma once\n// x\nbool g9 = ai::group_mgr::Blocks(1);" check_gates "gates: G9 is no gate" "a G9 gate against F15 (a)")
set(extra "\n    if (ai::group_mgr::Blocks(bot->GetGUIDLow())) return false;")
check_gates(r)
expect_reason("a new Blocks caller outside the census" "${r}" "gates: census")
set(extra "")
# (f) the mirrors.
probe(questband "                    ai::group_mgr::QueuedAge(bot->GetGUIDLow(), questId)), queuedFreeMinutes))" "                    0u), queuedFreeMinutes))" check_mirrors "mirrors: questband" "QuestBand queue age without the manager")
probe(stuck "std::max<uint8>(ai->GetQuestGroupRole(), group_mgr::QuestRoleOf(bot->GetGUIDLow()))" "ai->GetQuestGroupRole()" check_mirrors "mirrors: stuck" "StuckTriggers without the manager role")
probe(travel "${MIRROR_LEADER}\n" "" check_mirrors "mirrors: TravelMgr.cpp: the manager leader-stuck block" "TravelMgr without the manager leader-stuck block")
probe(ai_cpp "    edge.posStuck = managerPosStuck;" "    edge.posStuck = false;" check_mirrors "mirrors: ai_cpp" "the PosStuck mark not posted")
# (g) the order.
probe(dpol "        GapRule(in, r, io);\n        ConfirmEdges(in, r, io);" "        ConfirmEdges(in, r, io);\n        GapRule(in, r, io);" check_order "order: Engine::Pass step" "the gap rule after the confirmations")
probe(dpol "        if (!in.resumed)\n            Deadlines(r, io);" "        Deadlines(r, io);" check_order "order: Engine::Pass step" "deadlines in a resumed pass (M16)")
probe(mgr_cpp "    if (!resumedPass_)\n        engine_.ForgetGone(" "    engine_.ForgetGone(" check_order "order: RunDirectives" "forget in a resumed pass (M16)")
probe(dpol "constexpr std::uint32_t kOpsPerPass = 1;" "constexpr std::uint32_t kOpsPerPass = 4;" check_order "order: GroupDirectivePolicy.h missing" "a larger op budget")
# (h) the minute lines.
probe(dpol "\" gap_ms_max=%u pass_us_max=%u groups=%llu members=%llu silent=%llu owned=%llu\"" "\" gap_ms_max=%u pass_us_max=%u groups=%llu members=%llu silent=%llu\"" check_minute "minute: GroupDirectivePolicy.h missing" "a minute field dropped")
probe(dpol "constexpr std::uint32_t kLinesPerMinute = 300;" "constexpr std::uint32_t kLinesPerMinute = 100000;" check_minute "minute: GroupDirectivePolicy.h missing" "the line cap lifted")
probe(dpol "\" levels=%u-%u map=%u cohort=%c\"" "\" map=%u\"" check_minute "minute: GroupDirectivePolicy.h missing" "the formed line without levels and cohort")
probe(dpol "            if (!Owns(r.mode, r.types, low))\n                continue;\n            ++stands_.owned;" "            ++stands_.owned;" check_cohort "cohort: Form or Strays" "a bot of the other arm as a candidate")
probe(dpol "            if (!Owns(r.mode, r.types, low))\n                continue;\n            auto const rep" "            auto const rep" check_cohort "cohort: Form or Strays" "a foreign leave for a bot of the other arm")
probe(mgr_cpp "    void Line(char const* line) override { sLog.outBasic(\"%s\", line); }" "    void Line(char const* line) override { sLog.outBasic(\"[GroupMgr] %s\", line); }" check_minute "minute: GroupManager.cpp formats" "a [GroupMgr] format in the manager")
# (h3) the resume drain.
probe(mgr_cpp "        if (!resumed || !taken || inboxBuf_.size() >= manager_inbox::Capacity)\n            break;" "        break;" check_resume_drain "resume drain:" "one kDrainMaxPerPass pass after a resume (old leftovers stored as fresh later)")
probe(mgr_cpp " || inboxBuf_.size() >= manager_inbox::Capacity)\n            break;" ")\n            break;" check_resume_drain "resume drain:" "the resume drain without the capacity bound (may spin)")
probe(mgr_cpp "        if (!resumed)\n            StoreEvent(event, nowMs);" "        StoreEvent(event, nowMs);" check_resume_drain "resume drain:" "the resumed pass stores its old events")
# (h3b) the wish of the latest period.
probe(dpol "            if (w && !FreshWish(w->receivedMs))
                w = nullptr;" "            if (false)
                w = nullptr;" check_wish "wish: GroupDirectivePolicy.h missing" "a leftover wish of an older period used")
probe(dpol "    std::uint64_t const ms = std::uint64_t(statusSeconds) * 1500u;" "    std::uint64_t const ms = std::uint64_t(statusSeconds) * 3000u;" check_wish "wish: GroupDirectivePolicy.h missing" "the wish window widened to kStaleMs")
# (h4) seq and serial.
probe(dpol "        if (low16 && !inUse(low16))" "        if (!inUse(low16))" check_serial "serial: GroupDirectivePolicy.h missing" "a serial with low 16 bits 0 handed out")
probe(dpol "        for (auto const& entry : groups_)\n            if (std::uint16_t(entry.first) == low16)" "        for (auto const& entry : groups_)\n            if (entry.first == low16)" check_serial "serial: GroupDirectivePolicy.h missing" "the collision check on the full 32-bit serial")
probe(dpol "    std::uint32_t nextSerial_ = 0;   // only NextSerial moves it (never reset)" "    std::uint32_t nextSerial_ = 0;   // only NextSerial moves it (never reset)\n    void Reset() { nextSerial_ = 0; nextSeq_ = 0; }" check_serial "serial: a reset" "a counter reset")
probe(mgr_cpp "    engine_.Pass(in, rules, io);" "    if (in.resumed)\n        engine_ = Engine();\n    engine_.Pass(in, rules, io);" check_serial "serial: the engine is re-made" "the engine re-made on a resume")
probe(dpol "                Count(Cnt::AckStale);   // superseded or unknown (R4), any state: counted, nothing else\n                continue;\n            }\n            if (a.state == manager_inbox::kAckReceived)"
  "                Count(Cnt::AckStale);   // superseded or unknown (R4), any state: counted, nothing else\n                continue;\n            }\n            if (a.state == manager_inbox::kAckReceived || a.state == manager_inbox::kAckApplied)" check_serial "serial: GroupDirectivePolicy.h missing" "an applied ack treated as received")
# (h5) the T02-GROUP read view.
probe(dpol "        if (!Any() || !serial)\n            return false;\n" "" check_view "view: dpol missing" "the two-argument read without the atomic fast path")
probe(mgr_cpp "    return WorldManager().Directives().View().IsMember(guidLow, serial);\n}" "    return WorldManager().Directives().View().IsMember(guidLow, serial);\n    sLog.outBasic(\"managed %u\", guidLow);\n}" check_view "view: a read body logs or allocates \\(b2: sLog\\)" "a log line in the two-argument read")
probe(mgr_cpp "    ViewEntry v;\n    return WorldManager().Directives().View().Find(guidLow, v);\n}\n\nbool IsManaged(" "    ViewEntry v;\n    std::string why;\n    return WorldManager().Directives().View().Find(guidLow, v);\n}\n\nbool IsManaged(" check_view "view: a read body logs or allocates \\(b1: std::string\\)" "a string in the one-argument read")
probe(dpol "        auto const it = bots_.find(low);\n        return it != bots_.end() && it->second.serial == serial;" "        auto const it = bots_.find(low);\n        int* p = new int(1);\n        delete p;\n        return it != bots_.end() && it->second.serial == serial;" check_view "view: a read body logs or allocates \\(b4: new\\)" "an allocation in the two-argument lookup")
probe(dpol "        out = it->second;\n        return true;" "        out = it->second;\n        static std::vector<std::uint32_t> seen;\n        seen.push_back(low);\n        return true;" check_view "view: a read body logs or allocates \\(b3: push_back\\)" "a push_back in the one-argument lookup")
probe(dpol "                if (m.state != MemberState::Leaving)\n                    mv.serial = std::uint16_t(g.serial);" "                mv.serial = std::uint16_t(g.serial);" check_view "view: dpol missing" "an ending member still live under its serial")
probe(gm_policy "constexpr std::uint32_t kOrphanGraceMs = 60000;" "constexpr std::uint32_t kOrphanGraceMs = 10000;" check_view "view: gm_policy missing" "a shorter orphan grace")
set(extra "\n    if (!ai::group_mgr::IsManaged(bot->GetGUIDLow(), serial)) LeaveGroupMode();")
check_view(r)
expect_reason("a second caller of IsManaged(guid, serial)" "${r}" "view: IsManaged\\(guid, serial\\) appears 4 times")
set(extra "")
set(all_sources "${all_saved}")
string(REGEX REPLACE "group_mgr::IsManaged\\(([^(),]|\\([^()]*\\))*," "group_mgr::IsManagedGone(x," gone_sources "${all_sources}")
set(all_sources "${gone_sources}")
check_view(r)
expect_reason("the T02-GROUP caller of IsManaged(guid, serial) removed" "${r}" "view: IsManaged\\(guid, serial\\) appears 2 times")
set(all_sources "${all_saved}")
# (h5b) the gather bits.
check_gather_bits("${dpol}" r)
fail_if("${r}")
string(REPLACE "    std::uint8_t gatherKind = 0;" "    std::uint8_t gatherKind = 0;\n    std::uint8_t gatherKind2 = 0;" m "${dpol}")
check_gather_bits("${m}" r)
expect_reason("a second gatherKind in DirectiveBits" "${r}" "gather: DirectiveBits names")
string(REPLACE "    bool gatherFlag = false;" "" m "${dpol}")
check_gather_bits("${m}" r)
expect_reason("gatherFlag gone from DirectiveBits" "${r}" "gather: DirectiveBits names")
# twow-repo#751 part A (T34): Pack carries the b9-12 leg in front of the gather bits (anchor follows the new pack line).
string(REPLACE "d.verb != Verb::Exit ? leg | ((std::uint32_t(d.gatherKind)" "true ? leg | ((std::uint32_t(d.gatherKind)" m "${dpol}")
check_gather_bits("${m}" r)
expect_reason("Pack writes the gather bits for an Exit too" "${r}" "gather: pack does not touch")
string(REPLACE "    if (d.verb != Verb::Exit)\n    {\n        d.gatherKind" "    if (true)\n    {\n        d.gatherKind" m "${dpol}")
check_gather_bits("${m}" r)
expect_reason("Unpack reads the gather bits for an Exit too" "${r}" "gather: unpack does not touch")
string(REPLACE "(reason << 9) | gather" "gather" m "${dpol}")
check_gather_bits("${m}" r)
expect_reason("the Exit reason dropped from Pack" "${r}" "lost the Exit reason")
# (h6) T30-1b.
probe(inbox_h "constexpr std::uint8_t kAckLeft = 4;" "constexpr std::uint8_t kAckLeft = 5;" check_t30_1b "t30-1b: inbox_h missing" "ack state left not 4")
probe(dpol "    a.serial = std::uint16_t(e.mapOrDungeon >> 16);" "    a.serial = 0;" check_t30_1b "t30-1b: dpol missing" "AckOf without the serial word")
probe(dpol "    a.state = std::uint8_t(e.mapOrDungeon & 0xFFu);" "    a.state = std::uint8_t(e.mapOrDungeon);" check_t30_1b "t30-1b: dpol missing" "AckOf state without the b0-7 mask")
probe(dpol "        ManagedGroup* g = a.seq == 0 ? GroupOf(a.low, &m) : nullptr;" "        ManagedGroup* g = GroupOf(a.low, &m);" check_t30_1b "t30-1b: dpol missing" "a left ack with a seq accepted")
probe(dpol "        if (!g || std::uint16_t(g->serial) != a.serial || m->state" "        if (!g || m->state" check_t30_1b "t30-1b: dpol missing" "a left ack of another serial accepted")
probe(dpol " || (entry && entry->exitOpen))\n        {\n            Count(Cnt::LeftStale);" ")\n        {\n            Count(Cnt::LeftStale);" check_t30_1b "t30-1b: dpol missing" "a left ack while an Exit is open accepted")
probe(dpol "${LEFT_BRANCH}\n" "" check_t30_1b "t30-1b: ApplyAcks does not handle the left ack before" "the left branch dropped (left acks seq-matched)")
probe(dpol "        case EndReason::BotLeftLost: return \"bot_left_lost\";" "        case EndReason::BotLeftLost: return \"bot_left\";" check_t30_1b "t30-1b: dpol missing" "an end reason renamed")
probe(dpol "(retry cooldown only)\n    BotLeftOff,    // left reason 22"
  "(retry cooldown only)\n    Count,\n    BotLeftOff,    // left reason 22" check_t30_1b "t30-1b: dpol missing" "a bot_left reason after Count")
probe(dpol "            if (why == EndReason::TurnedIn || why == EndReason::BotLeftDone || m.turnedIn)" "            if (why == EndReason::TurnedIn || m.turnedIn)" check_t30_1b "t30-1b: dpol missing" "bot_left_done charges the S7 entry")
probe(dpol "        case kAckReasonFocusConflict: return \"focus_conflict\";\n" "" check_t30_1b "t30-1b: dpol missing" "ack reason 25 unnamed")
probe(dpol "constexpr std::uint8_t kAckReasonGoalLost = 27;" "constexpr std::uint8_t kAckReasonGoalLost = 28;" check_t30_1b "t30-1b: dpol missing" "goal_lost renumbered")
probe(dpol "constexpr std::uint32_t kOscSec = 900;" "constexpr std::uint32_t kOscSec = 1800;" check_t30_1b "t30-1b: dpol missing" "osc window widened")
probe(dpol " ||\n        r == EndReason::BotLeftDone;" ";" check_t30_1b "t30-1b: dpol missing" "bot_left_done not a natural end")
probe(dpol "        if (CountsAsOsc(m.ackKnown, m.ackSec, nowSec_, why))\n            Count(Cnt::Osc);" "" check_t30_1b "t30-1b: dpol missing" "osc never counted")
probe(dpol "i < kCountsMinuteLoop && n > 0" "i < kCounts && n > 0" check_t30_1b "t30-1b: dpol missing" "osc/self_left inserted mid minute line")
probe(dpol "    for (std::size_t i = kCountsMinuteLoop; i < kCountsMinute2Loop && n > 0" "    for (std::size_t i = kCountsMinuteLoop; i < kCounts && n > 0"
  check_t30_1b "t30-1b: minute2 does not end" "left_stale printed before skip_unknown_30m")
probe(dpol "constexpr std::uint32_t kSkipUnknownLongSec = 1800;" "constexpr std::uint32_t kSkipUnknownLongSec = 600;" check_t30_1b "t30-1b: dpol missing" "skip_unknown_30m on 10 minutes")
probe(conf_dist "skip_unknown_30m= (a level, not an increment" "skip_unknown_30m= (an increment" check_t30_1b "t30-1b: conf_dist missing" "the dist text calls the level an increment")
probe(unit_test "    TestSelfLeft();\n" "" check_unit "unit: t/group_directive_policy_tests.cpp does not run" "the self-left test not run")
# (h7) T30-1c: the gate off, shadow counted as enforce, the pass or the view back on EffectiveTypes, left_stale back to ack_stale.
probe(gm_policy "    return (arbiter == kManagerArbiter && SupervisorAny(supervisorMode)) ? EffectiveTypes(types, statusSeconds) : 0u;" "    return EffectiveTypes(types, statusSeconds);"
  check_t30_1c "t30-1c: gm_policy missing" "LiveTypes ignores the arbiter")
probe(gm_policy "constexpr std::uint32_t kManagerArbiter = 2;" "constexpr std::uint32_t kManagerArbiter = 1;" check_t30_1c "t30-1c: gm_policy missing" "the shadow (1) counted as enforce")
probe(gm_policy "(arbiter == kManagerArbiter && SupervisorAny(supervisorMode))" "(arbiter == kManagerArbiter)" check_t30_1c "t30-1c: gm_policy missing" "LiveTypes without the SupervisorOn trap")
probe(mgr_cpp "        ai::supervisor::ArbiterValue(sPlayerbotAIConfig.supervisorArbiter), sPlayerbotAIConfig.supervisor);" "        sPlayerbotAIConfig.supervisorArbiter, sPlayerbotAIConfig.supervisor);"
  check_t30_1c "t30-1c: mgr_cpp missing" "the key read without the console override")
probe(mgr_cpp "    std::uint32_t const types = LiveTypesNow();" "    std::uint32_t const types = EffectiveTypes(sPlayerbotAIConfig.botGroupsManagerTypes, sPlayerbotAIConfig.botGroupsManagerStatusSeconds);"
  check_t30_1c "t30-1c: GroupManager.cpp reads Types without the arbiter gate" "the manager pass without the gate")
probe(mgr_cpp "    return OwnsLive(sPlayerbotAIConfig.botGroupsManager, LiveTypesNow(), sPlayerbotAIConfig.supervisor, guidLow);" "    return Owns(sPlayerbotAIConfig.botGroupsManager, sPlayerbotAIConfig.botGroupsManagerTypes, guidLow);"
  check_t30_1c "t30-1c: LiveTypesNow\\(\\) appears 2 times" "the bot-thread view without the gate")
probe(dpol "        {\n            Count(Cnt::LeftStale);\n            return;\n        }\n        Count(Cnt::SelfLeft);" "        {\n            Count(Cnt::AckStale);\n            return;\n        }\n        Count(Cnt::SelfLeft);"
  check_t30_1b "t30-1b: dpol missing" "a stale left ack counted as ack_stale again")
probe(gm_test "    TestLiveTypes();\n" "" check_t30_1c "t30-1c: gm_test missing" "the live-types test not run")
# (h8) T30-1d: follow_other_map.
probe(dpol " && ls && Fresh(ls->receivedMs) && Fresh(s->receivedMs))\n                OtherMapEpisode(" " && ls)\n                OtherMapEpisode("
  check_t30_1d "t30-1d: QuestRules does not accrue" "an episode opened on stale snapshots")
probe(dpol " && Fresh(s->receivedMs))\n                OtherMapEpisode(" ")\n                OtherMapEpisode(" check_t30_1d "t30-1d: QuestRules does not accrue" "the follower's snapshot not checked")
probe(dpol "            if (m.state == MemberState::Acked && m.low != g.leaderLow)\n                Count(Cnt::FollowQuestMs"
  "            if (m.state == MemberState::Acked)\n                Count(Cnt::FollowQuestMs" check_t30_1d "t30-1d: QuestRules does not accrue" "the leader counted in the base")
probe(dpol "${OM_BASE}" "            if (m.state != MemberState::Acked || m.silent || m.bgWait)\n                continue;\n            if (m.state == MemberState::Acked && m.low != g.leaderLow)\n                Count(Cnt::FollowQuestMs, passDeltaMs_);"
  check_t30_1d "t30-1d: QuestRules does not accrue" "silent and bg_wait followers left out of the base")
probe(dpol "            return;\n        CloseOtherMap(g, m, \"ended\", EndReasonName(why), now_, &io);\n        m.reason = why;" "            return;\n        m.reason = why;"
  check_t30_1d "t30-1d: CloseOtherMap\\( appears 5 times" "switch_off leaves the episode open (EndMember)")
probe(dpol "            return;\n        CloseOtherMap(g, m, \"ended\", EndReasonName(m.reason), now_, &io);\n        m.state = MemberState::Left;" "            return;\n        m.state = MemberState::Left;"
  check_t30_1d "t30-1d: CloseOtherMap\\( appears 5 times" "MarkLeft leaves the episode open")
probe(dpol "                    CloseOtherMap(entry.second, m, \"gone\", \"-\", now_, nullptr);   // T30-1d" "                    // T30-1d"
  check_t30_1d "t30-1d: CloseOtherMap\\( appears 5 times" "a logout drops the open episode (ForgetGone)")
probe(dpol "                    CloseOtherMap(g, m, \"resume\", \"-\", lastPassMs_, &io);\n" ""
  check_t30_1d "t30-1d: CloseOtherMap\\( appears 5 times" "the resume keeps the open episode (the gap counted)")
probe(dpol "                    CloseOtherMap(g, m, \"resume\", \"-\", lastPassMs_, &io);" "                    CloseOtherMap(g, m, \"resume\", \"-\", now_, &io);"
  check_t30_1d "t30-1d: EndMember, MarkLeft, ForgetGone or the resume" "the resume close counts the gap")
probe(dpol "        else if (otherMap && !m.otherMapConfirmed && !After(m.otherMapSinceMs, leaderRcvMs) && !After(m.otherMapSinceMs, memberRcvMs))\n            m.otherMapConfirmed = true;\n"
  "" check_t30_1d "t30-1d: dpol missing" "an episode never confirmed")
probe(dpol " && !After(m.otherMapSinceMs, leaderRcvMs) && !After(m.otherMapSinceMs, memberRcvMs))" ")" check_t30_1d "t30-1d: dpol missing"
  "confirmed on the snapshots that opened it (joint map change counts)")
probe(dpol "        if (!confirmed)\n        {\n            Count(Cnt::FollowOtherMapShort);\n            return;\n        }\n" "" check_t30_1d "t30-1d: dpol missing"
  "unconfirmed episodes counted")
probe(dpol "constexpr std::uint32_t kOtherMapLongMs = 600000;" "constexpr std::uint32_t kOtherMapLongMs = 300000;" check_t30_1d "t30-1d: dpol missing" "follow_other_map_600 on 5 minutes")
probe(dpol "        if (ms >= kOtherMapLongMs)\n" "        if (ms > kOtherMapLongMs)\n" check_t30_1d "t30-1d: dpol missing" "an episode of exactly 600 s not counted")
probe(dpol "    FollowOtherMap,\n    FollowOtherMap600,\n" "    FollowOtherMap600,\n    FollowOtherMap,\n" check_t30_1d "t30-1d: dpol missing" "the minute2 counters reordered")
probe(dpol "    LeftStale,\n    // T30-1d" "    // T30-1d" check_t30_1d "t30-1d: dpol missing" "the T30-1d counters not after left_stale")
probe(dpol "                        ++minute_.otherMapOpen;\n" "" check_t30_1d "t30-1d: dpol missing" "the open level never set")
probe(dpol " (unsigned long long)m.otherMapMaxMs, (unsigned long long)m.otherMapOpen,\n" " (unsigned long long)m.otherMapOpen, (unsigned long long)m.otherMapMaxMs,\n"
  check_t30_1d "t30-1d: minute2 does not end" "max and open swapped")
probe(dpol "        passDeltaMs_ = passed_ ? now_ - lastPassMs_ : 0u;" "        passDeltaMs_ = 1000u;" check_t30_1d "t30-1d: dpol missing" "the base on a fixed pass length")
probe(dpol "        else if (!otherMap && m.otherMapSinceMs)\n            CloseOtherMap(g, m, \"back\", \"-\", now_, &io);" "" check_t30_1d "t30-1d: dpol missing" "an episode never closes as back")
probe(dpol "            OtherMapLine(io, ge.serial, ge.low, ge.ms, \"gone\", \"-\");\n" "" check_t30_1d "t30-1d: dpol missing" "the gone lines never written")
probe(dpol "                    m.leaderOtherMapSince = 0;\n" "                    m.leaderOtherMapSince = 0;\n                    m.otherMapSinceMs = 0;\n" check_t30_1d
  "t30-1d: m.otherMapSinceMs = +appears 3 times" "an extra reset of the episode clock")
probe(conf_dist "follow_other_map_open_max_ms= (the oldest open one's age), levels." "follow_other_map_open_max_ms= (an increment)." check_t30_1d
  "t30-1d: conf_dist missing" "the dist text calls the levels increments")
probe(unit_test "    TestFollowOtherMap();\n" "" check_t30_1d "t30-1d: unit_test missing" "the T30-1d test not run")
# T30-1f (R9 V3): the ack deadline key, default 10 (unchanged), 10..20, tied to the orphan grace.
probe(config_h "    uint32 botGroupsManagerAckTimeoutSeconds = 10;" "    uint32 botGroupsManagerAckTimeoutSeconds = 15;" check_t30_1f
  "t30-1f: config_h missing" "member default 15")
probe(conf_dist "AiPlayerbot.BotGroups.Manager.AckTimeoutSeconds = 10\n" "AiPlayerbot.BotGroups.Manager.AckTimeoutSeconds = 15\n" check_t30_1f
  "t30-1f: conf_dist missing" "dist default 15")
probe(gm_policy "constexpr std::uint32_t kAckTimeoutSecondsDefault = 10;" "constexpr std::uint32_t kAckTimeoutSecondsDefault = 15;" check_t30_1f
  "t30-1f: gm_policy missing" "loader default 15")
probe(gm_policy "constexpr std::uint32_t kAckTimeoutSecondsMax = 20;" "constexpr std::uint32_t kAckTimeoutSecondsMax = 30;" check_t30_1f
  "t30-1f: gm_policy missing" "max 30 (the Exit chain past the orphan grace)")
probe(gm_policy "static_assert(2u * kAckTimeoutSecondsMax * 1000u + 20000u <= kOrphanGraceMs, " "static_assert(true, " check_t30_1f
  "t30-1f: gm_policy missing" "the max no longer tied to the orphan grace")
probe(gm_policy "    if (seconds < std::int64_t(kAckTimeoutSecondsMin))\n        return kAckTimeoutSecondsMin;\n" "" check_t30_1f
  "t30-1f: gm_policy missing" "no lower bound (a 0 deadline times out every Enter)")
probe(dpol "                else if (m.state == MemberState::Directed && now_ - m.sentMs > ackTimeoutMs_)"
  "                else if (m.state == MemberState::Directed && now_ - m.sentMs > kAckTimeoutMs)" check_t30_1f "t30-1f: dpol missing"
  "the Enter deadline on the fixed constant")
probe(dpol "            else if (entry.second.exitOpen && now_ - entry.second.exitSentMs > ackTimeoutMs_)"
  "            else if (entry.second.exitOpen && now_ - entry.second.exitSentMs > kAckTimeoutMs)" check_t30_1f "t30-1f: dpol missing"
  "the Exit deadline on the fixed constant")
probe(dpol "        ackTimeoutMs_ = AckTimeoutMs(r.ackTimeoutSeconds);   // T30-1f: the Enter/Exit ack deadline of this pass\n" "" check_t30_1f
  "t30-1f: Pass does not set ackTimeoutMs_" "the key never reaches the engine")
probe(dpol "                    CloseOtherMap(g, m, \"resume\", \"-\", lastPassMs_, &io);"
  "                    CloseOtherMap(g, m, \"resume\", \"-\", lastPassMs_, &io);\n                    m.sentMs = now_ - kAckTimeoutMs;" check_t30_1f
  "t30-1f: dpol kAckTimeoutMs appears 4 times" "another reader of the fixed constant")
probe(mgr_cpp "    rules.ackTimeoutSeconds = sPlayerbotAIConfig.botGroupsManagerAckTimeoutSeconds;   // T30-1f\n" "" check_t30_1f
  "t30-1f: mgr_cpp missing" "the config never reaches the rules")
probe(config_cpp "            {\"BotGroups.Manager.AckTimeoutSeconds\", Value(botGroupsManagerAckTimeoutSeconds)},\n" "" check_t30_1f
  "t30-1f: config_cpp missing" "echo entry dropped")
probe(config_cpp "    botGroupsManagerAckTimeoutSeconds = ai::group_mgr::ClampAckTimeoutSeconds(ackTimeoutRaw);"
  "    botGroupsManagerAckTimeoutSeconds = uint32(ackTimeoutRaw);" check_t30_1f "t30-1f: config_cpp missing" "the key read without the clamp")
probe(unit_test "    TestAckTimeoutKey();\n" "" check_t30_1f "t30-1f: unit_test missing" "the key test not run")
probe(unit_test "    TestAckTimeoutOrphanGrace();\n" "" check_t30_1f "t30-1f: unit_test missing" "the orphan grace test not run")
# (i) the unit tests.
probe(tests_cmake "add_test(NAME group_directive_policy\n" "add_test(NAME other\n" check_unit "unit: tests.cmake missing" "the unit test not registered")
probe(unit_test "    TestTypesZero();\n" "" check_unit "unit: t/group_directive_policy_tests.cpp does not run" "the Types 0 test not run")

message(STATUS "A3S6_T30_DIRECTIVES_SOURCE_CONTRACT=PASS")
