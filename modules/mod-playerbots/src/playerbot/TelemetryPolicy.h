#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>
#include <unordered_set>

// twow-repo#640 (TELE-01) telemetry v1 (OB-00 order 25.10.2026, basis telemetry-audit/REPORT.md section 6): ONE switch
// (AiPlayerbot.Telemetry.Enable, default 0) and one small dated key=value file instead of one switch and one server-log line
// family per question. Pure rules here (no game types, no config reads, no file I/O), so every format and rule is a unit test:
// the line builder, the per-minute event budget, the trip histogram, the counters and the line formats. The sink (file, mutex,
// flush) and the hooks live in Telemetry.cpp and next to the places that already know the facts.
//
// Rules of the file:
//   - one line is "<UTC time> [Tag] key=value key=value ...", the time as 2026-10-25T03:12:45Z, so sorting and awk work;
//   - minute lines are written EVERY minute, also with zeros (a missing line means "no data", never "nothing happened");
//   - event lines (one unstuck, one death, one trip) have a budget per minute; what the budget drops is counted in dropped=;
//   - the counters are relaxed atomics, the lines are written once a minute on the world thread.
namespace ai::telemetry
{
// ---- bands: level / 5, like [BotActivityMin] and [GrindPick] (L0-4 .. L55-59, L60 and above in the last one) ----
constexpr std::size_t Bands = 13;

inline std::size_t BandOf(std::uint32_t level)
{
    std::size_t const band = std::size_t(level / 5);
    return band < Bands ? band : Bands - 1;
}

// ---- time ----
inline std::string IsoUtc(std::time_t t)
{
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &t);
#else
    gmtime_r(&t, &utc);
#endif
    char buf[24];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf;
}

inline std::string DateUtc(std::time_t t)
{
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &t);
#else
    gmtime_r(&t, &utc);
#endif
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &utc);
    return buf;
}

// "telemetry" -> "telemetry-2026-10-25.log"; "telemetry.log" -> "telemetry-2026-10-25.log"; a directory part is kept; a path that
// tries to leave the logs directory is the caller's to refuse (IsPlainFileName).
inline std::string DatedFileName(std::string const& base, std::time_t t)
{
    std::string stem = base.empty() ? std::string("telemetry") : base;
    std::string ext = ".log";
    std::size_t const dot = stem.rfind('.');
    std::size_t const slash = stem.find_last_of("/\\");
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash) && dot > 0)
    {
        ext = stem.substr(dot);
        stem.resize(dot);
    }
    return stem + "-" + DateUtc(t) + ext;
}

// The file lives in the logs directory: a bare name, no directory part, no "..".
inline bool IsPlainFileName(std::string const& name)
{
    return !name.empty() && name.find_first_of("/\\") == std::string::npos && name.find("..") == std::string::npos;
}

// ---- the line ----
class Line
{
public:
    Line(char const* tag, std::time_t now) : text(IsoUtc(now) + " [" + tag + "]") {}

    Line& U(char const* key, std::uint64_t value)
    {
        text += ' ';
        text += key;
        text += '=';
        text += std::to_string(value);
        return *this;
    }

    Line& S(char const* key, std::string const& value)
    {
        text += ' ';
        text += key;
        text += '=';
        text += value;
        return *this;
    }

    Line& F(char const* key, double value, int digits = 1)
    {
        char buf[48];
        std::snprintf(buf, sizeof(buf), " %s=%.*f", key, digits, value);
        text += buf;
        return *this;
    }

    // "b2:3,b3:5": the non-zero bands of a per-band array, nothing (an empty value "-") for all zeros.
    template <typename Array>
    Line& Bandsv(char const* key, Array const& perBand)
    {
        std::string value;
        for (std::size_t b = 0; b < Bands && b < perBand.size(); ++b)
            if (perBand[b])
            {
                if (!value.empty())
                    value += ',';
                value += "b" + std::to_string(b) + ":" + std::to_string(std::uint64_t(perBand[b]));
            }
        return S(key, value.empty() ? std::string("-") : value);
    }

    std::string const& str() const { return text; }

private:
    std::string text;
};

