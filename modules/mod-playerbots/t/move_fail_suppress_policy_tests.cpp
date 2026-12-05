#include "MoveFailSuppressPolicy.h"
#include "ContestedObjectivePolicy.h"
#include "DestinationDeathPolicy.h"
#include "QuestFailureClassPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

// twow-repo#575 F4-3 (AiPlayerbot.Path.MoveFailSuppress): the exemptions, the clamps, the counting rule and the source slot.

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
    using namespace ai::move_fail_suppress;

    // Exemptions, in order; a plain roster bot on its own counts.
    Facts f;
    f.max = 2; f.destination = true; f.roster = true;
    Require(ExemptOf(f) == Exempt::Count, "roster bot on its own, real destination: counts");
    { Facts g = f; g.max = 0; g.inCombat = true; Require(ExemptOf(g) == Exempt::Off, "Max 0: off before anything else"); }
    { Facts g = f; g.destination = false; Require(ExemptOf(g) == Exempt::NoDest, "no destination"); }
    { Facts g = f; g.progressTurnIn = true; Require(ExemptOf(g) == Exempt::TurnIn, "a progress-aware turn-in: the #485 park owns it"); }
    { Facts g = f; g.forced = true; Require(ExemptOf(g) == Exempt::Forced, "a forced target"); }
    { Facts g = f; g.roster = false; Require(ExemptOf(g) == Exempt::NotRoster, "not a roster bot"); }
    { Facts g = f; g.realMaster = true; Require(ExemptOf(g) == Exempt::RealMaster, "a real player's bot"); }
    { Facts g = f; g.inCombat = true; Require(ExemptOf(g) == Exempt::Combat, "combat"); }
    { Facts g = f; g.alive = false; Require(ExemptOf(g) == Exempt::Dead, "dead"); }
    { Facts g = f; g.taxi = true; Require(ExemptOf(g) == Exempt::Taxi, "flight"); }
    { Facts g = f; g.transport = true; Require(ExemptOf(g) == Exempt::Transport, "transport"); }
    { Facts g = f; g.resting = true; Require(ExemptOf(g) == Exempt::Resting, "resting"); }
    Require(std::string(ExemptName(Exempt::Transport)) == "transport" && std::string(ExemptName(Exempt::Count)) == "count", "names");

    // Clamps.
    Require(ClampMax(-1) == 0 && ClampMax(0) == 0 && ClampMax(3) == 3 && ClampMax(11) == 10, "Max 0..10");
    Require(ClampSeconds(0) == 60 && ClampSeconds(1800) == 1800 && ClampSeconds(100000) == 86400 && DefaultSeconds == 1800, "Seconds 60..86400");

    // The counting rule is the death rule's (RecordDeath, own map): Max 2 suppresses at the second cooldown, then counts anew.
    {
        using ai::destination_death::RecordDeath;
        ai::destination_death::Record r;
        Require(!RecordDeath(r, 1000, 2, 1800000), "first cooldown: counted");
        Require(RecordDeath(r, 61000, 2, 1800000), "second cooldown: suppressed");
        Require(ai::destination_death::IsSuppressed(r, 61000 + 1799999) && !ai::destination_death::IsSuppressed(r, 61000 + 1800000),
            "suppressed for Seconds");
        Require(!RecordDeath(r, 61000 + 1800000, 2, 1800000), "after the suppression: the count starts again");
        Require(!RecordDeath(r, 1000, 0, 1800000), "Max 0 never suppresses");
    }

    // The source slot: route has its own slot after gather; the other sources keep theirs; an unknown value counts as contested
    // (the old clamp).
    {
        using namespace ai::contested_objective;
        using namespace ai::destination_death;
        Require(SlotOf(SourceDeath) == 0 && SlotOf(SourceWork) == 1 && SlotOf(SourceEscape) == 2 && SlotOf(SourcePark) == 3 &&
            SlotOf(SourceContested) == 4, "old sources keep their slots");
        Require(SlotOf(SourceRoute) == SlotRoute && SlotRoute == 6, "route: its own slot");
        Require(SlotOf(200) == 4, "unknown: contested, as the old clamp");
        Require(SlotOf(SourceRoute) != SourceGather, "route never lands in the gather slot");

        SourceCounts c{};
        c[0] = 1; c[SourceGather] = 2;
        Require(FormatSources(c) == " death_suppressed_by=death:1,work:0,escape:0,park:0,contested:0,gather:2", "route 0: the old six fields");
        c[SlotRoute] = 3;
        Require(FormatSources(c) == " death_suppressed_by=death:1,work:0,escape:0,park:0,contested:0,gather:2,route:3", "route > 0: appended");
        SourceCounts onlyRoute{};
        onlyRoute[SlotRoute] = 1;
        Require(FormatSources(onlyRoute) == " death_suppressed_by=death:0,work:0,escape:0,park:0,contested:0,gather:0,route:1",
            "a route suppression alone is shown");
    }

    // A route suppression is a death_suppressed skip: a transient reject (no new RejectCounts reason, the sizeof pin stays).
    {
        ai::quest_search::RejectCounts r;
        r.deathSuppressed = 4;
        Require(ai::quest_failure_class::TransientRejects(r) == 4 && ai::quest_failure_class::StructuralRejects(r) == 0 &&
            ai::quest_failure_class::OtherRejects(r) == 0, "death_suppressed (route included) is transient");
    }

    std::cout << "move_fail_suppress_policy_tests passed\n";
    return 0;
}
