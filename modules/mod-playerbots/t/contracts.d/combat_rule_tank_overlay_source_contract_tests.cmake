# twow-repo#602 T3 (OB-00 05.12.2026, OB-10 triage c36cd956): the combat rule, part TankOverlay
# (AiPlayerbot.CombatRule.TankOverlay, default 0; 1 all, 2 cohort B, 3 cohort A). The free-bot overlay ("+dps,+dps assist,-threat")
# also goes onto tank kits, which already have "tank assist"; "dps assist" is not its sibling, so both would run. With the part on,
# a combat engine that has "tank assist" when the overlay goes on gets it without the exact entry "+dps assist". Pins: key default 0,
# > 3 = off, [ConfigEcho] in its sorted place, the .dist entry; the policy entry and exact-entry removal (shared WithoutEntry); the
# glue (part off = overlay unchanged, nothing counted or read; only tank kits; only the cohort; only "+dps assist"); the one AiFactory
# call site wraps the PriestOverlay call and reads "tank assist" from the combat engine; the minute line only with the part on.
# Every check runs once on the real sources and once per negative probe.

# cmake 3.x script mode (Debian trixie builder / CI): policies as in the host cmake 4.x.
cmake_policy(VERSION 3.16)

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/CombatRulePolicy.h" policy)
read_file("${PB_SOURCE_DIR}/CombatRule.cpp" glue)
read_file("${PB_SOURCE_DIR}/AiFactory.cpp" factory)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" dist)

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

function(check policy glue factory config_h config_cpp dist out_var)
  set(errors "")

  # 1. Key: default 0, > 3 off, [ConfigEcho] in its sorted place, .dist entry.
  need("${dist}" "\nAiPlayerbot.CombatRule.TankOverlay = 0\n" "dist key, default 0")
  need("${config_h}" "    uint32 combatRuleTankOverlay = 0;\n" "config member, default 0")
  need("${config_cpp}" "    combatRuleTankOverlay = uint32(config.GetIntDefault(\"AiPlayerbot.CombatRule.TankOverlay\", 0));\n    if (combatRuleTankOverlay > 3)\n        combatRuleTankOverlay = 0;\n" "config read, > 3 = off")
  need("${config_cpp}" "            {\"CombatRule.RestStartMana\", Value(combatRuleRestStartMana)},\n            {\"CombatRule.TankOverlay\", Value(combatRuleTankOverlay)},\n" "in [ConfigEcho], sorted after RestStartMana (the key after it is not pinned: CombatRule.TankTargetTrace sits there)")

  # 2. The policy: the exact entry, removed by the shared exact-match WithoutEntry.
  need("${policy}" "constexpr char const* TankOverlayEntry = \"+dps assist\";" "the tank part drops exactly +dps assist")
  need("${policy}" "        if (entry != token)\n" "exact match, no trimming")

  # 3. The glue: part off = overlay unchanged and nothing read; only tank kits; only the cohort; only "+dps assist".
  need("${glue}" "    uint32 const mode = sPlayerbotAIConfig.combatRuleTankOverlay;\n    // Part off: the overlay unchanged, nothing else is read.\n    if (!mode)\n        return overlay;\n" "glue: part off = overlay unchanged")
  need("${glue}" "    if (!tankAssist)\n        return overlay;\n" "glue: only tank kits")
  need("${glue}" "    if (!ai::cohort::Applies(mode, guidLow))\n        return overlay;\n    c.stripped[cohort].fetch_add(1, std::memory_order_relaxed);\n    return WithoutEntry(overlay, TankOverlayEntry);" "glue: only the cohort, only +dps assist")
  need("${glue}" "    if (!sPlayerbotAIConfig.combatRuleTankOverlay || now < lastReport + 60)\n        return;" "minute line only with the part on")
  need("${glue}" "\"[CombatRule] part=TankOverlay mode=%u overlays=%llu/%llu engines=%llu/%llu stripped=%llu/%llu\"" "minute line format")
  need("${glue}" "    ReportTankOverlay();\n" "the part's minute line is reported")

  # 4. The one call site: wraps the PriestOverlay call, "tank assist" read from the combat engine after the class set-up.
  need("${factory}" "        combatEngine->ChangeStrategy(ai::combat_rule::TankOverlay(player, combatEngine->HasStrategy(\"tank assist\"),\n            ai::combat_rule::CombatOverlay(player, tab, sPlayerbotAIConfig.randomBotCombatStrategies)));" "AiFactory wraps the overlay in the tank part")
  ban("${factory}" "combatEngine->ChangeStrategy(ai::combat_rule::CombatOverlay(" "the overlay applied around the tank part")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${policy}" "${glue}" "${factory}" "${config_h}" "${config_cpp}" "${dist}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "twow-repo#602 T3 combat rule TankOverlay contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "TankOverlay probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${policy}" "${glue}" "${factory}" "${config_h}" "${config_cpp}" "${dist}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "TankOverlay probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()
probe("default on" dist "\nAiPlayerbot.CombatRule.TankOverlay = 0\n" "\nAiPlayerbot.CombatRule.TankOverlay = 1\n")
probe("unknown mode kept" config_cpp "    if (combatRuleTankOverlay > 3)\n        combatRuleTankOverlay = 0;\n" "")
probe("echo missing" config_cpp "            {\"CombatRule.TankOverlay\", Value(combatRuleTankOverlay)},\n" "")
probe("wrong entry" policy "constexpr char const* TankOverlayEntry = \"+dps assist\";" "constexpr char const* TankOverlayEntry = \"+dps\";")
probe("every engine" glue "    if (!tankAssist)\n        return overlay;\n" "")
probe("every cohort" glue "    if (!ai::cohort::Applies(mode, guidLow))\n        return overlay;\n    c.stripped" "    c.stripped")
probe("part off reads on" glue "    if (!mode)\n        return overlay;\n\n    uint32 const guidLow" "\n    uint32 const guidLow")
probe("call site bypasses the part" factory "ai::combat_rule::TankOverlay(player, combatEngine->HasStrategy(\"tank assist\"),\n            " "(")
probe("minute line always on" glue "    if (!sPlayerbotAIConfig.combatRuleTankOverlay || now < lastReport + 60)" "    if (now < lastReport + 60)")
probe("report not called" glue "    ReportTankOverlay();\n" "")

message(STATUS "combat_rule_tank_overlay source contract passed (${probes} negative probes)")
