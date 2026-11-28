cmake_policy(VERSION 3.16)
# W2 / W3 planner value model and death cost (twow-repo#726; OB-10 planner review 921038f9; design
# ws-10/planer-prereg-w2w3w4/DESIGN-PREREG-W2-VALUEMODEL-v0.1.md and -W3-DEATHCOST-v0.1.md; AiPlayerbot.Planner.ValueModel /
# AiPlayerbot.Planner.DeathCost, default 0). Pinned here:
#   (a) key 0 is the pin-3j rule: Rank takes the params as a defaulted pointer, and a null pointer takes XpPerMin / Value;
#       ModelModeFor fails closed (any value but 1..4 is Off); PlannerPolicy.h stays pure (no new include);
#   (b) PlannerShadow.cpp: both Rank calls of the plan pass decideParams, which is null unless a part is Apply; the W2 / W3 fields
#       are filled only under modelOn / liveTarget, and liveTarget is null unless DeathCost is on for the bot; the comparison
#       rank runs only under modelOn; the [PlanMin] model fields are appended only when one of the two key values is not 0;
#   (c) TravelTarget::DestinationDeathCount reads only and returns 0 for a suppressed destination;
#   (d) the two mode keys: any value above 4 is 0 with one error line; RiskMax is clamped to 0.95;
#   (e) the unit suites run the new tests (planner_policy: TestModelMode, TestModelOffIsPin3j, TestValueModel, TestDeathCost).
# Every check_* returns "" when it holds, else the reason; the negative probes at the end reuse them on mutated text.
if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "a3s3 planner w2w3: PB_SOURCE_DIR is required")
endif()
if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "a3s3 planner w2w3: PB_MODULE_DIR is required")
endif()

set(TAG "a3s3 planner w2w3")

function(read_file path out_var)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "${TAG}: missing source ${path}")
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

function(expect_fail reason what)
  if("${reason}" STREQUAL "")
    message(FATAL_ERROR "${TAG}: negative probe '${what}' was not detected")
  endif()
endfunction()