// ---- budget of an event line per minute ----
struct MinuteBudget
{
    std::atomic<std::uint64_t> minute{0};
    std::atomic<std::uint32_t> used{0};
    std::atomic<std::uint32_t> dropped{0};

    // True while this minute's budget holds. A new minute starts a new budget; what was refused is counted for the minute line.
    bool Take(std::uint64_t nowSeconds, std::uint32_t perMinute)
    {
        std::uint64_t const now = nowSeconds / 60;
        std::uint64_t seen = minute.load(std::memory_order_relaxed);
        if (seen != now && minute.compare_exchange_strong(seen, now, std::memory_order_relaxed))
            used.store(0, std::memory_order_relaxed);
        if (used.fetch_add(1, std::memory_order_relaxed) < perMinute)
            return true;
        dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    std::uint32_t TakeDropped() { return dropped.exchange(0, std::memory_order_relaxed); }
};

// ---- trip histogram: seconds in fixed buckets (median and p90 as the upper edge of the bucket they fall into) ----
constexpr std::size_t HistBuckets = 16;
constexpr std::array<std::uint32_t, HistBuckets - 1> HistEdges = {5, 10, 20, 30, 45, 60, 90, 120, 180, 300, 480, 720, 1200, 1800, 3600};

inline std::size_t HistBucketOf(std::uint32_t seconds)
{
    for (std::size_t i = 0; i < HistEdges.size(); ++i)
        if (seconds <= HistEdges[i])
            return i;
    return HistBuckets - 1;
}

// The upper edge of the bucket holding the p-th percentile (0..100); the open last bucket reports its lower edge. 0 for no samples.
inline std::uint32_t HistPercentile(std::array<std::uint32_t, HistBuckets> const& counts, unsigned percentile)
{
    std::uint64_t total = 0;
    for (std::uint32_t c : counts)
        total += c;
    if (!total)
        return 0;
    std::uint64_t const want = (total * percentile + 99) / 100;   // ceil
    std::uint64_t seen = 0;
    for (std::size_t i = 0; i < HistBuckets; ++i)
    {
        seen += counts[i];
        if (seen >= (want ? want : 1))
            return i < HistEdges.size() ? HistEdges[i] : HistEdges.back();
    }
    return HistEdges.back();
}

// ---- T3 [Unstuck]: where a bot was got moving again, by source and by action ----
enum class UnstuckSource : std::uint8_t
{
    MoveStuck, MoveLongStuck, CombatStuck, CombatLongStuck, UnstuckDefault,   // M19, UnstuckAction (the upstream chain)
    PosStuck, QuestRescue, S7LeaderStuck, S7NoProgress, ReachIgnore, ReachPlayerMaster, StuckCombat,
    Count
};

constexpr std::size_t UnstuckSources = std::size_t(UnstuckSource::Count);

inline char const* Name(UnstuckSource s)
{
    switch (s)
    {
        case UnstuckSource::MoveStuck: return "move_stuck";
        case UnstuckSource::MoveLongStuck: return "move_long_stuck";
        case UnstuckSource::CombatStuck: return "combat_stuck";
        case UnstuckSource::CombatLongStuck: return "combat_long_stuck";
        case UnstuckSource::UnstuckDefault: return "unstuck_default";
        case UnstuckSource::PosStuck: return "posstuck";
        case UnstuckSource::QuestRescue: return "quest_rescue";
        case UnstuckSource::S7LeaderStuck: return "s7_leader_stuck";
        case UnstuckSource::S7NoProgress: return "s7_no_progress";
        case UnstuckSource::ReachIgnore: return "reach_ignore";
        case UnstuckSource::ReachPlayerMaster: return "reach_player_master";
        case UnstuckSource::StuckCombat: return "stuck_combat";
        default: return "none";
    }
}

enum class UnstuckAction : std::uint8_t { Reset, Hearth, Repop, Homebind, Teleport, Park, Ignore, None, Count };

constexpr std::size_t UnstuckActions = std::size_t(UnstuckAction::Count);

inline char const* Name(UnstuckAction a)
{
    switch (a)
    {
        case UnstuckAction::Reset: return "reset";
        case UnstuckAction::Hearth: return "hearth";
        case UnstuckAction::Repop: return "repop";
        case UnstuckAction::Homebind: return "homebind";
        case UnstuckAction::Teleport: return "teleport";
        case UnstuckAction::Park: return "park";
        case UnstuckAction::Ignore: return "ignore";
        default: return "none";
    }
}

// The upstream UnstuckAction gets the source as text (Event::getSource). Same order as its if-chain; "move long stuck" does not
// contain "move stuck" and "combat long stuck" does not contain "combat stuck", so each text maps to exactly one source.
inline UnstuckSource SourceFromUnstuckText(std::string const& text)
{
    if (text.find("move stuck") != std::string::npos)
        return UnstuckSource::MoveStuck;
    if (text.find("move long stuck") != std::string::npos)
        return UnstuckSource::MoveLongStuck;
    if (text.find("combat stuck") != std::string::npos)
        return UnstuckSource::CombatStuck;
    if (text.find("combat long stuck") != std::string::npos)
        return UnstuckSource::CombatLongStuck;
    return UnstuckSource::UnstuckDefault;
}

// ---- T6 [Death]: what killed the bot ----
enum class DeathCause : std::uint8_t { Creature, Fall, Drown, Lava, Other, Count };

constexpr std::size_t DeathCauses = std::size_t(DeathCause::Count);

inline char const* Name(DeathCause c)
{
    switch (c)
    {
        case DeathCause::Creature: return "creature";
        case DeathCause::Fall: return "fall";
        case DeathCause::Drown: return "drown";
        case DeathCause::Lava: return "lava";
        default: return "other";
    }
}

// ---- T5 [Trip]: what the bot travelled for, and how the trip ended ----
enum class TripPurpose : std::uint8_t { QuestGiver, Objective, TurnIn, Grind, Vendor, Trainer, Gather, Explore, Other, Count };

constexpr std::size_t TripPurposes = std::size_t(TripPurpose::Count);

inline char const* Name(TripPurpose p)
{
    switch (p)
    {
        case TripPurpose::QuestGiver: return "quest_giver";
        case TripPurpose::Objective: return "objective";
        case TripPurpose::TurnIn: return "turnin";
        case TripPurpose::Grind: return "grind";
        case TripPurpose::Vendor: return "vendor";
        case TripPurpose::Trainer: return "trainer";
        case TripPurpose::Gather: return "gather";
        case TripPurpose::Explore: return "explore";
        default: return "other";
    }
}

enum class TripResult : std::uint8_t { Arrived, Expired, Abandoned, Count };

constexpr std::size_t TripResults = std::size_t(TripResult::Count);

inline char const* Name(TripResult r)
{
    switch (r)
    {
        case TripResult::Arrived: return "arrived";
        case TripResult::Expired: return "expired";
        default: return "abandoned";
    }
}

// TravelDestinationPurpose is a bit mask (strategy/values/TravelValues.h); the caller hands the bits over so this header needs no game include.
namespace purpose_bits
{
constexpr std::uint32_t QuestGiver = 1u << 0, QuestObjectives = (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4), QuestTaker = 1u << 5,
    Trainer = 1u << 7, Repair = 1u << 8, Vendor = 1u << 9, AH = 1u << 10, Mail = 1u << 11, Grind = 1u << 12,
    GatherSkinning = 1u << 14, GatherMining = 1u << 15, GatherHerbalism = 1u << 16, GatherFishing = 1u << 17, Explore = 1u << 18;
}

inline TripPurpose PurposeFromBits(std::uint32_t bits)
{
    using namespace purpose_bits;
    if (bits & QuestTaker)
        return TripPurpose::TurnIn;
    if (bits & QuestObjectives)
        return TripPurpose::Objective;
    if (bits & QuestGiver)
        return TripPurpose::QuestGiver;
    if (bits & Grind)
        return TripPurpose::Grind;
    if (bits & (Vendor | Repair | AH | Mail))
        return TripPurpose::Vendor;
    if (bits & Trainer)
        return TripPurpose::Trainer;
    if (bits & (GatherSkinning | GatherMining | GatherHerbalism | GatherFishing))
        return TripPurpose::Gather;
    if (bits & Explore)
        return TripPurpose::Explore;
    return TripPurpose::Other;
}

// TravelStatus (TravelMgr.h): NONE 0, PREPARE 1, READY 2, TRAVEL 3, WORK 4, COOLDOWN 5, EXPIRED 6. A trip is the stay in TRAVEL.
// Returns true and the result when the move from status "from" to status "to" ends a trip that was running.
inline bool TripEnds(std::uint8_t from, std::uint8_t to, TripResult& result)
{
    constexpr std::uint8_t Travel = 3, Work = 4;
    if (from != Travel || to == Travel)
        return false;
    result = to == Work ? TripResult::Arrived : (to == 6 ? TripResult::Expired : TripResult::Abandoned);
    return true;
}

// ---- T4 [IdleWhy]: where the bot's seconds went; idle is split by the reason that can be read cheaply ----
enum class Reason : std::uint8_t
{
    QuestTravel, QuestWork, Grind, GrindIdle, Stuck, Combat, Other, IdleNoTarget, IdleCooldown, IdleExpired, IdleResting, IdleUnknown,
    Dead, Parked, Group, Count
};

constexpr std::size_t Reasons = std::size_t(Reason::Count);

inline char const* Name(Reason r)
{
    switch (r)
    {
        case Reason::QuestTravel: return "quest_travel";
        case Reason::QuestWork: return "quest_work";
        case Reason::Grind: return "grind";
        case Reason::GrindIdle: return "grind_idle";
        case Reason::Stuck: return "stuck";
        case Reason::Combat: return "combat";
        case Reason::Other: return "other";
        case Reason::IdleNoTarget: return "idle_no_target";
        case Reason::IdleCooldown: return "idle_cooldown";
        case Reason::IdleExpired: return "idle_expired";
        case Reason::IdleResting: return "idle_resting";
        case Reason::IdleUnknown: return "idle_unknown";
        case Reason::Dead: return "dead";
        case Reason::Parked: return "parked";
        default: return "group";
    }
}

inline bool IsIdle(Reason r)
{
    return r == Reason::IdleNoTarget || r == Reason::IdleCooldown || r == Reason::IdleExpired || r == Reason::IdleResting ||
        r == Reason::IdleUnknown;
}

// The idle reason from the travel status when the bot has no active target: 0 NONE = no target, 5 COOLDOWN, 6 EXPIRED; a bot that
// sits or rests is resting whatever its target says.
inline Reason IdleReasonOf(std::uint8_t travelStatus, bool resting)
{
    if (resting)
        return Reason::IdleResting;
    switch (travelStatus)
    {
        case 0: return Reason::IdleNoTarget;
        case 5: return Reason::IdleCooldown;
        case 6: return Reason::IdleExpired;
        default: return Reason::IdleUnknown;
    }
}

// ---- distinct bots of a minute (rare events only: an unstuck, a death) ----
class DistinctBots
{
public:
    void Add(std::uint32_t guid)
    {
        std::lock_guard<std::mutex> guard(mutex);
        guids.insert(guid);
    }

