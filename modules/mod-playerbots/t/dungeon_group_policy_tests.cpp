// twow-repo#751 part A (T34, Manager.Types bit 4, default 0): the pure rules of the manager's DUNGEON groups
// (DungeonGroupPolicy.h). No game header, so this suite compiles it standalone. The game side is pinned by
// t/contracts.d/t34_dungeon_groups_source_contract_tests.cmake.

#include "DungeonGroupPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <utility>
#include <vector>

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

using namespace ai::group_mgr;

DungeonCand Cand(std::uint32_t low, Role role, std::uint32_t level, bool alliance, float x, float y, std::uint32_t map = 0)
{
    DungeonCand c;
    c.low = low;
    c.role = role;
    c.level = level;
    c.alliance = alliance;
    c.mapId = map;
    c.x = x;
    c.y = y;
    return c;
}

// Deadmines-like: Alliance, bossTop 21 -> band 21..24.
DungeonInfo Dm()
{
    DungeonInfo d;
    d.map = 36;
    d.teamMask = kTeamAlliance;
    d.bossTop = 21;
    d.meetingMap = 0;   // Eastern Kingdoms: map 0 is a real meeting map
    d.hasMeeting = true;
    d.mx = 0.0f;
    d.my = 0.0f;
    return d;
}

std::vector<DungeonCand> FullAlliance()
{
    return {Cand(10, Role::Tank, 22, true, 5, 0), Cand(11, Role::Healer, 21, true, 6, 0), Cand(12, Role::Dps, 23, true, 10, 0),
        Cand(13, Role::Dps, 21, true, 20, 0), Cand(14, Role::Dps, 24, true, 30, 0)};
}

void TestAllowlist()
{
    Require(kDungeonAllowCount == 7, "v0 allowlist: 7 maps");
    std::uint32_t const maps[] = {389, 822, 43, 36, 33, 34, 48};
    for (std::uint32_t m : maps)
        Require(FindDungeonAllow(m) != nullptr, "allowlisted map found");
    Require(!FindDungeonAllow(47) && !FindDungeonAllow(90) && !FindDungeonAllow(409) && !FindDungeonAllow(0), "not allowlisted");
    Require(FindDungeonAllow(48)->teamMask == (kTeamAlliance | kTeamHorde), "BFD both factions");
    Require(FindDungeonAllow(389)->teamMask == kTeamHorde && FindDungeonAllow(34)->teamMask == kTeamAlliance, "faction masks");
}

void TestBand()
{
    Require(kDungeonBossMargin == 0 && kDungeonHealerSlack == 0 && kDungeonAbove == 3, "v0 band constants (OB-10 05.12.)");
    Require(DungeonMaxFor(28) == 31 && DungeonMaxFor(0) == 0, "max = bossTop + 3, unknown stays 0");
    Require(kDungeonRunMaxSec > 6660 && kDungeonEntryLegSec == 1080, "clocks after part B's");
}

void TestRunEndBucket()
{
    Require(RunEndBucketOf("no_dungeon_clear_hook") == DungeonEnd::Hook, "hook");
    Require(RunEndBucketOf("gather_timeout") == DungeonEnd::GatherTimeout, "gather");
    Require(RunEndBucketOf("start_timeout") == DungeonEnd::StartTimeout, "start");
    Require(RunEndBucketOf("refused") == DungeonEnd::Refused && RunEndBucketOf("refused:busy") == DungeonEnd::Refused, "refused");
    Require(RunEndBucketOf("ended:cleared") == DungeonEnd::Ended, "ended");
    Require(RunEndBucketOf("wipe") == DungeonEnd::Wipe && RunEndBucketOf("wiped") == DungeonEnd::Other, "wipe, no prefix");
    Require(RunEndBucketOf("run_timeout") == DungeonEnd::RunTimeout, "run timeout");
    Require(RunEndBucketOf("exit_incomplete:wipe") == DungeonEnd::Incomplete, "incomplete first");
    Require(RunEndBucketOf("exit_incomplete:refused:x") == DungeonEnd::Incomplete, "incomplete any tail");
    Require(RunEndBucketOf("") == DungeonEnd::Other && RunEndBucketOf("report_unknown") == DungeonEnd::Other, "other");
    Require(RunEndBucketOf("endedx") == DungeonEnd::Other && RunEndBucketOf("refusedx") == DungeonEnd::Other, "no false prefix");
    Require(RunEndBucketOf(nullptr) == DungeonEnd::Other, "nullptr guard");
    Require(RunEndBucketOf("no_hold_hook") == DungeonEnd::Hold && RunEndBucketOf("hold_timeout") == DungeonEnd::Hold &&
        RunEndBucketOf("started_post_failed") == DungeonEnd::Hold, "hold");
    for (std::size_t i = 0; i < kDungeonEnds; ++i)
    {
        char const* name = DungeonEndName(DungeonEnd(i));
        Require(name && *name && !SameText(name, "unknown"), "every end has a name");
    }
}

