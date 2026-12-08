cmake_policy(VERSION 3.16)
# V2 guild model (twow-repo#548, design note v1 section 7 step 3, G1/G4; spec V2-OBS-SPEC-20261208 PR A). Two RosterGuild keys, both default
# 0 = byte for byte the old behaviour:
#   AiPlayerbot.RosterGuild.MaxGuilds (uint32, 0 = no cap): the faction target is min(ceil(roster / BotsPerGuild), MaxGuilds),
#     computed at one site (RecountRosterGuilds) that every gate reads through fs.target;
#   AiPlayerbot.RosterGuild.MercTrace (bool, 0 = off): "[RosterGuild] event=mercs" per faction, only with BotsPerGuild > 0, on change
#     and again at the first recount at least 3600 s after the faction's last line; exclusive reasons in a pure helper
#     (RosterGuildRolePolicy.h CountMerc); quota / plan read this recount's deal, none / rejected never read state.assigned.
# Pins: the pure cap and merc rules, the single cap site, the line format, the change/hourly gate, the switch defaults (code,
# member without in-class default, dist), no [ConfigEcho] entry, the trace after the deal. Negative probes on string copies at
# the end.

if(NOT DEFINED PB_SOURCE_DIR)
  message(FATAL_ERROR "roster guild mercs/max guilds: PB_SOURCE_DIR is required")
endif()

function(read_file path out_var)
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(between text first second out_var)
  string(FIND "${text}" "${first}" a)
  if(a EQUAL -1)
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${text}" ${a} -1 rest)
  string(FIND "${rest}" "${second}" b)
  if(b EQUAL -1)
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${rest}" 0 ${b} region)
  set(${out_var} "${region}" PARENT_SCOPE)
endfunction()

read_file("${PB_SOURCE_DIR}/RosterGuildPolicy.h" policy)
read_file("${PB_SOURCE_DIR}/RosterGuildRolePolicy.h" role_policy)
read_file("${PB_SOURCE_DIR}/strategy/actions/GuildCreateActions.cpp" create)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.h" config_h)
read_file("${PB_SOURCE_DIR}/PlayerbotAIConfig.cpp" config_cpp)
read_file("${PB_SOURCE_DIR}/aiplayerbot.conf.dist.in" conf_dist)
read_file("${PB_SOURCE_DIR}/strategy/actions/PetitionSignAction.cpp" sign)
read_file("${PB_SOURCE_DIR}/strategy/actions/GuildAcceptAction.cpp" accept)
read_file("${PB_SOURCE_DIR}/strategy/actions/GuildManagementActions.cpp" manage)
read_file("${PB_SOURCE_DIR}/strategy/triggers/GuildTriggers.cpp" triggers)
read_file("${PB_SOURCE_DIR}/strategy/values/GuildValues.cpp" values)

