# twow-repo#726 PULL-SELF (owner decision 27.11.2026 via OB-00; OB-10 pre-review 13377561): AiPlayerbot.Grind.PullToSelf (default 0;
# 1 all, 2 cohort B, 3 cohort A, 4 shadow only) - C1 a warrior's Charge only on an isolated creature, C2 one step back after it,
# C4 the dungeon pack order counted in shadow only (OB-10 V3), the [PullSelf] episode and minute lines, and the CLI-ROT [RotPull]
# near= suffix behind Rotation.CastTrace.
# Pins: switch default 0, > 4 = off, Radius 8 (6-10) / StepBack 3 (0-5) clamped, all three in [ConfigEcho], sorted; pure policy;
# the target never counts as its own neighbour; creatures only, same Map object; C1 through ChargeAllowed, counted once per target
# in both arms (OB-10 V1); C4 returns the nearest (shadow); off = no episode; dropped pulls counted (OB-10 V2); the step window is
# bounded; the episode hook before the death snapshot; report order SafePull -> PullSelf -> CampBlock; the [RotPull] scan only inside
# the CastTrace + budget block (OB-10: CastTrace 0 computes nothing). Every check runs once on the real sources and once per negative
# probe (a mutated copy that must fail).

# cmake 3.x script mode (Debian trixie builder / CI): policies as in the host cmake 4.x.
cmake_policy(VERSION 3.16)

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "#726 pull self: PB_SOURCE_DIR is required")
endif()

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/PullSelfPolicy.h" policy)
read_file("${PB_SOURCE_DIR}/PlayerbotAI.cpp" ai_cpp)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" dist)
read_file("${PB_SOURCE_DIR}/RandomPlayerbotMgr.cpp" mgr_cpp)
read_file("${PB_SOURCE_DIR}/strategy/actions/ChooseTargetActions.cpp" choose_cpp)
read_file("${PB_SOURCE_DIR}/strategy/actions/PullActions.cpp" pull_cpp)
read_file("${PB_SOURCE_DIR}/strategy/warrior/WarriorActions.cpp" war_cpp)
read_file("${PB_SOURCE_DIR}/strategy/warrior/WarriorTriggers.cpp" wtrig_cpp)

# text from `start` up to (not including) `stop`, empty when either is missing
function(between text start stop out_var)
  string(FIND "${text}" "${start}" a)
  if(a EQUAL -1)
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${text}" ${a} -1 rest)
  string(FIND "${rest}" "${stop}" b)
  if(b EQUAL -1)
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${rest}" 0 ${b} part)
  set(${out_var} "${part}" PARENT_SCOPE)
endfunction()

# append to `errors` of the calling function instead of failing (functions, not macros)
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
function(before text first second what)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(errors "${errors};order ${what}: ${first} before ${second}" PARENT_SCOPE)
  endif()
endfunction()
# exactly `n` occurrences of needle
function(count text needle n what)
  string(LENGTH "${needle}" len)
  set(found 0)
  set(rest "${text}")
  while(TRUE)
    string(FIND "${rest}" "${needle}" at)
    if(at EQUAL -1)
      break()
    endif()
    math(EXPR found "${found} + 1")
    math(EXPR at "${at} + ${len}")
    string(SUBSTRING "${rest}" ${at} -1 rest)
  endwhile()
  if(NOT found EQUAL n)
    set(errors "${errors};count ${what}: ${found} x ${needle} (want ${n})" PARENT_SCOPE)
  endif()
endfunction()