void TestPick()
{
    DungeonInfo infos[] = {Dm()};
    std::vector<DungeonCand> c = FullAlliance();
    DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(p.ok && p.reject == DungeonReject::None && p.info == 0, "five fitting: a pick");
    Require(p.lows[0] == 10 && p.lows[1] == 11, "tank leads, healer second");
    Require(p.lows[2] == 12 && p.lows[3] == 13 && p.lows[4] == 14, "dps nearest to the tank first");
    Require(p.minLevel == 21 && p.maxLevel == 24 && p.nearEntrance == 5, "band echo and near count");

    // two tanks: the higher leads; equal level -> lower low
    c.push_back(Cand(9, Role::Tank, 24, true, 1, 0));
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(p.ok && p.lows[0] == 9, "highest tank leads");
    c.back().level = 22;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(p.ok && p.lows[0] == 9, "tie -> lowest low");

    // below the boss floor / above max -> Level
    c = FullAlliance();
    c[0].level = 20;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Level, "tank below bossTop: Level");
    c = FullAlliance();
    c[2].level = 25;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Level, "dps above max and no spare: Level");
    c.push_back(Cand(15, Role::Dps, 22, true, 40, 0));
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(p.ok && p.lows[4] == 15, "a spare fitting dps fills in");

    // composition: no tank -> Comp; unknown roles ignored
    c = FullAlliance();
    c[0].role = Role::Healer;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Comp, "no tank: Comp");
    c = FullAlliance();
    c[4].role = Role::Unknown;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Comp, "unknown role does not count as dps");

    // far / other map / other faction
    c = FullAlliance();
    for (DungeonCand& x : c)
        x.x += 5000.0f;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Far && p.nearEntrance == 0, "outside the radius: Far");
    c = FullAlliance();
    c[3].mapId = 1;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.nearEntrance == 4, "other map excluded");
    c = FullAlliance();
    for (DungeonCand& x : c)
        x.alliance = false;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok, "Horde never forms at an Alliance-only dungeon");
    c = FullAlliance();
    c[4].alliance = false;
    infos[0].teamMask = kTeamAlliance | kTeamHorde;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok, "factions are never mixed");
    infos[0] = Dm();

    // no data -> nothing
    infos[0].bossTop = 0;
    c = FullAlliance();
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Far && p.nearEntrance == 0, "bossTop 0: map unusable");
    p = PickDungeon(c.data(), c.size(), nullptr, 0, 800.0f);
    Require(!p.ok, "empty catalog: no pick");
    infos[0] = Dm();
    infos[0].hasMeeting = false;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.nearEntrance == 0, "no go-back trigger: map unusable");
    infos[0] = Dm();
    Require(infos[0].meetingMap == 0 && InfoUsable(infos[0]), "a meeting point on map 0 (Eastern Kingdoms) is usable");

    // determinism: the same five under every rotation of the input
    c = FullAlliance();
    c.push_back(Cand(20, Role::Dps, 22, true, 25, 0));
    c.push_back(Cand(21, Role::Healer, 21, true, 7, 0));
    DungeonPick const ref = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    for (std::size_t r = 0; r < c.size(); ++r)
    {
        std::vector<DungeonCand> rot;
        for (std::size_t i = 0; i < c.size(); ++i)
            rot.push_back(c[(i + r) % c.size()]);
        DungeonPick const q = PickDungeon(rot.data(), rot.size(), infos, 1, 800.0f);
        bool same = q.ok == ref.ok;
        for (std::size_t m = 0; m < kDungeonSize; ++m)
            same = same && q.lows[m] == ref.lows[m];
        Require(same, "pick independent of input order");
    }
}

