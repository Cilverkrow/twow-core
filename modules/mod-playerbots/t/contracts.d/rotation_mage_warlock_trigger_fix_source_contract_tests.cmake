# Mage/warlock trigger fixes (twow-repo#602 ROT-01 B1/B2, HARM-UPSTREAM bug fix; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 §4, OB-10
# review 7cf2cbb5, default 0 until the acceptance unit): AiPlayerbot.Rotation.MageWarlockTriggerFix (0/1, other values 0 + error line).
# B1: the frost "cold snap" trigger used TBC ids; switch off keeps the old rule, switch on asks the fixed rule (Cold Snap known and
# ready; Ice Block used at low health, or Frost Nova used with an enemy within 10 yd below medium health). B2: the demonology
# "soul link" trigger is registered in the trigger factory and fires only with the switch on.
# Pins: the policy rules, the switch-off branches (OB-10: key 0 = the old behaviour), the old strategy nodes unchanged, the trigger
# registration, the keys (default 0, clamp, error line, [ConfigEcho] sorted, .dist), the summary only when a count moved, the
# minute call and the unit test registration. Every check runs once on the real sources and once per negative probe.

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

read_file("${PB_SOURCE_DIR}/MageWarlockTriggerFixPolicy.h" policy)
read_file("${PB_SOURCE_DIR}/strategy/mage/MageTriggers.h" mage_h)
read_file("${PB_SOURCE_DIR}/strategy/mage/MageTriggers.cpp" mage_cpp)
read_file("${PB_SOURCE_DIR}/strategy/mage/FrostMageStrategy.cpp" frost)
read_file("${PB_SOURCE_DIR}/strategy/warlock/WarlockTriggers.cpp" lock_cpp)
read_file("${PB_SOURCE_DIR}/strategy/warlock/WarlockAiObjectContext.cpp" lock_ctx)
read_file("${PB_SOURCE_DIR}/strategy/warlock/DemonologyWarlockStrategy.cpp" demo)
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

