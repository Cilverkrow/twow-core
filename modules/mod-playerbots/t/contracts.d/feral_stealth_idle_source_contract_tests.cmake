# Feral stealth idle (CLI-Deep 05911ee7; OB-10 go 05.12.2026, bug fix: default 0, acceptance unit, then a default-1 pair):
# AiPlayerbot.Rotation.FeralStealthIdleDrop (0 off, 1 all, 2 cohort B, 3 cohort A; > 3 = 1, < 0 = 0). A stealthed feral out of
# combat with no stealth target in reach drops Prowl (the "stealthed" multiplier blocks every move, so the old moving rule never
# fired). Pins: key default 0, the clamp, [ConfigEcho] in its sorted place, the .dist entry; the pure policy; StealthTrigger and the
# drop share one reach rule; the old unstealth rule unchanged and first; the new branch behind the switch, out of combat only,
# master read on the own Map object, cohort before the drop, log cooldown, line fields; the minute summary only with the switch on;
# the unit test registration. Every check runs once on the real sources and once per negative probe.

# cmake 3.x script mode (Debian trixie builder / CI): policies as in the host cmake 4.x.
cmake_policy(VERSION 3.16)

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

if(NOT DEFINED PB_MODULE_DIR)
  get_filename_component(PB_MODULE_DIR "${PB_SOURCE_DIR}/../.." ABSOLUTE)
endif()

read_file("${PB_SOURCE_DIR}/FeralStealthIdlePolicy.h" policy)
read_file("${PB_SOURCE_DIR}/strategy/druid/DruidTriggers.h" trig_h)
read_file("${PB_SOURCE_DIR}/strategy/druid/DruidTriggers.cpp" trig_cpp)
read_file("${PB_SOURCE_DIR}/RandomPlayerbotMgr.cpp" rpm)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" dist)
read_file("${PB_MODULE_DIR}/tests.cmake" tests_cmake)

function(need text needle what)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    set(errors "${errors};missing ${what}: ${needle}" PARENT_SCOPE)
  endif()
endfunction()
function(ban text needle what)
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    set(errors "${errors};forbidden ${what}: ${needle}" PARENT_SCOPE)
  endif()
endfunction()
function(order text first second what)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(errors "${errors};order ${what}: '${first}' before '${second}'" PARENT_SCOPE)
  endif()
endfunction()

set(OLD_RULE "    if (ai->HasAura(\"prowl\", bot) && !bot->InBattleGround())\n    {\n        if (!AI_VALUE(bool, \"has attackers\") && !AI_VALUE(bool, \"has enemy player targets\"))\n        {\n            if (AI_VALUE2(bool, \"moving\", \"self target\"))\n            {\n                if (ai->GetMaster())\n                {\n                    return sServerFacade.IsDistanceGreaterThan(AI_VALUE2(float, \"distance\", \"master target\"), 10.0f);\n                }\n                else\n                {\n                    return true;\n                }\n            }\n        }\n    }\n")
set(GATE "    uint32 const mode = sPlayerbotAIConfig.rotationFeralStealthIdleDrop;\n    if (!mode || !ai->HasAura(\"prowl\", bot) || !ai->IsStateActive(BotState::BOT_STATE_NON_COMBAT))\n        return false;\n")
set(COHORT "    c.idle[cohort].fetch_add(1, std::memory_order_relaxed);\n    if (!ai::cohort::Applies(mode, guidLow))\n        return false;\n\n    c.drops[cohort].fetch_add(1, std::memory_order_relaxed);\n")

