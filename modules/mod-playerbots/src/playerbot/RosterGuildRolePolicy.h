#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <cmath>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace ai::roster_guild_role
{
// twow-repo#485 / #518: fill roster guilds by role. The split is configuration
// (AiPlayerbot.RosterGuild.Tanks/Healers/Dps per guild, 0/0/0 = no role quota = the behaviour of
// core#281; the config default is the owner's 7/10/28 of 04.10., active only with BotsPerGuild > 0).
// With a plan file set the server follows the plan for every bot it lists; quota and switches only
// deal the bots the file does not list.
// The deal follows
// OB-40's planner twow-repo PR #519 deploy/roster/plan-360/guild_plan.py: per role (tanks, healers,
// DPS), class by class with the rarest class first, then level band, race and ordinal; members that
// already have a guild keep it (--keep); a new member goes to the open guild with the fewest of its
// class in that role, then the fewest of its role, then the fewest of its level band, then the
// first guild. This deal holds for every role with or without switches, so with the switches off
// the core deals exactly as guild_plan.py. Three switches, default off, only add hard limits
// (assignment v3):
//   HealerClassMin  - healers: class spread, and healer slots stay free for every healer class of
//                     the faction that the guild still lacks (buffs, dispels);
//   TankClassSpread - tanks: class spread, and at most ceil(tanks of the class / guilds) per guild;
//   RareComboSpread - every race x class pair at most ceil(pair count / guilds) per guild, so rare
//                     pairs (dwarf shaman, undead paladin, druids) land in different guilds.
// DPS are dealt class by class as in guild_plan.py. Two owner rules (assignment v3, 04.10.), empty
// (off) in the structs here, set by the config defaults:
//   tankMix   - per tank class a minimum and an optional maximum per guild (owner: 2-3 warriors and one
//               bear, rogue, paladin and shaman tank each, as far as the faction has them); a minimum
//               keeps tank slots free only while the faction still has an unplaced tank of that class;
//   rarePairs - listed race x class pairs (dwarf shaman, dwarf warlock, undead paladin) at most
//               rarePairCap per guild (owner: about 2.5 % per pair, so 1 in a guild of 45).
// Pure code, std only.

enum class Role : std::uint8_t
{
    Unknown = 0,
    Tank = 1,
    Healer = 2,
    Dps = 3,
};

inline char const* RoleName(Role role)
{
    switch (role)
    {
        case Role::Tank: return "TANK";
        case Role::Healer: return "HEALER";
        case Role::Dps: return "DPS";
        case Role::Unknown: break;
    }
    return "UNKNOWN";
}

// The role column of guilds.tsv / the roster plan (TANK, HEALER, DPS).
inline Role ParseRole(std::string const& text)
{
    if (text == "TANK")
        return Role::Tank;
    if (text == "HEALER")
        return Role::Healer;
    if (text == "DPS")
        return Role::Dps;
    return Role::Unknown;
}

// From the bot's own spec (AiFactory::GetPlayerRoles bits: tank 0x01, healer 0x02, dps 0x04). A bot
// without spent talents has no role yet.
inline Role RoleFromBits(std::uint32_t bits, bool hasTalents)
{
    if (!hasTalents)
        return Role::Unknown;
    if (bits & 0x01)
        return Role::Tank;
    if (bits & 0x02)
        return Role::Healer;
    return Role::Dps;
}

struct Quota
{
    std::uint32_t tanks = 0;
    std::uint32_t healers = 0;
    std::uint32_t dps = 0;
};

// 0/0/0 (default) = no role quota. With any value set, a role at 0 gets no slot.
inline bool QuotaActive(Quota const& quota)
{
    return quota.tanks || quota.healers || quota.dps;
}

inline std::uint32_t QuotaFor(Quota const& quota, Role role)
{
    switch (role)
    {
        case Role::Tank: return quota.tanks;
        case Role::Healer: return quota.healers;
        case Role::Dps: return quota.dps;
        case Role::Unknown: break;
    }
    return 0;
}

typedef std::pair<Role, std::uint8_t> RoleClass;
typedef std::pair<std::uint8_t, std::uint8_t> RaceClass;

// Tank class -> (minimum, maximum) per guild; maximum 0 = no cap.
typedef std::map<std::uint8_t, std::pair<std::uint32_t, std::uint32_t>> TankMix;

struct Switches
{
    bool healerClassMin = false;
    bool tankClassSpread = false;
    bool rareComboSpread = false;
    TankMix tankMix;                    // empty = no tank class mix
    std::set<RaceClass> rarePairs;      // (race, class) pairs under rarePairCap
    std::uint32_t rarePairCap = 0;      // 0 = no cap
};

// Role fill only on the roster path (BotsPerGuild > 0, roster bot, no real master) and only with a
// quota or a plan file set (a set but rejected plan file too: fail-closed, see ParsePlan); otherwise
// everything stays as in core#281.
inline bool UsesRoleFill(bool rosterPath, Quota const& quota, bool planSet)
{
    return rosterPath && (QuotaActive(quota) || planSet);
}

struct Member
{
    std::uint32_t guid = 0;
    std::uint32_t ordinal = 0;     // plan ordinal, else the guid (deterministic tie-break)
    std::uint8_t cls = 0;
    std::uint8_t race = 0;
    std::uint32_t level = 1;
    Role role = Role::Unknown;
    std::uint32_t guild = 0;       // 0 = no guild
};

// 5-level bands as guild_plan.py: (level - 1) // 5.
inline std::uint32_t Band(std::uint32_t level)
{
    return level ? (level - 1) / 5 : 0;
}

// ceil(total / guilds): the most of one kind a guild takes when the kind is spread.
inline std::uint32_t SpreadCap(std::uint32_t total, std::uint32_t guilds)
{
    return guilds ? (total + guilds - 1) / guilds : total;
}

// Counts of one guild or one charter.
struct GuildCounts
{
    std::map<Role, std::uint32_t> role;
    std::map<RoleClass, std::uint32_t> roleClass;
    std::map<RaceClass, std::uint32_t> combo;
    std::map<std::pair<Role, std::uint32_t>, std::uint32_t> roleBand;

    std::uint32_t Get(Role r) const { auto it = role.find(r); return it == role.end() ? 0 : it->second; }
    std::uint32_t Get(RoleClass const& k) const { auto it = roleClass.find(k); return it == roleClass.end() ? 0 : it->second; }
    std::uint32_t GetCombo(RaceClass const& k) const { auto it = combo.find(k); return it == combo.end() ? 0 : it->second; }
    std::uint32_t GetBand(Role r, std::uint32_t band) const { auto it = roleBand.find(std::make_pair(r, band)); return it == roleBand.end() ? 0 : it->second; }
};

inline void AddToCounts(GuildCounts& counts, Member const& member)
{
    if (member.role == Role::Unknown)
        return;
    ++counts.role[member.role];
    ++counts.roleClass[RoleClass(member.role, member.cls)];
    ++counts.combo[RaceClass(member.race, member.cls)];
    ++counts.roleBand[std::make_pair(member.role, Band(member.level))];
}

// Faction totals the spread rules need.
struct FactionStats
{
    std::uint32_t guilds = 0;                                   // guild target of the faction
    std::map<RoleClass, std::uint32_t> roleClass;               // all members with a known role
    std::map<RaceClass, std::uint32_t> combo;
    std::map<std::uint8_t, std::uint32_t> unplacedHealers;      // healers without a guild, by class
    std::map<std::uint8_t, std::uint32_t> unplacedTanks;        // tanks without a guild, by class

    std::uint32_t Get(RoleClass const& k) const { auto it = roleClass.find(k); return it == roleClass.end() ? 0 : it->second; }
    std::uint32_t GetCombo(RaceClass const& k) const { auto it = combo.find(k); return it == combo.end() ? 0 : it->second; }
};

inline FactionStats MakeStats(std::vector<Member> const& members, std::uint32_t guilds)
{
    FactionStats stats;
    stats.guilds = guilds;
    for (Member const& member : members)
    {
        if (member.role == Role::Unknown)
            continue;
        ++stats.roleClass[RoleClass(member.role, member.cls)];
        ++stats.combo[RaceClass(member.race, member.cls)];
        if (member.role == Role::Healer && !member.guild)
            ++stats.unplacedHealers[member.cls];
        if (member.role == Role::Tank && !member.guild)
            ++stats.unplacedTanks[member.cls];
    }
    return stats;
}

// V2 guild model (twow-repo#548, design G4; AiPlayerbot.RosterGuild.MercTrace, default 0): why the roster bots of a faction
// have no guild ("mercenaries"). Every roster bot without a guild counts once, in the first reason that holds:
//   belowMinLevel - level below the effective RosterGuild.JoinMinLevel (0 = no level reason); the level is the player
//                   cache's, which lags up to one save interval;
//   dealtWaiting  - dealt to a guild by the plan or the quota deal, waiting for the invite;
//   planOverCap   - a plan row whose plan guild has no guild and cannot get one: the faction target is at most the
//                   existing guilds;
//   planUnfounded - a plan row whose plan guild has no guild yet;
//   freeBots      - the rest: real mercenaries, unknown-role or no-slot bots of the quota deal, unguilded holders of a
//                   player's charter, and every bot when nothing is dealt (role fill off, or a rejected plan).
// mercs = belowMinLevel + dealtWaiting + planOverCap + planUnfounded + freeBots. poached is not part of mercs: a roster
// bot in a guild whose leader is not a roster bot (the "bot guild" rule of the poach check; rare legacy guilds led by a
// non-roster random bot count too). roster: every roster bot counted.
struct MercCounts
{
    std::uint32_t roster = 0;
    std::uint32_t mercs = 0;
    std::uint32_t belowMinLevel = 0;
    std::uint32_t dealtWaiting = 0;
    std::uint32_t planUnfounded = 0;
    std::uint32_t planOverCap = 0;
    std::uint32_t freeBots = 0;
    std::uint32_t poached = 0;
};

inline bool operator==(MercCounts const& a, MercCounts const& b)
{
    return std::tie(a.roster, a.mercs, a.belowMinLevel, a.dealtWaiting, a.planUnfounded, a.planOverCap, a.freeBots, a.poached) ==
        std::tie(b.roster, b.mercs, b.belowMinLevel, b.dealtWaiting, b.planUnfounded, b.planOverCap, b.freeBots, b.poached);
}

inline bool operator!=(MercCounts const& a, MercCounts const& b)
{
    return !(a == b);
}

// The faction cannot found another guild: its target is at most its existing guilds (RosterGuild.MaxGuilds can do that).
inline bool TargetCovered(std::uint32_t target, std::uint32_t guilds)
{
    return target <= guilds;
}

// One roster bot. guild: its guild (0 = none); rosterGuild: that guild's leader is a roster bot; dealt: dealt by the plan
// or the quota deal; planUnfounded: a plan row whose plan guild has no guild; targetCovered: see TargetCovered.
inline void CountMerc(MercCounts& counts, std::uint32_t guild, bool rosterGuild, std::uint32_t level, std::uint32_t joinMinLevel,
    bool dealt, bool planUnfounded, bool targetCovered)
{
    ++counts.roster;
    if (guild)
    {
        if (!rosterGuild)
            ++counts.poached;
        return;
    }
    ++counts.mercs;
    if (level < joinMinLevel)
        ++counts.belowMinLevel;
    else if (dealt)
        ++counts.dealtWaiting;
    else if (planUnfounded && targetCovered)
        ++counts.planOverCap;
    else if (planUnfounded)
        ++counts.planUnfounded;
    else
        ++counts.freeBots;
}

// mode= of the line: quota / plan (the role deal of the recount), none (role fill off: nothing is dealt), rejected (the
// plan file is rejected: nothing is dealt, the dealt and plan reasons are not known and land in free).
enum class MercMode : std::uint8_t
{
    Quota = 0,
    Plan = 1,
    None = 2,
    Rejected = 3,
};

inline char const* MercModeName(MercMode mode)
{
    switch (mode)
    {
        case MercMode::Quota: return "quota";
        case MercMode::Plan: return "plan";
        case MercMode::None: return "none";
        case MercMode::Rejected: return "rejected";
    }
    return "none";
}

// The line is a state carried forward, not something to sum over lines: written on a change, and again at the first
// recount at least MercTraceRepeatSeconds after the faction's last line, so every readout window has a recent value.
constexpr std::time_t MercTraceRepeatSeconds = 3600;

inline bool MercTraceDue(bool changed, std::time_t now, std::time_t lastLine)
{
    return changed || now - lastLine >= MercTraceRepeatSeconds;
}

// Tank slots the guild keeps free for the other mix classes still below their minimum, as far as the
// faction still has unplaced tanks of that class (owner: "soweit die Fraktion sie hat").
inline std::uint32_t MissingTankMix(GuildCounts const& counts, FactionStats const& stats, TankMix const& mix, std::uint8_t cls)
{
    std::uint32_t missing = 0;
    for (auto const& item : mix)
    {
        if (item.first == cls)
            continue;
        std::uint32_t const have = counts.Get(RoleClass(Role::Tank, item.first));
        if (have >= item.second.first)
            continue;
        auto const unplaced = stats.unplacedTanks.find(item.first);
        if (unplaced == stats.unplacedTanks.end())
            continue;
        missing += std::min(item.second.first - have, unplaced->second);
    }
    return missing;
}

// Healer classes of the faction (any healer of the class in the roster) the guild has none of,
// other than cls, and that still have a healer without a guild.
inline std::uint32_t MissingHealerClasses(GuildCounts const& counts, FactionStats const& stats, std::uint8_t cls)
{
    std::uint32_t missing = 0;
    for (auto const& item : stats.unplacedHealers)
        if (item.first != cls && item.second && !counts.Get(RoleClass(Role::Healer, item.first)))
            ++missing;
    return missing;
}

enum class Fit
{
    Ok,
    UnknownRole,
    RoleFull,
    HealerClassReserved,
    TankClassSpread,
    RareComboSpread,
    TankClassMix,
    RarePairCap,
};

inline char const* FitName(Fit fit)
{
    switch (fit)
    {
        case Fit::Ok: return "ok";
        case Fit::UnknownRole: return "unknown_role";
        case Fit::RoleFull: return "role_full";
        case Fit::HealerClassReserved: return "healer_class_reserved";
        case Fit::TankClassSpread: return "tank_class_spread";
        case Fit::RareComboSpread: return "rare_combo_spread";
        case Fit::TankClassMix: return "tank_class_mix";
        case Fit::RarePairCap: return "rare_pair_cap";
    }
    return "unknown";
}

// May the member join this guild (or sign this charter)? The role slot must be open; the switches
// add the spread rules.
inline Fit CheckFit(GuildCounts const& counts, Member const& member, Quota const& quota, Switches const& switches,
    FactionStats const& stats)
{
    if (member.role == Role::Unknown)
        return Fit::UnknownRole;

    std::uint32_t const inRole = counts.Get(member.role);
    if (inRole >= QuotaFor(quota, member.role))
        return Fit::RoleFull;

    if (switches.healerClassMin && member.role == Role::Healer &&
        inRole + 1 + MissingHealerClasses(counts, stats, member.cls) > quota.healers)
        return Fit::HealerClassReserved;

    RoleClass const roleClass(member.role, member.cls);
    if (switches.tankClassSpread && member.role == Role::Tank &&
        counts.Get(roleClass) >= SpreadCap(stats.Get(roleClass), stats.guilds))
        return Fit::TankClassSpread;

    // Owner tank mix: the class maximum, and tank slots kept free for mix classes below their minimum.
    if (member.role == Role::Tank && !switches.tankMix.empty())
    {
        auto const own = switches.tankMix.find(member.cls);
        if (own != switches.tankMix.end() && own->second.second && counts.Get(roleClass) >= own->second.second)
            return Fit::TankClassMix;
        if (inRole + 1 + MissingTankMix(counts, stats, switches.tankMix, member.cls) > quota.tanks)
            return Fit::TankClassMix;
    }

    RaceClass const combo(member.race, member.cls);
    if (switches.rareComboSpread && counts.GetCombo(combo) >= SpreadCap(stats.GetCombo(combo), stats.guilds))
        return Fit::RareComboSpread;

    // Owner rare pairs: at most rarePairCap of a listed race x class pair per guild.
    if (switches.rarePairCap && switches.rarePairs.count(combo) && counts.GetCombo(combo) >= switches.rarePairCap)
        return Fit::RarePairCap;

    return Fit::Ok;
}
// The deal: guid -> guild for every member with a guild among `guilds` (kept) and every member
// without a guild that gets a slot. `guilds` in a fixed order (ascending id): the index is the last
// tie-break. targetGuilds (>= guilds.size()) sets the spread caps. A member whose role slots are all
// taken stays without a guild. The spread rules are hard while guilds of the target are still missing
// (the member waits for the next guild, as a charter does); once every target guild exists they step
// back to the role slot alone where no guild fits, so nobody waits for a guild that cannot come.
inline std::map<std::uint32_t, std::uint32_t> Deal(std::vector<Member> const& members, std::vector<std::uint32_t> const& guilds,
    Quota const& quota, Switches const& switches, std::uint32_t targetGuilds)
{
    std::map<std::uint32_t, std::uint32_t> assigned;
    std::map<std::uint32_t, GuildCounts> counts;
    for (std::uint32_t guild : guilds)
        counts[guild];

    FactionStats stats = MakeStats(members, std::max<std::uint32_t>(targetGuilds, std::uint32_t(guilds.size())));
    // Fall back to the role slot alone only when no further guild of the target can come.
    bool const allGuilds = guilds.size() >= targetGuilds;
    for (Member const& member : members)
    {
        if (!member.guild || !counts.count(member.guild))
            continue;
        AddToCounts(counts[member.guild], member);
        assigned[member.guid] = member.guild;
    }

    for (Role role : { Role::Tank, Role::Healer, Role::Dps })
    {
        std::map<std::uint8_t, std::uint32_t> perClass;
        std::vector<Member> fresh;
        for (Member const& member : members)
        {
            if (member.role != role)
                continue;
            ++perClass[member.cls];
            if (!member.guild)
                fresh.push_back(member);
        }

        // Rarest class first, then class, level band, race, ordinal (guild_plan.py, every role).
        std::sort(fresh.begin(), fresh.end(), [&perClass](Member const& a, Member const& b)
        {
            return std::make_tuple(perClass[a.cls], a.cls, Band(a.level), a.race, a.ordinal, a.guid) <
                std::make_tuple(perClass[b.cls], b.cls, Band(b.level), b.race, b.ordinal, b.guid);
        });

        for (Member const& member : fresh)
        {
            std::vector<std::size_t> open;
            std::vector<std::size_t> fitting;
            for (std::size_t i = 0; i < guilds.size(); ++i)
            {
                Fit const fit = CheckFit(counts[guilds[i]], member, quota, switches, stats);
                if (fit == Fit::RoleFull || fit == Fit::UnknownRole)
                    continue;
                open.push_back(i);
                if (fit == Fit::Ok)
                    fitting.push_back(i);
            }
            std::vector<std::size_t> const& candidates = (fitting.empty() && allGuilds) ? open : fitting;
            if (candidates.empty())
                continue;

            RoleClass const roleClass(role, member.cls);
            RaceClass const combo(member.race, member.cls);
            std::uint32_t const band = Band(member.level);
            // guild_plan.py: (cls_count, count, band_count, index); RareComboSpread puts the pair second.
            auto key = [&](std::size_t i)
            {
                GuildCounts const& c = counts[guilds[i]];
                return std::make_tuple(c.Get(roleClass), switches.rareComboSpread ? c.GetCombo(combo) : 0u,
                    c.Get(role), c.GetBand(role, band), i);
            };
            std::size_t best = candidates.front();
            for (std::size_t i : candidates)
                if (key(i) < key(best))
                    best = i;

            std::uint32_t const guild = guilds[best];
            AddToCounts(counts[guild], member);
            assigned[member.guid] = guild;
            if (role == Role::Healer && stats.unplacedHealers[member.cls])
                --stats.unplacedHealers[member.cls];
            if (role == Role::Tank && stats.unplacedTanks[member.cls])
                --stats.unplacedTanks[member.cls];
        }
    }

    return assigned;
}

// --- Plan file (AiPlayerbot.RosterGuild.PlanFile): OB-40's roster-guilds.tsv (twow-repo#518, spec of
//     04.10.): TAB separated, LF, exactly one header line, one row per roster member, key = guid. ------
//     Fail-closed: a wrong header, a malformed row or a guid listed twice rejects the whole file, so no
//     bot is ever dealt from half a plan. Blank lines carry no row and are skipped.

char const* const PlanHeader = "ordinal\tguid\tfaction\tguild\trole\tclass\trace";

struct PlanEntry
{
    std::uint32_t ordinal = 0;
    std::uint32_t guid = 0;
    std::string faction;       // "A" / "H"
    std::string guild;         // stable plan id, "A1".."An" / "H1".."Hn"
    Role role = Role::Unknown;
    std::uint8_t cls = 0;
    std::uint8_t race = 0;
};

inline bool ParseUnsigned(std::string const& text, std::uint32_t& out)
{
    if (text.empty() || text.size() > 9)
        return false;
    std::uint32_t value = 0;
    for (char c : text)
    {
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + std::uint32_t(c - '0');
    }
    out = value;
    return true;
}

// A plan guild id: the faction letter, then a number from 1 ("A1", "H12").
inline bool IsPlanGuildId(std::string const& guild, std::string const& faction)
{
    std::uint32_t number = 0;
    return guild.size() >= 2 && guild.compare(0, 1, faction) == 0 && guild[1] != '0' &&
        ParseUnsigned(guild.substr(1), number) && number > 0;
}

// One data row: exactly 7 columns, no CR (the file is LF), faction A/H, guild id of that faction, role
// TANK/HEALER/DPS, class and race numeric (1-255). False for anything else.
inline bool ParsePlanLine(std::string const& line, PlanEntry& out)
{
    if (line.find('\r') != std::string::npos)
        return false;

    std::vector<std::string> cols;
    std::string::size_type start = 0;
    while (true)
    {
        std::string::size_type const tab = line.find('\t', start);
        cols.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
        if (tab == std::string::npos)
            break;
        start = tab + 1;
    }
    if (cols.size() != 7)
        return false;

    PlanEntry entry;
    std::uint32_t cls = 0;
    std::uint32_t race = 0;
    if (!ParseUnsigned(cols[0], entry.ordinal) || !ParseUnsigned(cols[1], entry.guid) || !entry.guid ||
        (cols[2] != "A" && cols[2] != "H") || !IsPlanGuildId(cols[3], cols[2]) ||
        !ParseUnsigned(cols[5], cls) || !ParseUnsigned(cols[6], race) || !cls || cls > 255 || !race || race > 255)
        return false;
    entry.faction = cols[2];
    entry.guild = cols[3];
    entry.role = ParseRole(cols[4]);
    if (entry.role == Role::Unknown)
        return false;
    entry.cls = std::uint8_t(cls);
    entry.race = std::uint8_t(race);
    out = entry;
    return true;
}

struct PlanParse
{
    std::map<std::uint32_t, PlanEntry> rows;   // guid -> row; empty unless Usable()
    bool headerOk = false;
    std::uint32_t badRows = 0;
    std::uint32_t duplicateGuids = 0;

    bool Usable() const { return headerOk && !badRows && !duplicateGuids && !rows.empty(); }
};

// The trace reason of a rejected plan ("ok" for a usable one).
inline char const* PlanRejectReason(PlanParse const& parse)
{
    if (!parse.headerOk)
        return "header";
    if (parse.badRows)
        return "bad_rows";
    if (parse.duplicateGuids)
        return "duplicate_guid";
    if (parse.rows.empty())
        return "no_rows";
    return "ok";
}

// The whole file: the first line must be exactly PlanHeader; then rows, blank lines skipped. A rejected
// file keeps no row (fail-closed); the counters say why.
inline PlanParse ParsePlan(std::vector<std::string> const& lines)
{
    PlanParse parse;
    if (lines.empty() || lines.front() != PlanHeader)
        return parse;
    parse.headerOk = true;

    for (std::size_t i = 1; i < lines.size(); ++i)
    {
        if (lines[i].empty())
            continue;
        PlanEntry entry;
        if (!ParsePlanLine(lines[i], entry))
        {
            ++parse.badRows;
            continue;
        }
        if (!parse.rows.emplace(entry.guid, entry).second)
            ++parse.duplicateGuids;
    }
    if (!parse.Usable())
        parse.rows.clear();
    return parse;
}

// Plan guild <-> guild via the founder (spec 04.10.): the first bot of plan guild X that founds a guild
// links that guild to X; a link holds as long as the guild exists, whoever leads it later, and a plan
// guild links at most one guild. FounderLinks: guild -> plan guild id.
typedef std::map<std::uint32_t, std::string> FounderLinks;

// Plan guild -> its linked guild.
inline std::map<std::string, std::uint32_t> LabelGuilds(FounderLinks const& links)
{
    std::map<std::string, std::uint32_t> out;
    for (auto const& item : links)
        if (!item.second.empty() && !out.count(item.second))
            out[item.second] = item.first;
    return out;
}

// A founding: links the new guild when the founder has a plan guild, the guild has no link yet and the
// plan guild has no guild yet. True when linked.
inline bool LinkFounding(FounderLinks& links, std::uint32_t guild, std::string const& founderLabel)
{
    if (!guild || founderLabel.empty() || links.count(guild) || LabelGuilds(links).count(founderLabel))
        return false;
    links[guild] = founderLabel;
    return true;
}

// At each recount: links of guilds that no longer exist are dropped. A guild without a link (after a
// restart the links are gone; the core keeps no founder) takes its leader's plan guild - the leader is
// the founder until a hand-over - in ascending guild id, only while that plan guild has no guild.
// existing: every guild (ascending id) with its leader's plan guild ("" = none).
inline FounderLinks RefreshFounderLinks(FounderLinks const& links, std::vector<std::pair<std::uint32_t, std::string>> const& existing)
{
    FounderLinks out;
    for (auto const& item : existing)
    {
        auto it = links.find(item.first);
        if (it != links.end())
            out[item.first] = it->second;
    }
    for (auto const& item : existing)
        if (!out.count(item.first))
            LinkFounding(out, item.first, item.second);
    return out;
}

// Plan mode, charter: the signer and the charter owner carry the same label. Bots without a plan
// entry ("" label) are not ruled by the plan.
inline bool SamePlanGuild(std::string const& signerLabel, std::string const& ownerLabel)
{
    return signerLabel.empty() || ownerLabel.empty() || signerLabel == ownerLabel;
}


// "1:2-3,11:1,4:1,2:1,7:1" -> class -> (minimum, maximum): "<class>:<min>" or "<class>:<min>-<max>",
// maximum 0 = no cap. Malformed entries and classes outside 1..11 are skipped; "" = no mix.
inline TankMix ParseTankMix(std::string const& text)
{
    TankMix mix;
    std::string::size_type start = 0;
    while (start <= text.size())
    {
        std::string::size_type const comma = text.find(',', start);
        std::string entry = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        start = comma == std::string::npos ? text.size() + 1 : comma + 1;

        std::string clean;
        for (char c : entry)
            if (c != ' ' && c != '\t' && c != '"')
                clean += c;
        std::string::size_type const colon = clean.find(':');
        if (colon == std::string::npos)
            continue;
        std::string const range = clean.substr(colon + 1);
        std::string::size_type const dash = range.find('-');
        std::uint32_t cls = 0, minimum = 0, maximum = 0;
        if (!ParseUnsigned(clean.substr(0, colon), cls) || cls < 1 || cls > 11 ||
            !ParseUnsigned(range.substr(0, dash), minimum) ||
            (dash != std::string::npos && (!ParseUnsigned(range.substr(dash + 1), maximum) || maximum < minimum)))
            continue;
        mix[std::uint8_t(cls)] = std::make_pair(minimum, maximum);
    }
    return mix;
}

// "3:7,3:9,5:2" -> (race, class) pairs. Malformed entries are skipped; "" = no pair.
inline std::set<RaceClass> ParseRarePairs(std::string const& text)
{
    std::set<RaceClass> pairs;
    std::string::size_type start = 0;
    while (start <= text.size())
    {
        std::string::size_type const comma = text.find(',', start);
        std::string entry = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        start = comma == std::string::npos ? text.size() + 1 : comma + 1;

        std::string clean;
        for (char c : entry)
            if (c != ' ' && c != '\t' && c != '"')
                clean += c;
        std::string::size_type const colon = clean.find(':');
        std::uint32_t race = 0, cls = 0;
        if (colon == std::string::npos || !ParseUnsigned(clean.substr(0, colon), race) ||
            !ParseUnsigned(clean.substr(colon + 1), cls) || !race || race > 255 || !cls || cls > 255)
            continue;
        pairs.insert(RaceClass(std::uint8_t(race), std::uint8_t(cls)));
    }
    return pairs;
}

// Per-guild cap of a rare pair: share of the guild size, rounded, at least 1 (owner: about 2.5 % per
// pair, 1 in a guild of 45). share <= 0 or no guild size = no cap (0).
inline std::uint32_t RarePairCapFor(float share, std::uint32_t guildSize)
{
    if (!(share > 0.0f) || !guildSize)
        return 0;
    std::uint32_t const cap = std::uint32_t(std::lround(double(share) * double(guildSize)));
    return cap ? cap : 1;
}
}
