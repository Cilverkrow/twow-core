# twow-repo#333 Berufe F1 GrantFollowRanks (follow ranks). AiPlayerbot.ProfessionTraining.GrantFollowRanks (code and dist
# default 0 = off; 1 all, 2 cohort B, 3 cohort A; a new A/B lever, so an unknown value is OFF, unlike GrantOnInit): a persistent
# roster bot that has a planned primary learns its next follow rank (Journeyman, Expert, Artisan) once the core trainer state
# is GREEN (skill value reached, previous rank held, trainer row reqlevel met), without a trainer visit, the way
# TrainerAction::Learn does (learnSpell of the taught spell, no cast); the cost follows ProfessionTraining.FreeForPersistentRoster
# as at the trainer (free, else the trainer spellcost from the bot's money; too little money = no grant). The rule behaviour is
# tested in t/profession_grant_policy_tests.cpp; this contract pins the switch (dist key + BEHAVIOUR CHANGE note, member, read
# with > 3 = 0 and its error line, sorted [ConfigEcho] entry), the wiring (both calls directly after the GrantOnInit calls), the
# grant (mode first, guards, GREEN gate, cost rule, money check before the charge, learn path, no direct skill write) and the
# rank table (both trainer lists, primary reqskill with reqskillvalue > 0, taught spell with a step / skill effect, strictest row, resolver).

# cmake 3.x script mode (Debian trixie builder / CI): policies as in the host cmake 4.x.
cmake_policy(VERSION 3.16)

function(read_source path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "#333 GrantFollowRanks: missing ${description}: ${needle}")
  endif()
endfunction()

