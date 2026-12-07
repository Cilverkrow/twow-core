# ROT-01 retest traces (twow-repo#602; OB-10 07.12.2026 after the casters48 arm A RESULT d1b1eb0c; log only, both keys default 0):
# AiPlayerbot.Rotation.CastFunnel - the per-spell funnel of Cold Snap and Soul Link outside the top-N [RotCast] book (useful,
# possible, start, server) and the Soul Link trigger conditions one by one; needs Rotation.CastTrace = 1.
# AiPlayerbot.Rotation.ArcanePowerTrace (f1) - "[APTrace]" check / cast / tick / death lines of a mage with Arcane Power up.
# Pins: the policies (ids, names, clamps, the tick rule and SharpAgeMs), every hook behind its key and at its place (funnel steps
# on the CastTrace hooks after their switch, the Soul Link counts after the trigger-fix switch, the server steps before the
# handler queue, the trace calls in the sampler, the death branch and gate 2), the keys (default 0, clamps with error lines,
# [ConfigEcho] sorted, .dist), the minute calls and the unit tests. Every check runs once on the real sources and once per
# negative probe.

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

read_file("${PB_SOURCE_DIR}/CastFunnelPolicy.h" funnel)
read_file("${PB_SOURCE_DIR}/ArcanePowerGuardPolicy.h" ap_policy)
read_file("${PB_SOURCE_DIR}/ArcanePowerGuard.cpp" guard_cpp)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.cpp" ai_cpp)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.h" ai_h)
read_file("${PB_SOURCE_DIR}/strategy/actions/GenericSpellActions.cpp" spell_cpp)
read_file("${PB_SOURCE_DIR}/strategy/actions/GenericSpellActions.h" spell_h)
read_file("${PB_SOURCE_DIR}/strategy/warlock/WarlockTriggers.cpp" lock_cpp)
read_file("${PB_SOURCE_DIR}/RotCastTrace.cpp" rt_cpp)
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
# `first` occurs, and before `second` (both must exist).
function(order text first second what)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(errors "${errors};order ${what}: '${first}' before '${second}'" PARENT_SCOPE)
  endif()
endfunction()

