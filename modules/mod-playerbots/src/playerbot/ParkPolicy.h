#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string_view>
#include <vector>

namespace ai::park
{
// twow-repo#541/#551 (owner 07.10.2026, "das lohnt sich und ist genau das was wir für die 800
// inaktiven bots möchten - dafür muss das ruhestein setzen aber auch zuverlässig funktionieren";
// "was ist mit den gasthäusern ihrer zugehörigkeit"): a parked bot stands at an inn of its own
// faction for its level band near where it quests, its hearthstone bound there and verified in the
// database, with no travel, quest, grind or rpg and a strongly reduced AI tick.
// Console: rndbot park <name|count> [game_tele name], rndbot unpark <name|count|all>.

// AI update interval of a parked bot out of combat (an attacked bot updates normally).
constexpr std::uint32_t AiIntervalMs = 10000;
// Arrival: within this distance of the inn the bind runs.
constexpr float ArriveYards = 40.0f;
// Bind check: the homebind in the database must match the inn this closely.
constexpr float BindToleranceYards = 1.0f;
// The database check runs this long after the bind (the UPDATE is asynchronous), up to MaxBindTries.
constexpr std::uint32_t BindCheckDelaySeconds = 5;
constexpr std::uint32_t MaxBindTries = 3;
// A bot that has not arrived after this long is teleported to the inn again (once per window).
constexpr std::uint32_t ArriveTimeoutSeconds = 60;

enum class Stage : std::uint8_t
{
    Travel,     // teleport issued, waiting for arrival
    Bind,       // arrived: set the homebind
    Verify,     // homebind set: waiting for the database check
    Parked,     // bound, standing or sitting
    BindFailed  // MaxBindTries database checks failed: parked anyway, logged
};

struct Point
{
    std::uint32_t map = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

inline float Distance2d(Point const& a, Point const& b)
{
    float const dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

// The inn for a bot: the nearest candidate on the bot's map, else the first candidate (another map).
// Returns the index or -1 for no candidate.
inline int NearestInn(Point const& bot, std::vector<Point> const& inns)
{
    int best = -1;
    float bestDistance = 0.0f;
    for (std::size_t i = 0; i < inns.size(); ++i)
    {
        if (inns[i].map != bot.map)
            continue;
        float const d = Distance2d(bot, inns[i]);
        if (best < 0 || d < bestDistance)
        {
            best = int(i);
            bestDistance = d;
        }
    }
    if (best < 0 && !inns.empty())
        best = 0;
    return best;
}

inline bool Arrived(Point const& bot, Point const& inn)
{
    return bot.map == inn.map && Distance2d(bot, inn) <= ArriveYards;
}

// Homebind as stored (map, x, y, z) against the inn the bot was bound to.
inline bool BindMatches(Point const& stored, Point const& inn)
{
    return stored.map == inn.map && std::fabs(stored.x - inn.x) <= BindToleranceYards &&
        std::fabs(stored.y - inn.y) <= BindToleranceYards && std::fabs(stored.z - inn.z) <= BindToleranceYards;
}

// After a failed check: bind again (true) or give up (false).
inline bool RetryBind(std::uint32_t triesDone)
{
    return triesDone < MaxBindTries;
}

// Owner 07.10.2026: "ab 25 bots ist ein gasthaus voll, dann in die hauptstadt" - and the limit test
// PARK:1600 (60-130 bots per spot: 285 ticks/min, p95 1132 ms) showed why: visibility grows with
// the square of the bots at one spot. At most SpotCapacity parked bots per inn or city spot.
constexpr std::uint32_t SpotCapacity = 25;

// The spot for a bot: the nearest candidate on its map with room (occupied < capacity), else the
// first candidate on another map with room; -1 when every candidate is full or there is none.
// occupied[i] belongs to candidates[i].
inline int ChooseSpot(Point const& bot, std::vector<Point> const& candidates, std::vector<std::uint32_t> const& occupied,
    std::uint32_t capacity = SpotCapacity)
{
    int best = -1;
    float bestDistance = 0.0f;
    int otherMap = -1;
    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        if (i < occupied.size() && occupied[i] >= capacity)
            continue;
        if (candidates[i].map != bot.map)
        {
            if (otherMap < 0)
                otherMap = int(i);
            continue;
        }
        float const d = Distance2d(bot, candidates[i]);
        if (best < 0 || d < bestDistance)
        {
            best = int(i);
            bestDistance = d;
        }
    }
    return best >= 0 ? best : otherMap;
}

// Owner 07.10.2026: standing bots keep at least 2 yards from each other. The slot-th bot at a spot
// stands on rings around it: 8 places per ring (first ring 3 yd), 2.5 yd between rings, every second ring turned by
// half a step - neighbours stay >= 2 yd apart for every slot below SpotCapacity.
constexpr float SlotFirstRingYards = 3.0f;  // 8 places at 3 yd: 2.3 yd apart
constexpr float SlotRingYards = 2.5f;

inline Point SlotOffset(Point const& spot, std::uint32_t slot)
{
    std::uint32_t const ring = slot / 8;
    float const radius = SlotFirstRingYards + SlotRingYards * float(ring);
    float const step = 3.14159265f / 4.0f;
    float const angle = float(slot % 8) * step + ((ring % 2) ? step / 2.0f : 0.0f);
    return Point{ spot.map, spot.x + radius * std::cos(angle), spot.y + radius * std::sin(angle), spot.z };
}

// Owner 10.10.2026 (OB-00 relay): "20 bots pro gasthaus ... 150 pro stadt" - AiPlayerbot.Park.MaxPerInn and
// AiPlayerbot.Park.MaxPerCity, both 0 = off (SpotCapacity per spot, no city limit, as before). A city is a
// capital zone with all its inns and city spots. Capacity of one spot:
inline std::uint32_t SpotCapacityFor(bool inn, std::uint32_t maxPerInn)
{
    return inn && maxPerInn ? maxPerInn : SpotCapacity;
}

// Occupancy as ChooseSpot sees it: a spot in a capital zone that has reached MaxPerCity counts as full,
// so the bot goes to the next spot with room - for an inn that is the next inn outside the city.
inline std::uint32_t EffectiveOccupied(std::uint32_t occupied, std::uint32_t capacity, std::uint32_t cityZone,
    std::uint32_t cityCount, std::uint32_t maxPerCity)
{
    if (cityZone && maxPerCity && cityCount >= maxPerCity)
        return capacity;
    return occupied;
}

// With a cap on, a bot with no spot left is not parked at all (owner: never park in the open world
// because of a cap; the bot stays active). Caps off: the old fallback, park where it stands.
inline bool FallbackHere(std::uint32_t maxPerInn, std::uint32_t maxPerCity)
{
    return !maxPerInn && !maxPerCity;
}

// Parked bots per capital zone. Today every park decision runs on the world thread (console command,
// ProcessParkedBots); the mutex keeps the count right if that ever changes (owner order: thread-safe).
class CityCounts
{
public:
    void Add(std::uint32_t zone)
    {
        if (!zone)
            return;
        std::scoped_lock lock(mutex);
        ++counts[zone];
    }

