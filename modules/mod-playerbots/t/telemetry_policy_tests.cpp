#include "TelemetryPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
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

bool Has(std::string const& text, std::string const& needle)
{
    return text.find(needle) != std::string::npos;
}
}

int main()
{
    using namespace ai::telemetry;

    // 1700000000 = 2023-11-14T22:13:20Z
    std::time_t const t = 1700000000;

    // Bands: level / 5, like [BotActivityMin] and [GrindPick]; 13 bands, level 60 and above in the last one.
    Require(Bands == 13, "13 bands");
    Require(BandOf(0) == 0 && BandOf(4) == 0 && BandOf(5) == 1 && BandOf(59) == 11 && BandOf(60) == 12 && BandOf(200) == 12, "band edges");

    // Time and file names.
    Require(IsoUtc(0) == "1970-01-01T00:00:00Z", "epoch");
    Require(IsoUtc(t) == "2023-11-14T22:13:20Z", "iso utc");
    Require(DateUtc(t) == "2023-11-14", "date utc");
    Require(DatedFileName("telemetry", t) == "telemetry-2023-11-14.log", "bare name gets the date and .log");
    Require(DatedFileName("tele.log", t) == "tele-2023-11-14.log", "extension kept after the date");
    Require(DatedFileName("tele.csv", t) == "tele-2023-11-14.csv", "other extension kept");
    Require(DatedFileName("", t) == "telemetry-2023-11-14.log", "empty falls back to telemetry");
    Require(DatedFileName("dir.d/name", t) == "dir.d/name-2023-11-14.log", "a dot in the directory part is no extension");
    Require(IsPlainFileName("telemetry") && IsPlainFileName("tele.log"), "plain names");
    Require(!IsPlainFileName("") && !IsPlainFileName("a/b") && !IsPlainFileName("a\\b") && !IsPlainFileName("..") && !IsPlainFileName("x..y"),
        "no directory part, no ..");

    // Line builder.
    {
        Line line("Quest", t);
        line.S("state", "minute").U("window_s", 60).U("n", 0).F("ratio", 0.25, 2);
        Require(line.str() == "2023-11-14T22:13:20Z [Quest] state=minute window_s=60 n=0 ratio=0.25", "line format");
        std::array<std::uint32_t, Bands> perBand{};
        Line zero("X", t);
        zero.Bandsv("b", perBand);
        Require(zero.str() == "2023-11-14T22:13:20Z [X] b=-", "all-zero bands are a dash");
        perBand[2] = 3;
        perBand[12] = 7;
        Line some("X", t);
        some.Bandsv("b", perBand);
        Require(some.str() == "2023-11-14T22:13:20Z [X] b=b2:3,b12:7", "non-zero bands only");
    }

    // Event budget per minute: counted, refused ones go to dropped; a new minute starts again.
    {
        MinuteBudget budget;
        Require(budget.Take(600, 3) && budget.Take(601, 3) && budget.Take(659, 3), "three within the budget");
        Require(!budget.Take(659, 3) && !budget.Take(659, 3), "the rest is refused");
        Require(budget.TakeDropped() == 2 && budget.TakeDropped() == 0, "dropped counted once");
        Require(budget.Take(660, 3), "next minute: budget again");
        MinuteBudget none;
        Require(!none.Take(600, 0), "budget 0 refuses everything");
    }

    // Histogram: edges, percentiles as bucket upper edges, empty = 0.
    {
        Require(HistBucketOf(0) == 0 && HistBucketOf(5) == 0 && HistBucketOf(6) == 1 && HistBucketOf(3600) == HistBuckets - 2 &&
            HistBucketOf(3601) == HistBuckets - 1, "bucket edges");
        std::array<std::uint32_t, HistBuckets> counts{};
        Require(HistPercentile(counts, 50) == 0, "no samples = 0");
        counts[HistBucketOf(25)] = 5;    // <= 30
        counts[HistBucketOf(100)] = 4;   // <= 120
        counts[HistBucketOf(1000)] = 1;  // <= 1200
        Require(HistPercentile(counts, 50) == 30, "median in the 30 s bucket");
        Require(HistPercentile(counts, 90) == 120, "p90 in the 120 s bucket");
        Require(HistPercentile(counts, 100) == 1200, "max bucket");
        counts[HistBuckets - 1] = 100;
        Require(HistPercentile(counts, 99) == HistEdges.back(), "the open last bucket reports its lower edge");
    }

    // Unstuck sources from the upstream M19 text; each text maps to exactly one source.
    Require(SourceFromUnstuckText("move stuck") == UnstuckSource::MoveStuck, "move stuck");
    Require(SourceFromUnstuckText("move long stuck") == UnstuckSource::MoveLongStuck, "move long stuck");
    Require(SourceFromUnstuckText("combat stuck") == UnstuckSource::CombatStuck, "combat stuck");
    Require(SourceFromUnstuckText("combat long stuck") == UnstuckSource::CombatLongStuck, "combat long stuck");
    Require(SourceFromUnstuckText("") == UnstuckSource::UnstuckDefault && SourceFromUnstuckText("whatever") == UnstuckSource::UnstuckDefault,
        "default");
    Require(std::string(Name(UnstuckSource::ReachPlayerMaster)) == "reach_player_master" && std::string(Name(UnstuckAction::Hearth)) == "hearth",
        "names");

    // Trip purposes from the TravelDestinationPurpose bit mask; a trip is the stay in TRAVEL.
    {
        using namespace purpose_bits;
        Require(PurposeFromBits(0) == TripPurpose::Other, "none");
        Require(PurposeFromBits(QuestGiver) == TripPurpose::QuestGiver && PurposeFromBits(1u << 2) == TripPurpose::Objective &&
            PurposeFromBits(QuestTaker) == TripPurpose::TurnIn, "quest purposes");
        Require(PurposeFromBits(Grind) == TripPurpose::Grind && PurposeFromBits(Repair) == TripPurpose::Vendor &&
            PurposeFromBits(Mail) == TripPurpose::Vendor && PurposeFromBits(Trainer) == TripPurpose::Trainer, "grind vendor trainer");
        Require(PurposeFromBits(GatherMining) == TripPurpose::Gather && PurposeFromBits(Explore) == TripPurpose::Explore, "gather explore");
        Require(PurposeFromBits(QuestObjectives | QuestTaker) == TripPurpose::TurnIn, "turn-in wins over an objective bit");
        TripResult r = TripResult::Arrived;
        Require(TripEnds(3, 4, r) && r == TripResult::Arrived, "travel -> work = arrived");
        Require(TripEnds(3, 6, r) && r == TripResult::Expired, "travel -> expired");
        Require(TripEnds(3, 0, r) && r == TripResult::Abandoned && TripEnds(3, 5, r) && r == TripResult::Abandoned, "travel -> none/cooldown = abandoned");
        Require(!TripEnds(3, 3, r) && !TripEnds(4, 5, r) && !TripEnds(0, 3, r) && !TripEnds(1, 2, r), "no other move ends a trip");
    }

    // Idle reason by travel status.
    Require(IdleReasonOf(0, false) == Reason::IdleNoTarget && IdleReasonOf(5, false) == Reason::IdleCooldown &&
        IdleReasonOf(6, false) == Reason::IdleExpired && IdleReasonOf(2, false) == Reason::IdleUnknown, "idle reasons");
    Require(IdleReasonOf(0, true) == Reason::IdleResting && IsIdle(Reason::IdleResting) && !IsIdle(Reason::Stuck) && !IsIdle(Reason::Parked),
        "resting wins; idle set");

    // The minute lines are written with zeros: an empty minute still has every key.
    {
        Counters counters;
        std::string const unstuck = FormatUnstuck(counters.TakeUnstuck(), 60, t);
        Require(unstuck == "2023-11-14T22:13:20Z [Unstuck] state=minute window_s=60 move_stuck=0 move_long_stuck=0 combat_stuck=0 "
            "combat_long_stuck=0 unstuck_default=0 posstuck=0 quest_rescue=0 s7_leader_stuck=0 s7_no_progress=0 reach_ignore=0 "
            "reach_player_master=0 stuck_combat=0 act_reset=0 act_hearth=0 act_repop=0 act_homebind=0 act_teleport=0 act_park=0 "
            "act_ignore=0 act_none=0 events=0 bots=0 dropped=0 by_band=-", "empty unstuck minute");
        std::string const deaths = FormatDeaths(counters.TakeDeaths(), 60, t);
        Require(deaths == "2023-11-14T22:13:20Z [Death] state=minute window_s=60 creature=0 fall=0 drown=0 lava=0 other=0 deaths=0 bots=0 "
            "adds_sum=0 on_route=0 at_dest=0 dropped=0 by_band=-", "empty death minute");
        std::string const quests = FormatQuests(counters.TakeQuests(), 60, t);
        Require(Has(quests, "accepted=0 objectives_done=0 turned_in=0 abandoned=0 failed_timer=0 xp=0 level_ups=0 accepted_b=- turned_in_b=-"),
            "empty quest minute");
        Require(Has(FormatTrips(counters.TakeTrips(), 60, t), "quest_giver_n=0 quest_giver_ok=0 quest_giver_p50=0 quest_giver_p90=0") &&
            Has(FormatTrips(counters.TakeTrips(), 60, t), "trips=0 dropped=0"), "empty trip minute");
        std::string const idle = FormatIdle(counters.TakeIdle(), 60, t);
        Require(Has(idle, "samples=0 quest_travel_s=0 quest_work_s=0") && Has(idle, "idle_s=0 idle_s_b=- sampled_s_b=-"), "empty idle minute");
    }

    // Counting, taking and resetting.
    {
        Counters counters;
        counters.Unstuck(UnstuckSource::MoveLongStuck, UnstuckAction::Hearth, BandOf(23), 1001);
        counters.Unstuck(UnstuckSource::MoveLongStuck, UnstuckAction::Repop, BandOf(23), 1001);
        counters.Unstuck(UnstuckSource::PosStuck, UnstuckAction::Park, BandOf(7), 1002);
        UnstuckSnapshot const u = counters.TakeUnstuck();
        Require(u.bySource[std::size_t(UnstuckSource::MoveLongStuck)] == 2 && u.bySource[std::size_t(UnstuckSource::PosStuck)] == 1, "sources");
        Require(u.byAction[std::size_t(UnstuckAction::Hearth)] == 1 && u.byAction[std::size_t(UnstuckAction::Repop)] == 1 &&
            u.byAction[std::size_t(UnstuckAction::Park)] == 1, "actions");
        Require(u.byBand[4] == 2 && u.byBand[1] == 1 && u.bots == 2, "bands and distinct bots");
        std::string const line = FormatUnstuck(u, 60, t);
        Require(Has(line, "move_long_stuck=2") && Has(line, "posstuck=1") && Has(line, "events=3 bots=2") && Has(line, "by_band=b1:1,b4:2"), "unstuck line");
        UnstuckSnapshot const again = counters.TakeUnstuck();
        Require(again.bots == 0 && again.bySource[std::size_t(UnstuckSource::MoveLongStuck)] == 0, "Take resets");

        counters.Death(DeathCause::Creature, BandOf(12), 3, true, 5);
        counters.Death(DeathCause::Fall, BandOf(12), 0, false, 5);
        DeathSnapshot const d = counters.TakeDeaths();
        Require(d.byCause[std::size_t(DeathCause::Creature)] == 1 && d.byCause[std::size_t(DeathCause::Fall)] == 1 && d.addsSum == 3 &&
            d.onRoute == 1 && d.atDest == 1 && d.bots == 1 && d.byBand[2] == 2, "deaths");

        counters.QuestAccepted(BandOf(3));
        counters.QuestTurnedIn(BandOf(3));
        counters.QuestObjectivesDone(BandOf(3));
        counters.QuestAbandoned(BandOf(40));
        counters.LevelUp(BandOf(4));
        counters.QuestFailedTimer();
        counters.Xp(250);
        counters.Xp(50);
        counters.QuestAccepted(99);   // no such band: ignored
        QuestSnapshot const q = counters.TakeQuests();
        Require(q.accepted[0] == 1 && q.turnedIn[0] == 1 && q.objectivesDone[0] == 1 && q.abandoned[8] == 1 && q.levelUps[0] == 1 &&
            q.failedTimer == 1 && q.xp == 300, "quests");

        counters.Trip(TripPurpose::Objective, TripResult::Arrived, 25);
        counters.Trip(TripPurpose::Objective, TripResult::Arrived, 100);
        counters.Trip(TripPurpose::Objective, TripResult::Expired, 700);
        TripSnapshot const tr = counters.TakeTrips();
        std::string const trips = FormatTrips(tr, 60, t);
        Require(Has(trips, "objective_n=3 objective_ok=2 objective_p50=120 objective_p90=720") && Has(trips, "trips=3"), "trip line");

        counters.Idle(Reason::QuestTravel, BandOf(6), 60);
        counters.Idle(Reason::IdleNoTarget, BandOf(6), 30);
        counters.Idle(Reason::IdleResting, BandOf(52), 10);
        IdleSnapshot const i = counters.TakeIdle();
        Require(i.samples == 3 && i.seconds[std::size_t(Reason::QuestTravel)] == 60 && i.idleSecondsByBand[1] == 30 &&
            i.sampledSecondsByBand[1] == 90 && i.idleSecondsByBand[10] == 10, "idle");
        Require(Has(FormatIdle(i, 60, t), "idle_s=40"), "idle seconds are the idle reasons only");
    }

    // Many map threads at once: nothing is lost.
    {
        Counters counters;
        std::vector<std::thread> threads;
        for (int k = 0; k < 8; ++k)
            threads.emplace_back([&counters, k]()
            {
                for (int n = 0; n < 10000; ++n)
                {
                    counters.Unstuck(UnstuckSource::MoveStuck, UnstuckAction::Reset, std::size_t(k % 3), std::uint32_t(k));
                    counters.Trip(TripPurpose::Grind, TripResult::Arrived, std::uint32_t(n % 90));
                }
            });
        for (std::thread& th : threads)
            th.join();
        UnstuckSnapshot const u = counters.TakeUnstuck();
        Require(u.bySource[std::size_t(UnstuckSource::MoveStuck)] == 80000 && u.bots == 8, "80000 unstuck events, 8 bots");
        TripSnapshot const tr = counters.TakeTrips();
        std::uint64_t n = 0;
        for (std::uint32_t c : tr.hist[std::size_t(TripPurpose::Grind)])
            n += c;
        Require(n == 80000 && tr.results[std::size_t(TripPurpose::Grind)][std::size_t(TripResult::Arrived)] == 80000, "80000 trips");
    }

    // Event line formats.
    Require(FormatUnstuckEvent(t, 12, 34, UnstuckSource::StuckCombat, UnstuckAction::Teleport, 1, 17, 100.4f, -200.6f) ==
        "2023-11-14T22:13:20Z [Unstuck] state=event bot=12 level=34 source=stuck_combat action=teleport map=1 zone=17 x=100 y=-201", "unstuck event");
    Require(FormatDeathEvent(t, 12, 34, 0, 12, 1.0f, 2.0f, 1234, DeathCause::Creature, 3, true, "objective") ==
        "2023-11-14T22:13:20Z [Death] state=event bot=12 level=34 map=0 zone=12 x=1 y=2 killer_entry=1234 cause=creature attackers=3 "
        "where=on_route travel_purpose=objective", "death event");
    Require(FormatTripEvent(t, 12, 34, TripPurpose::TurnIn, TripResult::Arrived, 95, 300, 1, 17) ==
        "2023-11-14T22:13:20Z [Trip] state=event bot=12 level=34 purpose=turnin result=arrived seconds=95 dist_start=300 map=1 zone=17",
        "trip event");

    std::cout << "telemetry_policy_tests passed\n";
    return 0;
}
