# TankTargetTrace (twow-repo#602 T3; PREREG-T3-OVERLAY §3/§8/§9; design DESIGN-TANKTARGETTRACE-v0.2, OB-10 05.12.2026, log only):
# AiPlayerbot.CombatRule.TankTargetTrace (1 on; every other value off). One "[CombatRule] part=TankTarget" line per group fight,
# written by the last member out; the minute line part=TankTargetSum. Pins: key default 0, fail-closed clamp, [ConfigEcho] sorted,
# .dist entry; the bounded claim map; the snapshot handed over through atomics with release (writer) / acquire (reader) and no plain
# field read of another bot (OB-10 thread condition: continents update players in parallel); the member read only on the own Map
# object; the sampler gate and its call; the cast, death and IMPOSSIBLE notes behind their gates; the line and the minute line; the
# unit test registration. Every check runs once on the real sources and once per negative probe.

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

read_file("${PB_SOURCE_DIR}/TankTargetTracePolicy.h" policy)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.h" ai_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.cpp" ai_cpp)
read_file("${PB_SOURCE_DIR}/strategy/Engine.cpp" engine)
read_file("${PB_SOURCE_DIR}/CombatRule.cpp" glue)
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

set(EXIT_EDGE "    tt.cur.end = now;\n    tt.last.Publish(tt.cur);\n    tt.sampledIn = false;\n    tt.inFight.store(false, std::memory_order_release);\n    ai::tank_target::Global().exits.fetch_add(1, std::memory_order_relaxed);\n    EmitTankTargetFight(now);\n")
set(READER "            ai::tank_target::BotFight const& fight = memberAi->TankTargetFight();\n            if (fight.inFight.load(std::memory_order_acquire))\n                return;   // not the last one out: the member still in the fight writes the line\n            ai::tank_target::FightAcc const episode = fight.last.Read();\n")
set(MEMBER_GUARD "            if (!member || !SameMapObject(bot, member))\n            {\n                ++offMap;\n                continue;\n            }\n            PlayerbotAI* const memberAi = GetBotAIOnMapOf(bot, member);\n")
set(GATE "    ai::tank_target::BotFight& tt = tankTargetFight;\n    if (!sPlayerbotAIConfig.combatRuleTankTargetTrace)\n    {\n")
set(CLAIM "    if (!ai::tank_target::GlobalClaims().Claim(group->GetId(), line.start, now))\n    {\n        c.dedup.fetch_add(1, std::memory_order_relaxed);\n        return;\n    }\n")