    std::uint32_t Take()
    {
        std::lock_guard<std::mutex> guard(mutex);
        std::uint32_t const n = std::uint32_t(guids.size());
        guids.clear();
        return n;
    }

private:
    std::mutex mutex;
    std::unordered_set<std::uint32_t> guids;
};

// ---- the counters: any thread adds (relaxed), the world thread takes once a minute ----
template <std::size_t N>
using Counts = std::array<std::atomic<std::uint32_t>, N>;

template <std::size_t N>
std::array<std::uint32_t, N> TakeAll(Counts<N>& counts)
{
    std::array<std::uint32_t, N> out{};
    for (std::size_t i = 0; i < N; ++i)
        out[i] = counts[i].exchange(0, std::memory_order_relaxed);
    return out;
}

struct UnstuckSnapshot
{
    std::array<std::uint32_t, UnstuckSources> bySource{};
    std::array<std::uint32_t, UnstuckActions> byAction{};
    std::array<std::uint32_t, Bands> byBand{};
    std::uint32_t bots = 0;
    std::uint32_t dropped = 0;
};

struct DeathSnapshot
{
    std::array<std::uint32_t, DeathCauses> byCause{};
    std::array<std::uint32_t, Bands> byBand{};
    std::uint32_t addsSum = 0;
    std::uint32_t onRoute = 0;
    std::uint32_t atDest = 0;
    std::uint32_t bots = 0;
    std::uint32_t dropped = 0;
};

struct QuestSnapshot
{
    std::array<std::uint32_t, Bands> accepted{}, objectivesDone{}, turnedIn{}, abandoned{}, levelUps{};
    std::uint32_t failedTimer = 0;
    std::uint64_t xp = 0;
};

struct TripSnapshot
{
    std::array<std::array<std::uint32_t, HistBuckets>, TripPurposes> hist{};
    std::array<std::array<std::uint32_t, TripResults>, TripPurposes> results{};
    std::uint32_t dropped = 0;
};

struct IdleSnapshot
{
    std::array<std::uint32_t, Reasons> seconds{};
    std::array<std::uint32_t, Bands> idleSecondsByBand{};
    std::array<std::uint32_t, Bands> sampledSecondsByBand{};
    std::uint32_t samples = 0;
};

class Counters
{
public:
    // T3
    void Unstuck(UnstuckSource source, UnstuckAction action, std::size_t band, std::uint32_t guid)
    {
        bySource[std::size_t(source)].fetch_add(1, std::memory_order_relaxed);
        byAction[std::size_t(action)].fetch_add(1, std::memory_order_relaxed);
        if (band < Bands)
            unstuckBand[band].fetch_add(1, std::memory_order_relaxed);
        unstuckBots.Add(guid);
    }