void TestEntry()
{
    GatherPoint const meet = EntryMeeting(0, 100.0f, 100.0f, 10.0f);
    Require(meet.leg == Leg::InstanceEntry && meet.radius == kEntryArriveRadius, "the entry leg");
    Place p;
    p.alive = true;
    p.inWorld = true;
    p.mapId = 0;
    p.x = 500.0f;
    p.y = 100.0f;
    p.z = 10.0f;
    Require(NextEntryStep(p, meet, 36, true, false) == EntryStep::ToMeeting, "far: to the meeting point");
    p.x = 105.0f;
    Require(NextEntryStep(p, meet, 36, true, false) == EntryStep::Enter, "leader at the portal: enter");
    Require(NextEntryStep(p, meet, 36, false, false) == EntryStep::Wait, "member waits for the leader (two waves)");
    Require(NextEntryStep(p, meet, 36, false, true) == EntryStep::Enter, "member enters once the leader is inside");
    p.teleporting = true;
    Require(NextEntryStep(p, meet, 36, true, true) == EntryStep::Wait, "teleporting: wait");
    p.teleporting = false;
    p.mapId = 36;
    p.instanceId = 7;
    Require(NextEntryStep(p, meet, 36, false, true) == EntryStep::Inside, "on the dungeon map: inside");
    p.alive = false;
    Require(NextEntryStep(p, meet, 36, false, true) == EntryStep::Wait, "dead: wait");
    Require(EntrySplit(36, 8, 36, 7) && !EntrySplit(36, 7, 36, 7) && !EntrySplit(0, 0, 36, 7) && !EntrySplit(36, 8, 36, 0),
        "split = inside another instance than the leader");
    Require(!EntrySplit(36, 0, 36, 7), "OB-10 Q-B: the member's instance unknown (0) - no split");
}

// twow-repo#751 part A (T34, review rm 5): the QUEST join range is tank (inviter) - member <= R, so the healer and the dps are
// picked within R of the tank; the tank within R of the meeting point.
void TestPickJoinRange()
{
    DungeonInfo infos[] = {Dm()};
    std::vector<DungeonCand> c = {Cand(10, Role::Tank, 22, true, 90, 0), Cand(11, Role::Healer, 21, true, -90, 0),
        Cand(12, Role::Dps, 22, true, 95, 0), Cand(13, Role::Dps, 22, true, 100, 0), Cand(14, Role::Dps, 22, true, 120, 0)};
    DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, 100.0f);
    Require(!p.ok && p.reject == DungeonReject::Comp && p.nearEntrance == 4,
        "healer near the meeting point but 2R from the tank: no pick (its join would fail), Comp");
    c.push_back(Cand(15, Role::Healer, 21, true, 150, 0));
    p = PickDungeon(c.data(), c.size(), infos, 1, 100.0f);
    Require(p.ok && p.lows[0] == 10 && p.lows[1] == 15 && p.lows[2] == 12 && p.lows[3] == 13 && p.lows[4] == 14,
        "healer and dps within R of the tank (outside R of the meeting point is fine): a pick");

    c = FullAlliance();
    c[0].x = 150.0f;
    p = PickDungeon(c.data(), c.size(), infos, 1, 100.0f);
    Require(!p.ok && p.reject == DungeonReject::Comp, "tank outside R of the meeting point: no pick, Comp");

    c = FullAlliance();
    c.push_back(Cand(9, Role::Tank, 24, true, -95, 0));
    p = PickDungeon(c.data(), c.size(), infos, 1, 100.0f);
    Require(p.ok && p.lows[0] == 10 && p.lows[1] == 11,
        "a higher tank without a healer in its range does not block the lower tank's five");

    c = FullAlliance();
    c[1].mapId = 1;
    c[1].x = 5.0f;
    p = PickDungeon(c.data(), c.size(), infos, 1, 800.0f);
    Require(!p.ok && p.reject == DungeonReject::Comp, "the healer on another map than the tank: not in its range");
}

