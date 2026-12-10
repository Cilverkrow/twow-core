#include "playerbot/Telemetry.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PlayerbotAI.h"
#include "Map.h"
#include "Group.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>

// twow-repo#640 (TELE-01) telemetry v1, see Telemetry.h and TelemetryPolicy.h.
namespace ai::telemetry
{
namespace
{
struct Sink
{
    std::mutex mutex;
    std::string base = "telemetry";
    std::string logsDir;
    std::string openDate;       // the UTC day of the open file
    FILE* file = nullptr;
    std::chrono::steady_clock::time_point lastFlush = std::chrono::steady_clock::now();
    bool dirty = false;
    std::time_t lastError = 0;
};

Sink& TheSink()
{
    static Sink sink;
    return sink;
}

// The sink's mutex is held by the caller.
void CloseLocked(Sink& sink)
{
    if (sink.file)
    {
        fflush(sink.file);
        fclose(sink.file);
        sink.file = nullptr;
    }
    sink.openDate.clear();
    sink.dirty = false;
}

void FlushLocked(Sink& sink)
{
    if (sink.file && sink.dirty)
    {
        fflush(sink.file);
        sink.dirty = false;
    }
    sink.lastFlush = std::chrono::steady_clock::now();
}

bool BotCountsForTelemetry(Player* bot)
{
    return bot != nullptr;
}
}

void Configure(bool enable, std::string const& file)
{
    Sink& sink = TheSink();
    std::lock_guard<std::mutex> guard(sink.mutex);
    std::string name = file.empty() ? std::string("telemetry") : file;
    if (!IsPlainFileName(name))
    {
        sLog.outError("[Telemetry] AiPlayerbot.Telemetry.File '%s' is not a plain file name (no directory part, no ..): using 'telemetry'", name.c_str());
        name = "telemetry";
    }
    std::string dir = sConfig.GetStringDefault("LogsDir");
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
        dir += '/';
    if (name != sink.base || dir != sink.logsDir)
        CloseLocked(sink);   // a changed name or directory opens a new file on the next line
    sink.base = name;
    sink.logsDir = dir;
    if (!enable)
        CloseLocked(sink);
    EnabledFlag().store(enable, std::memory_order_relaxed);
}

void Write(std::string const& line)
{
    if (!Enabled())
        return;
    Sink& sink = TheSink();
    std::lock_guard<std::mutex> guard(sink.mutex);
    std::time_t const now = std::time(nullptr);
    std::string const day = DateUtc(now);
    if (!sink.file || sink.openDate != day)
    {
        CloseLocked(sink);
        std::string const path = sink.logsDir + DatedFileName(sink.base, now);
        sink.file = fopen(path.c_str(), "a");
        if (!sink.file)
        {
            // Tell once a minute at most; the line is lost, the game goes on.
            if (now - sink.lastError >= 60)
            {
                sink.lastError = now;
                sLog.outError("[Telemetry] cannot open %s: telemetry lines are dropped until it opens", path.c_str());
            }
            return;
        }
        sink.openDate = day;
    }
    fputs(line.c_str(), sink.file);
    fputc('\n', sink.file);
    sink.dirty = true;
    if (std::chrono::steady_clock::now() - sink.lastFlush >= std::chrono::seconds(1))
        FlushLocked(sink);
}

static void FlushNow()
{
    Sink& sink = TheSink();
    std::lock_guard<std::mutex> guard(sink.mutex);
    FlushLocked(sink);
}

// ---- hooks ----
void OnUnstuck(Player* bot, UnstuckSource source, UnstuckAction action)
{
    if (!Enabled() || !BotCountsForTelemetry(bot))
        return;
    Counters& counters = Global();
    counters.Unstuck(source, action, BandOf(bot->GetLevel()), bot->GetGUIDLow());
    std::time_t const now = std::time(nullptr);
    if (counters.unstuckBudget.Take(std::uint64_t(now), 30))
        Write(FormatUnstuckEvent(now, bot->GetGUIDLow(), bot->GetLevel(), source, action, bot->GetMapId(), bot->GetZoneId(),
            bot->GetPositionX(), bot->GetPositionY()));
}

void OnUnstuckGuid(std::uint32_t guid, std::uint32_t level, UnstuckSource source, UnstuckAction action)
{
    if (!Enabled())
        return;
    Counters& counters = Global();
    counters.Unstuck(source, action, BandOf(level), guid);
    std::time_t const now = std::time(nullptr);
    if (counters.unstuckBudget.Take(std::uint64_t(now), 30))
        Write(FormatUnstuckEvent(now, guid, level, source, action, 0, 0, 0.0f, 0.0f));
}

void OnDeath(Player* bot, std::int64_t killerEntry, std::uint32_t attackers, bool onRoute, TripPurpose purpose, DeathCause cause)
{
    if (!Enabled() || !BotCountsForTelemetry(bot))
        return;
    Counters& counters = Global();
    counters.Death(cause, BandOf(bot->GetLevel()), attackers, onRoute, bot->GetGUIDLow());
    std::time_t const now = std::time(nullptr);
    if (counters.deathBudget.Take(std::uint64_t(now), 120))
        Write(FormatDeathEvent(now, bot->GetGUIDLow(), bot->GetLevel(), bot->GetMapId(), bot->GetZoneId(), bot->GetPositionX(),
            bot->GetPositionY(), killerEntry, cause, attackers, onRoute, Name(purpose)));
}

void OnBotEvent(PlayerbotAI* ai, std::string const& eventName, std::string const& info1, std::string const& info2)
{
    if (!Enabled() || !ai)
        return;
    Player* const bot = ai->GetBot();
    if (!bot)
        return;
    std::size_t const band = BandOf(bot->GetLevel());
    Counters& counters = Global();
    if (eventName == "AcceptQuestAction" || eventName == "AcceptQuestShareAction")
        counters.QuestAccepted(band);
    else if (eventName == "QuestUpdateCompleteAction")
        counters.QuestObjectivesDone(band);
    else if (eventName == "TalkToQuestGiverAction")
        counters.QuestTurnedIn(band);
    else if (eventName == "QuestUpdateFailedTimerAction")
        counters.QuestFailedTimer();
    else if (eventName == "XpGainAction")
        OnXp(ai, std::uint32_t(strtoul(info2.c_str(), nullptr, 10)));
    (void) info1;
}

void OnQuestAbandoned(Player* bot)
{
    if (!Enabled() || !BotCountsForTelemetry(bot))
        return;
    Global().QuestAbandoned(BandOf(bot->GetLevel()));
}

void OnXp(PlayerbotAI* ai, std::uint32_t amount)
{
    if (!Enabled() || !ai)
        return;
    Global().Xp(amount);
    ai->telemetryLastXp.store(std::uint32_t(std::time(nullptr)), std::memory_order_relaxed);
}

void OnTrip(Player* bot, TripPurpose purpose, TripResult result, std::uint32_t seconds, std::uint32_t distStart)
{
    if (!Enabled() || !BotCountsForTelemetry(bot))
        return;
    Counters& counters = Global();
    counters.Trip(purpose, result, seconds);
    std::time_t const now = std::time(nullptr);
    if (counters.tripBudget.Take(std::uint64_t(now), 60))
        Write(FormatTripEvent(now, bot->GetGUIDLow(), bot->GetLevel(), purpose, result, seconds, distStart, bot->GetMapId(), bot->GetZoneId()));
}

void OnActivity(Player* bot, Reason reason, std::uint32_t seconds)
{
    if (!Enabled() || !BotCountsForTelemetry(bot))
        return;
    Global().Idle(reason, BandOf(bot->GetLevel()), seconds);
}

void OnLevel(Player* bot, std::uint32_t previousLevel)
{
    if (!Enabled() || !BotCountsForTelemetry(bot))
        return;
    std::uint32_t const level = bot->GetLevel();
    // one count per level gained since the last sample, each in the band of the level it was reached at
    for (std::uint32_t reached = previousLevel + 1; reached <= level && reached <= previousLevel + 10; ++reached)
        Global().LevelUp(BandOf(reached));
}

// ---- the minute report ----
void ReportMinute(std::uint32_t now)
{
    static std::uint32_t lastReport = 0;
    static bool seeded = false;
    if (!Enabled())
    {
        seeded = false;   // the next time it comes on, the first call only seeds the window
        return;
    }
    if (seeded && now < lastReport + 60)
        return;
    Counters& counters = Global();
    std::uint32_t const window = seeded ? now - lastReport : 60;
    lastReport = now;
    if (!seeded)
    {
        // A partial minute is not written: drop what was counted since the switch came on and start the window here.
        counters.TakeUnstuck();
        counters.TakeDeaths();
        counters.TakeQuests();
        counters.TakeTrips();
        counters.TakeIdle();
        seeded = true;
        return;
    }
    std::time_t const t = std::time_t(now);
    Write(FormatUnstuck(counters.TakeUnstuck(), window, t));
    Write(FormatDeaths(counters.TakeDeaths(), window, t));
    Write(FormatQuests(counters.TakeQuests(), window, t));
    Write(FormatTrips(counters.TakeTrips(), window, t));
    Write(FormatIdle(counters.TakeIdle(), window, t));
    FlushNow();
}

// ---- T1 [Census] ----
namespace
{
struct FactionCensus
{
    std::uint32_t online = 0, inWorld = 0, stale = 0, parked = 0, dead = 0, ghost = 0, inGroup = 0, inInstance = 0, inBg = 0, resting = 0,
        noXp60m = 0, noXp24h = 0;
    std::vector<std::uint32_t> levels;
    std::array<std::uint32_t, Bands> byBand{};
};

std::uint32_t Percentile(std::vector<std::uint32_t>& values, unsigned percentile)
{
    if (values.empty())
        return 0;
    std::sort(values.begin(), values.end());
    std::size_t index = (values.size() * percentile) / 100;
    if (index >= values.size())
        index = values.size() - 1;
    return values[index];
}
}

void ReportCensus(CensusInput const& input, std::uint32_t now, bool (*isRosterMember)(std::uint32_t guid, void* context), void* context)
{
    if (!Enabled() || !input.online)
        return;
    static std::uint32_t lastCensus = 0;
    static std::uint32_t censusCount = 0;
    if (lastCensus && now < lastCensus + 60)
        return;
    bool const first = lastCensus == 0;
    lastCensus = now;
    if (first)
        return;   // seeds the clock, like ReportMinute
    ++censusCount;

    FactionCensus census[2];   // 0 Alliance, 1 Horde
    std::uint32_t online = 0;
    for (auto const& entry : *input.online)
    {
        Player* const bot = entry.second;
        if (!bot || !isRosterMember(entry.first, context))
            continue;
        PlayerbotAI* const ai = GetBotAI(bot);
        if (!ai)
            continue;
        ++online;
        FactionCensus& c = census[bot->GetTeam() == ALLIANCE ? 0 : 1];
        ++c.online;
        if (bot->IsInWorld())
            ++c.inWorld;
        if (now > ai->GetLastUpdateTime() && now - ai->GetLastUpdateTime() > 120)
            ++c.stale;
        if (ai->IsParked())
            ++c.parked;
        bool const ghost = bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST);
        if (!bot->IsAlive())
            ++(ghost ? c.ghost : c.dead);
        if (bot->GetGroup())
            ++c.inGroup;
        Map* const map = bot->GetMap();
        if (map && map->IsDungeon())
            ++c.inInstance;
        if (bot->InBattleGround())
            ++c.inBg;
        if (bot->IsSitState())
            ++c.resting;
        // no XP: the time since the last XP gain seen, or since the first census that saw the bot after a restart
        std::uint32_t last = ai->telemetryLastXp.load(std::memory_order_relaxed);
        if (!last)
        {
            std::uint32_t seen = ai->telemetryFirstSeen.load(std::memory_order_relaxed);
            if (!seen)
            {
                ai->telemetryFirstSeen.store(now, std::memory_order_relaxed);
                seen = now;
            }
            last = seen;
        }
        if (now > last && now - last > 3600)
            ++c.noXp60m;
        if (now > last && now - last > 86400)
            ++c.noXp24h;
        std::uint32_t const level = bot->GetLevel();
        c.levels.push_back(level);
        ++c.byBand[BandOf(level)];
    }