    // T6
    void Death(DeathCause cause, std::size_t band, std::uint32_t adds, bool onRoute, std::uint32_t guid)
    {
        byCause[std::size_t(cause)].fetch_add(1, std::memory_order_relaxed);
        if (band < Bands)
            deathBand[band].fetch_add(1, std::memory_order_relaxed);
        addsSum.fetch_add(adds, std::memory_order_relaxed);
        (onRoute ? onRouteDeaths : atDestDeaths).fetch_add(1, std::memory_order_relaxed);
        deathBots.Add(guid);
    }

    // T2
    void QuestAccepted(std::size_t band) { Bump(accepted, band); }
    void QuestObjectivesDone(std::size_t band) { Bump(objectivesDone, band); }
    void QuestTurnedIn(std::size_t band) { Bump(turnedIn, band); }
    void QuestAbandoned(std::size_t band) { Bump(abandoned, band); }
    void LevelUp(std::size_t band) { Bump(levelUps, band); }
    void QuestFailedTimer() { failedTimer.fetch_add(1, std::memory_order_relaxed); }
    void Xp(std::uint64_t amount) { xp.fetch_add(amount, std::memory_order_relaxed); }

    // T5
    void Trip(TripPurpose purpose, TripResult result, std::uint32_t seconds)
    {
        hist[std::size_t(purpose)][HistBucketOf(seconds)].fetch_add(1, std::memory_order_relaxed);
        tripResults[std::size_t(purpose)][std::size_t(result)].fetch_add(1, std::memory_order_relaxed);
    }