// Review rm 6/7: the end bucket of a DUNGEON group and the exit wait (pure).
void TestEndAndExitWait()
{
    Require(DungeonEndOf(DungeonEnd::Count, true, false) == DungeonEnd::Other &&
        DungeonEndOf(DungeonEnd::Count, true, true) == DungeonEnd::Other, "unset after Ready (e.g. no_supervisor): other");
    Require(DungeonEndOf(DungeonEnd::Count, false, true) == DungeonEnd::NotReadyTimeout &&
        DungeonEndOf(DungeonEnd::Count, false, false) == DungeonEnd::NotReadyLost, "unset before Ready: join_stale = timeout, else lost");
    Require(DungeonEndOf(DungeonEnd::Wipe, true, false) == DungeonEnd::Wipe &&
        DungeonEndOf(DungeonEnd::SwitchOff, false, true) == DungeonEnd::SwitchOff, "a bucket already set stays");
    Require(DungeonExitWaitSec(10) == kExitHomebindSec + 20 && DungeonExitWaitSec(0) == kExitHomebindSec,
        "exit wait = homebind + 2 x StatusSeconds");
    Require(DungeonExitCapSec(10) == 2 * DungeonExitWaitSec(10), "the whole way out: two waits");
}

// ---- V2 G3 GuildFill (AiPlayerbot.DungeonRun.GuildFill, default 0; spec V2-G3-SPEC-20261208) ----------------------------------
DungeonCand G(DungeonCand c, std::uint32_t guild, bool playerGuild = false, bool reserved = false)
{
    c.guildId = guild;
    c.playerGuild = playerGuild;
    c.reserved = reserved;
    return c;
}

bool LowsAre(DungeonPick const& p, std::uint32_t tank, std::uint32_t healer, std::uint32_t d1, std::uint32_t d2, std::uint32_t d3)
{
    return p.lows[0] == tank && p.lows[1] == healer && p.lows[2] == d1 && p.lows[3] == d2 && p.lows[4] == d3;
}

bool FillZero(DungeonPick const& p)
{
    return p.fillSame == 0 && p.fillMerc == 0 && p.fillOther == 0 && p.excludedPlayerGuild == 0 && p.excludedReserved == 0 &&
        !p.leaderGuild;
}

bool SamePick(DungeonPick const& a, DungeonPick const& b)
{
    bool same = a.ok == b.ok && a.reject == b.reject && a.info == b.info && a.minLevel == b.minLevel && a.maxLevel == b.maxLevel &&
        a.nearEntrance == b.nearEntrance;
    for (std::size_t m = 0; m < kDungeonSize; ++m)
        same = same && a.lows[m] == b.lows[m];
    return same;
}

bool SameFill(DungeonPick const& a, DungeonPick const& b)
{
    return a.fillSame == b.fillSame && a.fillMerc == b.fillMerc && a.fillOther == b.fillOther &&
        a.excludedPlayerGuild == b.excludedPlayerGuild && a.excludedReserved == b.excludedReserved && a.leaderGuild == b.leaderGuild;
}