    std::time_t const t = std::time_t(now);
    for (int f = 0; f < 2; ++f)
    {
        FactionCensus& c = census[f];
        Line line("Census", t);
        line.S("faction", f == 0 ? "A" : "H").U("online", c.online).U("in_world", c.inWorld).U("stale", c.stale).U("parked", c.parked)
            .U("dead", c.dead).U("ghost", c.ghost).U("in_group", c.inGroup).U("in_instance", c.inInstance).U("in_bg", c.inBg)
            .U("resting", c.resting).U("no_xp_60m", c.noXp60m).U("no_xp_24h", c.noXp24h);
        Write(line.str());
    }
    // the totals: desired comes from the roster (online or not), offline = desired - online
    {
        Line line("Census", t);
        std::uint32_t const offline = input.desiredTotal > online ? input.desiredTotal - online : 0;
        line.S("faction", "all").U("desired", input.desiredTotal).U("online", online).U("offline", offline);
        Write(line.str());
    }
    if (censusCount % 10 == 0)
    {
        for (int f = 0; f < 2; ++f)
        {
            FactionCensus& c = census[f];
            Line line("Census", t);
            line.S("faction", f == 0 ? "A" : "H").S("state", "levels").U("level_p10", Percentile(c.levels, 10))
                .U("level_p50", Percentile(c.levels, 50)).U("level_p90", Percentile(c.levels, 90)).Bandsv("by_band", c.byBand);
            Write(line.str());
        }
    }
}
}