    // T4
    void Idle(Reason reason, std::size_t band, std::uint32_t seconds)
    {
        idleSeconds[std::size_t(reason)].fetch_add(seconds, std::memory_order_relaxed);
        if (band < Bands)
        {
            sampled[band].fetch_add(seconds, std::memory_order_relaxed);
            if (IsIdle(reason))
                idleBand[band].fetch_add(seconds, std::memory_order_relaxed);
        }
        samples.fetch_add(1, std::memory_order_relaxed);
    }

    UnstuckSnapshot TakeUnstuck()
    {
        UnstuckSnapshot s;
        s.bySource = TakeAll(bySource);
        s.byAction = TakeAll(byAction);
        s.byBand = TakeAll(unstuckBand);
        s.bots = unstuckBots.Take();
        s.dropped = unstuckBudget.TakeDropped();
        return s;
    }

    DeathSnapshot TakeDeaths()
    {
        DeathSnapshot s;
        s.byCause = TakeAll(byCause);
        s.byBand = TakeAll(deathBand);
        s.addsSum = addsSum.exchange(0, std::memory_order_relaxed);
        s.onRoute = onRouteDeaths.exchange(0, std::memory_order_relaxed);
        s.atDest = atDestDeaths.exchange(0, std::memory_order_relaxed);
        s.bots = deathBots.Take();
        s.dropped = deathBudget.TakeDropped();
        return s;
    }

