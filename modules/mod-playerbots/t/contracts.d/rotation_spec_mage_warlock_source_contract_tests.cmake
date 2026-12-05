# Spec rotations mage/warlock P1 (twow-repo#602 ROT-01, BEHAVIOUR CHANGE; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 311704cb, OB-10
# design OK 7cf2cbb5, input OB-50 spec-rotation tables): AiPlayerbot.Rotation.SpecMage and AiPlayerbot.Rotation.SpecWarlock (0/1,
# other values 0 + error line; default 0 until a frozen-PREREG ADOPT). Mage: M1 (G7) frost AoE without Flamestrike, Cone of Cold /
# Arcane Explosion on enemies too close; M2 Fire Blast finisher only fire/arcane; M4 Arcane Rupture / Arcane Surge. Warlock: W2
# demonology Immolate + guarded Health Funnel; W3 affliction Drain Life below medium health with both own dots up.
# Pins: key 0 keeps the old nodes (the base Fire Blast node, the frost Flamestrike node), the new nodes only under the key, the
# new triggers check the key first, the policy rules and purity, the registrations, the keys (default 0, clamp, error line,
# [ConfigEcho] sorted, .dist), the summary only when a count moved, the minute call and the unit test registration. Every check
# runs once on the real sources and once per negative probe.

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

read_file("${PB_SOURCE_DIR}/SpecRotationPolicy.h" policy)
read_file("${PB_SOURCE_DIR}/SpecRotation.cpp" rot_cpp)
read_file("${PB_SOURCE_DIR}/strategy/mage/MageStrategy.cpp" mage)
read_file("${PB_SOURCE_DIR}/strategy/mage/FrostMageStrategy.cpp" frost)
read_file("${PB_SOURCE_DIR}/strategy/mage/FireMageStrategy.cpp" fire)
read_file("${PB_SOURCE_DIR}/strategy/mage/ArcaneMageStrategy.cpp" arcane)
read_file("${PB_SOURCE_DIR}/strategy/mage/MageAiObjectContext.cpp" mage_ctx)
read_file("${PB_SOURCE_DIR}/strategy/warlock/DemonologyWarlockStrategy.cpp" demo)
read_file("${PB_SOURCE_DIR}/strategy/warlock/AfflictionWarlockStrategy.cpp" affli)
read_file("${PB_SOURCE_DIR}/strategy/warlock/WarlockAiObjectContext.cpp" lock_ctx)
read_file("${PB_SOURCE_DIR}/strategy/warlock/WarlockActions.h" lock_act)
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