    void Remove(std::uint32_t zone)
    {
        if (!zone)
            return;
        std::scoped_lock lock(mutex);
        auto const it = counts.find(zone);
        if (it == counts.end())
            return;
        if (--it->second == 0)
            counts.erase(it);
    }

    std::uint32_t Get(std::uint32_t zone) const
    {
        std::scoped_lock lock(mutex);
        auto const it = counts.find(zone);
        return it == counts.end() ? 0 : it->second;
    }

    std::map<std::uint32_t, std::uint32_t> Snapshot() const
    {
        std::scoped_lock lock(mutex);
        return counts;
    }

private:
    mutable std::mutex mutex;
    std::map<std::uint32_t, std::uint32_t> counts;
};

// Reduced AI tick: update when in combat, or when AiIntervalMs passed since the last update.
inline bool AiUpdateDue(bool inCombat, std::uint32_t nowMs, std::uint32_t lastMs)
{
    return inCombat || lastMs == 0 || std::uint32_t(nowMs - lastMs) >= AiIntervalMs;
}

// twow-repo#551 (owner 11.10.2026, "Schleifen-Fluten", AiPlayerbot.Park.Quiet, default 0): a quiet parked bot drops
// its social strategies (emote: greet on "new player nearby", talk, suggest trade, emote reactions; custom::say;
// ai chat) and answers only whispers - say, yell, party, guild and channel chat around it get no reply.
inline char const* QuietDroppedStrategies()
{
    return ",-emote,-custom::say,-ai chat";
}

inline bool QuietDropsChatReply(bool quiet, bool parked, bool whisper)
{
    return quiet && parked && !whisper;
}

// At most one idle emote per intervalSeconds (0 = none). The first one falls at a guid-dependent second of the interval
// after parking, so a full inn does not emote together; after each one the next is a full interval away.
inline std::uint32_t FirstIdleEmote(std::uint32_t guid, std::uint32_t nowSeconds, std::uint32_t intervalSeconds)
{
    return nowSeconds + (intervalSeconds ? 1 + guid % intervalSeconds : 0);
}

inline bool IdleEmoteDue(std::uint32_t nowSeconds, std::uint32_t nextSeconds, std::uint32_t intervalSeconds)
{
    return intervalSeconds && nextSeconds && nowSeconds >= nextSeconds;
}

// twow-repo#551 (owner 11.10.2026, AiPlayerbot.Park.Persist, default 0): the park state survives restarts. A parked bot
// keeps a "park" row in the existing bot event store (no schema change) with the park target as data ("inn" = the
// normal inn choice, "here", or a game_tele name); unpark deletes it. After a login the world thread parks the bot
// again through ParkBot - caps and faction checks run again. A bot that is busy right after login (not in world yet,
// teleporting, in a group) is retried, at most RestoreAttempts times.
constexpr char const* PersistEvent = "park";
constexpr std::uint32_t PersistValidSeconds = 30 * 24 * 3600;
constexpr std::uint32_t RestoreIntervalSeconds = 10;
constexpr std::uint32_t RestoreAttempts = 30;

inline char const* PersistData(char const* teleName)
{
    return teleName && *teleName ? teleName : "inn";
}

inline char const* RestoreTarget(char const* data)
{
    return data && std::string_view(data) != "inn" ? data : "";
}

inline bool RestoreRetries(char const* reason, std::uint32_t attempts)
{
    return attempts < RestoreAttempts && reason && (std::string_view(reason) == "busy" || std::string_view(reason) == "no_ai");
}

// twow-repo#561 follow-up c1 (owner 05.12.2026, precedence GM/console > player park > rotation): who parked the bot. Kept in
// the value of the existing "park" event row (no schema change; Park.Persist rows of earlier runs carry 1 = Console, the safe
// reading). A player unparks only a bot a player parked; a GM/console park of a player-parked bot takes it over. The rotation
// never parks or unparks; the owner's login does not wake a parked bot (only an unpark does).
enum class Source : std::uint8_t { Console = 1, Player = 2 };

inline Source SourceOf(std::uint32_t value)
{
    return value == std::uint32_t(Source::Player) ? Source::Player : Source::Console;
}

inline char const* SourceName(Source source)
{
    return source == Source::Player ? "player" : "console";
}

inline bool PlayerMayUnpark(Source current)
{
    return current == Source::Player;
}

// A park request on a bot that is already parked: true = the request takes the bot over (GM/console over a player park).
inline bool TakesOver(Source incoming, Source current)
{
    return incoming == Source::Console && current == Source::Player;
}

// twow-repo#551 (owner 11.10.2026, AiPlayerbot.Park.Seats, default 1, 0 = rollback): parked bots sit on real chairs of the inn, not
// in a ring on the floor or the street. A seat is one slot of a CHAIR gameobject (benches have several, on a line at
// right angles to the object, size apart - as GameObject::GetClosestChairSlotPosition), within SeatRadiusYards of the
// spot (the innkeeper) and SeatMaxHeightDiff in height (the upper floor counts). Bots without a free seat stand on the
// rings from FallbackRingSkip on, so the first ring (3 yd) around the innkeeper stays free for players. A game_tele
// target within TeleSnapYards of an inn of the faction parks in that inn.
constexpr float SeatRadiusYards = 15.0f;
constexpr float SeatMaxHeightDiff = 10.0f;
constexpr std::uint32_t FallbackRingSkip = 8;
constexpr float TeleSnapYards = 60.0f;

struct Seat
{
    Point at;
    float orientation = 0.0f;
    std::uint32_t height = 0;   // chair height: stand state UNIT_STAND_STATE_SIT_LOW_CHAIR + height
};

inline bool SeatNearSpot(Point const& spot, Point const& chair)
{
    float const dx = chair.x - spot.x, dy = chair.y - spot.y, dz = chair.z - spot.z;
    return chair.map == spot.map && dx * dx + dy * dy <= SeatRadiusYards * SeatRadiusYards && std::fabs(dz) <= SeatMaxHeightDiff;
}

// All seats of one chair object (slots 0 = a plain chair counts as one seat).
inline std::vector<Seat> ChairSeats(Point const& chair, float orientation, float size, std::uint32_t slots, std::uint32_t height)
{
    std::vector<Seat> seats;
    std::uint32_t const count = slots ? slots : 1;
    float const across = orientation + 3.14159265f * 0.5f;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        float const offset = size * float(i) - size * float(count - 1) / 2.0f;
        seats.push_back(Seat{ Point{ chair.map, chair.x + offset * std::cos(across), chair.y + offset * std::sin(across), chair.z },
            orientation, height });
    }
    return seats;
}

// The standing place of a bot without a seat: the rings from FallbackRingSkip on (never the first ring).
inline Point FallbackPlace(Point const& spot, std::uint32_t slot, std::uint32_t seats)
{
    return SlotOffset(spot, (slot >= seats ? slot - seats : slot) + FallbackRingSkip);
}

// The inn a game_tele target belongs to: the nearest one within TeleSnapYards, -1 = none.
inline int SnapToInn(Point const& tele, std::vector<Point> const& inns)
{
    int best = -1;
    float bestSq = TeleSnapYards * TeleSnapYards;
    for (std::size_t i = 0; i < inns.size(); ++i)
    {
        if (inns[i].map != tele.map)
            continue;
        float const dx = inns[i].x - tele.x, dy = inns[i].y - tele.y;
        float const sq = dx * dx + dy * dy;
        if (sq <= bestSq)
        {
            bestSq = sq;
            best = int(i);
        }
    }
    return best;
}
}