    QuestSnapshot TakeQuests()
    {
        QuestSnapshot s;
        s.accepted = TakeAll(accepted);
        s.objectivesDone = TakeAll(objectivesDone);
        s.turnedIn = TakeAll(turnedIn);
        s.abandoned = TakeAll(abandoned);
        s.levelUps = TakeAll(levelUps);
        s.failedTimer = failedTimer.exchange(0, std::memory_order_relaxed);
        s.xp = xp.exchange(0, std::memory_order_relaxed);
        return s;
    }

    TripSnapshot TakeTrips()
    {
        TripSnapshot s;
        for (std::size_t p = 0; p < TripPurposes; ++p)
        {
            s.hist[p] = TakeAll(hist[p]);
            s.results[p] = TakeAll(tripResults[p]);
        }
        s.dropped = tripBudget.TakeDropped();
        return s;
    }

    IdleSnapshot TakeIdle()
    {
        IdleSnapshot s;
        s.seconds = TakeAll(idleSeconds);
        s.idleSecondsByBand = TakeAll(idleBand);
        s.sampledSecondsByBand = TakeAll(sampled);
        s.samples = samples.exchange(0, std::memory_order_relaxed);
        return s;
    }

    MinuteBudget unstuckBudget, deathBudget, tripBudget;

private:
    static void Bump(Counts<Bands>& counts, std::size_t band)
    {
        if (band < Bands)
            counts[band].fetch_add(1, std::memory_order_relaxed);
    }