function(check policy ai_cpp config_h config_cpp dist mgr_cpp choose_cpp pull_cpp war_cpp wtrig_cpp out_var)
  set(errors "")

  # 1. Switch: default 0 in the dist, the member and the read; unknown modes are off; clamps; [ConfigEcho], sorted.
  need("${dist}" "\nAiPlayerbot.Grind.PullToSelf = 0\nAiPlayerbot.Grind.PullToSelf.Radius = 8\nAiPlayerbot.Grind.PullToSelf.StepBack = 3\n" "dist keys, default 0 / 8 / 3")
  need("${config_h}" "uint32 grindPullToSelf = 0;" "config member, default 0")
  need("${config_h}" "uint32 grindPullToSelfRadius = 8;" "radius member, default 8")
  need("${config_h}" "uint32 grindPullToSelfStepBack = 3;" "step back member, default 3")
  need("${config_cpp}" "grindPullToSelf = config.GetIntDefault(\"AiPlayerbot.Grind.PullToSelf\", 0);" "config read, default 0")
  need("${config_cpp}" "    if (grindPullToSelf > 4)\n        grindPullToSelf = 0;" "unknown mode = off")
  need("${config_cpp}" "grindPullToSelfRadius = ai::pull_self::ClampRadius(config.GetIntDefault(\"AiPlayerbot.Grind.PullToSelf.Radius\", 8));" "radius read, clamped")
  need("${config_cpp}" "grindPullToSelfStepBack = ai::pull_self::ClampStepBack(config.GetIntDefault(\"AiPlayerbot.Grind.PullToSelf.StepBack\", 3));" "step back read, clamped")
  need("${config_cpp}" "            {\"Grind.NeighbourAware\", Value(grindNeighbourAware)},\n            {\"Grind.PullToSelf\", Value(grindPullToSelf)},\n            {\"Grind.PullToSelf.Radius\", Value(grindPullToSelfRadius)},\n            {\"Grind.PullToSelf.StepBack\", Value(grindPullToSelfStepBack)},\n            {\"Grind.QuestFirstOrder\"" "parsed values in [ConfigEcho], sorted (#615, #710)")
  need("${policy}" "    return mode >= ai::cohort::ModeAll && mode <= ModeShadow;" "computes in modes 1-4")
  need("${policy}" "    return yd < std::int32_t(MinRadius) ? MinRadius : yd > std::int32_t(MaxRadius) ? MaxRadius : std::uint32_t(yd);" "radius clamp 6-10")

  # 2. Pure policy: no game types.
  ban("${policy}" "#include \"Entities" "game include in the policy")
  ban("${policy}" "#include \"Unit" "game include in the policy")
  ban("${policy}" "#include \"Creature" "game include in the policy")
  ban("${policy}" "#include \"Player" "game include in the policy")

  # 3. The neighbour scan: the target never counts (CLI-ROT 28.11.), creatures only, same Map object, idle hostiles, the tally.
  between("${ai_cpp}" "uint32 PlayerbotAI::PullSelfNeighbours(Unit* target, float* nearest)\n{\n" "\n}\n" scan)
  need("${scan}" "    if (!target || !target->IsCreature() || !target->IsInWorld() || target->FindMap() != bot->FindMap())\n        return 0;" "creature target only, same Map object")
  need("${scan}" "        if (guid == target->GetObjectGuid())\n            continue;\n        Unit* unit = GetUnit(guid);" "the target is skipped before anything else")
  need("${scan}" "        if (!unit || !unit->IsCreature() || ((Creature*)unit)->IsPet() || !unit->IsInWorld() || unit->FindMap() != bot->FindMap())\n            continue;" "creatures only, no pet, same Map object (HARM-RACE)")
  need("${scan}" "        if (!unit->IsAlive() || unit->IsInCombat() || !bot->IsHostileTo(unit))\n            continue;" "idle hostiles only")
  need("${scan}" "        tally.Note(sServerFacade.GetDistance2d(unit, target), radius);" "the pure tally counts")
  need("${scan}" "aiObjectContext->GetValue<std::list<ObjectGuid>>(\"possible targets\")->Get()" "the bot's own list (no grid search)")
  ban("${scan}" "break;" "an early stop (nearest must stay exact)")
  ban("${scan}" "IsWithinLOS" "a raycast in the scan")
  ban("${scan}" "Cell::Visit" "a grid search in the scan")
  need("${scan}" "    if (Computes(sPlayerbotAIConfig.grindPullToSelf))   // the minute counters are only taken while the switch computes" "scan counters only while on")
  need("${policy}" "        if (distance <= radius && count < CountCap)\n            ++count;" "count within radius, capped")

  # 4. C1: through ChargeAllowed, counted once per target in both arms (OB-10 V1); not counted at the cast.
  between("${war_cpp}" "bool CastChargeAction::isUseful()\n{\n" "\n}\n" use)
  need("${use}" "    if (!CastReachTargetSpellAction::isUseful())\n        return false;" "the old reach rule first")
  need("${use}" "    if (ai->pullSelfChargeSeen != raw)" "one decision per target")
  need("${use}" "            (applies ? c.chargeBlocked : c.chargeWouldBlock).fetch_add(1, std::memory_order_relaxed);" "blocked / would block at one point")
  need("${use}" "    return pull_self::ChargeAllowed(applies, neighbours);" "the gate through ChargeAllowed")
  need("${policy}" "    return !applies || Isolated(neighbours);" "shadow and off never block")
  between("${war_cpp}" "bool CastChargeAction::Execute(Event& event)\n{\n" "\n}\n" exe)
  ban("${exe}" "chargeChecks" "decisions counted at the cast (OB-10 V1)")
  ban("${exe}" "chargeWouldBlock" "would block counted at the cast (OB-10 V1)")
  need("${exe}" "    if (!pull_self::Applies(sPlayerbotAIConfig.grindPullToSelf, bot->GetGUIDLow()))\n        return cast;" "the step back only where applied")

  # 5. C2: the step window is bounded.
  need("${wtrig_cpp}" "    if (since > pull_self::StepMaxMs || !bot->IsAlive())\n    {\n        ai->pullSelfStep.pending = false;" "a late or dead step is dropped")

  # 6. C4: shadow only (OB-10 V3) - the pick stays the nearest; only the action counts.
  between("${pull_cpp}" "Unit* PullNearestTargetAction::FindPullTarget(PlayerbotAI* ai, bool count)\n{\n" "\n}\n" find)
  need("${find}" "    bool const computes = count && pull_self::Computes(mode) && !ai->HasRealPlayerMaster() && !bot->InBattleGround();" "only the action computes")
  need("${find}" "        c.dungeonWould.fetch_add(1, std::memory_order_relaxed);\n    return best;" "the nearest is returned")
  ban("${find}" "return packBest" "the pack pick applied")
  ban("${find}" "? packBest" "the pack pick applied")

  # 7. Episodes: off = none; dropped pulls counted (OB-10 V2); the hook before the death snapshot.
  need("${ai_cpp}" "void PlayerbotAI::OpenPullSelfEpisode(bool dungeon)\n{\n    if (!ai::pull_self::Computes(sPlayerbotAIConfig.grindPullToSelf) || HasRealPlayerMaster() || bot->InBattleGround())\n        return;" "no episode while off")
  need("${ai_cpp}" "            (dead ? d.droppedDead : d.droppedNoEngage).fetch_add(1, std::memory_order_relaxed);" "dropped pulls counted")
  need("${ai_cpp}" "    else if (ai::death_adds::Fresh(deathAdds, nowMs) && deathAdds.attackers > pullSelfEpisode.maxAttackers)" "only a fresh death snapshot")
  need("${ai_cpp}" "    if (pullSelfEpisode.open)\n        UpdatePullSelfEpisode();\n\n    UpdateDeathAddsSnapshot();" "episode hook right before the death snapshot")
  need("${choose_cpp}" "            ai->OpenPullSelfEpisode();" "the grind pull opens an episode")
  need("${pull_cpp}" "        ai->OpenPullSelfEpisode(true);" "the dungeon pull opens an episode")

  # 8. Minute report: after SafePull, before CampBlock (camp_block contract keeps SafePull -> CampBlock).
  before("${mgr_cpp}" "    ReportSafePull();" "    ReportPullSelf();" "report after SafePull")
  before("${mgr_cpp}" "    ReportPullSelf();" "    ReportCampBlock();" "report before CampBlock")
  need("${mgr_cpp}" "        if (!any)\n            continue;\n        sLog.outBasic(\"[PullSelf] mode=%u" "NODATA = no line")

  # 9. [RotPull] near= (CLI-ROT; OB-10: CastTrace 0 computes nothing): the only scan in AttackAnythingAction sits in the trace block.
  count("${choose_cpp}" "PullSelfNeighbours(" 1 "one scan in ChooseTargetActions")
  between("${choose_cpp}" "if (sPlayerbotAIConfig.rotationCastTrace && ai::rot_cast_rt::TakePullBudget(uint32(time(nullptr))))" "if (ai->HasStrategy(\"pull\", BotState::BOT_STATE_COMBAT))" trace)
  need("${trace}" "uint32 const near = ai->PullSelfNeighbours(grindTarget, &nearest);" "the scan inside the CastTrace + budget block")
  need("${trace}" "ai::pull_self::FormatNear(" "the suffix inside the block")
  ban("${trace}" "grindPullToSelf)" "the diagnostic gated on the behaviour switch")

  set(${out_var} "${errors}" PARENT_SCOPE)
