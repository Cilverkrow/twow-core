#pragma once

#include <cstddef>
#include <cstdint>

#include "GroupManagerPolicy.h"

// twow-repo#751 part A (T34, AiPlayerbot.BotGroups.Manager.Types bit 4, default 0): the pure rules of the manager's DUNGEON
// groups. Plan ws-10/cli-grp/t34-dungeon/T34-IMPL-PLAN-v0-20261205.md (a97a8ff5, OB-10 decisions section 8/9) and design note
// T34-DESIGN-v0.2-ANREISE-20261205.md (5ba9712d, OB-10 05.12.2026). No game types, no config, no Player: the game side
// (GroupManager.cpp, DungeonGroupLink.h, SupervisorGroup.cpp) fills the facts. The run itself is part B (DungeonRunDriver).
namespace ai::group_mgr
{
// ---- v0 allowlist (OB-15 05.12.2026; OB-10: 5-player maps <= L30 only, a raid map here is a review blocker) ----------------
// A's own data is the map id and the faction mask only. Run level, boss level and the inside point come from part B's run-info
// hook (mod-dungeon-clear DcTestDungeonRegistry, bossTop from OB-50 bosstop-751.tsv 33b055c0); no second level table here.
constexpr std::uint8_t kTeamAlliance = 1;
constexpr std::uint8_t kTeamHorde = 2;

struct DungeonAllow
{
    std::uint32_t map;
    std::uint8_t teamMask;
};

constexpr DungeonAllow kDungeonAllow[] = {
    {389, kTeamHorde},                  // Ragefire Chasm (Orgrimmar)
    {822, kTeamAlliance},               // Frostmane Hollow (Dun Morogh)
    {43, kTeamHorde},                   // Wailing Caverns (Barrens)
    {36, kTeamAlliance},                // Deadmines (Westfall)
    {33, kTeamHorde},                   // Shadowfang Keep (Silverpine)
    {34, kTeamAlliance},                // Stormwind Stockade
    {48, kTeamAlliance | kTeamHorde},   // Blackfathom Deeps (Ashenvale)
};
constexpr std::size_t kDungeonAllowCount = sizeof(kDungeonAllow) / sizeof(kDungeonAllow[0]);

inline DungeonAllow const* FindDungeonAllow(std::uint32_t map)
{
    for (std::size_t i = 0; i < kDungeonAllowCount; ++i)
        if (kDungeonAllow[i].map == map)
            return &kDungeonAllow[i];
    return nullptr;
}

// ---- level band (OB-10 05.12.2026: GroupFitsDungeon unchanged, the G1rc rule; E3 stays an owner decision before any flip) ---
// floor = bossTop - kDungeonBossMargin (the healer kDungeonHealerSlack lower), max = bossTop + kDungeonAbove. No config key.
constexpr std::uint32_t kDungeonBossMargin = 0;
constexpr std::uint32_t kDungeonHealerSlack = 0;
constexpr std::uint32_t kDungeonAbove = 3;

inline LevelFitRules DungeonLevelRules()
{
    LevelFitRules r;
    r.bossMargin = kDungeonBossMargin;
    r.healerSlack = kDungeonHealerSlack;
    return r;
}

inline std::uint32_t DungeonMaxFor(std::uint32_t bossTop)
{
    return bossTop ? bossTop + kDungeonAbove : 0;
}

// ---- clocks ----------------------------------------------------------------------------------------------------------------
// Created -> Ready (5 acked, the leader's edge shows 5). Confirm budget: 4 joins x 20 s join confirm + 20 s ack = 100 s; the rest
// is the one-op-per-pass queue shared with every group (measured in the smoke, OB-10 Q6).
constexpr std::uint32_t kDungeonJoinConfirmSec = 20;
constexpr std::uint32_t kDungeonAckSec = 20;
constexpr std::uint32_t kDungeonReadyMaxSec = 300;
static_assert(4 * kDungeonJoinConfirmSec + kDungeonAckSec < kDungeonReadyMaxSec, "Ready bound below the confirm budget");

// Ready -> RunEnd. Part B's worst case (DungeonRunDriverPolicy.h: pending 120 + gather 900 + run 5400 + exit 120 + forced
// exit 120 = 6660 s); A's own backstop must come later, so B always has the first word.
constexpr std::uint32_t kDriverPendingSec = 120;
constexpr std::uint32_t kDriverGatherSec = 900;
constexpr std::uint32_t kDriverRunSec = 5400;
constexpr std::uint32_t kDriverExitSec = 120;
constexpr std::uint32_t kDriverForcedExitSec = 120;
constexpr std::uint32_t kDungeonRunMaxSec = 7200;
static_assert(kDungeonRunMaxSec > kDriverPendingSec + kDriverGatherSec + kDriverRunSec + kDriverExitSec + kDriverForcedExitSec,
    "A's no_run_end backstop must come after part B's worst case");

// Ready -> Started: the travel and entry leg (B gathers for 900 s; A ends with not_ready_timeout only 60 s after that, so a
// gather_timeout RunEnd from B comes first).
constexpr std::uint32_t kDungeonEntryLegSec = kDriverPendingSec + kDriverGatherSec + 60;

constexpr std::uint32_t kDungeonFormEverySec = 30;   // the candidate scan runs at most this often
constexpr std::uint32_t kOrphanWindowSec = 180;      // cold start: foreign all-bot groups are logged as orphans
constexpr float kEntryArriveRadius = 15.0f;          // at the meeting point in front of the portal (pre-step only)
constexpr float kEntryZBand = 10.0f;

// ---- ends -------------------------------------------------------------------------------------------------------------------
// One bucket per DUNGEON group end, for the minute2 counts dungeon_disband_<name>. Hook..Other are part B's RunEnd reasons
// (RunEndBucketOf), the rest are A's own ends.
enum class DungeonEnd : std::uint8_t
{
    Hook = 0,
    GatherTimeout,
    StartTimeout,
    Refused,
    Ended,
    Wipe,
    RunTimeout,
    Incomplete,
    Hold,              // part B saw no hold of A in time: no_hold_hook, hold_timeout, started_post_failed (#751 follow-up)
    Other,
    NotReadyLost,      // a member left, refused or was lost before Ready (OB-10 Q11: no refill in v0)
    NotReadyTimeout,   // Ready not reached in kDungeonReadyMaxSec, or the entry leg expired
    SwitchOff,
    NoRunEnd,
    Orphan,
    Count
};
constexpr std::size_t kDungeonEnds = std::size_t(DungeonEnd::Count);

inline char const* DungeonEndName(DungeonEnd end)
{
    switch (end)
    {
        case DungeonEnd::Hook: return "hook";
        case DungeonEnd::GatherTimeout: return "gather_timeout";
        case DungeonEnd::StartTimeout: return "start_timeout";
        case DungeonEnd::Refused: return "refused";
        case DungeonEnd::Ended: return "ended";
        case DungeonEnd::Wipe: return "wipe";
        case DungeonEnd::RunTimeout: return "run_timeout";
        case DungeonEnd::Incomplete: return "incomplete";
        case DungeonEnd::Hold: return "hold";
        case DungeonEnd::Other: return "other";
        case DungeonEnd::NotReadyLost: return "not_ready_lost";
        case DungeonEnd::NotReadyTimeout: return "not_ready_timeout";
        case DungeonEnd::SwitchOff: return "switch_off";
        case DungeonEnd::NoRunEnd: return "no_run_end";
        case DungeonEnd::Orphan: return "orphan";
        case DungeonEnd::Count: break;
    }
    return "unknown";
}

inline bool StartsWith(char const* s, char const* prefix)
{
    for (; *prefix; ++s, ++prefix)
        if (*s != *prefix)
            return false;
    return true;
}

inline bool SameText(char const* a, char const* b)
{
    for (; *a && *a == *b; ++a, ++b)
    {
    }
    return *a == *b;
}

// Part B's RunEnd reason (DungeonRunDriver.cpp) to a bucket. exit_incomplete:<any> first: its tail repeats another reason.
inline DungeonEnd RunEndBucketOf(char const* reason)
{
    if (!reason)
        return DungeonEnd::Other;
    if (StartsWith(reason, "exit_incomplete:"))
        return DungeonEnd::Incomplete;
    if (SameText(reason, "no_dungeon_clear_hook"))
        return DungeonEnd::Hook;
    if (SameText(reason, "gather_timeout"))
        return DungeonEnd::GatherTimeout;
    if (SameText(reason, "start_timeout"))
        return DungeonEnd::StartTimeout;
    if (SameText(reason, "refused") || StartsWith(reason, "refused:"))
        return DungeonEnd::Refused;
    if (StartsWith(reason, "ended:"))
        return DungeonEnd::Ended;
    if (SameText(reason, "wipe"))
        return DungeonEnd::Wipe;
    if (SameText(reason, "run_timeout"))
        return DungeonEnd::RunTimeout;
    if (SameText(reason, "no_hold_hook") || SameText(reason, "hold_timeout") || SameText(reason, "started_post_failed"))
        return DungeonEnd::Hold;
    return DungeonEnd::Other;
}

// ---- forming ----------------------------------------------------------------------------------------------------------------
// One free candidate (the manager's Candidate() rule passed, role known), from the bot's own status only.
struct DungeonCand
{
    std::uint32_t low = 0;
    Role role = Role::Unknown;
    std::uint32_t level = 0;
    bool alliance = false;
    std::uint32_t mapId = 0;
    float x = 0.0f;
    float y = 0.0f;
    // V2 G3 GuildFill (AiPlayerbot.DungeonRun.GuildFill, default 0; spec V2-G3-SPEC-20261208, owner decision 4 (a)): read only
    // with the key on. guildId 0 = no guild (a mercenary); playerGuild = its guild is not led by a persistent roster bot (the bot
    // side reads both into its own GroupEdge); reserved = held for its player under #542 (no source on main yet: always false).
    std::uint32_t guildId = 0;
    bool playerGuild = false;
    bool reserved = false;
};

// One allowlisted dungeon with its data (game side: allowlist + run-info hook + the entrance trigger's way back point).
// bossTop 0 or no meeting point = the map forms nothing.
struct DungeonInfo
{
    std::uint32_t map = 0;
    std::uint8_t teamMask = 0;
    std::uint32_t bossTop = 0;
    std::uint32_t meetingMap = 0;   // the continent map in front of the portal (0 = Eastern Kingdoms is a real map)
    bool hasMeeting = false;        // the go-back trigger's destination was found (map 0 is no "unknown" marker)
    float mx = 0.0f;
    float my = 0.0f;
};

enum class DungeonReject : std::uint8_t
{
    None = 0,
    Far = 1,     // no candidate within the radius of any meeting point
    Comp = 2,    // candidates near an entrance, but no 1 tank + 1 healer + 3 dps of one team there
    Level = 3,   // the roles are there, but no five fit the level band
};

struct DungeonPick
{
    bool ok = false;
    DungeonReject reject = DungeonReject::Far;
    std::size_t info = 0;            // index into the infos
    std::uint32_t lows[kDungeonSize] = {};   // [0] = the tank (leader), [1] = the healer, [2..4] = dps
    std::uint32_t minLevel = 0;      // the healer floor (the lowest level the band admits)
    std::uint32_t maxLevel = 0;      // dungeonMax
    std::uint32_t nearEntrance = 0;  // distinct candidates within the radius of any meeting point (OB-10 condition 4)
    // V2 G3 GuildFill (key 1 only, else all 0): the four members after the leader by fill tier (FillTier: the leader's guild,
    // mercenaries, other bot guilds), the healers and dps of the leader's team within the radius of the leader that the key
    // skipped (FillSkips; any level), and whether the leader has a guild.
    std::uint32_t fillSame = 0;
    std::uint32_t fillMerc = 0;
    std::uint32_t fillOther = 0;
    std::uint32_t excludedPlayerGuild = 0;
    std::uint32_t excludedReserved = 0;
    bool leaderGuild = false;
};

inline bool NearMeeting(DungeonCand const& c, DungeonInfo const& d, float radius)
{
    if (c.mapId != d.meetingMap)
        return false;
    float const dx = c.x - d.mx;
    float const dy = c.y - d.my;
    return dx * dx + dy * dy <= radius * radius;
}

inline bool TeamFits(DungeonCand const& c, DungeonInfo const& d)
{
    return (d.teamMask & (c.alliance ? kTeamAlliance : kTeamHorde)) != 0;
}

inline bool InfoUsable(DungeonInfo const& d)
{
    return d.map != 0 && d.bossTop != 0 && d.hasMeeting && d.teamMask != 0;
}

// Better = higher level, then lower low (deterministic).
inline bool HigherFirst(DungeonCand const& a, DungeonCand const& b)
{
    return a.level != b.level ? a.level > b.level : a.low < b.low;
}

inline float Dist2(DungeonCand const& a, DungeonCand const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    return dx * dx + dy * dy;
}

// twow-repo#751 part A (T34, review rm 5, OB-10/CLI-Projekt 06.12.2026): the QUEST join path checks inviter - invitee <= R
// (GroupOps.cpp), and the tank invites. So the healer and the dps must be within R of the TANK (same map), not only of the
// meeting point.
inline bool NearTank(DungeonCand const& c, DungeonCand const& tank, float radius)
{
    return c.mapId == tank.mapId && Dist2(c, tank) <= radius * radius;
}

// V2 G3 GuildFill (AiPlayerbot.DungeonRun.GuildFill, default 0): the fill tier of a member relative to the leader (the tank):
// 0 = the leader's guild, 1 = a mercenary (no guild), 2 = another bot guild (the team gate keeps it to the same faction). An
// unguilded leader has no tier 0 (mercenaries first, then the bot guilds). The one tier rule of the pick.
inline std::uint32_t FillTier(DungeonCand const& c, DungeonCand const& leader)
{
    if (c.guildId == 0)
        return 1;
    return leader.guildId != 0 && c.guildId == leader.guildId ? 0 : 2;
}

// -1 = a before b by tier, 1 = b before a, 0 = the same tier or the key off (then today's rule decides).
inline int FillTierCompare(DungeonCand const& a, DungeonCand const& b, DungeonCand const& leader, bool guildFill)
{
    if (!guildFill)
        return 0;
    std::uint32_t const ta = FillTier(a, leader);
    std::uint32_t const tb = FillTier(b, leader);
    return ta < tb ? -1 : (ta > tb ? 1 : 0);
}

// With the key a bot of a player guild and a reserved bot (#542) are not available: not as the leader, not in a slot, not
// counted for Comp / Level, not in nearEntrance (decisions D1 / D4). Key 0: nothing is skipped.
inline bool FillSkips(DungeonCand const& c, bool guildFill)
{
    return guildFill && (c.playerGuild || c.reserved);
}

// Deterministic: infos in table order, Alliance before Horde. Per team, every fitting tank within the radius of the meeting
// point is tried as the leader (the highest wins, then the lower low): the healer = the highest fitting healer, the dps = the
// three nearest fitting dps to that tank (then level descending, then low ascending), both within the radius of the TANK (the
// join range, review rm 5). The five are confirmed with DungeonCompositionOk and GroupFitsDungeon. The reject is the best stage
// any team reached (Level > Comp > Far): Comp = candidates near the entrance, but no tank near it with 1 healer and 3 dps of
// its team within the radius of that tank (any level); Level = such a tank exists, but no five fit the band.
// V2 G3 GuildFill (guildFill, the key; false = all of the above unchanged): FillSkips bots leave the pool first; then each slot
// takes the lowest fill tier that has a fitting candidate (FillTierCompare), and inside a tier the rule above decides. The leader
// rule is unchanged and a tier never makes a five infeasible: it only orders the candidates that fit.
inline DungeonPick PickDungeon(DungeonCand const* cands, std::size_t n, DungeonInfo const* infos, std::size_t nInfos,
    float radius, bool guildFill = false)
{
    DungeonPick pick;
    LevelFitRules const rules = DungeonLevelRules();
    for (std::size_t i = 0; i < n; ++i)
    {
        if (FillSkips(cands[i], guildFill))
            continue;
        for (std::size_t k = 0; k < nInfos; ++k)
            if (InfoUsable(infos[k]) && NearMeeting(cands[i], infos[k], radius))
            {
                ++pick.nearEntrance;
                break;
            }
    }

    for (std::size_t k = 0; k < nInfos; ++k)
    {
        DungeonInfo const& d = infos[k];
        if (!InfoUsable(d))
            continue;
        std::uint32_t const maxLevel = DungeonMaxFor(d.bossTop);
        std::uint32_t const floor = FloorFor(d.bossTop, rules.bossMargin);
        std::uint32_t const healerFloor = FloorFor(floor, rules.healerSlack);
        for (int team = 0; team < 2; ++team)
        {
            bool const alliance = team == 0;
            if (!(d.teamMask & (alliance ? kTeamAlliance : kTeamHorde)))
                continue;
            bool nearAny = false;    // a candidate of this team near the entrance -> at least Comp
            bool rolesNear = false;  // a tank near the entrance with 1 healer + 3 dps within its radius (any level) -> Level
            DungeonCand const* best[kDungeonSize] = {nullptr, nullptr, nullptr, nullptr, nullptr};
            std::uint32_t bestExcludedPlayerGuild = 0;   // V2 G3: the skips around the stored five's leader
            std::uint32_t bestExcludedReserved = 0;
            for (std::size_t t = 0; t < n; ++t)
            {
                DungeonCand const& tank = cands[t];
                if (tank.alliance != alliance || !NearMeeting(tank, d, radius))
                    continue;
                if (FillSkips(tank, guildFill))
                    continue;   // V2 G3 (D1): not available, so no leader and no Comp stage either
                nearAny = true;
                if (tank.role != Role::Tank)
                    continue;
                std::uint32_t healers = 0;
                std::uint32_t dps = 0;
                std::uint32_t excludedPlayerGuild = 0;
                std::uint32_t excludedReserved = 0;
                DungeonCand const* healer = nullptr;
                for (std::size_t i = 0; i < n; ++i)
                {
                    DungeonCand const& c = cands[i];
                    if (i == t || c.alliance != alliance || !NearTank(c, tank, radius))
                        continue;
                    if (FillSkips(c, guildFill))
                    {
                        if (c.role == Role::Healer || c.role == Role::Dps)   // the fill roles only (any level)
                        {
                            excludedPlayerGuild += c.playerGuild ? 1u : 0u;
                            excludedReserved += c.reserved ? 1u : 0u;
                        }
                        continue;   // V2 G3: counts neither for Comp nor for Level
                    }
                    if (c.role == Role::Healer)
                    {
                        ++healers;
                        if (c.level >= healerFloor && c.level <= maxLevel)
                        {
                            int const tier = healer ? FillTierCompare(c, *healer, tank, guildFill) : 0;
                            if (!healer || tier < 0 || (tier == 0 && HigherFirst(c, *healer)))
                                healer = &c;
                        }
                    }
                    else if (c.role == Role::Dps)
                        ++dps;
                }
                if (healers == 0 || dps < 3)
                    continue;
                rolesNear = true;
                if (tank.level < floor || tank.level > maxLevel || !healer)
                    continue;
                if (best[0] && !HigherFirst(tank, *best[0]))
                    continue;   // a higher tank already leads a fitting five
                DungeonCand const* chosen[3] = {nullptr, nullptr, nullptr};
                for (int slot = 0; slot < 3; ++slot)
                {
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        DungeonCand const& c = cands[i];
                        if (FillSkips(c, guildFill) || c.role != Role::Dps || c.alliance != alliance ||
                            !NearTank(c, tank, radius))
                            continue;
                        if (c.level < floor || c.level > maxLevel)
                            continue;
                        bool taken = false;
                        for (int s = 0; s < slot; ++s)
                            taken = taken || chosen[s] == &c;
                        if (taken)
                            continue;
                        DungeonCand const* const cur = chosen[slot];
                        if (!cur)
                        {
                            chosen[slot] = &c;
                            continue;
                        }
                        int const tier = FillTierCompare(c, *cur, tank, guildFill);
                        if (tier != 0)
                        {
                            if (tier < 0)
                                chosen[slot] = &c;   // V2 G3: a lower tier first, whatever the distance
                            continue;
                        }
                        float const dc = Dist2(c, tank);
                        float const db = Dist2(*cur, tank);
                        if (dc < db || (dc == db && HigherFirst(c, *cur)))
                            chosen[slot] = &c;
                    }
                }
                if (!chosen[0] || !chosen[1] || !chosen[2])
                    continue;
                DungeonCand const* five[kDungeonSize] = {&tank, healer, chosen[0], chosen[1], chosen[2]};
                Role roles[kDungeonSize];
                MemberLevel levels[kDungeonSize];
                for (std::size_t m = 0; m < kDungeonSize; ++m)
                {
                    roles[m] = five[m]->role;
                    levels[m].level = five[m]->level;
                    levels[m].role = five[m]->role;
                }
                if (!DungeonCompositionOk(roles, kDungeonSize) ||
                    GroupFitsDungeon(levels, kDungeonSize, d.bossTop, maxLevel, rules) != LevelFit::Fits)
                    continue;
                for (std::size_t m = 0; m < kDungeonSize; ++m)
                    best[m] = five[m];
                bestExcludedPlayerGuild = excludedPlayerGuild;
                bestExcludedReserved = excludedReserved;
            }
            if (best[0])
            {
                pick.ok = true;
                pick.reject = DungeonReject::None;
                pick.info = k;
                for (std::size_t m = 0; m < kDungeonSize; ++m)
                    pick.lows[m] = best[m]->low;
                pick.minLevel = healerFloor;
                pick.maxLevel = maxLevel;
                if (guildFill)
                {
                    pick.leaderGuild = best[0]->guildId != 0;
                    for (std::size_t m = 1; m < kDungeonSize; ++m)
                    {
                        std::uint32_t const tier = FillTier(*best[m], *best[0]);
                        pick.fillSame += tier == 0 ? 1u : 0u;
                        pick.fillMerc += tier == 1 ? 1u : 0u;
                        pick.fillOther += tier == 2 ? 1u : 0u;
                    }
                    pick.excludedPlayerGuild = bestExcludedPlayerGuild;
                    pick.excludedReserved = bestExcludedReserved;
                }
                return pick;
            }
            if (rolesNear)
                pick.reject = DungeonReject::Level;
            else if (nearAny && pick.reject == DungeonReject::Far)
                pick.reject = DungeonReject::Comp;
        }
    }
    return pick;
}