function(check funnel ap_policy guard_cpp ai_cpp ai_h spell_cpp spell_h lock_cpp rt_cpp rpm config_h config_cpp dist tests_cmake out_var)
  set(errors "")

  # 1. Funnel policy: the list (vanilla ids, the action names), the clamp (1 only with the cast trace), the last refusal kept.
  need("${funnel}" "constexpr std::uint32_t ColdSnapSpellId = 12472;" "Cold Snap id")
  need("${funnel}" "constexpr std::uint32_t SoulLinkSpellId = 19028;" "Soul Link id")
  need("${funnel}" "    bad = (value != 0 && value != 1) || (value == 1 && !castTrace);\n    return value == 1 && castTrace ? 1u : 0u;" "0/1 clamp, 1 only with the trace")
  need("${funnel}" "    if (name == \"cold snap\")\n        return ColdSnap;\n    if (name == \"soul link\")\n        return SoulLink;" "action names")
  need("${funnel}" "    if (stage == PossibleNo)\n        c.lastEvalFail[index].store(code, std::memory_order_relaxed);" "last eval refusal kept")
  need("${funnel}" "    c.soulLinkEvaluated.fetch_add(1, std::memory_order_relaxed);\n    if (hasSpell)" "Soul Link: evaluated always, each condition on its own")

  # 2. Funnel hooks: on the CastTrace hooks after their switch; usefulness of the aura actions behind the key; the step checks the key.
  need("${spell_cpp}" "{\n    if (!sPlayerbotAIConfig.rotationCastTrace)\n        return possible;\n\n    CastFunnelStep(possible ? ai::cast_funnel::PossibleYes : ai::cast_funnel::PossibleNo, code);" "possible step after the trace switch")
  need("${spell_cpp}" "{\n    if (!sPlayerbotAIConfig.rotationCastTrace)\n        return;\n\n    CastFunnelStep(code == ai::rot_cast::StartOk ? ai::cast_funnel::StartOk : ai::cast_funnel::StartFail, code);" "start step after the trace switch")
  need("${spell_cpp}" "void CastSpellAction::CastFunnelStep(uint8 stage, uint16 code)\n{\n    if (!sPlayerbotAIConfig.rotationCastFunnel)\n        return;\n" "funnel step: switch first")
  need("${spell_cpp}" "    if (castFunnelIndex == -2)\n        castFunnelIndex = int8(ai::cast_funnel::IndexOfName(spellName));\n    if (castFunnelIndex < 0)\n        return;" "name looked up once, other spells not counted")
  need("${spell_cpp}" "    bool const useful = CastSpellAction::isUseful() && !ai->HasAura(GetSpellName(), GetTarget(), false, isOwner);" "aura usefulness unchanged")
  need("${spell_cpp}" "    if (sPlayerbotAIConfig.rotationCastFunnel)\n        CastFunnelStep(useful ? ai::cast_funnel::UsefulYes : ai::cast_funnel::UsefulNo, 0);\n    return useful;" "useful step behind the key, verdict unchanged")
  need("${spell_h}" "        void CastFunnelStep(uint8 stage, uint16 code);" "funnel step declaration")
  need("${spell_h}" "        int8 castFunnelIndex = -2;" "funnel index member")

  # 3. Soul Link conditions: after the trigger-fix switch, behind the funnel key, before the unchanged rule.
  order("${lock_cpp}" "\tif (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)\n\t\treturn false;\n" "\tif (sPlayerbotAIConfig.rotationCastFunnel)\n\t\tai::cast_funnel::SoulLinkConditions(" "Soul Link counts only with the fix on")
  need("${lock_cpp}" "\t\tai::cast_funnel::SoulLinkConditions(ai->HasSpell(ai::mw_fix::SoulLinkSpellId), !ai->HasAura(ai::mw_fix::SoulLinkSpellId, bot),\n\t\t\tAI_VALUE(Unit*, \"pet target\") != nullptr);" "the trigger's three conditions")
  order("${lock_cpp}" "ai::cast_funnel::SoulLinkConditions(" "\tif (!(ai->HasSpell(ai::mw_fix::SoulLinkSpellId) && !ai->HasAura(ai::mw_fix::SoulLinkSpellId, bot) && AI_VALUE(Unit*, \"pet target\")))" "counts before the unchanged rule")

  # 4. Server steps: the funnel inside the CastTrace block (no new trace switch read), the AP trace in its own block; both before the
  # handler queue.
  need("${ai_cpp}" "\t\t\tif (sPlayerbotAIConfig.rotationCastFunnel)\n\t\t\t{\n\t\t\t\tstd::uint16_t const code = ai::rot_cast::ServerCode(size, status, result);" "funnel server step in the trace block")
  order("${ai_cpp}" "ai::rot_cast_rt::RecordServer(" "ai::cast_funnel::ServerStage(code, ai::rot_cast::ResultOk, ai::rot_cast::ServerOther, ai::rot_cast::ServerShort)" "funnel after the [RotCast] server count")
  need("${ai_cpp}" "\t\tif (sPlayerbotAIConfig.rotationArcanePowerTrace && packet.GetOpcode() == SMSG_CAST_RESULT && bot && packet.size() >= 5)\n\t\t\tTraceArcanePowerServer(packet.read<uint32>(0), packet.read<uint8>(4) == 0);" "AP trace server step behind its key")
  string(FIND "${ai_cpp}" "void PlayerbotAI::HandleBotOutgoingPacket(const WorldPacket& packet)\n{\n" o_at)
  string(FIND "${ai_cpp}" "\nvoid PlayerbotAI::SpellInterrupted(" o_end)
  if(o_at EQUAL -1 OR o_end EQUAL -1 OR NOT o_at LESS o_end)
    set(errors "${errors};missing the HandleBotOutgoingPacket body")
  else()
    math(EXPR o_len "${o_end} - ${o_at}")
    string(SUBSTRING "${ai_cpp}" ${o_at} ${o_len} outgoing)
    # The default branch only (earlier cases queue their own packets).
    string(FIND "${outgoing}" "\n\tdefault:\n" d_at)
    if(d_at EQUAL -1)
      set(errors "${errors};missing the default branch of HandleBotOutgoingPacket")
    else()
      string(SUBSTRING "${outgoing}" ${d_at} -1 outgoing_default)
      order("${outgoing_default}" "ai::cast_funnel::ServerStage(" "botOutgoingPacketHandlers.AddPacket(packet);" "funnel server step before the handler queue")
      order("${outgoing_default}" "TraceArcanePowerServer(packet.read<uint32>(0)" "botOutgoingPacketHandlers.AddPacket(packet);" "AP trace before the handler queue")
    endif()
  endif()

  # 5. AP trace: the tick rule, every call behind the key, at its place.
  need("${ap_policy}" "constexpr std::uint32_t SharpAgeMs = 300;" "unscharf threshold (OB-10 07.12. (1), fixed before the run)")
  need("${ap_policy}" "    return std::uint64_t(elapsedMs) / amplitudeMs;" "ticks done from the aura ms elapsed")
  need("${ap_policy}" "    t.ageBeforeMs = std::uint32_t((before + 1) * amplitudeMs - std::uint64_t(prevElapsedMs > 0 ? prevElapsedMs : 0));\n    t.ageAfterMs = std::uint32_t(std::uint64_t(elapsedMs) - after * amplitudeMs);" "ages to the first and the last tick")
  need("${ap_policy}" "    return t.n > 1 || t.ageBeforeMs > SharpAgeMs || t.ageAfterMs > SharpAgeMs;" "unscharf rule")
  need("${guard_cpp}" "            if (sPlayerbotAIConfig.rotationArcanePowerTrace && apSample.open)\n                TraceArcanePowerDeath(nowMs);\n            if (apSample.open)\n                LogArcanePowerWindow(true);" "death line before the window line")
  need("${guard_cpp}" "    if (sPlayerbotAIConfig.rotationArcanePowerTrace)\n        TraceArcanePowerSample(nowMs, mana, maxMana, amount, shieldDrain, holder->GetAuraMaxDuration() - holder->GetAuraDuration(),\n            holder->GetAuraDuration());\n}" "sample trace at the end of the sampler")
  need("${guard_cpp}" "    if (sPlayerbotAIConfig.rotationArcanePowerTrace)\n        TraceArcanePowerCheck(spellInfo->Id, cost, mana, maxMana, tick, ticksLeft, shieldDrain, isManaShield);\n    if (ai::ap_guard::CastAllowed(mana, maxMana, cost, tick, ticksLeft, isManaShield, shieldDrain))" "check line right before the unchanged gate 2")
  need("${guard_cpp}" "    if (!ok || bot->getClass() != CLASS_MAGE || !apSample.open)\n        return;" "cast line: only confirmed casts of a mage with the window open")
  need("${guard_cpp}" "    sLog.outBasic(\"[APTrace] tick guid=%u n=%u age_before_ms=%u age_after_ms=%u gap_ms=%u unscharf=%u mana_before=%u mana_after=%u \"" "tick line fields")
  need("${guard_cpp}" "    sLog.outBasic(\"[APTrace] death guid=%u last_mana=%u floor=%llu mana_minus_floor=%lld sample_age_ms=%u remaining_ms=%d target_hp_pct=%d \"" "death line fields")
  need("${guard_cpp}" "    if (checks == 0 && casts == 0 && ticks == 0 && deaths == 0)\n        return;\n    sLog.outBasic(\"[APTrace] summary mode=%u checks=%llu casts=%llu ticks=%llu unscharf=%llu deaths=%llu\"" "summary only with a line")
  need("${ai_h}" "    void TraceArcanePowerServer(uint32 spellId, bool ok);" "AP trace declarations")

  # 6. Funnel report: no config read in the runtime file (rot_cast_trace contract), lines only with a count.
  need("${rt_cpp}" "        if (!AnyCount(v))\n            continue;\n        sLog.outBasic(\"[CastFunnel] spell=%u name=%s useful=%llu/%llu possible=%llu/%llu last_eval_fail=0x%X start=%llu/%llu \"" "funnel line only with a count, fields")
  need("${rt_cpp}" "    if (evaluated != 0)\n        sLog.outBasic(\"[CastFunnel] soul_link_cond evaluated=%llu has_spell=%llu no_aura=%llu pet=%llu\"" "Soul Link condition line")
  ban("${rt_cpp}" "sPlayerbotAIConfig" "config read in the runtime")

  # 7. Keys.
  need("${config_h}" "    uint32 rotationArcanePowerTrace = 0;" "trace member, default 0")
  need("${config_h}" "    uint32 rotationCastFunnel = 0;" "funnel member, default 0")
  need("${config_cpp}" "        rotationArcanePowerTrace = ai::ap_guard::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.ArcanePowerTrace\", 0), apTraceBad);\n        if (apTraceBad)\n            sLog.outError(" "trace clamp with error line")
  need("${config_cpp}" "        rotationCastFunnel = ai::cast_funnel::ClampMode(config.GetIntDefault(\"AiPlayerbot.Rotation.CastFunnel\", 0), rotationCastTrace, funnelBad);\n        if (funnelBad)\n            sLog.outError(" "funnel clamp with the trace, error line")
  order("${config_cpp}" "    rotationCastTrace = config.GetBoolDefault(\"AiPlayerbot.Rotation.CastTrace\", false);" "rotationCastFunnel = ai::cast_funnel::ClampMode(" "trace loaded before the funnel clamp reads it")
  need("${config_cpp}" "            {\"Rotation.ArcanePowerReservePct\", Value(rotationArcanePowerReservePct)},\n            {\"Rotation.ArcanePowerTrace\", Value(rotationArcanePowerTrace)},\n            {\"Rotation.CastFunnel\", Value(rotationCastFunnel)},\n            {\"Rotation.CastLosGate\", Value(rotationCastLosGate)}," "[ConfigEcho] entries, sorted")
  need("${dist}" "\nAiPlayerbot.Rotation.ArcanePowerTrace = 0\n" "dist trace key, default 0")
  need("${dist}" "\nAiPlayerbot.Rotation.CastFunnel = 0\n" "dist funnel key, default 0")

  # 8. Minute calls and unit tests.
  need("${rpm}" "    ai::ap_guard::TraceReport();" "AP trace summary call")
  need("${rpm}" "    ai::cast_funnel::Report();" "funnel report call")
  need("${tests_cmake}" "add_test(NAME cast_funnel_policy\n  COMMAND cast_funnel_policy_tests" "funnel unit test registration")
  need("${tests_cmake}" "add_test(NAME arcane_power_guard_policy\n  COMMAND arcane_power_guard_policy_tests" "AP unit test (tick rule) registration")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${funnel}" "${ap_policy}" "${guard_cpp}" "${ai_cpp}" "${ai_h}" "${spell_cpp}" "${spell_h}" "${lock_cpp}" "${rt_cpp}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "retest trace contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "retest trace probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${funnel}" "${ap_policy}" "${guard_cpp}" "${ai_cpp}" "${ai_h}" "${spell_cpp}" "${spell_h}" "${lock_cpp}" "${rt_cpp}" "${rpm}" "${config_h}" "${config_cpp}" "${dist}" "${tests_cmake}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "retest trace probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()

