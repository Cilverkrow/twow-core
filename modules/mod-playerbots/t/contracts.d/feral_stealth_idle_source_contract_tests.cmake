# Feral stealth idle (CLI-Deep 05911ee7; OB-10 go 05.12.2026, bug fix: default 0, acceptance unit, then a default-1 pair; variant
# (a): no reach condition out of combat): AiPlayerbot.Rotation.FeralStealthIdleDrop (0 off, 1 all, 2 cohort B, 3 cohort A; > 3 = 1,
# < 0 = 0). A free feral's non-combat engine has no "stealth" strategy, so after a fight that ended in Prowl nothing could drop it
# while "stealthed" blocked every move. Default 1 since the PREREG-FERAL-STEALTH v1.0 acceptance (twow-repo#602). Pins: key default 1, the clamp, [ConfigEcho] sorted, the .dist entry; the pure policy (no
# reach condition); the wiring (trigger "feral stealth idle" on the non-combat triggers of "stealthed", firing "unstealth"); the
# unstealth and Prowl triggers unchanged; the trigger behind the switch, master read on the own Map object, drop only in the
# switch's cohort, log cooldown, line fields; the Prowl-cast note for the flip-flop guard; the minute summary only with the switch
# on; the unit test registration. Every check runs once on the real sources and once per negative probe.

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
read_file("${PB_SOURCE_DIR}/strategy/druid/DruidActions.h" act_h)
read_file("${PB_SOURCE_DIR}/strategy/druid/DpsFeralDruidStrategy.cpp" strat_cpp)
read_file("${PB_SOURCE_DIR}/strategy/druid/DruidAiObjectContext.cpp" ctx_cpp)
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

# The old unstealth rule (moving out of a fight; master branch) and the Prowl reach rule, as they were.
set(OLD_UNSTEALTH "            if (ai->HasAura(\"prowl\", bot) && !bot->InBattleGround())\n            {\n                if (!AI_VALUE(bool, \"has attackers\") && !AI_VALUE(bool, \"has enemy player targets\"))\n                {\n                    if (AI_VALUE2(bool, \"moving\", \"self target\"))\n                    {\n                        if (ai->GetMaster())\n                        {\n                            return sServerFacade.IsDistanceGreaterThan(AI_VALUE2(float, \"distance\", \"master target\"), 10.0f);\n")
set(OLD_PROWL "            float distance = 30.0f;\n            if (target && target->GetVictim())\n            {\n                distance -= 10;\n            }\n")
set(WIRING "void DpsFeralDruidStealthedStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)\n{\n    triggers.push_back(new TriggerNode(\n        \"feral stealth idle\",\n        NextAction::array(0, new NextAction(\"unstealth\", ACTION_NORMAL), NULL)));\n}")
set(GATE "    uint32 const mode = sPlayerbotAIConfig.rotationFeralStealthIdleDrop;\n    if (!mode || !ai->HasAura(\"prowl\", bot) || !ai->IsStateActive(BotState::BOT_STATE_NON_COMBAT))\n        return false;\n")
set(COHORT "    c.idle[cohort].fetch_add(1, std::memory_order_relaxed);\n    if (!ai::cohort::Applies(mode, guidLow))\n        return false;\n\n    c.drops[cohort].fetch_add(1, std::memory_order_relaxed);\n")