// ---- the leg of a DUNGEON directive (design note v0.3 section 1: b9-12 of an Enter/Update; OB-10 + CLI-Projekt 06.12.2026) --
enum class DungeonLeg : std::uint8_t
{
    Follow = 0,    // before Ready: follow the tank like Adhoc
    Meeting = 1,   // walk to the anchor (the point in front of the portal)
    Wave1 = 2,     // the leader fires the entrance trigger (c); the others wait at the meeting point
    Wave2 = 3,     // everybody not inside fires the entrance trigger (c)
    Hold = 4,      // run hold: no follow, no move write (part B is the one writer)
    Exit = 5,      // walk to the exit trigger inside and fire it (c); after kExitHomebindSec still inside: homebind (own thread)
    Unknown = 6,   // 6..15 and any leg on a non-Dungeon directive: no movement, a reject (fail closed)
};

constexpr std::uint32_t kExitHomebindSec = 300;   // OB-10 (1): 0 lost bots outranks "no teleport"

// Total decoding (OB-10 (2), CLI-Projekt 1): every value 0..15 maps to exactly one leg; a non-Dungeon type with a leg set is
// Unknown, never a guess.
inline DungeonLeg DungeonLegOf(GroupType type, std::uint8_t raw)
{
    if (type != GroupType::Dungeon)
        return raw == 0 ? DungeonLeg::Follow : DungeonLeg::Unknown;
    return raw <= std::uint8_t(DungeonLeg::Exit) ? DungeonLeg(raw) : DungeonLeg::Unknown;
}