    Counts<UnstuckSources> bySource{};
    Counts<UnstuckActions> byAction{};
    Counts<Bands> unstuckBand{};
    DistinctBots unstuckBots;
    Counts<DeathCauses> byCause{};
    Counts<Bands> deathBand{};
    std::atomic<std::uint32_t> addsSum{0}, onRouteDeaths{0}, atDestDeaths{0};
    DistinctBots deathBots;
    Counts<Bands> accepted{}, objectivesDone{}, turnedIn{}, abandoned{}, levelUps{};
    std::atomic<std::uint32_t> failedTimer{0};
    std::atomic<std::uint64_t> xp{0};
    std::array<Counts<HistBuckets>, TripPurposes> hist{};
    std::array<Counts<TripResults>, TripPurposes> tripResults{};
    Counts<Reasons> idleSeconds{};
    Counts<Bands> idleBand{}, sampled{};
    std::atomic<std::uint32_t> samples{0};
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}

// ---- the minute lines (one each, every minute, zeros included) ----
inline std::string FormatUnstuck(UnstuckSnapshot const& s, std::uint32_t windowSeconds, std::time_t now)
{
    Line line("Unstuck", now);
    line.S("state", "minute").U("window_s", windowSeconds);
    std::uint64_t total = 0;
    for (std::size_t i = 0; i < UnstuckSources; ++i)
    {
        line.U(Name(UnstuckSource(i)), s.bySource[i]);
        total += s.bySource[i];
    }
    for (std::size_t i = 0; i < UnstuckActions; ++i)
        line.U((std::string("act_") + Name(UnstuckAction(i))).c_str(), s.byAction[i]);
    line.U("events", total).U("bots", s.bots).U("dropped", s.dropped).Bandsv("by_band", s.byBand);
    return line.str();
}

inline std::string FormatDeaths(DeathSnapshot const& s, std::uint32_t windowSeconds, std::time_t now)
{
    Line line("Death", now);
    line.S("state", "minute").U("window_s", windowSeconds);
    std::uint64_t total = 0;
    for (std::size_t i = 0; i < DeathCauses; ++i)
    {
        line.U(Name(DeathCause(i)), s.byCause[i]);
        total += s.byCause[i];
    }
    line.U("deaths", total).U("bots", s.bots).U("adds_sum", s.addsSum).U("on_route", s.onRoute).U("at_dest", s.atDest)
        .U("dropped", s.dropped).Bandsv("by_band", s.byBand);
    return line.str();
}

inline std::string FormatQuests(QuestSnapshot const& s, std::uint32_t windowSeconds, std::time_t now)
{
    auto sum = [](std::array<std::uint32_t, Bands> const& a)
    {
        std::uint64_t t = 0;
        for (std::uint32_t v : a)
            t += v;
        return t;
    };
    Line line("Quest", now);
    line.S("state", "minute").U("window_s", windowSeconds).U("accepted", sum(s.accepted)).U("objectives_done", sum(s.objectivesDone))
        .U("turned_in", sum(s.turnedIn)).U("abandoned", sum(s.abandoned)).U("failed_timer", s.failedTimer).U("xp", s.xp)
        .U("level_ups", sum(s.levelUps)).Bandsv("accepted_b", s.accepted).Bandsv("turned_in_b", s.turnedIn)
        .Bandsv("abandoned_b", s.abandoned).Bandsv("level_ups_b", s.levelUps);
    return line.str();
}

inline std::string FormatTrips(TripSnapshot const& s, std::uint32_t windowSeconds, std::time_t now)
{
    Line line("Trip", now);
    line.S("state", "minute").U("window_s", windowSeconds);
    std::uint64_t all = 0;
    for (std::size_t p = 0; p < TripPurposes; ++p)
    {
        std::uint64_t n = 0;
        for (std::uint32_t c : s.hist[p])
            n += c;
        all += n;
        std::string const name = Name(TripPurpose(p));
        line.U((name + "_n").c_str(), n)
            .U((name + "_ok").c_str(), s.results[p][std::size_t(TripResult::Arrived)])
            .U((name + "_p50").c_str(), HistPercentile(s.hist[p], 50))
            .U((name + "_p90").c_str(), HistPercentile(s.hist[p], 90));
    }
    line.U("trips", all).U("dropped", s.dropped);
    return line.str();
}

inline std::string FormatIdle(IdleSnapshot const& s, std::uint32_t windowSeconds, std::time_t now)
{
    Line line("IdleWhy", now);
    line.S("state", "minute").U("window_s", windowSeconds).U("samples", s.samples);
    std::uint64_t idle = 0;
    for (std::size_t i = 0; i < Reasons; ++i)
    {
        line.U((std::string(Name(Reason(i))) + "_s").c_str(), s.seconds[i]);
        if (IsIdle(Reason(i)))
            idle += s.seconds[i];
    }
    line.U("idle_s", idle).Bandsv("idle_s_b", s.idleSecondsByBand).Bandsv("sampled_s_b", s.sampledSecondsByBand);
    return line.str();
}

// The event lines (budgeted).
inline std::string FormatUnstuckEvent(std::time_t now, std::uint32_t guid, std::uint32_t level, UnstuckSource source, UnstuckAction action,
    std::uint32_t map, std::uint32_t zone, float x, float y)
{
    Line line("Unstuck", now);
    line.S("state", "event").U("bot", guid).U("level", level).S("source", Name(source)).S("action", Name(action)).U("map", map)
        .U("zone", zone).F("x", x, 0).F("y", y, 0);
    return line.str();
}

inline std::string FormatDeathEvent(std::time_t now, std::uint32_t guid, std::uint32_t level, std::uint32_t map, std::uint32_t zone, float x,
    float y, std::int64_t killerEntry, DeathCause cause, std::uint32_t attackers, bool onRoute, std::string const& purpose)
{
    Line line("Death", now);
    line.S("state", "event").U("bot", guid).U("level", level).U("map", map).U("zone", zone).F("x", x, 0).F("y", y, 0)
        .S("killer_entry", std::to_string(killerEntry)).S("cause", Name(cause)).U("attackers", attackers)
        .S("where", onRoute ? "on_route" : "at_dest").S("travel_purpose", purpose);
    return line.str();
}

inline std::string FormatTripEvent(std::time_t now, std::uint32_t guid, std::uint32_t level, TripPurpose purpose, TripResult result,
    std::uint32_t seconds, std::uint32_t distStart, std::uint32_t map, std::uint32_t zone)
{
    Line line("Trip", now);
    line.S("state", "event").U("bot", guid).U("level", level).S("purpose", Name(purpose)).S("result", Name(result)).U("seconds", seconds)
        .U("dist_start", distStart).U("map", map).U("zone", zone);
    return line.str();
}
}