probe("funnel without the trace" funnel "(value == 1 && !castTrace);\n    return value == 1 && castTrace ? 1u : 0u;" "false;\n    return value == 1 ? 1u : 0u;")
probe("funnel step without its switch" spell_cpp "void CastSpellAction::CastFunnelStep(uint8 stage, uint16 code)\n{\n    if (!sPlayerbotAIConfig.rotationCastFunnel)\n        return;\n" "void CastSpellAction::CastFunnelStep(uint8 stage, uint16 code)\n{\n")
probe("useful verdict changed" spell_cpp "        CastFunnelStep(useful ? ai::cast_funnel::UsefulYes : ai::cast_funnel::UsefulNo, 0);\n    return useful;" "        CastFunnelStep(useful ? ai::cast_funnel::UsefulYes : ai::cast_funnel::UsefulNo, 0);\n    return true;")
probe("possible step before the trace switch" spell_cpp "{\n    if (!sPlayerbotAIConfig.rotationCastTrace)\n        return possible;\n\n    CastFunnelStep(" "{\n    CastFunnelStep(")
probe("Soul Link counts with the fix off" lock_cpp "\tif (!sPlayerbotAIConfig.rotationMageWarlockTriggerFix)\n\t\treturn false;\n\n" "")
probe("Soul Link counts without the key" lock_cpp "\tif (sPlayerbotAIConfig.rotationCastFunnel)\n\t\tai::cast_funnel::SoulLinkConditions(" "\tai::cast_funnel::SoulLinkConditions(")
probe("funnel server step without its key" ai_cpp "\t\t\tif (sPlayerbotAIConfig.rotationCastFunnel)\n\t\t\t{\n\t\t\t\tstd::uint16_t const code" "\t\t\t{\n\t\t\t\tstd::uint16_t const code")
probe("AP trace server step without its key" ai_cpp "\t\tif (sPlayerbotAIConfig.rotationArcanePowerTrace && packet.GetOpcode() == SMSG_CAST_RESULT" "\t\tif (packet.GetOpcode() == SMSG_CAST_RESULT")
probe("unscharf threshold widened" ap_policy "constexpr std::uint32_t SharpAgeMs = 300;" "constexpr std::uint32_t SharpAgeMs = 1000;")
probe("two ticks counted sharp" ap_policy "    return t.n > 1 || t.ageBeforeMs > SharpAgeMs" "    return t.ageBeforeMs > SharpAgeMs")
probe("ticks done rounded up" ap_policy "    return std::uint64_t(elapsedMs) / amplitudeMs;" "    return (std::uint64_t(elapsedMs) + amplitudeMs - 1) / amplitudeMs;")
probe("check line without its key" guard_cpp "    if (sPlayerbotAIConfig.rotationArcanePowerTrace)\n        TraceArcanePowerCheck(" "    if (true)\n        TraceArcanePowerCheck(")
probe("sample trace without its key" guard_cpp "    if (sPlayerbotAIConfig.rotationArcanePowerTrace)\n        TraceArcanePowerSample(" "    TraceArcanePowerSample(")
probe("death line after the reset" guard_cpp "            if (sPlayerbotAIConfig.rotationArcanePowerTrace && apSample.open)\n                TraceArcanePowerDeath(nowMs);\n" "")
probe("cast line for every class" guard_cpp "    if (!ok || bot->getClass() != CLASS_MAGE || !apSample.open)" "    if (!ok || !apSample.open)")
probe("summary without a line" guard_cpp "    if (checks == 0 && casts == 0 && ticks == 0 && deaths == 0)\n        return;\n" "")
probe("trace default on" dist "\nAiPlayerbot.Rotation.ArcanePowerTrace = 0\n" "\nAiPlayerbot.Rotation.ArcanePowerTrace = 1\n")
probe("funnel default on" dist "\nAiPlayerbot.Rotation.CastFunnel = 0\n" "\nAiPlayerbot.Rotation.CastFunnel = 1\n")
probe("trace member default on" config_h "    uint32 rotationArcanePowerTrace = 0;" "    uint32 rotationArcanePowerTrace = 1;")
probe("funnel member default on" config_h "    uint32 rotationCastFunnel = 0;" "    uint32 rotationCastFunnel = 1;")
probe("funnel clamp ignores the trace" config_cpp "(\"AiPlayerbot.Rotation.CastFunnel\", 0), rotationCastTrace, funnelBad);" "(\"AiPlayerbot.Rotation.CastFunnel\", 0), true, funnelBad);")
probe("echo missing" config_cpp "            {\"Rotation.CastFunnel\", Value(rotationCastFunnel)},\n" "")
probe("config read in the runtime" rt_cpp "    if (evaluated != 0)\n" "    if (evaluated != 0 && sPlayerbotAIConfig.rotationCastFunnel)\n")
probe("funnel report not called" rpm "    ai::cast_funnel::Report();" "")
probe("trace summary not called" rpm "    ai::ap_guard::TraceReport();" "")
probe("funnel test not registered" tests_cmake "add_test(NAME cast_funnel_policy\n" "add_test(NAME cast_funnel_policy_off\n")

message(STATUS "retest trace contract: all checks passed, ${probes} negative probes caught")