# needle_var is the NAME of a variable holding the needle.
function(count_text text needle_var out)
  set(needle "${${needle_var}}")
  string(LENGTH "${needle}" nl)
  set(n 0)
  set(rest "${text}")
  while(TRUE)
    string(FIND "${rest}" "${needle}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR n "${n} + 1")
    math(EXPR next "${at} + ${nl}")
    string(SUBSTRING "${rest}" ${next} -1 rest)
  endwhile()
  set(${out} ${n} PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/PlannerPolicy.h" policy)
read_file("${PB_SOURCE_DIR}/PlannerShadowPolicy.h" shadow_policy)
read_file("${PB_SOURCE_DIR}/PlannerShadow.cpp" shadow_cpp)
read_file("${PB_SOURCE_DIR}/TravelMgr.cpp" travel_cpp)
read_file("${PB_SOURCE_DIR}/TravelMgr.h" travel_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_MODULE_DIR}/t/planner_policy_tests.cpp" policy_tests)
read_file("${PB_MODULE_DIR}/t/planner_shadow_policy_tests.cpp" shadow_tests)

# ---- (a) key 0 = pin 3j ------------------------------------------------------------------------------------------------------
function(check_policy text out)
  foreach(v
      "inline std::size_t Rank(Candidate const* in, std::size_t n, Weights const& w, Scored* out, std::size_t k, ValueParams const* p = nullptr)"
      "        s.xpPerMin = p ? XpPerMinModel(c, w, *p) : XpPerMin(c, w);\n        s.value = p ? ValueModel(c, w, *p) : Value(c, w);"
      "        case 4: return ModelMode::Shadow;\n        default: return ModelMode::Off;"
      "    if (!p.valueModel)\n        return WorkSec(c, w);"
      "    if (!p.deathCost)\n        return 0.0f;")
    set(needle "${v}")
    count_text("${text}" needle n)
    if(NOT n EQUAL 1)
      set(${out} "PlannerPolicy.h: '${v}' found ${n} times, want 1" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  string(REGEX MATCHALL "#include [<\"][^>\"]+[>\"]" includes "${text}")
  foreach(inc IN LISTS includes)
    if(NOT inc MATCHES "^#include (<cstddef>|<cstdint>)$")
      set(${out} "PlannerPolicy.h: not a pure include: ${inc}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (b) the plan ------------------------------------------------------------------------------------------------------------
function(check_plan text out)
  set(decide "ranked.data(), ranked.size(), decideParams);")
  count_text("${text}" decide n)
  if(NOT n EQUAL 2)
    set(${out} "PlannerShadow.cpp: decideParams passed to ${n} Rank calls, want 2" PARENT_SCOPE)
    return()
  endif()
  set(plain "ranked.data(), ranked.size());")
  count_text("${text}" plain n)
  if(NOT n EQUAL 0)
    set(${out} "PlannerShadow.cpp: ${n} plan Rank calls without decideParams" PARENT_SCOPE)
    return()
  endif()
  foreach(v
      "    ValueParams const* const decideParams = anyApply ? &modelApply : nullptr;"
      "    ai::TravelTarget const* const liveTarget = dcMode != ModelMode::Off ? target : nullptr;"
      "        if (liveTarget)   // W3: only with DeathCost != 0 for the bot\n            s.c.destDeaths = liveTarget->DestinationDeathCount(dest);"
      "            if (modelOn)   // W2 / W3: only with ValueModel or DeathCost != 0 for the bot\n            {\n                s.c.remaining = RemainingShare(bot, quest);"
      "    if (modelOn && !pool.empty())\n    {\n        ++c.vmPlans;"
      "        ValueParams noDeath = modelFull;   // the full model without W3 (= W2 only, or the old rule when W2 is off)\n        noDeath.deathCost = false;"
      "            std::size_t const nOld = Rank(pool.data(), pool.size(), w, topOld, 1);"
      "            std::size_t const nFull = Rank(pool.data(), pool.size(), w, topFull, 1, &modelFull);\n            if (nFull && (!nNoDeath || keyOf(topFull[0]) != keyOf(topNoDeath[0])))\n                ++c.dcDiff;"
      "                if (!cand.blockedReason && DeathRisk(cand, modelFull) > 0.0f)   // OB-60 M2: eligible candidates only"
      "        if (sPlayerbotAIConfig.plannerValueModel || sPlayerbotAIConfig.plannerDeathCost)\n            AppendPlanMinModel(buf, sizeof(buf), len, out.sums[i]);")
    set(needle "${v}")
    count_text("${text}" needle n)
    if(NOT n EQUAL 1)
      set(${out} "PlannerShadow.cpp: '${v}' found ${n} times, want 1" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  foreach(word "RemainingShare(" "DestinationDeathCount(" "AppendPlanMinModel(")
    set(needle "${word}")
    count_text("${text}" needle n)
    if(n GREATER 2)
      set(${out} "PlannerShadow.cpp: '${word}' used ${n} times (definition + one gated use at most)" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (c) the read-only death count ---------------------------------------------------------------------------------------------
function(check_travel cpp h out)
  set(decl "        uint8 DestinationDeathCount(TravelDestination const* destination) const;")
  count_text("${h}" decl n)
  if(NOT n EQUAL 1)
    set(${out} "TravelMgr.h: DestinationDeathCount declared ${n} times, want 1 (const)" PARENT_SCOPE)
    return()
  endif()
  set(body "    if (it == destinationDeaths.end() || destination_death::IsSuppressed(it->second, WorldTimer::getMSTime()))\n        return 0;")
  count_text("${cpp}" body n)
  if(NOT n EQUAL 1)
    set(${out} "TravelMgr.cpp: DestinationDeathCount does not return 0 for a suppressed destination" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (d) the keys --------------------------------------------------------------------------------------------------------------
function(check_keys text out)
  foreach(key ValueModel DeathCost)
    set(needle "    if (planner${key} > 4)\n    {\n        sLog.outError(\"[Planner] config key=Planner.${key} value=%u result=0 (0 off, 1 all, 2 cohort B, 3 cohort A, 4 shadow)\",\n            planner${key});\n        planner${key} = 0;\n    }")
    count_text("${text}" needle n)
    if(NOT n EQUAL 1)
      set(${out} "PlayerbotAIConfig.cpp: Planner.${key} above 4 is not 0 with one error line" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(needle "plannerRiskMax = std::min(0.95f, std::max(0.0f, config.GetFloatDefault(\"AiPlayerbot.Planner.RiskMax\", 0.9f)));")
  count_text("${text}" needle n)
  if(NOT n EQUAL 1)
    set(${out} "PlayerbotAIConfig.cpp: RiskMax is not clamped to 0.95" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# ---- (e) the unit tests ----------------------------------------------------------------------------------------------------------
function(check_tests ptests stests out)
  foreach(t TestModelMode TestModelOffIsPin3j TestValueModel TestDeathCost)
    set(needle "    ${t}();\n")
    count_text("${ptests}" needle n)
    if(NOT n EQUAL 1)
      set(${out} "planner_policy_tests.cpp: ${t} is not run once" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(needle "the [PlanMin] line with the W2 / W3 fields fits kPlanMinBuf, not cut")
  count_text("${stests}" needle n)
  if(NOT n EQUAL 1)
    set(${out} "planner_shadow_policy_tests.cpp: the W2 / W3 line length test is missing" PARENT_SCOPE)
    return()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

check_policy("${policy}" r)
fail_if("${r}")
check_plan("${shadow_cpp}" r)
fail_if("${r}")
check_travel("${travel_cpp}" "${travel_h}" r)
fail_if("${r}")
check_keys("${config_cpp}" r)
fail_if("${r}")
check_tests("${policy_tests}" "${shadow_tests}" r)
fail_if("${r}")

# ---- negative probes -------------------------------------------------------------------------------------------------------------
string(REPLACE "ValueParams const* p = nullptr)" "ValueParams const* p)" m "${policy}")
check_policy("${m}" r)
expect_fail("${r}" "Rank params not defaulted")
string(REPLACE "        default: return ModelMode::Off;" "        default: return ModelMode::Apply;" m "${policy}")
check_policy("${m}" r)
expect_fail("${r}" "ModelModeFor not fail closed")
string(REPLACE "ranked.data(), ranked.size(), decideParams);" "ranked.data(), ranked.size());" m "${shadow_cpp}")
check_plan("${m}" r)
expect_fail("${r}" "a plan Rank call without decideParams")
string(REPLACE "dcMode != ModelMode::Off ? target : nullptr;" "target;" m "${shadow_cpp}")
check_plan("${m}" r)
expect_fail("${r}" "liveTarget read at DeathCost 0")
string(REPLACE "        if (sPlayerbotAIConfig.plannerValueModel || sPlayerbotAIConfig.plannerDeathCost)\n            AppendPlanMinModel"
  "        AppendPlanMinModel" m "${shadow_cpp}")
check_plan("${m}" r)
expect_fail("${r}" "[PlanMin] model fields at key 0")
string(REPLACE "        noDeath.deathCost = false;" "" m "${shadow_cpp}")
check_plan("${m}" r)
expect_fail("${r}" "dc_diff compared against a model that still has W3")
string(REPLACE "if (!cand.blockedReason && DeathRisk(" "if (DeathRisk(" m "${shadow_cpp}")
check_plan("${m}" r)
expect_fail("${r}" "dc_cand counts blocked candidates")
string(REPLACE "        return 0;\n    return it->second.source" "        return it->second.deaths;\n    return it->second.source" m "${travel_cpp}")
check_travel("${m}" "${travel_h}" r)
expect_fail("${r}" "a suppressed destination counted")
string(REPLACE "    if (plannerDeathCost > 4)" "    if (plannerDeathCost > 5)" m "${config_cpp}")
check_keys("${m}" r)
expect_fail("${r}" "DeathCost 5 accepted")
string(REPLACE "    TestDeathCost();\n" "" m "${policy_tests}")
check_tests("${m}" "${shadow_tests}" r)
expect_fail("${r}" "TestDeathCost not run")

message(STATUS "${TAG}: OK")