void TestPickGuildFill()
{
    DungeonInfo infos[] = {Dm()};   // band 21..24, meeting point (0, 0) on map 0
    float const R = 800.0f;

    // The tier rule and the skip alone: relative to the leader, an unguilded leader has no tier 0; key 0 skips nothing.
    DungeonCand const lead7 = G(Cand(1, Role::Tank, 22, true, 0, 0), 7);
    DungeonCand const lead0 = Cand(1, Role::Tank, 22, true, 0, 0);
    DungeonCand const same = G(Cand(2, Role::Dps, 22, true, 0, 0), 7);
    DungeonCand const merc = Cand(3, Role::Dps, 22, true, 0, 0);
    DungeonCand const other = G(Cand(4, Role::Dps, 22, true, 0, 0), 8);
    Require(FillTier(same, lead7) == 0 && FillTier(merc, lead7) == 1 && FillTier(other, lead7) == 2, "GuildFill: tiers 0/1/2");
    Require(FillTier(same, lead0) == 2 && FillTier(merc, lead0) == 1, "GuildFill: an unguilded leader has no tier 0");
    Require(FillTierCompare(same, merc, lead7, true) < 0 && FillTierCompare(other, merc, lead7, true) > 0 &&
        FillTierCompare(merc, merc, lead7, true) == 0, "GuildFill: the compare by tier");
    Require(FillTierCompare(same, merc, lead7, false) == 0 && FillTierCompare(other, merc, lead7, false) == 0,
        "GuildFill: key 0 compares nothing");
    Require(FillSkips(G(merc, 9, true), true) && FillSkips(G(merc, 0, false, true), true) && !FillSkips(other, true) &&
        !FillSkips(G(merc, 9, true, true), false), "GuildFill: the skip only with the key, player guild or reserved");

    // (A) key 0 (the default argument and false): the decorated pool picks as the plain one on every fixture, the fill fields 0.
    {
        std::vector<std::vector<DungeonCand>> pools;
        pools.push_back(FullAlliance());
        pools.push_back(FullAlliance());
        pools.back().push_back(Cand(9, Role::Tank, 24, true, 1, 0));
        pools.push_back(FullAlliance());
        pools.back()[2].level = 25;
        pools.push_back(FullAlliance());
        pools.back()[0].role = Role::Healer;
        pools.push_back(FullAlliance());
        pools.back()[3].mapId = 1;
        pools.push_back(FullAlliance());
        pools.back().push_back(Cand(20, Role::Dps, 22, true, 25, 0));
        pools.back().push_back(Cand(21, Role::Healer, 21, true, 7, 0));
        for (std::vector<DungeonCand> const& plain : pools)
        {
            std::vector<DungeonCand> dec = plain;
            for (DungeonCand& x : dec)
            {
                if (x.low == 10 || x.low == 9)
                    x = G(x, 7);
                else if (x.low == 12)
                    x = G(x, 8);
                else if (x.low == 13)
                    x = G(x, 9, true);
                else if (x.low == 14 || x.low == 21)
                    x = G(x, 0, false, true);
            }
            DungeonPick const ref = PickDungeon(plain.data(), plain.size(), infos, 1, R);
            DungeonPick const byDefault = PickDungeon(dec.data(), dec.size(), infos, 1, R);
            DungeonPick const off = PickDungeon(dec.data(), dec.size(), infos, 1, R, false);
            Require(SamePick(ref, byDefault) && SamePick(ref, off), "GuildFill key 0: the decorated pool picks as the plain one");
            Require(FillZero(byDefault) && FillZero(off), "GuildFill key 0: the fill fields stay 0");
        }
        std::vector<DungeonCand> c = FullAlliance();
        DungeonPick const p = PickDungeon(c.data(), c.size(), infos, 1, R, false);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.nearEntrance == 5 && p.minLevel == 21 && p.maxLevel == 24,
            "GuildFill key 0: FullAlliance as in TestPick");
    }

    // (B) the leader's guild beats a nearer mercenary.
    {
        std::vector<DungeonCand> c = {G(Cand(10, Role::Tank, 22, true, 5, 0), 7), Cand(11, Role::Healer, 21, true, 6, 0),
            Cand(12, Role::Dps, 23, true, 10, 0), Cand(13, Role::Dps, 21, true, 20, 0), Cand(14, Role::Dps, 24, true, 30, 0),
            G(Cand(15, Role::Dps, 22, true, 300, 0), 7)};
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 15, 12, 13), "GuildFill (B): the same-guild dps first, then the nearest mercenaries");
        Require(p.fillSame == 1 && p.fillMerc == 3 && p.fillOther == 0 && p.leaderGuild && p.excludedPlayerGuild == 0 &&
            p.excludedReserved == 0 && p.nearEntrance == 6, "GuildFill (B): the fill fields");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && FillZero(p), "GuildFill (B) key 0: the nearest three");
    }

    // (C) a mercenary beats another bot guild; only mixed tiers left: the mercenary first, then the other guild by distance.
    {
        std::vector<DungeonCand> c = {G(Cand(10, Role::Tank, 22, true, 5, 0), 7), Cand(11, Role::Healer, 21, true, 6, 0),
            G(Cand(12, Role::Dps, 23, true, 10, 0), 8), G(Cand(13, Role::Dps, 21, true, 20, 0), 8), Cand(14, Role::Dps, 24, true, 30, 0),
            Cand(15, Role::Dps, 22, true, 40, 0), Cand(16, Role::Dps, 22, true, 50, 0)};
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 14, 15, 16) && p.fillSame == 0 && p.fillMerc == 4 && p.fillOther == 0,
            "GuildFill (C): mercenaries before another guild");
        c.pop_back();
        c.pop_back();
        p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 14, 12, 13) && p.fillSame == 0 && p.fillMerc == 2 && p.fillOther == 2 && p.leaderGuild,
            "GuildFill (C): one mercenary, then the other guild");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14), "GuildFill (C) key 0: the nearest three");
    }

    // (D) an unguilded leader: no tier 0 - mercenaries, then the bot guilds (a guild 7 is "another" guild here).
    {
        std::vector<DungeonCand> c = {Cand(10, Role::Tank, 22, true, 5, 0), Cand(11, Role::Healer, 21, true, 6, 0),
            G(Cand(12, Role::Dps, 23, true, 10, 0), 7), G(Cand(13, Role::Dps, 21, true, 20, 0), 7),
            G(Cand(14, Role::Dps, 24, true, 30, 0), 7), Cand(15, Role::Dps, 22, true, 300, 0)};
        DungeonPick const p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 15, 12, 13) && p.fillSame == 0 && p.fillMerc == 2 && p.fillOther == 2 && !p.leaderGuild,
            "GuildFill (D): an unguilded leader");
    }

    // (E) / (F) a player-guild or reserved dps is not taken and not counted as available (Comp, near=).
    for (int reservedCase = 0; reservedCase < 2; ++reservedCase)
    {
        std::vector<DungeonCand> c = FullAlliance();
        c[2] = reservedCase ? G(c[2], 0, false, true) : G(c[2], 9, true);
        c.push_back(Cand(15, Role::Dps, 22, true, 300, 0));
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 13, 14, 15), "GuildFill (E/F): the skipped dps is replaced");
        Require(p.excludedPlayerGuild == (reservedCase ? 0u : 1u) && p.excludedReserved == (reservedCase ? 1u : 0u) &&
            p.fillMerc == 4 && p.nearEntrance == 5, "GuildFill (E/F): counted once as excluded, not near the entrance (D4)");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.nearEntrance == 6, "GuildFill (E/F) key 0: taken as before");
        c.pop_back();
        p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(!p.ok && p.reject == DungeonReject::Comp && p.nearEntrance == 4 && FillZero(p),
            "GuildFill (E/F): without a spare only 2 dps are available - Comp");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14), "GuildFill (E/F) key 0: the five as before");
    }

    // (G) a five that fits only by mixing tiers still forms.
    {
        std::vector<DungeonCand> c = {G(Cand(10, Role::Tank, 22, true, 5, 0), 7), G(Cand(11, Role::Healer, 21, true, 6, 0), 8),
            G(Cand(12, Role::Dps, 23, true, 10, 0), 7), Cand(13, Role::Dps, 21, true, 20, 0), G(Cand(14, Role::Dps, 24, true, 30, 0), 8)};
        DungeonPick const p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.fillSame == 1 && p.fillMerc == 1 && p.fillOther == 2,
            "GuildFill (G): mixed tiers fit");
    }

    // (H) the healer tier: the leader's guild before a higher mercenary; out of the band never.
    {
        std::vector<DungeonCand> c = FullAlliance();
        c[0] = G(c[0], 7);
        c[1].level = 23;
        c.push_back(G(Cand(16, Role::Healer, 21, true, 7, 0), 7));
        c.push_back(G(Cand(17, Role::Healer, 25, true, 8, 0), 7));
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && p.lows[1] == 16 && p.fillSame == 1 && p.fillMerc == 3, "GuildFill (H): the same-guild healer in the band");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && p.lows[1] == 11, "GuildFill (H) key 0: the highest healer");
    }

    // (I) the leader choice is unchanged: the higher tank leads with and without the key, whatever its guild.
    {
        std::vector<DungeonCand> c = FullAlliance();
        c[0] = G(c[0], 7);
        c.push_back(G(Cand(9, Role::Tank, 24, true, 1, 0), 8));
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && p.lows[0] == 9 && p.leaderGuild && p.fillMerc == 4, "GuildFill (I): the highest tank leads");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && p.lows[0] == 9, "GuildFill (I) key 0: the highest tank leads");
    }

    // (J) D1: a player-guild tank does not lead; the next fitting tank does (an excluded tank is no fill role: not counted).
    {
        std::vector<DungeonCand> c = FullAlliance();
        c.push_back(G(Cand(9, Role::Tank, 24, true, 1, 0), 8, true));
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && p.lows[0] == 10 && p.excludedPlayerGuild == 0 && p.nearEntrance == 5,
            "GuildFill (J): the player-guild tank skipped");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && p.lows[0] == 9 && p.nearEntrance == 6, "GuildFill (J) key 0: it leads");
    }

    // (K) determinism with the key: the same five and fill fields under every rotation of a mixed pool.
    {
        std::vector<DungeonCand> c = {G(Cand(10, Role::Tank, 22, true, 5, 0), 7), Cand(11, Role::Healer, 21, true, 6, 0),
            G(Cand(12, Role::Dps, 23, true, 10, 0), 8), G(Cand(13, Role::Dps, 21, true, 20, 0), 7), Cand(14, Role::Dps, 24, true, 30, 0),
            G(Cand(15, Role::Dps, 22, true, 40, 0), 9, true), Cand(16, Role::Dps, 22, true, 30, 0),
            G(Cand(17, Role::Healer, 22, true, 9, 0), 7), G(Cand(9, Role::Tank, 22, true, 4, 0), 8, false, true)};
        DungeonPick const ref = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(ref.ok && LowsAre(ref, 10, 17, 13, 14, 16) && ref.fillSame == 2 && ref.fillMerc == 2 && ref.excludedPlayerGuild == 1,
            "GuildFill (K): the reference five");
        for (std::size_t r = 0; r < c.size(); ++r)
        {
            std::vector<DungeonCand> rot;
            for (std::size_t i = 0; i < c.size(); ++i)
                rot.push_back(c[(i + r) % c.size()]);
            DungeonPick const q = PickDungeon(rot.data(), rot.size(), infos, 1, R, true);
            Require(SamePick(q, ref) && SameFill(q, ref), "GuildFill (K): the pick independent of input order");
        }
    }

    // (L) the only healer is in a player guild: with the key no healer is available - no pick, Comp (D1/D4: it counts for
    // nothing, near= 4); key 0 takes it as before.
    {
        std::vector<DungeonCand> c = FullAlliance();
        c[0] = G(c[0], 7);
        c[1] = G(c[1], 9, true);
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(!p.ok && p.reject == DungeonReject::Comp && p.nearEntrance == 4 && FillZero(p),
            "GuildFill (L): the only healer in a player guild - no pick, Comp");
        p = PickDungeon(c.data(), c.size(), infos, 1, R);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.nearEntrance == 5 && FillZero(p),
            "GuildFill (L) key 0: the player-guild healer taken as before");
    }

    // (M) the band before the tier: a nearer same-guild dps above the band (25 > max 24) does not displace an in-band mercenary;
    // inside the band it goes first.
    {
        std::vector<DungeonCand> c = FullAlliance();
        c[0] = G(c[0], 7);
        c.push_back(G(Cand(15, Role::Dps, 25, true, 8, 0), 7));
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.fillSame == 0 && p.fillMerc == 4 && p.fillOther == 0 && p.leaderGuild &&
            p.excludedPlayerGuild == 0 && p.nearEntrance == 6, "GuildFill (M): the out-of-band same-guild dps is not taken");
        c.back().level = 24;
        p = PickDungeon(c.data(), c.size(), infos, 1, R, true);
        Require(p.ok && LowsAre(p, 10, 11, 15, 12, 13) && p.fillSame == 1 && p.fillMerc == 3 && p.fillOther == 0,
            "GuildFill (M): in the band the same-guild dps goes first");
    }

    // (N) two fitting tanks (R 100, both 50 from the meeting point): the fill counts and the excluded count are the stored
    // (winning, higher) tank's five and radius, whichever tank the loop tries first. Tank 9 (guild 8) reaches the player-guild
    // healer 16 and dps 17 (2 excluded), tank 10 (guild 7) only the player-guild dps 15 (1 excluded).
    {
        float const R100 = 100.0f;
        std::vector<DungeonCand> c = {G(Cand(10, Role::Tank, 22, true, -50, 0), 7), G(Cand(9, Role::Tank, 24, true, 50, 0), 8),
            Cand(11, Role::Healer, 21, true, 0, 0), G(Cand(12, Role::Dps, 22, true, -10, 0), 7),
            G(Cand(13, Role::Dps, 22, true, 10, 0), 8), G(Cand(14, Role::Dps, 22, true, 0, 5), 8),
            G(Cand(15, Role::Dps, 22, true, -120, 0), 99, true), G(Cand(16, Role::Healer, 21, true, 120, 0), 99, true),
            G(Cand(17, Role::Dps, 22, true, 110, 0), 99, true)};
        for (int swapTanks = 0; swapTanks < 2; ++swapTanks)
        {
            std::vector<DungeonCand> pool = c;
            if (swapTanks)
                std::swap(pool[0], pool[1]);
            DungeonPick const p = PickDungeon(pool.data(), pool.size(), infos, 1, R100, true);
            Require(p.ok && LowsAre(p, 9, 11, 13, 14, 12) && p.nearEntrance == 6,
                "GuildFill (N): the higher tank leads; its guild's dps first, then the other guild");
            Require(p.fillSame == 2 && p.fillMerc == 1 && p.fillOther == 1 && p.leaderGuild && p.excludedPlayerGuild == 2,
                "GuildFill (N): the fill and excluded counts of the stored five");
        }
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R100);
        Require(p.ok && LowsAre(p, 9, 11, 13, 14, 12) && p.nearEntrance == 6 && FillZero(p), "GuildFill (N) key 0: the same five");
        c.erase(c.begin() + 1);
        p = PickDungeon(c.data(), c.size(), infos, 1, R100, true);
        Require(p.ok && LowsAre(p, 10, 11, 12, 14, 13) && p.fillSame == 1 && p.fillMerc == 1 && p.fillOther == 2 &&
            p.excludedPlayerGuild == 1 && p.nearEntrance == 5, "GuildFill (N): the lower tank alone - its own counts");
    }

    // (O) fill_excluded_player_guild counts only the fill roles of the leader's team within R of the leader: a player-guild dps
    // 195 from the leader and one of the other team next to it count 0; one 35 from the leader counts 1.
    {
        float const R100 = 100.0f;
        std::vector<DungeonCand> c = FullAlliance();
        c[0] = G(c[0], 7);
        c.push_back(G(Cand(15, Role::Dps, 22, true, 200, 0), 9, true));
        c.push_back(G(Cand(16, Role::Dps, 22, false, 6, 0), 9, true));
        DungeonPick p = PickDungeon(c.data(), c.size(), infos, 1, R100, true);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.excludedPlayerGuild == 0 && p.fillMerc == 4 && p.nearEntrance == 5,
            "GuildFill (O): out of the leader's range and the other team - not counted");
        c.push_back(G(Cand(17, Role::Dps, 22, true, 40, 0), 9, true));
        p = PickDungeon(c.data(), c.size(), infos, 1, R100, true);
        Require(p.ok && LowsAre(p, 10, 11, 12, 13, 14) && p.excludedPlayerGuild == 1 && p.nearEntrance == 5,
            "GuildFill (O): a player-guild dps within the leader's range - counted once");
    }
}
}