function(check policy ai_h ai_cpp engine glue config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. Key: default 0, fail-closed clamp, [ConfigEcho] sorted, .dist entry.
  need("${dist}" "\nAiPlayerbot.CombatRule.TankTargetTrace = 0\n" "dist key, default 0")
  need("${config_h}" "    uint32 combatRuleTankTargetTrace = 0;\n" "config member, default 0")
  need("${config_cpp}" "    combatRuleTankTargetTrace = ai::tank_target::ClampMode(config.GetIntDefault(\"AiPlayerbot.CombatRule.TankTargetTrace\", 0));\n" "config read through the clamp")
  need("${config_cpp}" "            {\"CombatRule.TankOverlay\", Value(combatRuleTankOverlay)},\n            {\"CombatRule.TankTargetTrace\", Value(combatRuleTankTargetTrace)},\n            {\"CombatRule.TargetBackoffMs\"," "in [ConfigEcho], sorted")
  need("${policy}" "    return value == 1 ? 1u : 0u;" "fails closed: only 1 is on")

  # 2. The hand-over through atomics (OB-10 thread condition) and the bounded claim map (OB-10 build condition).
  need("${policy}" "    std::atomic<std::uint32_t> heal {0};" "snapshot fields are atomics")
  need("${policy}" "    std::atomic<bool> inFight {false};" "inFight is an atomic")
  need("${policy}" "    static constexpr std::uint32_t MaxAgeSeconds = 600;\n    static constexpr std::size_t Cap = 4096;" "claims bounded: 10 min, 4096 entries")
  need("${policy}" "        if (entries_.size() >= Cap)\n            EvictOldest();" "the cap evicts")
  need("${glue}" "    ai::tank_target::GlobalClaims().Prune(now);" "claims pruned in the minute round")
  need("${ai_cpp}" "${EXIT_EDGE}" "exit edge: publish, then release")
  need("${ai_cpp}" "${READER}" "reader: acquire, then the snapshot")
  need("${ai_cpp}" "${MEMBER_GUARD}" "members read only on the own Map object")
  ban("${ai_cpp}" "memberAi->tankTargetFight" "a plain read of another bot's fight state")
  ban("${ai_cpp}" "TankTargetFight().cur" "a read of another bot's open episode")
  need("${ai_cpp}" "${CLAIM}" "one line per fight (claim, dedup)")

  # 3. Gates: off = one check; the notes only in an open episode.
  need("${ai_cpp}" "    UpdateTankPathDiag(uint32(time(nullptr)));\n    // twow-repo#602 T3 (CombatRule.TankTargetTrace, log only): the group-fight episode; off = one bool check.\n    UpdateTankTargetTrace(uint32(time(nullptr)));\n" "sampler called from UpdateAI")
  need("${ai_cpp}" "${GATE}" "switch off: nothing read")
  need("${ai_cpp}" "            if (tankTargetFight.sampledIn)\n                tankTargetFight.cur.died = true;\n" "death in the open episode")
  need("${ai_cpp}" "    if (tankTargetFight.sampledIn && tankTargetFight.cur.priest)\n    {\n        bool healEffect = false;" "casts counted for healer priests in an open episode")
  need("${engine}" "                        if (sPlayerbotAIConfig.combatRuleTankTargetTrace)\n                            ai->NoteTankTargetImpossible(actionNode->getName());" "IMPOSSIBLE note behind the key")

  # 4. The lines.
  need("${ai_cpp}" "\"[CombatRule] part=TankTarget group=%u size=%u same_map=%u off_map=%u fighters=%u dur_s=%u tanks=%u/%u priests=%u/%u \"\n        \"switch=%u/%u switch_off=%u/%u lost=%u/%u tank_s=%u/%u heal=%u/%u dmg=%u/%u mf_imp=%u/%u grp_deaths=%u mixed=%u map=%u\"" "fight line format")
  need("${glue}" "\"[CombatRule] part=TankTargetSum exits=%llu ends=%llu emitted=%llu dropped_disband=%llu dropped_realplayer=%llu \"\n        \"dropped_nokit=%llu dedup=%llu mixed=%llu off_map_fights=%llu claims=%llu\"" "minute line format")
  need("${glue}" "    if (!sPlayerbotAIConfig.combatRuleTankTargetTrace || now < lastReport + 60)\n        return;" "minute line only with the key on")
  need("${glue}" "    ReportTankOverlay();\n    ReportTankTarget();\n" "minute line reported")

  # 5. The unit test is registered.
  need("${tests_cmake}" "add_test(NAME tank_target_trace_policy\n  COMMAND tank_target_trace_policy_tests" "unit test registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${policy}" "${ai_h}" "${ai_cpp}" "${engine}" "${glue}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "tank target trace contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "tank target trace probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${policy}" "${ai_h}" "${ai_cpp}" "${engine}" "${glue}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "tank target trace probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()
probe("default on" dist "\nAiPlayerbot.CombatRule.TankTargetTrace = 0\n" "\nAiPlayerbot.CombatRule.TankTargetTrace = 1\n")
probe("fails open" policy "    return value == 1 ? 1u : 0u;" "    return value != 0 ? 1u : 0u;")
probe("echo missing" config_cpp "            {\"CombatRule.TankTargetTrace\", Value(combatRuleTankTargetTrace)},\n" "")
probe("plain snapshot" policy "    std::atomic<std::uint32_t> heal {0};" "    std::uint32_t heal = 0;")
probe("unbounded claims" policy "        if (entries_.size() >= Cap)\n            EvictOldest();" "")
probe("never pruned" glue "    ai::tank_target::GlobalClaims().Prune(now);" "")
probe("release before publish" ai_cpp "    tt.last.Publish(tt.cur);\n    tt.sampledIn = false;\n    tt.inFight.store(false, std::memory_order_release);\n" "    tt.sampledIn = false;\n    tt.inFight.store(false, std::memory_order_release);\n    tt.last.Publish(tt.cur);\n")
probe("relaxed reader" ai_cpp "            if (fight.inFight.load(std::memory_order_acquire))" "            if (fight.inFight.load(std::memory_order_relaxed))")
probe("cross-map member" ai_cpp "            PlayerbotAI* const memberAi = GetBotAIOnMapOf(bot, member);\n" "            PlayerbotAI* const memberAi = GetBotAI(member);\n")
probe("plain foreign read" ai_cpp "            ai::tank_target::FightAcc const episode = fight.last.Read();" "            ai::tank_target::FightAcc const episode = memberAi->tankTargetFight.cur;")
probe("no dedup" ai_cpp "    if (!ai::tank_target::GlobalClaims().Claim(group->GetId(), line.start, now))" "    if (false)")
probe("sampler ungated" ai_cpp "    if (!sPlayerbotAIConfig.combatRuleTankTargetTrace)\n    {\n        if (tt.sampledIn)" "    if (false)\n    {\n        if (tt.sampledIn)")
probe("IMPOSSIBLE ungated" engine "                        if (sPlayerbotAIConfig.combatRuleTankTargetTrace)\n                            ai->NoteTankTargetImpossible" "                        if (true)\n                            ai->NoteTankTargetImpossible")
probe("summary always on" glue "    if (!sPlayerbotAIConfig.combatRuleTankTargetTrace || now < lastReport + 60)" "    if (now < lastReport + 60)")
probe("unit test unregistered" tests_cmake "add_test(NAME tank_target_trace_policy\n" "")

message(STATUS "combat_rule_tank_target_trace source contract passed (${probes} negative probes)")
