# Arcane Power mana guard (twow-repo#602 ROT-01, HARM-UPSTREAM bug fix; design v0.4 after the OB-10 review 05.12.2026,
# default 0 until the acceptance unit): AiPlayerbot.Rotation.ArcanePowerManaGuard (0/1, other values 0 + error line) and
# AiPlayerbot.Rotation.ArcanePowerReservePct (0..60, default 20). The Turtle Arcane Power (core spell_mage_arcane_power) drains
# maxMana * amount / 100 per effect-1 tick and kills its caster at a tick end when mana * 10 < maxMana.
# Pins: the core script's two rules (OB-10 05.12.: the drain per tick from the same expression as the script; a change of the script
# turns this red), the policy arithmetic (rounded up drain, floor), the keys (default 0 / 20, clamps, error line, [ConfigEcho] sorted,
# .dist), the sampler on every mage's tick NOT behind the switch (OB-10 (a): counts in both arms), the guard in all three
# CanCastSpell overloads behind the switch, the start rule shared with ArcanePowerTrigger (inert with the switch off), the
# mana shield drain added to the start need and no new shield during the aura, the drain per tick from the live aura amount, the cost
# only for mana spells without a cast item, the window line per aura (smoke: measured drop per tick), the summary only when a count
# moved (OB-10: no line without a count), the minute call and the unit test registration. Every check runs once on the real sources
# and once per negative probe.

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
if(NOT DEFINED CORE_SOURCE_DIR)
  get_filename_component(CORE_SOURCE_DIR "${PB_MODULE_DIR}/../.." ABSOLUTE)
endif()

read_file("${CORE_SOURCE_DIR}/src/scripts/spells/spell_mage.cpp" script)
read_file("${PB_SOURCE_DIR}/ArcanePowerGuardPolicy.h" policy)
read_file("${PB_SOURCE_DIR}/ArcanePowerGuard.cpp" guard_cpp)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.cpp" ai_cpp)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.h" ai_h)
read_file("${PB_SOURCE_DIR}/RandomPlayerbotMgr.cpp" rpm)
read_file("${PB_SOURCE_DIR}/strategy/mage/MageTriggers.h" trig_h)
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

# The guard call of the GameObject and the position overload, after their own target lines.
set(GUARD_CALL "\n\n    // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): Arcane Power start and casts while it is up.\n    if (sPlayerbotAIConfig.rotationArcanePowerManaGuard && ArcanePowerGuardBlocks(spellInfo, spell))\n    {\n        delete spell;\n        if (checkResult)\n            *checkResult = SPELL_FAILED_NO_POWER;\n        return false;\n    }\n\n    SpellCastResult result = spell->CheckCast(true);")
set(GO_TARGETS "    spell->m_targets.setGOTarget(goTarget);\n    spell->SetCastItem(aiObjectContext->GetValue<Item*>(\"item for spell\", spellid)->Get());\n    spell->m_targets.setItemTarget(spell->GetCastItem());")
set(POS_TARGETS "    spell->m_targets.setDestination(x, y, z);\n    spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>(\"item for spell\", spellid)->Get());\n    spell->m_targets.setItemTarget(spell->GetCastItem());")
set(SAMPLER_CALL "    if (bot->getClass() == CLASS_MAGE)\n        UpdateArcanePowerSample();")
set(UNIT_VERDICT "    spell->m_targets.setItemTarget(spell->GetCastItem());\n\n    // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): Arcane Power start and casts while it is up. The verdict is\n    // taken here on the same Spell; it is applied after CheckCast, so the #541 block and its single restore stay as they are.\n    bool const arcanePowerGuardBlocks = sPlayerbotAIConfig.rotationArcanePowerManaGuard && ArcanePowerGuardBlocks(spellInfo, spell);\n\n    // twow-repo#541 (audit A33")
set(UNIT_APPLY "        *checkResult = result;\n    }\n\n    if (arcanePowerGuardBlocks)\n    {\n        if (checkResult)\n            *checkResult = SPELL_FAILED_NO_POWER;\n        return false;\n    }\n\n    bool canCast = false;")