void TestLeg()
{
    for (std::uint8_t raw = 0; raw < 16; ++raw)
    {
        DungeonLeg const leg = DungeonLegOf(GroupType::Dungeon, raw);
        Require(raw <= 5 ? std::uint8_t(leg) == raw : leg == DungeonLeg::Unknown, "Dungeon: 0..5 named, 6..15 Unknown (total)");
        Require(DungeonLegOf(GroupType::Quest, raw) == (raw ? DungeonLeg::Unknown : DungeonLeg::Follow), "Quest with a leg: Unknown");
        Require(DungeonLegOf(GroupType::Adhoc, raw) == (raw ? DungeonLeg::Unknown : DungeonLeg::Follow), "Adhoc with a leg: Unknown");
    }
    Require(LegWritesNoMove(DungeonLeg::Hold) && LegWritesNoMove(DungeonLeg::Unknown), "hold and unknown write no movement");
    Require(!LegWritesNoMove(DungeonLeg::Follow) && !LegWritesNoMove(DungeonLeg::Exit), "the other legs may move");
    Require(SameText(DungeonLegName(DungeonLeg::Hold), "hold") && SameText(DungeonLegName(DungeonLeg::Unknown), "unknown"), "names");
}

int main()
{
    TestLeg();
    TestAllowlist();
    TestBand();
    TestRunEndBucket();
    TestPick();
    TestPickJoinRange();
    TestEndAndExitWait();
    TestEntry();
    TestPickGuildFill();   // V2 G3 GuildFill
    std::cout << "dungeon_group_policy_tests passed\n";
    return 0;
}