function(forbid_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(NOT offset EQUAL -1)
    message(FATAL_ERROR "#333 GrantFollowRanks: forbidden ${description}: ${needle}")
  endif()
endfunction()

function(require_order text first second description)
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    message(FATAL_ERROR "#333 GrantFollowRanks: order ${description}: '${first}' must come before '${second}'")
  endif()
endfunction()

function(between text first second out_var)
  string(FIND "${text}" "${first}" a)
  if(a EQUAL -1)
    message(FATAL_ERROR "#333 GrantFollowRanks: region not found: '${first}'")
  endif()
  string(SUBSTRING "${text}" ${a} -1 rest)
  string(FIND "${rest}" "${second}" b)
  if(b EQUAL -1)
    message(FATAL_ERROR "#333 GrantFollowRanks: region end not found after '${first}': '${second}'")
  endif()
  string(SUBSTRING "${rest}" 0 ${b} region)
  set(${out_var} "${region}" PARENT_SCOPE)
endfunction()

read_source("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_source("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_source("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" dist)
read_source("${PB_SOURCE_DIR}/RandomPlayerbotMgr.cpp" mgr)
read_source("${PB_SOURCE_DIR}/RandomPlayerbotMgr.h" mgr_h)
read_source("${PB_SOURCE_DIR}/ProfessionGrantPolicy.h" policy)

# 0. The switch: default 0 (a new lever), modes 0..3, unknown = 0 with an error line, sorted [ConfigEcho] entry.
require_text("${dist}" "\nAiPlayerbot.ProfessionTraining.GrantFollowRanks = 0\n" "dist key, default 0")
forbid_text("${dist}" "\nAiPlayerbot.ProfessionTraining.GrantFollowRanks = 1\n" "dist key default 1 before a frozen-PREREG ADOPT")
require_text("${dist}" "# BEHAVIOUR CHANGE when on:" "dist BEHAVIOUR CHANGE note")
require_text("${dist}" "Any other value acts like 0 (with an error line).\nAiPlayerbot.ProfessionTraining.GrantFollowRanks = 0\n" "dist unknown = 0")
require_order("${dist}" "\nAiPlayerbot.ProfessionTraining.GrantOnInit = " "\nAiPlayerbot.ProfessionTraining.GrantFollowRanks = 0\n" "dist block after the GrantOnInit block")
require_text("${config_h}" "uint32 professionTrainingGrantFollowRanks = 0;" "config member, default 0")
require_text("${config_cpp}" "professionTrainingGrantFollowRanks = config.GetIntDefault(\"AiPlayerbot.ProfessionTraining.GrantFollowRanks\", 0);\n    if (professionTrainingGrantFollowRanks > 3)\n    {\n        sLog.outError(\"[ProfessionGrant] config key=GrantFollowRanks value=%u result=off (0 off, 1 all, 2 cohort B, 3 cohort A)\", professionTrainingGrantFollowRanks);\n        professionTrainingGrantFollowRanks = 0;\n    }" "config read, > 3 = 0 (off) with the error line")
require_text("${config_cpp}" "            {\"ProfessionTraining.FreeForPersistentRoster\", Value(professionTrainingFreeForPersistentRoster)},\n            {\"ProfessionTraining.GrantFollowRanks\", Value(professionTrainingGrantFollowRanks)},\n            {\"ProfessionTraining.GrantOnInit\", Value(professionTrainingGrantOnInit)}," "parsed mode in [ConfigEcho], sorted between its neighbours")

# 1. Login: directly after the GrantOnInit call, inside the roster branch (the regions of the GrantOnInit contract).
between("${mgr}" "void RandomPlayerbotMgr::OnBotLoginInternal(Player * const bot)" "void RandomPlayerbotMgr::ProvisionPersistentRosterStarterOutfit(" login)
require_order("${login}" "if (IsPersistentRosterMember(bot->GetGUIDLow()))" "GrantPersistentRosterFollowRanks(bot, true);" "follow ranks in the roster branch")
require_order("${login}" "GrantPersistentRosterProfessions(bot, true);" "GrantPersistentRosterFollowRanks(bot, true);" "follow ranks after the apprentice grant")
require_text("${login}" "        GrantPersistentRosterProfessions(bot, true);\n        // twow-repo#333 F1 GrantFollowRanks: after the apprentice grant (a follow rank needs the skill).\n        GrantPersistentRosterFollowRanks(bot, true);\n    }" "login call directly after the GrantOnInit call")

# 2. Periodic roster check: in ProcessBot(uint32), directly after the GrantOnInit tick call.
between("${mgr}" "bool RandomPlayerbotMgr::ProcessBot(uint32 bot)" "bool RandomPlayerbotMgr::ProcessBot(Player* player)" process)
require_order("${process}" "persistentRoster->RecordOnline(bot);" "GrantPersistentRosterFollowRanks(player, false);" "tick check after RecordOnline")
require_order("${process}" "GrantPersistentRosterProfessions(player, false);" "GrantPersistentRosterFollowRanks(player, false);" "tick check after the apprentice tick check")
require_text("${process}" "        GrantPersistentRosterProfessions(player, false);\n        // twow-repo#333 F1 GrantFollowRanks: a follow rank whose skill value is reached; off this returns after the mode check.\n        GrantPersistentRosterFollowRanks(player, false);\n    }" "tick call directly after the GrantOnInit tick call")
require_text("${mgr_h}" "void GrantPersistentRosterFollowRanks(Player* bot, bool login);" "declaration")
require_order("${mgr_h}" "void GrantPersistentRosterProfessions(Player* bot, bool login);" "void GrantPersistentRosterFollowRanks(Player* bot, bool login);" "declared next to GrantPersistentRosterProfessions")
require_text("${mgr_h}" "std::set<std::tuple<uint32, uint32, uint32>> followRankFinal;" "learn_failed set")
require_text("${mgr_h}" "std::set<std::tuple<uint32, uint32, uint32>> followRankExpensiveLogged;" "too_expensive log set")

# 3. The grant: the mode check is the first statement (off = no other work), the GrantOnInit guards, GREEN gate, cost rule,
#    money check before the charge, the learn path of TrainerAction::Learn, HasSpell afterwards, one rank per skill and check.
between("${mgr}" "void RandomPlayerbotMgr::GrantPersistentRosterFollowRanks(Player* bot, bool login)\n{" "\n}\n" grant)
require_text("${grant}" "(Player* bot, bool login)\n{\n    if (!bot || !ai::profession_grant::FollowRanksApplies(sPlayerbotAIConfig.professionTrainingGrantFollowRanks, bot->GetGUIDLow()))\n        return;\n\n" "mode gate as the first statement, negated: an inactive mode returns at once")
require_order("${grant}" "FollowRanksApplies(sPlayerbotAIConfig.professionTrainingGrantFollowRanks" "GetProfessionPair(guid)" "mode before any work")
require_order("${grant}" "FollowRanksApplies(sPlayerbotAIConfig.professionTrainingGrantFollowRanks" "auto const& table = FollowRankTable();" "key 0: the rank table is never built")
require_text("${grant}" "if (!plan || !IsPersistentRosterMember(guid))\n        return;" "persistent roster members with a valid pair only")
require_text("${grant}" "if (bot->InBattleGround() || bot->GetLevel() < sPlayerbotAIConfig.professionTrainingStartLevel)\n        return;" "no grant in a battleground or below StartLevel")
require_text("${grant}" "for (uint32 const skill : { plan->first, plan->second })" "only the two planned primaries")
require_text("${grant}" "if (!bot->HasSkill(skill))\n            continue;" "only a skill the bot already has")
require_text("${grant}" "if (rank.ambiguous || followRankFinal.count(key))\n                continue;" "ambiguous and learn_failed ranks skipped")
require_text("${grant}" "if (bot->GetTrainerSpellState(&tSpell, tSpell.reqLevel) != TRAINER_SPELL_GREEN)\n                continue;" "core GREEN state check, others skipped silently")
require_order("${grant}" "!= TRAINER_SPELL_GREEN" "bot->ModifyMoney(" "GREEN gate before the charge")
require_text("${grant}" "bool const freeTraining = sPlayerbotAIConfig.professionTrainingFreeForPersistentRoster ||\n                sPlayerbotAIConfig.autoTrainSpells == \"free\" || (botAi && botAi->HasCheat(BotCheatMask::gold));" "cost rule of TrainerAction::Learn (FreeForPersistentRoster, AutoTrainSpells free, gold cheat)")
require_text("${grant}" "uint32 const cost = freeTraining ? 0 : tSpell.spellCost;" "trainer row spellcost, no discount")
require_text("${grant}" "if (!freeTraining && bot->GetMoney() < cost)\n                result = FollowResult::TooExpensive;" "too little money: no grant")
require_order("${grant}" "bot->GetMoney() < cost" "bot->ModifyMoney(-int32(cost));" "money check before the charge")
require_order("${grant}" "bot->ModifyMoney(-int32(cost));" "bot->learnSpell(" "charge before the learn, as TrainerAction::Learn")
require_text("${grant}" "if (proto->Effect[j] == SPELL_EFFECT_LEARN_SPELL)\n                        bot->learnSpell(proto->EffectTriggerSpell[j], false);" "learn path of TrainerAction::Learn")
require_text("${grant}" "if (proto->Effect[j] == SPELL_EFFECT_LEARN_SPELL && !bot->HasSpell(proto->EffectTriggerSpell[j]))\n                        result = FollowResult::LearnFailed;" "every taught spell held afterwards, else learn_failed")
require_text("${grant}" "if (result == FollowResult::LearnFailed)\n                followRankFinal.insert(key);\n            else if (result == FollowResult::TooExpensive)\n                log = followRankExpensiveLogged.insert(key).second;" "learn_failed final, too_expensive logged once per login")
require_text("${grant}" "\"[ProfessionGrant] rank guid=%u level=%u pair=%u skill=%u spell=%u req=%u source=%s result=%s value=%u max=%u cost=%u free=%u\"" "the rank line")
require_text("${grant}" "break;   // at most one rank per skill per check" "one rank per skill per check")
require_text("${grant}" "for (auto it = followRankFinal.lower_bound(std::make_tuple(guid, 0u, 0u)); it != followRankFinal.end() && std::get<0>(*it) == guid;)\n            it = followRankFinal.erase(it);" "login clears this bot's learn_failed ranks")
require_text("${grant}" "for (auto it = followRankExpensiveLogged.lower_bound(std::make_tuple(guid, 0u, 0u)); it != followRankExpensiveLogged.end() && std::get<0>(*it) == guid;)\n            it = followRankExpensiveLogged.erase(it);" "login clears this bot's too_expensive log marks")
forbid_text("${grant}" "SetSkill(" "direct skill write in the grant")
forbid_text("${grant}" "CastSpell" "cast in the grant (the trainer path learns, it does not cast)")
forbid_text("${grant}" "SetMoney(" "money set in the grant (only ModifyMoney of the cost)")
forbid_text("${grant}" "StoreNewItem" "items in the follow-rank grant (tools stay with GrantOnInit)")

# 4. The rank table: every tradeskill trainer, both lists, primary reqskill with reqskillvalue > 0, a taught spell at effect 0
#    with a SKILL_STEP or SKILL effect for that reqskill, strictest row per (skill, req, spell), the policy resolver, one table line.
between("${mgr}" "std::map<uint32, std::vector<FollowRankEntry>> const& FollowRankTable()" "void RandomPlayerbotMgr::GrantPersistentRosterFollowRanks(" table)
require_text("${table}" "info->TrainerType != TRAINER_TYPE_TRADESKILLS" "only tradeskill trainers")
require_text("${table}" "collect(sObjectMgr.GetNpcTrainerSpells(info->Entry));" "npc_trainer list")
require_text("${table}" "collect(sObjectMgr.GetNpcTrainerTemplateSpells(info->TrainerTemplateId));" "npc_trainer_template list")
require_text("${table}" "if (!ai::profession_grant::IsPrimary(tSpell.reqSkill) || tSpell.reqSkillValue == 0)\n                    continue;" "reqSkill a primary and reqSkillValue > 0")
require_text("${table}" "if (!proto || proto->Effect[0] != SPELL_EFFECT_LEARN_SPELL || !proto->EffectTriggerSpell[0] ||\n                    !sServerFacade.LookupSpellInfo(proto->EffectTriggerSpell[0]))\n                    continue;" "effect 0 teaches an existing spell (the core state check dereferences it)")
require_text("${table}" "SpellEntry const* taught = sServerFacade.LookupSpellInfo(proto->EffectTriggerSpell[0]);" "marker read on the taught spell (effect 0)")
require_text("${table}" "if ((taught->Effect[j] == SPELL_EFFECT_SKILL_STEP || taught->Effect[j] == SPELL_EFFECT_SKILL) &&\n                        uint32(taught->EffectMiscValue[j]) == tSpell.reqSkill)\n                        raisesSkill = true;" "taught spell steps or trains the row's reqSkill")
require_text("${table}" "if (!raisesSkill)\n                    continue;" "rows whose taught spell raises no skill skipped")
forbid_text("${table}" "proto->Effect[j] == SPELL_EFFECT_SKILL_STEP" "SKILL_STEP read on the teaching spell (the core marks the taught spell; OB-10 ccc554d7)")
require_text("${table}" "if (!inserted && (tSpell.reqLevel > row->second.reqLevel ||" "strictest trainer row (max reqLevel)")
require_text("${table}" "ai::profession_grant::ResolveFollowRanks(candidates)" "resolver")
require_text("${table}" "\"[ProfessionGrant] rank-table ranks=%u ambiguous=%u%s\"" "table line")
require_text("${table}" "summary << ' ' << key.first << ':' << key.second << '=';" "table line keys <skill>:<req>=")
require_text("${table}" "summary << spell << \"@L\" << entry.spell.reqLevel;" "strictest row level in the table line")

# 5. Policy: unknown follow mode = off; the resolver drops non-primaries, spell 0 and reqSkillValue 0; distinct spells = ambiguous.
require_text("${policy}" "return mode > cohort::ModeOnlyA ? cohort::ModeOff : mode;" "unknown follow mode = off")
require_text("${policy}" "return cohort::Applies(ClampFollowMode(mode), guidLow);" "follow cohort rule")
require_text("${policy}" "if (!IsPrimary(row.skill) || !row.spell || !row.reqSkillValue)\n            continue;" "resolver filter")
require_text("${policy}" "else if (it->second != row.spell)\n            it->second = kAmbiguous;" "resolver ambiguity")
require_text("${policy}" "case FollowResult::TooExpensive: return \"too_expensive\";" "too_expensive text")
# GrantOnInit keeps its own unknown-mode rule (default 1).
require_text("${policy}" "return mode > cohort::ModeOnlyA ? cohort::ModeAll : mode;" "GrantOnInit unknown mode unchanged")