inline char const* DungeonLegName(DungeonLeg leg)
{
    switch (leg)
    {
        case DungeonLeg::Follow: return "follow";
        case DungeonLeg::Meeting: return "meeting";
        case DungeonLeg::Wave1: return "wave1";
        case DungeonLeg::Wave2: return "wave2";
        case DungeonLeg::Hold: return "hold";
        case DungeonLeg::Exit: return "exit";
        case DungeonLeg::Unknown: break;
    }
    return "unknown";
}

// The run hold: true = this bot writes no follow and no movement (CLI-Projekt 5).
inline bool LegWritesNoMove(DungeonLeg leg)
{
    return leg == DungeonLeg::Hold || leg == DungeonLeg::Unknown;
}

// ---- the way out and the end bucket (manager side; twow-repo#751 part A review rm 6/7, OB-10/CLI-Projekt 06.12.2026) --------
// One member's exit wait, counted from its last leg-5 Update (the bot's own homebind clock starts when it takes that leg):
// kExitHomebindSec plus two status periods (the teleport and the next status that shows it outside).
inline std::uint32_t DungeonExitWaitSec(std::uint32_t statusSeconds)
{
    return kExitHomebindSec + 2 * statusSeconds;
}

// The whole way out from the RunEnd: two member waits. A member's wait runs from its first leg-5 Update (a resend of a refused
// leg 5 does not restart it, review rv 2); this cap bounds a way out whose leg-5 Updates start late (a member first seen
// inside long after the RunEnd).
inline std::uint32_t DungeonExitCapSec(std::uint32_t statusSeconds)
{
    return 2 * DungeonExitWaitSec(statusSeconds);
}