function(check policy trig_h trig_cpp rpm config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. Key: default 0, the clamp, [ConfigEcho] sorted, .dist entry.
  need("${dist}" "\nAiPlayerbot.Rotation.FeralStealthIdleDrop = 0\n" "dist key, default 0")
  need("${config_h}" "    uint32 rotationFeralStealthIdleDrop = 0;" "config member, default 0")
  need("${config_cpp}" "    rotationFeralStealthIdleDrop = ai::feral_stealth::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.FeralStealthIdleDrop\", 0));" "config read through the clamp")
  need("${config_cpp}" "            {\"Rotation.EmergencyLadder\", Value(rotationEmergencyLadder)},\n            {\"Rotation.FeralStealthIdleDrop\", Value(rotationFeralStealthIdleDrop)},\n            {\"Rotation.FleeAway\", Value(rotationFleeAway)}," "in [ConfigEcho], sorted")

  # 2. The pure policy.
  need("${policy}" "    if (value <= 0)\n        return 0;\n    if (value > 3)\n        return 1;\n" "clamp: < 0 off, > 3 all (OB-10)")
  need("${policy}" "    float yards = 30.0f;\n    if (f.targetHasVictim)\n        yards -= 10.0f;\n    if (f.targetMovingWithVictim)\n        yards -= 10.0f;\n    if (f.inBattleground)\n        yards += 20.0f;\n    if (f.inArena)\n        yards += 20.0f;\n" "StealthTrigger's reach numbers")
  need("${policy}" "    return f.hasTarget && f.distance < ReachYards(f);" "strict reach")
  need("${policy}" "    return f.stealthed && f.nonCombat && !f.inBattleground && !f.inDungeon && !f.hasAttackers && !f.enemyPlayers &&\n        !f.masterStealthed && !f.targetInReach;" "every drop condition")
  need("${policy}" "constexpr std::uint32_t LogCooldownSeconds = 300;" "log cooldown")
  foreach(bad "#include \"" "sLog" "sPlayerbotAIConfig" "mutex" "std::string")
    ban("${policy}" "${bad}" "in the pure policy")
  endforeach()

  # 3. One reach rule for Prowl and the drop.
  need("${trig_h}" "            return ai::feral_stealth::TargetInReach(StealthReachFacts(ai, bot));" "StealthTrigger uses the shared rule")
  ban("${trig_h}" "float distance = 30.0f;" "a second copy of the reach rule")
  need("${trig_cpp}" "    f.targetInReach = ai::feral_stealth::TargetInReach(StealthReachFacts(ai, bot));" "the drop uses the shared rule")

  # 4. The unstealth trigger: old rule unchanged and first, then the switch-gated branch.
  need("${trig_cpp}" "${OLD_RULE}" "the old unstealth rule (master branch unchanged)")
  need("${trig_cpp}" "${GATE}" "switch off / not stealthed / combat: nothing read")
  order("${trig_cpp}" "${OLD_RULE}" "${GATE}" "old rule first")
  need("${trig_cpp}" "    f.masterStealthed = master && SameMapObject(bot, master) && master->HasStealthAura();" "master read on the own Map object")
  need("${trig_cpp}" "${COHORT}" "idle counted in both cohorts, drop only in the switch's cohort")
  need("${trig_cpp}" "    if (ai::feral_stealth::LogDue(now, lastDropLog_))" "log cooldown")
  need("${trig_cpp}" "\"[FeralStealthDrop] guid=%u level=%u map=%u zone=%u cohort=%c reason=idle_no_target\"" "line fields")

  # 5. The minute summary.
  need("${trig_cpp}" "    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop || now < lastReport + 60)\n        return;" "summary only with the switch on")
  need("${trig_cpp}" "\"[FeralStealthDrop] summary mode=%u checks=%llu/%llu idle=%llu/%llu drops=%llu/%llu\"" "summary format")
  need("${rpm}" "    ai::combat_rule::ReportCombatRule();   // A3 step 5: [CombatRule] once per minute and part (AiPlayerbot.CombatRule.*)\n    ai::feral_stealth::Report();" "summary reported once a minute")

  # 6. The unit test is registered.
  need("${tests_cmake}" "add_test(NAME feral_stealth_idle_policy\n  COMMAND feral_stealth_idle_policy_tests" "unit test registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${policy}" "${trig_h}" "${trig_cpp}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "feral stealth idle contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "feral stealth idle probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${policy}" "${trig_h}" "${trig_cpp}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "feral stealth idle probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()
probe("default on" dist "\nAiPlayerbot.Rotation.FeralStealthIdleDrop = 0\n" "\nAiPlayerbot.Rotation.FeralStealthIdleDrop = 1\n")
probe("above 3 off" policy "    if (value > 3)\n        return 1;\n" "    if (value > 3)\n        return 0;\n")
probe("echo missing" config_cpp "            {\"Rotation.FeralStealthIdleDrop\", Value(rotationFeralStealthIdleDrop)},\n" "")
probe("drop in a dungeon" policy " && !f.inDungeon" "")
probe("drop with a stealthed master" policy "        !f.masterStealthed && !f.targetInReach;" "        !f.targetInReach;")
probe("own reach copy" trig_h "            return ai::feral_stealth::TargetInReach(StealthReachFacts(ai, bot));" "            float distance = 30.0f;\n            return false;")
probe("master branch changed" trig_cpp "AI_VALUE2(float, \"distance\", \"master target\"), 10.0f)" "AI_VALUE2(float, \"distance\", \"master target\"), 5.0f)")
probe("ungated branch" trig_cpp "    if (!mode || !ai->HasAura(\"prowl\", bot)" "    if (!ai->HasAura(\"prowl\", bot)")
probe("every cohort drops" trig_cpp "    if (!ai::cohort::Applies(mode, guidLow))\n        return false;\n\n    c.drops" "\n    c.drops")
probe("cross-map master read" trig_cpp "master && SameMapObject(bot, master) && master->HasStealthAura()" "master && master->HasStealthAura()")
probe("summary always on" trig_cpp "    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop || now < lastReport + 60)" "    if (now < lastReport + 60)")
probe("unit test unregistered" tests_cmake "add_test(NAME feral_stealth_idle_policy\n" "")

message(STATUS "feral_stealth_idle source contract passed (${probes} negative probes)")