function(check policy trig_h trig_cpp act_h strat_cpp ctx_cpp rpm config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. Key: default 1 (acceptance, twow-repo#602), the clamp, [ConfigEcho] sorted, .dist entry.
  need("${dist}" "\nAiPlayerbot.Rotation.FeralStealthIdleDrop = 1\n" "dist key, default 1")
  need("${config_h}" "    uint32 rotationFeralStealthIdleDrop = 1;" "config member, default 1")
  need("${config_cpp}" "    rotationFeralStealthIdleDrop = ai::feral_stealth::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.FeralStealthIdleDrop\", 1));" "config read through the clamp, default 1")
  need("${config_cpp}" "            {\"Rotation.EmergencyLadder\", Value(rotationEmergencyLadder)},\n            {\"Rotation.FeralStealthIdleDrop\", Value(rotationFeralStealthIdleDrop)},\n            {\"Rotation.FleeAway\", Value(rotationFleeAway)}," "in [ConfigEcho], sorted")

  # 2. The pure policy: clamp, every drop condition, no reach condition (OB-10 (a)), cooldown, recast window.
  need("${policy}" "    if (value <= 0)\n        return 0;\n    if (value > 3)\n        return 1;\n" "clamp: < 0 off, > 3 all (OB-10)")
  need("${policy}" "    return f.stealthed && f.nonCombat && !f.inBattleground && !f.inDungeon && !f.hasAttackers && !f.enemyPlayers &&\n        !f.masterStealthed;" "every drop condition")
  ban("${policy}" "targetInReach" "a reach condition out of combat (OB-10 (a): it keeps the deadlock next to a grindable mob)")
  need("${policy}" "constexpr std::uint32_t LogCooldownSeconds = 300;" "log cooldown")
  need("${policy}" "constexpr std::uint32_t RecastWindowSeconds = 10;" "drop -> recast window")
  foreach(bad "#include \"" "sLog" "sPlayerbotAIConfig" "mutex" "std::string")
    ban("${policy}" "${bad}" "in the pure policy")
  endforeach()

  # 3. The wiring: the one trigger on the non-combat triggers of "stealthed", firing "unstealth".
  need("${strat_cpp}" "${WIRING}" "the trigger on the non-combat engine of a stealthed feral")
  need("${ctx_cpp}" "creators[\"feral stealth idle\"] = [](PlayerbotAI* ai) { return new FeralStealthIdleTrigger(ai); };" "trigger creator")
  need("${trig_h}" "        FeralStealthIdleTrigger(PlayerbotAI* ai) : Trigger(ai, \"feral stealth idle\", 2) {}" "trigger name and 2 s check")

  # 4. The old triggers unchanged.
  need("${trig_h}" "${OLD_UNSTEALTH}" "the unstealth trigger unchanged (master branch)")
  need("${trig_h}" "${OLD_PROWL}" "the Prowl reach rule unchanged")

  # 5. The trigger body.
  need("${trig_cpp}" "${GATE}" "switch off / not stealthed / combat: nothing read")
  need("${trig_cpp}" "    f.masterStealthed = master && SameMapObject(bot, master) && master->HasStealthAura();" "master read on the own Map object")
  need("${trig_cpp}" "${COHORT}" "idle counted in both cohorts, drop only in the switch's cohort")
  need("${trig_cpp}" "    if (ai::feral_stealth::LogDue(now, lastDropLog_))" "log cooldown")
  need("${trig_cpp}" "\"[FeralStealthDrop] guid=%u level=%u map=%u zone=%u cohort=%c reason=idle\"" "line fields")
  ban("${trig_cpp}" "TargetInReach" "a reach condition in the trigger")

  # 6. The Prowl-cast note (flip-flop guard): after a successful cast, nothing read with the switch off.
  need("${act_h}" "                bot->InterruptSpell(CURRENT_MELEE_SPELL);\n                ai::feral_stealth::NoteProwlCast(ai);" "Prowl casts noted")
  need("${trig_cpp}" "void ai::feral_stealth::NoteProwlCast(PlayerbotAI* ai)\n{\n    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop)\n        return;\n" "cast note only with the switch on")
  need("${trig_cpp}" "    if (idle && QuickRecast(uint32(time(nullptr)), idle->LastDropAt()))\n        c.recast10[cohort].fetch_add(1, std::memory_order_relaxed);" "drop -> recast pairs counted")

  # 7. The minute summary.
  need("${trig_cpp}" "    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop || now < lastReport + 60)\n        return;" "summary only with the switch on")
  need("${trig_cpp}" "\"[FeralStealthDrop] summary mode=%u checks=%llu/%llu idle=%llu/%llu drops=%llu/%llu prowls=%llu/%llu recast10=%llu/%llu\"" "summary format")
  need("${rpm}" "    ai::combat_rule::ReportCombatRule();   // A3 step 5: [CombatRule] once per minute and part (AiPlayerbot.CombatRule.*)\n    ai::feral_stealth::Report();" "summary reported once a minute")

  # 8. The unit test is registered.
  need("${tests_cmake}" "add_test(NAME feral_stealth_idle_policy\n  COMMAND feral_stealth_idle_policy_tests" "unit test registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${policy}" "${trig_h}" "${trig_cpp}" "${act_h}" "${strat_cpp}" "${ctx_cpp}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" errs)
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
  check("${policy}" "${trig_h}" "${trig_cpp}" "${act_h}" "${strat_cpp}" "${ctx_cpp}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "feral stealth idle probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()
probe("default off" dist "\nAiPlayerbot.Rotation.FeralStealthIdleDrop = 1\n" "\nAiPlayerbot.Rotation.FeralStealthIdleDrop = 0\n")
probe("member default off" config_h "    uint32 rotationFeralStealthIdleDrop = 1;" "    uint32 rotationFeralStealthIdleDrop = 0;")
probe("above 3 off" policy "    if (value > 3)\n        return 1;\n" "    if (value > 3)\n        return 0;\n")
probe("echo missing" config_cpp "            {\"Rotation.FeralStealthIdleDrop\", Value(rotationFeralStealthIdleDrop)},\n" "")
probe("drop in a dungeon" policy " && !f.inDungeon" "")
probe("drop with a stealthed master" policy " &&\n        !f.masterStealthed;" ";")
probe("reach condition back" policy "        !f.masterStealthed;" "        !f.masterStealthed && !f.targetInReach;")
probe("not wired" strat_cpp "        \"feral stealth idle\",\n" "        \"unstealth\",\n")
probe("no creator" ctx_cpp "creators[\"feral stealth idle\"]" "creators[\"feral stealth idle x\"]")
probe("master branch changed" trig_h "AI_VALUE2(float, \"distance\", \"master target\"), 10.0f)" "AI_VALUE2(float, \"distance\", \"master target\"), 5.0f)")
probe("ungated trigger" trig_cpp "    if (!mode || !ai->HasAura(\"prowl\", bot)" "    if (!ai->HasAura(\"prowl\", bot)")
probe("every cohort drops" trig_cpp "    if (!ai::cohort::Applies(mode, guidLow))\n        return false;\n\n    c.drops" "\n    c.drops")
probe("cross-map master read" trig_cpp "master && SameMapObject(bot, master) && master->HasStealthAura()" "master && master->HasStealthAura()")
probe("no log cooldown" trig_cpp "    if (ai::feral_stealth::LogDue(now, lastDropLog_))" "    if (true)")
probe("casts not noted" act_h "                ai::feral_stealth::NoteProwlCast(ai);" "")
probe("cast note always on" trig_cpp "void ai::feral_stealth::NoteProwlCast(PlayerbotAI* ai)\n{\n    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop)\n        return;\n" "void ai::feral_stealth::NoteProwlCast(PlayerbotAI* ai)\n{\n")
probe("summary always on" trig_cpp "    if (!sPlayerbotAIConfig.rotationFeralStealthIdleDrop || now < lastReport + 60)" "    if (now < lastReport + 60)")
probe("unit test unregistered" tests_cmake "add_test(NAME feral_stealth_idle_policy\n" "")

message(STATUS "feral_stealth_idle source contract passed (${probes} negative probes)")