// The bucket of a DUNGEON group's end: a bucket already set stays. Unset (Count) after Ready: other (no reachable end path
// leaves it unset after Ready today; fail closed, never an index at Count). Unset before Ready: not_ready_timeout for a
// join_stale end, else not_ready_lost.
inline DungeonEnd DungeonEndOf(DungeonEnd set, bool readyPosted, bool joinStale)
{
    if (set < DungeonEnd::Count)
        return set;
    if (readyPosted)
        return DungeonEnd::Other;
    return joinStale ? DungeonEnd::NotReadyTimeout : DungeonEnd::NotReadyLost;
}

// ---- travel and entry: leg InstanceEntry (design note v0.2 section 3, OB-10 condition 3) -----------------------------------
// The bot side asks this every pass while its DUNGEON group is Ready and not yet in the run hold. Two waves (OB-10 lockout (a)):
// the leader enters first; a member enters only once the leader is Inside, never on a timer. Enter = the client path
// (CMSG_AREATRIGGER through HandleAreaTriggerOpcode, the core checks the box itself); this is only the pre-step.
enum class EntryStep : std::uint8_t
{
    ToMeeting = 0,   // walk to the meeting point in front of the portal
    Enter = 1,       // fire the entrance trigger (once per arrival; the caller keeps the one-shot)
    Inside = 2,      // on the dungeon map: no movement write (part B gathers)
    Wait = 3,        // teleporting, not in the world, dead, or a member waiting for the leader
};