endfunction()

check("${policy}" "${ai_cpp}" "${config_h}" "${config_cpp}" "${dist}" "${mgr_cpp}" "${choose_cpp}" "${pull_cpp}" "${war_cpp}" "${wtrig_cpp}" errs)
if(errs)
  string(REPLACE ";" "\n  " errs "${errs}")
  message(FATAL_ERROR "#726 pull self contract failed:\n  ${errs}")
endif()

# Negative probes: each mutation must make the contract fail.
set(probes 0)
function(probe label var from to)
  string(REPLACE "${from}" "${to}" mut "${${var}}")
  if(mut STREQUAL "${${var}}")
    message(FATAL_ERROR "#726 probe '${label}': mutation did not apply")
  endif()
  set(${var} "${mut}")
  check("${policy}" "${ai_cpp}" "${config_h}" "${config_cpp}" "${dist}" "${mgr_cpp}" "${choose_cpp}" "${pull_cpp}" "${war_cpp}" "${wtrig_cpp}" perrs)
  if(NOT perrs)
    message(FATAL_ERROR "#726 probe '${label}': the contract did not catch it")
  endif()
  math(EXPR probes "${probes} + 1")
  set(probes "${probes}" PARENT_SCOPE)
endfunction()
probe("default on" dist "\nAiPlayerbot.Grind.PullToSelf = 0\n" "\nAiPlayerbot.Grind.PullToSelf = 1\n")
probe("unknown mode kept" config_cpp "    if (grindPullToSelf > 4)\n        grindPullToSelf = 0;" "")
probe("echo missing" config_cpp "            {\"Grind.PullToSelf.Radius\", Value(grindPullToSelfRadius)},\n" "")
probe("radius unclamped" config_cpp "ai::pull_self::ClampRadius(config.GetIntDefault(\"AiPlayerbot.Grind.PullToSelf.Radius\", 8))" "uint32(config.GetIntDefault(\"AiPlayerbot.Grind.PullToSelf.Radius\", 8))")
probe("impure policy" policy "#include <cstdint>" "#include <cstdint>\n#include \"Entities/Unit.h\"")
probe("target counts itself" ai_cpp "        if (guid == target->GetObjectGuid())\n            continue;\n" "")
probe("players scanned" ai_cpp "        if (!unit || !unit->IsCreature() || ((Creature*)unit)->IsPet()" "        if (!unit || ((Creature*)unit)->IsPet()")
probe("early stop" ai_cpp "        tally.Note(sServerFacade.GetDistance2d(unit, target), radius);\n" "        tally.Note(sServerFacade.GetDistance2d(unit, target), radius);\n        if (tally.count >= CountCap)\n            break;\n")
probe("cap removed" policy "        if (distance <= radius && count < CountCap)" "        if (distance <= radius)")
probe("shadow blocks" policy "    return !applies || Isolated(neighbours);" "    return Isolated(neighbours);")
probe("gate bypassed" war_cpp "    return pull_self::ChargeAllowed(applies, neighbours);" "    return !applies || isolated;")
probe("counted per pass" war_cpp "    if (ai->pullSelfChargeSeen != raw)" "    if (true)")
probe("shadow counted at the cast" war_cpp "    ai->pullSelfEpisode.charged = true;\n" "    ai->pullSelfEpisode.charged = true;\n    c.chargeChecks.fetch_add(1, std::memory_order_relaxed);\n")
probe("unbounded step" wtrig_cpp "    if (since > pull_self::StepMaxMs || !bot->IsAlive())" "    if (!bot->IsAlive())")
probe("C4 applied" pull_cpp "        c.dungeonWould.fetch_add(1, std::memory_order_relaxed);\n    return best;" "        c.dungeonWould.fetch_add(1, std::memory_order_relaxed);\n    return packBest ? packBest : best;")
probe("trigger counts C4" pull_cpp "    bool const computes = count && pull_self::Computes(mode)" "    bool const computes = pull_self::Computes(mode)")
probe("episode while off" ai_cpp "    if (!ai::pull_self::Computes(sPlayerbotAIConfig.grindPullToSelf) || HasRealPlayerMaster() || bot->InBattleGround())\n        return;\n    if (pullSelfEpisode.open)" "    if (pullSelfEpisode.open)")
probe("dropped uncounted" ai_cpp "            (dead ? d.droppedDead : d.droppedNoEngage).fetch_add(1, std::memory_order_relaxed);\n" "")
probe("stale death snapshot" ai_cpp "    else if (ai::death_adds::Fresh(deathAdds, nowMs) && deathAdds.attackers" "    else if (deathAdds.taken && deathAdds.attackers")
probe("report order" mgr_cpp "    ReportSafePull();" "    ReportSafePullX();")
probe("scan outside the trace" choose_cpp "            ai->OpenPullSelfEpisode();\n" "            ai->OpenPullSelfEpisode();\n            ai->PullSelfNeighbours(grindTarget);\n")
probe("trace gated on the switch" choose_cpp "                    uint32 const near = ai->PullSelfNeighbours(grindTarget, &nearest);" "                    uint32 const near = sPlayerbotAIConfig.grindPullToSelf) ? ai->PullSelfNeighbours(grindTarget, &nearest) : 0;")

message(STATUS "pull_self source contract passed (${probes} negative probes)")
