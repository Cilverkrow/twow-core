#pragma once

#include "TelemetryPolicy.h"

#include <cstdint>
#include <list>
#include <map>
#include <string>

class Player;
class PlayerbotAI;

// twow-repo#640 (TELE-01) telemetry v1: the sink and the hooks. The pure rules, counters and line formats are in TelemetryPolicy.h.
//
// One switch, AiPlayerbot.Telemetry.Enable (default 0), and AiPlayerbot.Telemetry.File (a plain name in the logs directory, default
// "telemetry"; the file is "<name>-YYYY-MM-DD.log", one per UTC day). With the switch off every hook below is one relaxed atomic
// load and returns: no counter work, no line, no file. The hooks only count; the lines are written once a minute by ReportMinute()
// on the world thread (event lines have a per-minute budget and are written by the hook, behind the same switch).
namespace ai::telemetry
{
// Any thread. The flag is set by Configure() when the configuration is (re)loaded.
inline std::atomic<bool>& EnabledFlag()
{
    static std::atomic<bool> flag{false};
    return flag;
}

inline bool Enabled() { return EnabledFlag().load(std::memory_order_relaxed); }

// Config load/reload (world thread). Turning it off closes the file; a name that is not a plain file name falls back to "telemetry".
void Configure(bool enable, std::string const& file);

// One line, any thread: the sink has its own mutex. The file is opened (appended) on the first line of a UTC day; flushed at most
// once a second and at every minute report.
void Write(std::string const& line);

// ---- hooks (any map thread; each returns at once when the switch is off) ----
// T3: a bot was got moving again; the source is the check that fired, the action what was done to the bot.
void OnUnstuck(Player* bot, UnstuckSource source, UnstuckAction action);
// The same for a bot that is not at hand (the S7 help group manager only knows the leader's guid and level).
void OnUnstuckGuid(std::uint32_t guid, std::uint32_t level, UnstuckSource source, UnstuckAction action);
// T6: a roster bot died (not with a real player master, not in a battleground). killerEntry = creature entry of the first attacker
// still alive at the death (0 when none), attackers = creatures in the fight, purpose = the travel purpose of the bot's target.
void OnDeath(Player* bot, std::int64_t killerEntry, std::uint32_t attackers, bool onRoute, TripPurpose purpose, DeathCause cause);
// T2: the bot_events.csv events (central: PlayerbotAIConfig::logEvent, also with the CSV switched off).
void OnBotEvent(PlayerbotAI* ai, std::string const& eventName, std::string const& info1, std::string const& info2);
void OnQuestAbandoned(Player* bot);
void OnXp(PlayerbotAI* ai, std::uint32_t amount);
// T5: a trip (the stay of a travel target in status TRAVEL) ended.
void OnTrip(Player* bot, TripPurpose purpose, TripResult result, std::uint32_t seconds, std::uint32_t distStart);
// T4: the activity sample of a roster bot (once a minute per bot): its state, the seconds it covers.
void OnActivity(Player* bot, Reason reason, std::uint32_t seconds);
// A level the bot has reached since the last sample (level-ups are counted from the sample, at most a minute late).
void OnLevel(Player* bot, std::uint32_t previousLevel);

// ---- the minute report (world thread; throttled to once a minute by its own clock) ----
// Writes [Unstuck], [Death], [Quest], [Trip], [IdleWhy] every minute, zeros included. The first call after the switch came on only
// seeds the window (a partial minute is not written).
void ReportMinute(std::uint32_t now);

// T1 [Census]: from the roster manager (it knows the bots). Every minute one line per faction, every ten minutes the level bands.
// desired = the roster's desired guids (online or not), isRosterMember filters the online bots.
struct CensusInput
{
    std::map<std::uint32_t, Player*> const* online = nullptr;
    std::uint32_t desiredTotal = 0;
};

void ReportCensus(CensusInput const& input, std::uint32_t now, bool (*isRosterMember)(std::uint32_t guid, void* context), void* context);
}