inline char const* EntryStepName(EntryStep step)
{
    switch (step)
    {
        case EntryStep::ToMeeting: return "to_meeting";
        case EntryStep::Enter: return "enter";
        case EntryStep::Inside: return "inside";
        case EntryStep::Wait: return "wait";
    }
    return "unknown";
}

inline GatherPoint EntryMeeting(std::uint32_t meetingMap, float x, float y, float z)
{
    GatherPoint g;
    g.mapId = meetingMap;
    g.instanceId = 0;
    g.x = x;
    g.y = y;
    g.z = z;
    g.radius = kEntryArriveRadius;
    g.zBand = kEntryZBand;
    g.leg = Leg::InstanceEntry;
    return g;
}

inline EntryStep NextEntryStep(Place const& me, GatherPoint const& meeting, std::uint32_t dungeonMap, bool isLeader,
    bool leaderInside)
{
    if (!me.alive || !me.inWorld || me.teleporting)
        return EntryStep::Wait;
    if (me.mapId == dungeonMap)
        return EntryStep::Inside;
    if (!Arrived(me, meeting))
        return EntryStep::ToMeeting;
    return (isLeader || leaderInside) ? EntryStep::Enter : EntryStep::Wait;
}

// Split check for the manager's dungeon_inside line (OB-10 lockout (a), Q-B): a member inside another instance than its leader
// is counted (dungeon_entry_split) and reported, never corrected. Instance 0 = unknown: a split needs both known (twow-repo#751
// part A, T34, OB-10 Q-B / 1a 06.12.2026).
inline bool EntrySplit(std::uint32_t memberMap, std::uint32_t memberInstance, std::uint32_t dungeonMap,
    std::uint32_t leaderInstance)
{
    return memberMap == dungeonMap && leaderInstance != 0 && memberInstance != 0 && memberInstance != leaderInstance;
}
}
