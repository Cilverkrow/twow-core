// twow-repo#751 part A (T34, Manager.Types bit 4, default 0): the pure rules of the manager's DUNGEON groups
// (DungeonGroupPolicy.h). No game header, so this suite compiles it standalone. The game side is pinned by
// t/contracts.d/t34_dungeon_groups_source_contract_tests.cmake.

#include "DungeonGroupPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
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
    std::cout << "dungeon_group_policy_tests passed\n";
    return 0;
}
