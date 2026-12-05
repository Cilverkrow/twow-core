// TankTargetTrace (twow-repo#602 T3; design DESIGN-TANKTARGETTRACE-v0.2, OB-10 05.12.2026): AiPlayerbot.CombatRule.TankTargetTrace,
// pure parts (TankTargetTracePolicy.h). Mode clamp (fails closed), snapshot round trip, the lost tracker (once per mob, bounded), the
// overlap rule, the fight line (cohort attribution, mixed, deaths, duration), the cast kinds, and the bounded claim map (OB-10:
// aging and cap).
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "TankTargetTracePolicy.h"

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
}

int main()
{
    using namespace ai::tank_target;

    // 1. Mode: only 1 is on.
    Require(ClampMode(1) == 1, "1 on");
    Require(ClampMode(0) == 0 && ClampMode(2) == 0 && ClampMode(3) == 0 && ClampMode(-1) == 0, "every other value off");

    // 2. Snapshot round trip: every field and flag survives Publish / Read.
    {
        FightAcc f;
        f.start = 100; f.end = 160; f.tank = true; f.priest = false; f.cohortB = true; f.died = true;
        f.switches = 3; f.switchOff = 1; f.lost = 2; f.tankS = 60; f.heal = 7; f.dmg = 5; f.mfImp = 4;
        FightSnapshot s;
        s.Publish(f);
        FightAcc const r = s.Read();
        Require(r.start == 100 && r.end == 160 && r.tank && !r.priest && r.cohortB && r.died, "flags and times");
        Require(r.switches == 3 && r.switchOff == 1 && r.lost == 2 && r.tankS == 60, "tank fields");
        Require(r.heal == 7 && r.dmg == 5 && r.mfImp == 4, "priest fields");
        FightAcc g;
        g.priest = true;
        s.Publish(g);
        FightAcc const r2 = s.Read();
        Require(!r2.tank && r2.priest && !r2.cohortB && !r2.died && r2.switches == 0, "a new publish replaces every field");
    }

    // 3. Lost tracker: a mob counts once, only after it had the tank, and the lists are bounded.
    {
        LostTracker t;
        Require(!t.NoteOnMember(5), "never on the tank: no loss");
        t.NoteOnTank(5);
        Require(t.NoteOnMember(5), "had the tank, now on a member: loss");
        Require(!t.NoteOnMember(5), "the same mob again: no second loss");
        t.NoteOnTank(0);
        Require(!t.HadTank(0), "guid 0 is never noted");
        for (std::uint64_t g = 100; g < 100 + 2 * MaxMobs; ++g)
            t.NoteOnTank(g);
        Require(t.onTankCount == MaxMobs, "the tank list is bounded");
        int losses = 0;
        for (std::uint64_t g = 100; g < 100 + 2 * MaxMobs; ++g)
            losses += t.NoteOnMember(g) ? 1 : 0;
        Require(t.countedCount <= MaxMobs && losses == int(MaxMobs) - 1, "the counted list is bounded (one slot used by mob 5)");
        t.Clear();
        Require(t.onTankCount == 0 && t.countedCount == 0 && !t.HadTank(5), "clear on a new episode");
    }

    // 4. Overlap: the member's episode belongs to the fight ending with the emitter's episode.
    {
        FightAcc self; self.start = 100; self.end = 200;
        FightAcc m; m.start = 50; m.end = 120;
        Require(Overlaps(m, self), "overlapping episodes");
        m.start = 50; m.end = 98;
        Require(Overlaps(m, self), "ended within the 2 s slack before the emitter started");
        m.end = 97;
        Require(!Overlaps(m, self), "an earlier fight");
        m.start = 0; m.end = 150;
        Require(!Overlaps(m, self), "no episode");
    }

    // 5. Fight line: cohort attribution, kit, mixed, deaths, duration.
    {
        FightLine line;
        Require(!line.HasKit() && !line.Mixed(), "empty line");
        FightAcc tankA; tankA.start = 100; tankA.end = 190; tankA.tank = true; tankA.switches = 4; tankA.switchOff = 2; tankA.lost = 1; tankA.tankS = 90;
        FightAcc dpsB; dpsB.start = 95; dpsB.end = 200; dpsB.cohortB = true; dpsB.died = true; dpsB.heal = 9; dpsB.switches = 9;
        line.Add(tankA);
        line.Add(dpsB);
        Require(line.fighters == 2 && line.start == 95 && line.end == 200 && line.Duration() == 105, "fighters and duration");
        Require(line.tanks[0] == 1 && line.tanks[1] == 0 && line.switches[0] == 4 && line.switchOff[0] == 2 && line.lost[0] == 1 &&
            line.tankS[0] == 90, "tank fields by the tank's cohort");
        Require(line.switches[1] == 0 && line.heal[1] == 0 && line.priests[1] == 0, "a dps bot adds no tank or priest field");
        Require(line.grpDeaths == 1, "deaths of every fighter");
        Require(line.HasKit() && !line.Mixed(), "one kit, one cohort: not mixed");
        FightAcc priestB; priestB.start = 101; priestB.end = 199; priestB.priest = true; priestB.cohortB = true; priestB.heal = 6; priestB.dmg = 2; priestB.mfImp = 1;
        line.Add(priestB);
        Require(line.priests[1] == 1 && line.heal[1] == 6 && line.dmg[1] == 2 && line.mfImp[1] == 1, "priest fields by the priest's cohort");
        Require(line.Mixed(), "tank A + priest B: mixed");
        FightLine onlyB;
        onlyB.Add(priestB);
        FightAcc tankB = tankA; tankB.cohortB = true;
        onlyB.Add(tankB);
        Require(!onlyB.Mixed() && onlyB.tanks[1] == 1 && onlyB.priests[1] == 1, "both kits in cohort B: not mixed");
    }

    // 6. Cast kinds (cast counts, OB-10 Q1 (a)).
    Require(IsHealCast(true, false) && IsHealCast(false, true) && !IsHealCast(false, false), "heal: direct or periodic");
    Require(IsDamageCast(true, false) && IsDamageCast(false, true) && !IsDamageCast(false, false), "damage: direct or periodic");

    // 7. Claims: one line per fight, bounded by age and size (OB-10 05.12.).
    {
        Claims claims;
        Require(claims.Claim(7, 100, 1000), "first claim");
        Require(!claims.Claim(7, 100, 1000), "the second emitter of the same fight: dedup");
        Require(claims.Claim(7, 300, 1300), "the group's next fight");
        Require(claims.Size() == 1, "one entry per group");
        claims.Prune(1300 + Claims::MaxAgeSeconds);
        Require(claims.Size() == 1, "not older than MaxAgeSeconds: kept");
        claims.Prune(1300 + Claims::MaxAgeSeconds + 1);
        Require(claims.Size() == 0, "older than MaxAgeSeconds: pruned");
        Require(Claims::MaxAgeSeconds == 600 && Claims::Cap == 4096, "10 min, 4096 entries");

        Claims full;
        for (std::uint32_t g = 1; g <= Claims::Cap; ++g)
            Require(full.Claim(g, 1, 2000 + g), "fill to the cap");
        Require(full.Size() == Claims::Cap, "at the cap");
        Require(full.Claim(Claims::Cap + 1, 1, 9000), "a new group at the cap");
        Require(full.Size() == Claims::Cap, "never above the cap");
        Require(full.Claim(1, 1, 9001), "the oldest entry (group 1) was evicted, so its key is new again");
        Require(full.Size() == Claims::Cap, "still at the cap");
        Require(!full.Claim(Claims::Cap, 1, 9002), "a recent entry is still there");
    }

    // 8. Counters start at 0.
    Counters& c = Global();
    Require(c.ends.load() == 0 && c.emitted.load() == 0 && c.dedup.load() == 0 && c.exits.load() == 0, "counters start at 0");

    std::cout << "tank_target_trace_policy: all checks passed\n";
    return 0;
}