function(check policy rot_cpp mage frost fire arcane mage_ctx demo affli lock_ctx lock_act rpm config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. Policy: pure (std only), the clamp, the rules.
  string(REGEX MATCHALL "#include [<\"][^>\"]+[>\"]" incs "${policy}")
  foreach(inc ${incs})
    if(NOT inc STREQUAL "#include <atomic>" AND NOT inc STREQUAL "#include <cstdint>")
      set(errors "${errors};SpecRotationPolicy.h is not pure: ${inc}")
    endif()
  endforeach()
  need("${policy}" "    bad = value != 0 && value != 1;\n    return value == 1 ? 1u : 0u;" "0/1 clamp")
  need("${policy}" "constexpr std::uint32_t ArcaneRuptureBuffId = 52502;" "Arcane Rupture buff id")
  need("${policy}" "constexpr std::uint32_t FunnelPetHealthPct = 40;" "Health Funnel pet threshold")
  need("${policy}" "    return known && ready && !buffUp && hasTarget;" "Rupture only when its buff is missing")
  need("${policy}" "    return known && petAlive && petHealthPct < FunnelPetHealthPct && ownHealthPct >= mediumHealth && !enemyTargetsBot && !mounted;" "Health Funnel guards (OB-10)")
  need("${policy}" "    return known && corruptionUp && agonyUp && ownHealthPct < mediumHealth;" "affliction Drain Life rule")
  need("${policy}" "    return rupture != 0 || surge != 0 || funnel != 0 || drainLife != 0;" "line only with a count")

  # 2. Key 0 = the old nodes. Mage base: the Fire Blast finisher stays for every spec; frost AoE keeps Flamestrike.
  need("${mage}" "    if (!sPlayerbotAIConfig.rotationSpecMage)\n    {\n        triggers.push_back(new TriggerNode(\n            \"target critical health\",\n            NextAction::array(0, new NextAction(\"fire blast\", ACTION_HIGH + 2), NULL)));\n    }" "base Fire Blast node unchanged with the key off")
  need("${frost}" "    if (!sPlayerbotAIConfig.rotationSpecMage)\n    {\n        triggers.push_back(new TriggerNode(\n            \"ranged medium aoe\",\n            NextAction::array(0, new NextAction(\"flamestrike\", ACTION_HIGH), NULL)));\n    }\n    else\n    {" "frost Flamestrike node unchanged with the key off, G7 only under the key")
  need("${frost}" "            \"enemy too close for spell\",\n            NextAction::array(0, new NextAction(\"cone of cold\", ACTION_HIGH), new NextAction(\"arcane explosion\", ACTION_HIGH - 1), NULL)));" "frost close AoE: Cone of Cold, then Arcane Explosion")
  need("${frost}" "        \"ranged medium aoe\",\n        NextAction::array(0, new NextAction(\"blizzard\", ACTION_HIGH + 1), NULL)));" "Blizzard node unchanged")

  # 3. New nodes only under the key.
  need("${fire}" "    if (sPlayerbotAIConfig.rotationSpecMage)\n    {\n        triggers.push_back(new TriggerNode(\n            \"target critical health\",\n            NextAction::array(0, new NextAction(\"fire blast\", ACTION_HIGH + 2), NULL)));\n    }" "fire keeps Fire Blast under the key")
  need("${arcane}" "    if (sPlayerbotAIConfig.rotationSpecMage)\n    {\n        triggers.push_back(new TriggerNode(\n            \"target critical health\",\n            NextAction::array(0, new NextAction(\"fire blast\", ACTION_HIGH + 2), NULL)));\n\n        triggers.push_back(new TriggerNode(\n            \"arcane surge\",\n            NextAction::array(0, new NextAction(\"arcane surge\", ACTION_NORMAL + 3), NULL)));\n\n        triggers.push_back(new TriggerNode(\n            \"arcane rupture\",\n            NextAction::array(0, new NextAction(\"arcane rupture\", ACTION_NORMAL + 2), NULL)));\n    }" "arcane nodes under the key")
  need("${demo}" "    if (sPlayerbotAIConfig.rotationSpecWarlock)\n    {\n        triggers.push_back(new TriggerNode(\n            \"health funnel\",\n            NextAction::array(0, new NextAction(\"health funnel\", ACTION_HIGH), NULL)));\n\n        triggers.push_back(new TriggerNode(\n            \"immolate\",\n            NextAction::array(0, new NextAction(\"immolate\", ACTION_NORMAL + 1), NULL)));\n    }" "demonology nodes under the key")
  need("${affli}" "    if (sPlayerbotAIConfig.rotationSpecWarlock)\n    {\n        triggers.push_back(new TriggerNode(\n            \"affliction drain life\",\n            NextAction::array(0, new NextAction(\"drain life\", ACTION_HIGH + 1), NULL)));\n    }" "affliction node under the key")

  # 4. The triggers check the key first, Surge counts only after its cast check, Funnel targets the bot's own pet.
  need("${rot_cpp}" "bool ArcaneRuptureTrigger::IsActive()\n{\n    if (!sPlayerbotAIConfig.rotationSpecMage)\n        return false;" "Rupture quiet with the key off")
  need("${rot_cpp}" "bool ArcaneSurgeTrigger::IsActive()\n{\n    if (!sPlayerbotAIConfig.rotationSpecMage)\n        return false;" "Surge quiet with the key off")
  need("${rot_cpp}" "    if (!ai->CanCastSpell(\"arcane surge\", target, true, nullptr, true))\n        return false;\n\n    spec_rotation::Global().surge.fetch_add(1, std::memory_order_relaxed);" "Surge only after its cast check (no retry spam)")
  need("${rot_cpp}" "bool HealthFunnelTrigger::IsActive()\n{\n    if (!sPlayerbotAIConfig.rotationSpecWarlock)\n        return false;" "Funnel quiet with the key off")
  need("${rot_cpp}" "bool AfflictionDrainLifeTrigger::IsActive()\n{\n    if (!sPlayerbotAIConfig.rotationSpecWarlock)\n        return false;" "Drain Life quiet with the key off")
  need("${rot_cpp}" "    bool const enemyTargetsBot = !bot->GetAttackers().empty() || (target && target->GetVictim() == bot);" "Funnel: no attacker on the bot (c1: any attacker)")
  need("${lock_act}" "        CastHealthFunnelAction(PlayerbotAI* ai) : CastSpellAction(ai, \"health funnel\") {}\n        virtual std::string GetTargetName() override { return \"pet target\"; }" "Health Funnel on the own pet")

  # 5. Registrations.
  need("${mage_ctx}" "creators[\"arcane rupture\"] = [](PlayerbotAI* ai) { return new ArcaneRuptureTrigger(ai); };" "Rupture trigger registered")
  need("${mage_ctx}" "creators[\"arcane surge\"] = [](PlayerbotAI* ai) { return new ArcaneSurgeTrigger(ai); };" "Surge trigger registered")
  need("${mage_ctx}" "creators[\"arcane rupture\"] = [](PlayerbotAI* ai) { return new CastArcaneRuptureAction(ai); };" "Rupture action registered")
  need("${mage_ctx}" "creators[\"arcane surge\"] = [](PlayerbotAI* ai) { return new CastArcaneSurgeAction(ai); };" "Surge action registered")
  need("${lock_ctx}" "creators[\"health funnel\"] = [](PlayerbotAI* ai) { return new HealthFunnelTrigger(ai); };" "Funnel trigger registered")
  need("${lock_ctx}" "creators[\"affliction drain life\"] = [](PlayerbotAI* ai) { return new AfflictionDrainLifeTrigger(ai); };" "Drain Life trigger registered")
  need("${lock_ctx}" "creators[\"health funnel\"] = [](PlayerbotAI* ai) { return new CastHealthFunnelAction(ai); };" "Funnel action registered")

  # 6. Keys.
  need("${config_h}" "    uint32 rotationSpecMage = 0;" "mage member, default 0")
  need("${config_h}" "    uint32 rotationSpecWarlock = 0;" "warlock member, default 0")
  need("${config_cpp}" "        rotationSpecMage = ai::spec_rotation::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.SpecMage\", 0), specMageBad);\n        if (specMageBad)\n            sLog.outError(" "mage 0/1 clamp with error line")
  need("${config_cpp}" "        rotationSpecWarlock = ai::spec_rotation::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.SpecWarlock\", 0), specWarlockBad);\n        if (specWarlockBad)\n            sLog.outError(" "warlock 0/1 clamp with error line")
  need("${config_cpp}" "            {\"Rotation.SpecFromPath\", Value(rotationSpecFromPath)},\n            {\"Rotation.SpecMage\", Value(rotationSpecMage)},\n            {\"Rotation.SpecWarlock\", Value(rotationSpecWarlock)},\n" "[ConfigEcho] entries, sorted")
  need("${dist}" "\nAiPlayerbot.Rotation.SpecMage = 0\n" "dist mage key, default 0")
  need("${dist}" "\nAiPlayerbot.Rotation.SpecWarlock = 0\n" "dist warlock key, default 0")

  # 7. Summary only with a count; called once a minute; unit test registered.
  need("${rot_cpp}" "    if (!AnyCount(rupture, surge, funnel, drainLife))\n        return;\n    sLog.outBasic(\"[SpecRotation] summary mage=%u warlock=%u rupture=%llu surge=%llu funnel=%llu drain_life=%llu\"" "summary only with a count, line fields")
  need("${rpm}" "    ai::spec_rotation::Report();" "minute summary call")
  need("${tests_cmake}" "add_test(NAME spec_rotation_policy\n  COMMAND spec_rotation_policy_tests" "unit test registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

macro(run_check out)
  check("${policy}" "${rot_cpp}" "${mage}" "${frost}" "${fire}" "${arcane}" "${mage_ctx}" "${demo}" "${affli}" "${lock_ctx}" "${lock_act}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" ${out})
endmacro()

run_check(errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "spec rotation mage/warlock contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "spec rotation probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  run_check(perrs)
  if(NOT perrs)
    message(FATAL_ERROR "spec rotation probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()

probe("policy not pure" policy "#include <cstdint>\n" "#include <cstdint>\n#include \"Player.h\"\n")
probe("Funnel without own-health guard" policy " && ownHealthPct >= mediumHealth" "")
probe("Funnel with enemy on the bot" policy " && !enemyTargetsBot" "")
probe("Drain Life without dots" policy "known && corruptionUp && agonyUp && ownHealthPct" "known && ownHealthPct")
probe("Rupture refresh with buff up" policy "known && ready && !buffUp && hasTarget" "known && ready && hasTarget")
probe("base Fire Blast dropped with the key off" mage "    if (!sPlayerbotAIConfig.rotationSpecMage)\n    {\n        triggers.push_back" "    if (false)\n    {\n        triggers.push_back")
probe("frost Flamestrike dropped with the key off" frost "            NextAction::array(0, new NextAction(\"flamestrike\", ACTION_HIGH), NULL)));" "")
probe("arcane nodes without the key" arcane "    if (sPlayerbotAIConfig.rotationSpecMage)\n    {" "    {")
probe("demonology nodes without the key" demo "    if (sPlayerbotAIConfig.rotationSpecWarlock)\n    {" "    {")
probe("Surge counts before its cast check" rot_cpp "    if (!ai->CanCastSpell(\"arcane surge\", target, true, nullptr, true))\n        return false;\n" "")
probe("Funnel on with the key off" rot_cpp "bool HealthFunnelTrigger::IsActive()\n{\n    if (!sPlayerbotAIConfig.rotationSpecWarlock)\n        return false;" "bool HealthFunnelTrigger::IsActive()\n{")
probe("Funnel checks only its target (c1)" rot_cpp "!bot->GetAttackers().empty() || (target && target->GetVictim() == bot)" "target && target->GetVictim() == bot")
probe("Funnel on the target" lock_act "virtual std::string GetTargetName() override { return \"pet target\"; }\n    };\n}" "\n    };\n}")
probe("Surge trigger not registered" mage_ctx "creators[\"arcane surge\"] = [](PlayerbotAI* ai) { return new ArcaneSurgeTrigger(ai); };" "")
probe("mage default on" dist "\nAiPlayerbot.Rotation.SpecMage = 0\n" "\nAiPlayerbot.Rotation.SpecMage = 1\n")
probe("warlock member default on" config_h "    uint32 rotationSpecWarlock = 0;" "    uint32 rotationSpecWarlock = 1;")
probe("echo missing" config_cpp "            {\"Rotation.SpecWarlock\", Value(rotationSpecWarlock)},\n" "")
probe("summary without count" rot_cpp "    if (!AnyCount(rupture, surge, funnel, drainLife))\n        return;\n" "")
probe("summary not called" rpm "    ai::spec_rotation::Report();" "")
probe("test not registered" tests_cmake "add_test(NAME spec_rotation_policy\n" "add_test(NAME spec_rotation_policy_off\n")

message(STATUS "spec rotation mage/warlock contract: all checks passed, ${probes} negative probes caught")