# Functions, not macros: a macro re-parses its arguments, and source text with quotes and backslashes would break it. Each helper
# sets r in the caller (check_all) only when r is still empty, so the first failure wins.
function(need text needle what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    set(r "missing ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(never text needle what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    set(r "forbidden ${what}: ${needle}" PARENT_SCOPE)
  endif()
endfunction()

function(order text first second what)
  if(r)
    return()
  endif()
  string(FIND "${text}" "${first}" a)
  string(FIND "${text}" "${second}" b)
  if(a EQUAL -1 OR b EQUAL -1 OR NOT a LESS b)
    set(r "order: ${what}" PARENT_SCOPE)
  endif()
endfunction()

function(count text needle expected what)
  if(r)
    return()
  endif()
  string(LENGTH "${needle}" len)
  set(n 0)
  string(FIND "${text}" "${needle}" at)
  while(NOT at EQUAL -1)
    math(EXPR n "${n} + 1")
    math(EXPR at "${at} + ${len}")
    string(SUBSTRING "${text}" ${at} -1 text)
    string(FIND "${text}" "${needle}" at)
  endwhile()
  if(NOT n EQUAL expected)
    set(r "${what}: expected ${expected} of '${needle}', found ${n}" PARENT_SCOPE)
  endif()
endfunction()

# Returns the first failure in out ("" = all checks passed).
function(check_all policy role_policy create config_h config_cpp conf_dist sign accept manage triggers values out)
  set(r "")

  # 1. Pure cap: 0 = no cap, never above the cap.
  need("${policy}" "inline std::uint32_t CapGuilds(std::uint32_t target, std::uint32_t maxGuilds)\n{\n    return maxGuilds && target > maxGuilds ? maxGuilds : target;\n}" "CapGuilds (0 = no cap)")

  # 2. The single cap site: the pinned TargetGuilds call wrapped (roster_guild_source_contract), one read of the key, in the recount.
  between("${create}" "void RecountRosterGuilds(RosterGuildState& state, time_t now)" "RosterGuildFaction& FreshRosterGuildFaction(" recount)
  if(NOT r AND recount STREQUAL "")
    set(r "RecountRosterGuilds region not found")
  endif()
  need("${recount}" "            fs.target = roster_guild::CapGuilds(roster_guild::TargetGuilds(roster[f], sPlayerbotAIConfig.rosterGuildBotsPerGuild), sPlayerbotAIConfig.rosterGuildMaxGuilds);\n" "the cap at the target site")
  count("${create}" "rosterGuildMaxGuilds" 1 "one MaxGuilds read in GuildCreateActions.cpp")
  count("${create}" "roster_guild::CapGuilds(" 1 "one cap call")
  count("${create}" "fs.target =" 1 "one target assignment")
  foreach(src sign accept manage triggers values)
    count("${${src}}" "rosterGuildMaxGuilds" 0 "no MaxGuilds read in ${src}")
    count("${${src}}" "rosterGuildMercTrace" 0 "no MercTrace read in ${src}")
  endforeach()

  # 3. Keys: plain reads (config_key_usage sees them), default 0, members without in-class default, documented 0, no echo.
  need("${config_cpp}" "\n    rosterGuildMaxGuilds = config.GetIntDefault(\"AiPlayerbot.RosterGuild.MaxGuilds\", 0);\n" "MaxGuilds read, default 0")
  need("${config_cpp}" "\n    rosterGuildMercTrace = config.GetBoolDefault(\"AiPlayerbot.RosterGuild.MercTrace\", false);\n" "MercTrace read, default off")
  order("${config_cpp}" "\"AiPlayerbot.RosterGuild.BotsPerGuild\"" "\"AiPlayerbot.RosterGuild.MaxGuilds\"" "MaxGuilds loaded after BotsPerGuild")
  order("${config_cpp}" "\"AiPlayerbot.RosterGuild.SnapshotSeconds\"" "\"AiPlayerbot.RosterGuild.MercTrace\"" "MercTrace loaded after SnapshotSeconds")
  need("${config_h}" "\n    uint32 rosterGuildMaxGuilds;\n" "member MaxGuilds")
  need("${config_h}" "\n    bool rosterGuildMercTrace;\n" "member MercTrace")
  never("${config_h}" "rosterGuildMaxGuilds =" "in-class default of MaxGuilds (counts as a read for config_key_usage)")
  never("${config_h}" "rosterGuildMercTrace =" "in-class default of MercTrace (counts as a read for config_key_usage)")
  never("${config_cpp}" "{\"RosterGuild.MaxGuilds\"" "[ConfigEcho] entry (would break rotation_arcane_power_mana_guard:96)")
  never("${config_cpp}" "{\"RosterGuild.MercTrace\"" "[ConfigEcho] entry (would break rotation_arcane_power_mana_guard:96)")
  need("${conf_dist}" "\nAiPlayerbot.RosterGuild.MaxGuilds = 0\n" "dist MaxGuilds = 0")
  need("${conf_dist}" "\nAiPlayerbot.RosterGuild.MercTrace = 0\n" "dist MercTrace = 0")
  count("${conf_dist}" "AiPlayerbot.RosterGuild.MaxGuilds = " 1 "one dist line MaxGuilds")
  count("${conf_dist}" "AiPlayerbot.RosterGuild.MercTrace = " 1 "one dist line MercTrace")
  order("${conf_dist}" "\nAiPlayerbot.RosterGuild.SnapshotSeconds = 60\n" "\nAiPlayerbot.RosterGuild.MaxGuilds = 0\n" "dist MaxGuilds after SnapshotSeconds")
  order("${conf_dist}" "\nAiPlayerbot.RosterGuild.MaxGuilds = 0\n" "\nAiPlayerbot.RosterGuild.MercTrace = 0\n" "dist MercTrace after MaxGuilds")
  need("${conf_dist}" "free=<n> poached=<n>\". mercs = roster bots of the faction" "dist: the line format")
  need("${conf_dist}" "the counts are a state carried forward from the\n# last line, not something to sum over lines." "dist: carried-forward state")

  # 4. Pure merc rules: exclusive reasons in order, poached outside mercs, the change / hourly gate.
  need("${role_policy}" "    ++counts.roster;\n    if (guild)\n    {\n        if (!rosterGuild)\n            ++counts.poached;\n        return;\n    }\n    ++counts.mercs;\n" "guilded bots: poached only outside roster guilds, never mercs")
  need("${role_policy}" "    if (level < joinMinLevel)\n        ++counts.belowMinLevel;\n    else if (dealt)\n        ++counts.dealtWaiting;\n    else if (planUnfounded && targetCovered)\n        ++counts.planOverCap;\n    else if (planUnfounded)\n        ++counts.planUnfounded;\n    else\n        ++counts.freeBots;\n" "reasons in order below_min_level, dealt_waiting, plan_over_cap, plan_unfounded, free")
  need("${role_policy}" "inline bool TargetCovered(std::uint32_t target, std::uint32_t guilds)\n{\n    return target <= guilds;\n}" "over the cap = target at most the existing guilds")
  need("${role_policy}" "constexpr std::time_t MercTraceRepeatSeconds = 3600;" "hourly re-emit")
  need("${role_policy}" "    return changed || now - lastLine >= MercTraceRepeatSeconds;\n" "on change or an hour after the last line")
  need("${role_policy}" "        case MercMode::Quota: return \"quota\";\n        case MercMode::Plan: return \"plan\";\n        case MercMode::None: return \"none\";\n        case MercMode::Rejected: return \"rejected\";\n" "mode names")
  never("${role_policy}" "#include \"" "game include in the pure policy")

  # 5. The trace: one line site with the spec format, the gate per faction, state.assigned only on the dealt path.
  between("${create}" "    void TraceRosterGuildMercs(" "    // Caller holds state.lock.\n    void RecountRosterGuilds(" trace)
  if(NOT r AND trace STREQUAL "")
    set(r "TraceRosterGuildMercs region not found")
  endif()
  count("${create}" "\"[RosterGuild] event=mercs " 1 "one event=mercs line site")
  need("${trace}" "sLog.outBasic(\"[RosterGuild] event=mercs faction=%s mode=%s roster=%u mercs=%u below_min_level=%u dealt_waiting=%u plan_unfounded=%u plan_over_cap=%u free=%u poached=%u\",\n                f == 0 ? \"alliance\" : \"horde\", roster_guild_role::MercModeName(mode), counts.roster, counts.mercs, counts.belowMinLevel,\n                counts.dealtWaiting, counts.planUnfounded, counts.planOverCap, counts.freeBots, counts.poached);" "the event=mercs format and its arguments")
  need("${trace}" "        roster_guild_role::MercMode const mode = !roleFill ? roster_guild_role::MercMode::None :\n            (state.planRejected ? roster_guild_role::MercMode::Rejected :\n            (state.plan.empty() ? roster_guild_role::MercMode::Quota : roster_guild_role::MercMode::Plan));" "mode none / rejected / quota / plan")
  need("${trace}" "bool const changed = counts != state.tracedMercs[f] || mode != state.tracedMercsMode[f];" "change = counts or mode")
  need("${trace}" "            if (!roster_guild_role::MercTraceDue(changed, now, state.mercsTracedAt[f]))\n                continue;" "the change / hourly gate before the line")
  order("${trace}" "if (!roster_guild_role::MercTraceDue(" "sLog.outBasic(" "gate before the line")
  need("${trace}" "state.mercsTracedAt[f] = now;" "time of the last line per faction")
  need("${trace}" "bool const targetCovered = roster_guild_role::TargetCovered(fs.target, fs.ledger.guilds);" "over the cap from the capped target, no second key read")
  count("${trace}" "state.assigned" 1 "state.assigned read once")
  order("${trace}" "if (dealt)" "state.assigned" "state.assigned only on the dealt path")
  order("${trace}" "state.assigned" "uint32 const guild = sGuildMgr.GetPlayerGuildId(member.guid);" "none / rejected path after the dealt path")
  need("${trace}" "uint32 const joinMinLevel = sPlayerbotAIConfig.rosterGuildJoinMinLevel;" "the effective JoinMinLevel (the join gate)")
  never("${trace}" "rosterGuildMinLevel" "founding MinLevel for the merc level reason")
  foreach(forbidden "CharacterDatabase" "PQuery" "shared_mutex" "sObjectMgr.GetPlayer(" "GetGuildById(" "GetGuildByLeader(" "GetBotAI(" "GetMemberSlot(")
    never("${trace}" "${forbidden}" "tick-path hazard in the merc trace")
  endforeach()

  # 6. The recount: one MercTrace read, gated on BotsPerGuild, members from the cache also for MercTrace, trace after the deal.
  need("${recount}" "        bool const mercTrace = sPlayerbotAIConfig.rosterGuildMercTrace && sPlayerbotAIConfig.rosterGuildBotsPerGuild;\n" "MercTrace only with BotsPerGuild > 0")
  count("${create}" "rosterGuildMercTrace" 1 "one MercTrace read in GuildCreateActions.cpp")
  need("${recount}" "            if (roleFill || mercTrace)\n            {" "members collected for MercTrace without role fill")
  need("${recount}" "        if (mercTrace)\n            TraceRosterGuildMercs(state, roleFill, roleMembers, guilds, rosterFaction, now);\n" "the trace behind the switch")
  order("${recount}" "if (roleFill)\n            DealRosterGuildRoles(state, roleMembers, guilds, petitions, rosterFaction);" "TraceRosterGuildMercs(state, roleFill" "trace after the deal")
  order("${recount}" "TraceRosterGuildMercs(state, roleFill" "state.builtAt = now;" "trace inside the recount")
  # Pinned neighbours stay verbatim (roster_guild_role_source_contract check_plan_spec / :195, roster_guild_source_contract :92).
  need("${create}" "if (state.planRejected)\n            return;" "pinned planRejected return of the deal")
  need("${create}" "continue;   // plan guild not founded yet: the bot waits for it" "pinned plan-unfounded comment")
  need("${create}" "[RosterGuild] event=deal faction=%s mode=%s guilds=%u dealt_without_guild=%u unplaced=%u unknown_role=%u plan_rows=%u\"," "event=deal unchanged")
  need("${create}" "[RosterGuild] event=plan faction=%s roster=%u target=%u guilds=%u open_charters=%u free_names=%u\"," "event=plan unchanged")

  set(${out} "${r}" PARENT_SCOPE)
endfunction()

check_all("${policy}" "${role_policy}" "${create}" "${config_h}" "${config_cpp}" "${conf_dist}" "${sign}" "${accept}" "${manage}" "${triggers}" "${values}" result)
if(NOT result STREQUAL "")
  message(FATAL_ERROR "roster guild mercs/max guilds: ${result}")
endif()

# Negative probes: one mutation of a string copy each; the mutant must differ from the original, and check_all must fail on it.
function(probe label target original replacement)
  set(m_policy "${policy}")
  set(m_role_policy "${role_policy}")
  set(m_create "${create}")
  set(m_config_h "${config_h}")
  set(m_config_cpp "${config_cpp}")
  set(m_conf_dist "${conf_dist}")
  string(REPLACE "${original}" "${replacement}" mutant "${${target}}")
  if("${mutant}" STREQUAL "${${target}}")
    message(FATAL_ERROR "roster guild mercs/max guilds: probe '${label}' did not apply (${target}): ${original}")
  endif()
  set(m_${target} "${mutant}")
  check_all("${m_policy}" "${m_role_policy}" "${m_create}" "${m_config_h}" "${m_config_cpp}" "${m_conf_dist}" "${sign}" "${accept}" "${manage}" "${triggers}" "${values}" probe_result)
  if(probe_result STREQUAL "")
    message(FATAL_ERROR "roster guild mercs/max guilds: probe '${label}' was not caught - the check is broken")
  endif()
endfunction()

probe("cap dropped" create
  "roster_guild::CapGuilds(roster_guild::TargetGuilds(roster[f], sPlayerbotAIConfig.rosterGuildBotsPerGuild), sPlayerbotAIConfig.rosterGuildMaxGuilds)"
  "roster_guild::TargetGuilds(roster[f], sPlayerbotAIConfig.rosterGuildBotsPerGuild)")
probe("second cap site" create
  "roster_guild::TryReserveFounding(fs.target, fs.ledger)"
  "roster_guild::TryReserveFounding(roster_guild::CapGuilds(fs.target, sPlayerbotAIConfig.rosterGuildMaxGuilds), fs.ledger)")
probe("cap ignores 0" policy
  "return maxGuilds && target > maxGuilds ? maxGuilds : target;"
  "return target > maxGuilds ? maxGuilds : target;")
probe("MercTrace default on" config_cpp
  "\"AiPlayerbot.RosterGuild.MercTrace\", false)"
  "\"AiPlayerbot.RosterGuild.MercTrace\", true)")
probe("MaxGuilds dist default 6" conf_dist
  "\nAiPlayerbot.RosterGuild.MaxGuilds = 0\n"
  "\nAiPlayerbot.RosterGuild.MaxGuilds = 6\n")
probe("MaxGuilds in-class default" config_h
  "\n    uint32 rosterGuildMaxGuilds;\n"
  "\n    uint32 rosterGuildMaxGuilds = 0;\n")
probe("echo entry" config_cpp
  "\n    rosterGuildMaxGuilds = config.GetIntDefault("
  "\n            {\"RosterGuild.MaxGuilds\", Value(rosterGuildMaxGuilds)},\n    rosterGuildMaxGuilds = config.GetIntDefault(")
probe("format field dropped" create
  " plan_unfounded=%u plan_over_cap=%u free=%u"
  " plan_unfounded=%u free=%u")
probe("hourly re-emit dropped" role_policy
  "    return changed || now - lastLine >= MercTraceRepeatSeconds;\n"
  "    return changed;\n")
probe("daily instead of hourly" role_policy
  "constexpr std::time_t MercTraceRepeatSeconds = 3600;"
  "constexpr std::time_t MercTraceRepeatSeconds = 86400;")
probe("gate bypassed" create
  "if (!roster_guild_role::MercTraceDue(changed, now, state.mercsTracedAt[f]))"
  "if (false)")
probe("level reason after dealt" role_policy
  "    if (level < joinMinLevel)\n        ++counts.belowMinLevel;\n    else if (dealt)\n        ++counts.dealtWaiting;\n"
  "    if (dealt)\n        ++counts.dealtWaiting;\n    else if (level < joinMinLevel)\n        ++counts.belowMinLevel;\n")
probe("poached counted as merc" role_policy
  "            ++counts.poached;\n        return;\n    }\n    ++counts.mercs;\n"
  "            ++counts.poached;\n    }\n    ++counts.mercs;\n")
probe("state.assigned without role fill" create
  "uint32 const guild = sGuildMgr.GetPlayerGuildId(member.guid);"
  "uint32 const guild = state.assigned.count(member.guid) ? 0 : sGuildMgr.GetPlayerGuildId(member.guid);")
probe("MercTrace without BotsPerGuild" create
  "sPlayerbotAIConfig.rosterGuildMercTrace && sPlayerbotAIConfig.rosterGuildBotsPerGuild;"
  "sPlayerbotAIConfig.rosterGuildMercTrace;")
probe("founding MinLevel for the level reason" create
  "uint32 const joinMinLevel = sPlayerbotAIConfig.rosterGuildJoinMinLevel;"
  "uint32 const joinMinLevel = sPlayerbotAIConfig.rosterGuildMinLevel;")
probe("trace call dropped" create
  "        if (mercTrace)\n            TraceRosterGuildMercs(state, roleFill, roleMembers, guilds, rosterFaction, now);\n"
  "")

message(STATUS "ROSTER_GUILD_MERCS_MAX_GUILDS_SOURCE_CONTRACT=PASS")