function(check script policy guard_cpp ai_cpp ai_h rpm trig_h config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. The core script (OB-10 05.12.: the guard uses the script's own expression; any change here must be looked at again).
  need("${script}" "struct spell_mage_arcane_power : public AuraScript" "the scripted Arcane Power")
  need("${script}" "    void OnPeriodicCalculateAmount(Aura* aura, float& amount) override\n    {\n        if (!aura || aura->GetEffIndex() != EFFECT_INDEX_1)\n            return;" "drain on effect 1")
  need("${script}" "        amount = float(target->GetMaxPower(POWER_MANA)) * amount / 100.0f;" "drain = maxMana * amount / 100")
  need("${script}" "    void OnPeriodicTickEnd(Aura* aura) override\n    {\n        if (!aura || aura->GetEffIndex() != EFFECT_INDEX_1)\n            return;" "kill check after effect-1 ticks")
  need("${script}" "        if (!maxMana || uint64(target->GetPower(POWER_MANA)) * 10 >= maxMana)\n            return;\n\n        target->Kill(target, aura->GetSpellProto(), false);" "kill when mana * 10 < maxMana")
  need("${script}" "    RegisterAuraScript(\"spell_mage_arcane_power\", &GetAuraScript<spell_mage_arcane_power>);" "script registered")

  # 2. The policy arithmetic, the spell id and the aura shape.
  need("${policy}" "constexpr std::uint32_t ArcanePowerSpellId = 12042;" "spell id")
  need("${policy}" "constexpr std::uint32_t PeriodicManaLeechAura = 64;" "effect-1 aura")
  need("${policy}" "constexpr std::uint32_t DeathWindowMs = 2000;" "death window")
  need("${policy}" "constexpr std::int32_t MaxReservePct = 60;" "reserve clamp")
  need("${policy}" "    return (std::uint64_t(maxMana) * std::uint64_t(amount) + 99) / 100;" "drain per tick rounded up (script expression)")
  need("${policy}" "    return (std::uint64_t(maxMana) + 9) / 10;" "kill floor: lowest mana with mana * 10 >= maxMana")
  need("${policy}" "    return f.auraType == PeriodicManaLeechAura && f.amount > 0 && f.amplitudeMs > 0 && f.durationMs > 0;" "fail-closed data check")
  need("${policy}" "    return KillFloor(maxMana) + ticks * tick + tick;" "keep: floor + ticks + one tick")
  need("${policy}" "    if (!Valid(f) || maxMana == 0 || mana < cost)\n        return false;" "gate 1: data, cost")
  need("${policy}" "    std::uint64_t const need = Keep(maxMana, tick, Ticks(f.durationMs, f.amplitudeMs)) + shieldDrain +\n        std::uint64_t(maxMana) * ClampReservePct(std::int32_t(reservePct)) / 100;\n    return std::uint64_t(mana - cost) >= need;" "gate 1: all ticks + shield drain + reserve after the cost")
  need("${policy}" "    if (remainingAbsorb <= 0 || !(manaPerDamage > 0.0f))\n        return 0;\n    double const drain = double(remainingAbsorb) * double(manaPerDamage);" "shield drain = remaining absorb x mana per damage")
  need("${policy}" "    if (isManaShield)\n        return false;\n    if (cost == 0)\n        return true;" "gate 2: shield always, free spells never")
  need("${policy}" "    return std::uint64_t(mana - cost) >= Keep(maxMana, tick, ticksLeft) + shieldDrain;" "gate 2: remaining ticks and the shield drain after the cost")
  need("${policy}" "    return s.seenMs != 0 && std::uint32_t(nowMs - s.seenMs) <= DeathWindowMs;" "death window, wrap-safe")
  need("${policy}" "    return checks != 0 || apSeen != 0 || deathsApWindow != 0 || startHeld != 0;" "line only with a count")

  # 3. Keys: defaults, clamps, error line, [ConfigEcho] sorted, .dist.
  need("${config_h}" "    uint32 rotationArcanePowerManaGuard = 0;" "switch member, default 0")
  need("${config_h}" "    uint32 rotationArcanePowerReservePct = 20;" "reserve member, default 20")
  need("${config_cpp}" "        rotationArcanePowerManaGuard = ai::ap_guard::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.ArcanePowerManaGuard\", 0), apGuardBad);\n        if (apGuardBad)\n            sLog.outError(" "0/1 clamp with error line")
  need("${config_cpp}" "    rotationArcanePowerReservePct = ai::ap_guard::ClampReservePct(config.GetIntDefault(\"AiPlayerbot.Rotation.ArcanePowerReservePct\", 20));" "reserve clamp")
  need("${config_cpp}" "            {\"RosterFarMove.LevelGuard.ZWindow\", Value(rosterFarMoveLevelGuardZWindow)},\n            {\"Rotation.ArcanePowerManaGuard\", Value(rotationArcanePowerManaGuard)},\n            {\"Rotation.ArcanePowerReservePct\", Value(rotationArcanePowerReservePct)},\n" "[ConfigEcho] entries, sorted (the key after ReservePct is not pinned: Rotation.ArcanePowerTrace, twow-repo#602 f1, sits there)")
  need("${dist}" "\nAiPlayerbot.Rotation.ArcanePowerManaGuard = 0\n" "dist key, default 0")
  need("${dist}" "\nAiPlayerbot.Rotation.ArcanePowerReservePct = 20\n" "dist reserve, default 20")

  # 4. The sampler: every mage, every tick, NOT behind the switch (OB-10 (a)); no switch read in its body.
  need("${ai_cpp}" "${SAMPLER_CALL}" "sampler on every mage's tick")
  ban("${ai_cpp}" "rotationArcanePowerManaGuard && bot->getClass() == CLASS_MAGE" "sampler behind the switch")
  string(FIND "${guard_cpp}" "void PlayerbotAI::UpdateArcanePowerSample()" s_at)
  string(FIND "${guard_cpp}" "bool PlayerbotAI::ArcanePowerGuardBlocks(" g_at)
  if(s_at EQUAL -1 OR g_at EQUAL -1 OR NOT s_at LESS g_at)
    set(errors "${errors};missing sampler before guard in ArcanePowerGuard.cpp")
  else()
    math(EXPR s_len "${g_at} - ${s_at}")
    string(SUBSTRING "${guard_cpp}" ${s_at} ${s_len} sampler_body)
    ban("${sampler_body}" "rotationArcanePowerManaGuard" "switch read in the sampler")
    need("${sampler_body}" "    if (!bot->IsAlive())\n    {\n        if (apSample.seenMs)\n        {\n            if (ai::ap_guard::DeathInWindow(apSample, nowMs))" "death counted on the first dead tick")
    need("${sampler_body}" "    int32 const amount = LiveAmount(holder);" "sampler: the live aura amount")
    need("${sampler_body}" "ai::ap_guard::NearKill(mana, maxMana, ai::ap_guard::TickMana(maxMana, amount), shieldDrain);" "near kill from the script expression and the shield drain")
    need("${sampler_body}" "    uint64 const shieldDrain = ManaShieldDrain(bot);\n    if (!apSample.open)" "sampler: the shield drain")
  endif()
  # The window line per aura (in the sampler; pinned on the whole file, these needles exist only there).
  need("${guard_cpp}" "            if (apSample.open)\n                LogArcanePowerWindow(true);" "window line at death")
  need("${guard_cpp}" "        if (apSample.open)\n        {\n            LogArcanePowerWindow(false);" "window line at the aura's end")
  need("${guard_cpp}" "        apSample.durStart = holder->GetAuraDuration();" "window: remaining duration at the first sample")
  need("${guard_cpp}" "    apSample.durEnd = holder->GetAuraDuration();\n    if (shieldDrain > apSample.shieldMax)\n        apSample.shieldMax = shieldDrain;" "window: remaining duration and shield drain at the last sample")
  need("${guard_cpp}" "    sLog.outBasic(\"[ArcanePowerGuard] window guid=%u mode=%u mana_start=%u mana_end=%u max_mana=%u window_ms=%u dur_start=%d dur_end=%d \"" "window line fields (smoke: measured drop per tick)")

  # 5. The guard in all three CanCastSpell overloads, behind the switch.
  need("${ai_cpp}" "${UNIT_VERDICT}" "unit overload: verdict before the #541 block")
  need("${ai_cpp}" "${UNIT_APPLY}" "unit overload: verdict applied after CheckCast")
  need("${ai_cpp}" "${GO_TARGETS}${GUARD_CALL}" "GameObject overload guard")
  need("${ai_cpp}" "${POS_TARGETS}${GUARD_CALL}" "position overload guard (Blizzard, Flamestrike)")
  need("${ai_h}" "    bool ArcanePowerGuardBlocks(SpellEntry const* spellInfo, Spell* spell);" "guard declaration")

  # 6. The guard body: class first, Arcane Power or the aura, mana cost like prepare, spell data from effect 1, shield both ways.
  need("${guard_cpp}" "    if (!spellInfo || !spell || bot->getClass() != CLASS_MAGE)\n        return false;" "mages only")
  need("${guard_cpp}" "    if (!isArcanePower && !holder)\n        return false;" "only Arcane Power or casts while it is up")
  need("${guard_cpp}" "    if (spellInfo->powerType == POWER_MANA && !spell->GetCastItem())\n    {\n        cost = Spell::CalculatePowerCost(spellInfo, bot, spell, spell->GetCastItem());\n        bot->RestoreSpellMods(spell);" "mana cost as prepare, no cast items")
  need("${guard_cpp}" "    facts.auraType = spellInfo->EffectApplyAuraName[EFFECT_INDEX_1];\n    facts.amount = bot->CalculateSpellDamage(bot, spellInfo, EFFECT_INDEX_1);\n    facts.amplitudeMs = spellInfo->EffectAmplitude[EFFECT_INDEX_1];\n    facts.durationMs = GetSpellDuration(spellInfo);" "gate 1 data from effect 1, amount as the core computes it at apply")
  need("${guard_cpp}" "        sPlayerbotAIConfig.rotationArcanePowerReservePct, ManaShieldDrain(bot));" "gate 1 adds what the mana shields can still drain")
  need("${guard_cpp}" "    for (Aura* aura : bot->GetAurasByType(SPELL_AURA_MANA_SHIELD))\n    {\n        if (aura)\n            drain += ai::ap_guard::ShieldDrain(aura->GetModifier()->m_amount, aura->GetSpellProto()->EffectMultipleValue[aura->GetEffIndex()]);" "shield drain from each own mana shield")
  need("${guard_cpp}" "    if (Aura* leech = holder->GetAuraByEffectIndex(EFFECT_INDEX_1))\n        return leech->GetModifier()->m_amount;" "live amount = what the core hands the script")
  need("${guard_cpp}" "        bool badData = false;\n        if (ArcanePowerStartCheck(spellInfo, cost, badData))\n            return false;" "CanCastSpell gate 1 = the trigger's rule with the real cost")
  need("${guard_cpp}" "    uint64 const shieldDrain = ManaShieldDrain(bot);
    if (ai::ap_guard::LowBeforeCast(mana, maxMana, tick, ticksLeft, shieldDrain))" "gate 2: the shield drain up")
  need("${guard_cpp}" "    if (ai::ap_guard::CastAllowed(mana, maxMana, cost, tick, ticksLeft, isManaShield, shieldDrain))" "gate 2 keeps the shield drain")
  need("${guard_cpp}" "    uint64 const tick = ai::ap_guard::TickMana(maxMana, LiveAmount(holder));\n    uint64 const ticksLeft = ai::ap_guard::Ticks(holder->GetAuraDuration(), apInfo->EffectAmplitude[EFFECT_INDEX_1]);" "gate 2 drain from the live aura, ticks from its spell")
  # The trigger holds Arcane Power back while gate 1 would block it (no node failing every tick); guard off: always true.
  need("${guard_cpp}" "bool PlayerbotAI::ArcanePowerStartReady()\n{\n    if (!sPlayerbotAIConfig.rotationArcanePowerManaGuard)\n        return true;" "trigger gate inert with the guard off")
  need("${trig_h}" "        virtual bool IsActive() override\n        {\n            // twow-repo#602 ROT-01 (AiPlayerbot.Rotation.ArcanePowerManaGuard): held back while the start gate would block it.\n            if (!ai->ArcanePowerStartReady())\n                return false;\n            const uint32 spellId = AI_VALUE2(uint32, \"spell id\", spell);" "ArcanePowerTrigger asks the start gate first")
  need("${ai_h}" "    bool ArcanePowerStartReady();" "trigger gate declaration (public)")
  need("${guard_cpp}" "    bool const isManaShield = spellInfo->IsAuraAddedBySpell(SPELL_AURA_MANA_SHIELD);" "no mana shield while it is up")

  # 7. Summary only with a count; called once a minute; unit test registered.
  need("${guard_cpp}" "    if (!ai::ap_guard::AnyCount(checks, apSeen, deathsApWindow, startHeld))\n        return;\n    sLog.outBasic(\"[ArcanePowerGuard] summary mode=%u reserve_pct=%u checks=%llu start_held=%llu blocked_start=%llu blocked_cast=%llu \"" "summary only with a count, line fields")
  need("${rpm}" "    ai::ap_guard::Report();" "minute summary call")
  need("${tests_cmake}" "add_test(NAME arcane_power_guard_policy\n  COMMAND arcane_power_guard_policy_tests" "unit test registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${script}" "${policy}" "${guard_cpp}" "${ai_cpp}" "${ai_h}" "${rpm}" "${trig_h}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "arcane power mana guard contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "arcane power mana guard probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${script}" "${policy}" "${guard_cpp}" "${ai_cpp}" "${ai_h}" "${rpm}" "${trig_h}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "arcane power mana guard probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()

probe("script floor changed" script "uint64(target->GetPower(POWER_MANA)) * 10 >= maxMana" "uint64(target->GetPower(POWER_MANA)) * 5 >= maxMana")
probe("script drain changed" script "* amount / 100.0f;" "* amount / 50.0f;")
probe("drain rounded down" policy "    return (std::uint64_t(maxMana) * std::uint64_t(amount) + 99) / 100;" "    return std::uint64_t(maxMana) * std::uint64_t(amount) / 100;")
probe("floor rounded down" policy "    return (std::uint64_t(maxMana) + 9) / 10;" "    return std::uint64_t(maxMana) / 10;")
probe("no tick margin" policy "    return KillFloor(maxMana) + ticks * tick + tick;" "    return KillFloor(maxMana) + ticks * tick;")
probe("shield drain ignored" policy "Ticks(f.durationMs, f.amplitudeMs)) + shieldDrain +" "Ticks(f.durationMs, f.amplitudeMs)) +")
probe("shield drain not passed" guard_cpp "        sPlayerbotAIConfig.rotationArcanePowerReservePct, ManaShieldDrain(bot));" "        sPlayerbotAIConfig.rotationArcanePowerReservePct, 0);")
probe("start amount without dice and level" guard_cpp "    facts.amount = bot->CalculateSpellDamage(bot, spellInfo, EFFECT_INDEX_1);" "    facts.amount = spellInfo->CalculateSimpleValue(EFFECT_INDEX_1);")
probe("gate 2 base amount" guard_cpp "TickMana(maxMana, LiveAmount(holder));" "TickMana(maxMana, apInfo->CalculateSimpleValue(EFFECT_INDEX_1));")
probe("gate 2 spends the shield reserve" policy "Keep(maxMana, tick, ticksLeft) + shieldDrain;" "Keep(maxMana, tick, ticksLeft);")
probe("gate 2 shield drain not passed" guard_cpp "isManaShield, shieldDrain))" "isManaShield, 0))")
probe("no window shield field" guard_cpp "        apSample.shieldMax = shieldDrain;" "")
probe("window ticks from elapsed ms" guard_cpp "        apSample.durStart = holder->GetAuraDuration();
" "")
probe("trigger not gated" trig_h "            if (!ai->ArcanePowerStartReady())\n                return false;\n" "")
probe("trigger gate on with the guard off" guard_cpp "    if (!sPlayerbotAIConfig.rotationArcanePowerManaGuard)\n        return true;\n    // Unknown" "    // Unknown")
probe("no window line at death" guard_cpp "            if (apSample.open)\n                LogArcanePowerWindow(true);" "")
probe("shield allowed in aura" policy "    if (isManaShield)\n        return false;\n    if (cost == 0)" "    if (cost == 0)")
probe("default on" dist "\nAiPlayerbot.Rotation.ArcanePowerManaGuard = 0\n" "\nAiPlayerbot.Rotation.ArcanePowerManaGuard = 1\n")
probe("member default on" config_h "    uint32 rotationArcanePowerManaGuard = 0;" "    uint32 rotationArcanePowerManaGuard = 1;")
probe("echo missing" config_cpp "            {\"Rotation.ArcanePowerManaGuard\", Value(rotationArcanePowerManaGuard)},\n" "")
probe("no error line" config_cpp "        if (apGuardBad)\n            sLog.outError(" "        if (false)\n            sLog.outError(")
probe("sampler behind switch" ai_cpp "${SAMPLER_CALL}" "    if (sPlayerbotAIConfig.rotationArcanePowerManaGuard && bot->getClass() == CLASS_MAGE)\n        UpdateArcanePowerSample();")
probe("unit verdict ignored" ai_cpp "    if (arcanePowerGuardBlocks)\n" "    if (false)\n")
probe("GameObject overload unguarded" ai_cpp "${GO_TARGETS}${GUARD_CALL}" "${GO_TARGETS}\n\n    SpellCastResult result = spell->CheckCast(true);")
probe("position overload unguarded" ai_cpp "${POS_TARGETS}${GUARD_CALL}" "${POS_TARGETS}\n\n    SpellCastResult result = spell->CheckCast(true);")
probe("cast items gated" guard_cpp "    if (spellInfo->powerType == POWER_MANA && !spell->GetCastItem())" "    if (spellInfo->powerType == POWER_MANA)")
probe("summary without count" guard_cpp "    if (!ai::ap_guard::AnyCount(checks, apSeen, deathsApWindow, startHeld))\n        return;\n" "")
probe("summary not called" rpm "    ai::ap_guard::Report();" "")
probe("test not registered" tests_cmake "add_test(NAME arcane_power_guard_policy\n" "add_test(NAME arcane_power_guard_policy_off\n")

message(STATUS "arcane power mana guard contract: all checks passed, ${probes} negative probes caught")