function(check policy mage_h mage_cpp frost lock_cpp lock_ctx demo rpm config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. Policy: vanilla ids, the old rule kept, the fixed rule's conditions (OB-10 Q3 (a): Frost Nova only below medium health).
  need("${policy}" "constexpr std::uint32_t ColdSnapSpellId = 12472;" "Cold Snap id (vanilla)")
  need("${policy}" "constexpr std::uint32_t SoulLinkSpellId = 19028;" "Soul Link id")
  need("${policy}" "    bad = value != 0 && value != 1;\n    return value == 1 ? 1u : 0u;" "0/1 clamp")
  need("${policy}" "    return !icyVeinsReady12472 && coldSnapReady11958;" "old rule kept for the switch off")
  need("${policy}" "    if (!coldSnapKnown || !coldSnapReady)\n        return false;" "fixed rule: Cold Snap known and ready")
  need("${policy}" "    bool const iceBlockReset = iceBlockKnown && !iceBlockReady && lowHealth;" "Ice Block reset at low health")
  need("${policy}" "    bool const frostNovaReset = frostNovaKnown && !frostNovaReady && enemyWithin10 && belowMediumHealth;" "Frost Nova reset, enemy near, below medium health")
  need("${policy}" "    return iceBlock != 0 || frostNova != 0 || soulLink != 0;" "line only with a count")

  # 2. B1: the trigger body moved to the .cpp; switch off = the old rule; switch on = the fixed rule.
  need("${mage_h}" "        ColdSnapTrigger(PlayerbotAI* ai) : Trigger(ai, \"cold snap\", 2) {}\n\n        // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.MageWarlockTriggerFix): the old rule used TBC ids; MageTriggers.cpp.\n        virtual bool IsActive() override;" "Cold Snap trigger declared, body in the .cpp")
  ban("${mage_h}" "return !bot->IsSpellReady(12472)" "old inline body left in the header")
  need("${mage_cpp}" "bool ColdSnapTrigger::IsActive()\n{\n    if (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)\n        return ai::mw_fix::ColdSnapOld(bot->IsSpellReady(12472), bot->IsSpellReady(11958));" "switch off: the old rule first")
  need("${mage_cpp}" "    uint32 const iceBlock = AI_VALUE2(uint32, \"spell id\", \"ice block\");\n    uint32 const frostNova = AI_VALUE2(uint32, \"spell id\", \"frost nova\");" "known ranks of Ice Block and Frost Nova")
  need("${mage_cpp}" "        frostNova != 0, frostNovaReady, enemyWithin10, health < sPlayerbotAIConfig.mediumHealth))" "Frost Nova branch below medium health")
  need("${mage_cpp}" "    bool const enemyWithin10 = target && sServerFacade.IsDistanceLessOrEqualThan(AI_VALUE2(float, \"distance\", \"current target\"), 10.0f);" "enemy within 10 yd")
  need("${frost}" "        \"cold snap\",\n        NextAction::array(0, new NextAction(\"cold snap\", ACTION_HIGH + 3), NULL)));" "frost boost node unchanged")

  # 3. B2: the trigger registered in the trigger factory; switch off = never fires (the old behaviour).
  need("${lock_ctx}" "                creators[\"demonic sacrifice\"] = [](PlayerbotAI* ai) { return new DemonicSacrificeTrigger(ai); };\n                creators[\"soul link\"] = [](PlayerbotAI* ai) { return new SoulLinkTrigger(ai); };" "soul link trigger registered next to demonic sacrifice (trigger factory)")
  need("${lock_ctx}" "creators[\"soul link\"] = [](PlayerbotAI* ai) { return new CastSoulLinkAction(ai); };" "soul link action kept")
  need("${lock_cpp}" "bool SoulLinkTrigger::IsActive()\n{\n\t// twow-repo#602 ROT-01 B2 (AiPlayerbot.Rotation.MageWarlockTriggerFix): this trigger was never registered, so the demonology\n\t// \"soul link\" rule never fired. Registered now; switch off = the old behaviour (never fires).\n\tif (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)\n\t\treturn false;" "switch off: soul link never fires")
  need("${lock_cpp}" "\tif (!(ai->HasSpell(ai::mw_fix::SoulLinkSpellId) && !ai->HasAura(ai::mw_fix::SoulLinkSpellId, bot) && AI_VALUE(Unit*, \"pet target\")))\n\t\treturn false;" "soul link: known, not up, pet present")
  need("${demo}" "        \"soul link\",\n        NextAction::array(0, new NextAction(\"soul link\", ACTION_NORMAL), NULL)));" "demonology soul link node unchanged")

  # 4. Keys.
  need("${config_h}" "    uint32 rotationMageWarlockTriggerFix = 0;" "member, default 0")
  need("${config_cpp}" "        rotationMageWarlockTriggerFix = ai::mw_fix::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.MageWarlockTriggerFix\", 0), mwFixBad);\n        if (mwFixBad)\n            sLog.outError(" "0/1 clamp with error line")
  need("${config_cpp}" "            {\"Rotation.LosCacheMs\", Value(rotationLosCacheMs)},\n            {\"Rotation.MageWarlockTriggerFix\", Value(rotationMageWarlockTriggerFix)},\n            {\"Rotation.MeleeFleeBreak\", Value(rotationMeleeFleeBreak)}," "[ConfigEcho] entry, sorted")
  need("${dist}" "\nAiPlayerbot.Rotation.MageWarlockTriggerFix = 0\n" "dist key, default 0")

  # 5. Summary only with a count; called once a minute; unit test registered.
  need("${mage_cpp}" "    if (!AnyCount(iceBlock, frostNova, soulLink))\n        return;\n    sLog.outBasic(\"[MageWarlockTriggerFix] summary mode=%u cold_snap_ice_block=%llu cold_snap_frost_nova=%llu soul_link=%llu\"" "summary only with a count, line fields")
  need("${rpm}" "    ai::mw_fix::Report();" "minute summary call")
  need("${tests_cmake}" "add_test(NAME mage_warlock_trigger_fix_policy\n  COMMAND mage_warlock_trigger_fix_policy_tests" "unit test registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${policy}" "${mage_h}" "${mage_cpp}" "${frost}" "${lock_cpp}" "${lock_ctx}" "${demo}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "mage/warlock trigger fix contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "mage/warlock trigger fix probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${policy}" "${mage_h}" "${mage_cpp}" "${frost}" "${lock_cpp}" "${lock_ctx}" "${demo}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "mage/warlock trigger fix probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()

probe("old rule changed for the switch off" policy "    return !icyVeinsReady12472 && coldSnapReady11958;" "    return coldSnapReady11958;")
probe("Frost Nova at any health" policy "enemyWithin10 && belowMediumHealth;" "enemyWithin10;")
probe("Ice Block reset without low health" policy "!iceBlockReady && lowHealth;" "!iceBlockReady;")
probe("Cold Snap on cooldown allowed" policy "    if (!coldSnapKnown || !coldSnapReady)" "    if (!coldSnapKnown)")
probe("switch off runs the fix" mage_cpp "    if (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)\n        return ai::mw_fix::ColdSnapOld(" "    if (false)\n        return ai::mw_fix::ColdSnapOld(")
probe("old inline body kept" mage_h "        virtual bool IsActive() override;\n    };" "        virtual bool IsActive() override\n        {\n            return !bot->IsSpellReady(12472)    //icy veins on cooldown\n                && bot->IsSpellReady(11958);    //cold snap not on cooldown\n        }\n    };")
probe("frost boost node changed" frost "new NextAction(\"cold snap\", ACTION_HIGH + 3)" "new NextAction(\"cold snap\", ACTION_HIGH + 4)")
probe("soul link trigger not registered" lock_ctx "                creators[\"soul link\"] = [](PlayerbotAI* ai) { return new SoulLinkTrigger(ai); };" "")
probe("soul link on with the switch off" lock_cpp "\tif (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)\n\t\treturn false;\n\n\tif (!(ai->HasSpell" "\tif (!(ai->HasSpell")
probe("default on" dist "\nAiPlayerbot.Rotation.MageWarlockTriggerFix = 0\n" "\nAiPlayerbot.Rotation.MageWarlockTriggerFix = 1\n")
probe("member default on" config_h "    uint32 rotationMageWarlockTriggerFix = 0;" "    uint32 rotationMageWarlockTriggerFix = 1;")
probe("echo missing" config_cpp "            {\"Rotation.MageWarlockTriggerFix\", Value(rotationMageWarlockTriggerFix)},\n" "")
probe("summary without count" mage_cpp "    if (!AnyCount(iceBlock, frostNova, soulLink))\n        return;\n" "")
probe("summary not called" rpm "    ai::mw_fix::Report();" "")
probe("test not registered" tests_cmake "add_test(NAME mage_warlock_trigger_fix_policy\n" "add_test(NAME mage_warlock_trigger_fix_policy_off\n")

message(STATUS "mage/warlock trigger fix contract: all checks passed, ${probes} negative probes caught")
