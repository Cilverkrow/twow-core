#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

class Player;

namespace ai::dungeon_run
{
// twow-repo#629 B4/D2 (CLI-GRP, DungeonClear.AutoRun): the seam between a playerbots group manager and mod-dungeon-clear.
// Playerbots does not link dungeon-clear symbols; dungeon clear (which already includes playerbots) registers its hooks here
// at config load, and posts the end of every run into a small mailbox the manager takes from. Header-only, no game types
// beyond a Player* the hooks receive.

enum class Start
{
    Off,        // AutoRun 0, no hook registered, or not a bot-only group
    Pending,    // the strategies are being installed on the members' own map threads (the gate) - ask again next pass
    Running,    // the run is enabled on the group's leader tank
    Refused,    // dungeon clear refused (no boss roster, a dead member it cannot recover, ...) - see the reason
};

using StartHook = Start (*)(Player* anyMember, std::string* why);
using StopHook = void (*)(Player* anyMember, char const* why);

// twow-repo#751 follow-up (OB-10 + CLI-GRP 05.12.2026): what dungeon clear knows of a dungeon map, for part A's level band and
// meeting point. runLevel = the lowest run level of the map's rows (wing maps: the min row); bossTop = the highest boss level
// of the map (OB-50 bosstop-751.tsv, 0 = unknown); entry = the registry point INSIDE the instance (the outside meeting point
// is the map's go-back trigger destination, not this). Pure data, no game types; false = the map has no row.
struct RunInfo
{
    std::uint32_t runLevel = 0;
    std::uint32_t bossTop = 0;
    std::uint32_t entryMap = 0;
    float x = 0.0f, y = 0.0f, z = 0.0f, o = 0.0f;
};

using RunInfoHook = bool (*)(std::uint32_t mapId, RunInfo* out);

struct Hooks
{
    StartHook start = nullptr;
    StopHook stop = nullptr;
    RunInfoHook runInfo = nullptr;
};

inline Hooks& Registered()
{
    static Hooks hooks;
    return hooks;
}

inline bool GetRunInfo(std::uint32_t mapId, RunInfo& out)
{
    RunInfoHook const h = Registered().runInfo;
    return h && h(mapId, &out);
}

// twow-repo#751 follow-up (OB-10 condition 2): part A registers this hook. It answers true once A holds the group for the run
// with exactly this group id and serial (A writes no more movement for its members). B writes movement only after it sees
// true; no hook = fail-closed (B refuses the run up front, no_hold_hook).
using InRunHoldHook = bool (*)(std::uint32_t groupId, std::uint32_t serial);

struct GroupHooks
{
    InRunHoldHook inRunHold = nullptr;
};

inline GroupHooks& GroupRegistered()
{
    static GroupHooks hooks;
    return hooks;
}

inline bool InRunHold(std::uint32_t groupId, std::uint32_t serial)
{
    InRunHoldHook const h = GroupRegistered().inRunHold;
    return h && h(groupId, serial);
}

// The world-thread manager calls these (maps idle, the .dc test pattern); without dungeon clear they are no-ops.
inline Start StartRun(Player* anyMember, std::string* why)
{
    StartHook const h = Registered().start;
    return h ? h(anyMember, why) : Start::Off;
}

inline void StopRun(Player* anyMember, char const* why)
{
    if (StopHook const h = Registered().stop)
        h(anyMember, why);
}

// Run ends, keyed by the leader tank's low guid; bounded (a manager that never takes them must not grow it).
constexpr std::size_t MaxEnded = 256;

struct Ended
{
    std::string reason;
    std::uint32_t at = 0;
};

class EndedMailbox
{
public:
    void Note(std::uint32_t leader, std::string reason, std::uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (ended.size() >= MaxEnded && ended.find(leader) == ended.end())
        {
            auto oldest = ended.begin();
            for (auto it = ended.begin(); it != ended.end(); ++it)
                if (it->second.at < oldest->second.at)
                    oldest = it;
            ended.erase(oldest);
        }
        ended[leader] = Ended{ std::move(reason), now };
    }

    bool Take(std::uint32_t leader, Ended& out)
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = ended.find(leader);
        if (it == ended.end())
            return false;
        out = std::move(it->second);
        ended.erase(it);
        return true;
    }

    std::size_t Size() const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return ended.size();
    }

private:
    mutable std::mutex mutex;
    std::map<std::uint32_t, Ended> ended;
};

inline EndedMailbox& Mailbox()
{
    static EndedMailbox box;
    return box;
}

// twow-repo#751 v1.1 (OB-10 05.12.2026): the A <-> B handshake between the group manager (part A, T34: forms and disbands
// DUNGEON groups) and the run driver (part B, AiPlayerbot.DungeonRun.Enable). Any thread posts, the world thread drains.
// Bounded: a full box drops the newest post (Post returns false).
constexpr std::size_t MaxQueued = 256;

template <typename T>
class BoundedBox
{
public:
    bool Post(T const& item)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (items.size() >= MaxQueued)
            return false;
        items.push_back(item);
        return true;
    }
    std::vector<T> Drain()
    {
        std::lock_guard<std::mutex> lock(mutex);
        std::vector<T> out;
        out.swap(items);
        return out;
    }
private:
    std::mutex mutex;
    std::vector<T> items;
};

// A -> B: the group is formed, all 5 members acked.
struct Ready
{
    std::uint32_t groupId = 0;
    std::uint32_t serial = 0;
    std::uint32_t leaderLow = 0;
    std::uint32_t dungeonMap = 0;
    std::uint32_t minLevel = 0;   // A's level fit band for the dungeon; B checks it again at the start (0 = no bound)
    std::uint32_t maxLevel = 0;
};

// B -> A: the group stands complete in one instance and B takes over (Gather -> Starting). A sets its hold for exactly this
// group id and serial and stops writing movement; A releases the hold only on a RunEnd with the same group id and serial.
// Posted before B logs state=start; a refused post (full box) ends the run via exit (started_post_failed).
struct Started
{
    std::uint32_t groupId = 0;
    std::uint32_t serial = 0;
};

// B -> A: the run is over and every member is confirmed outside the instance; A disbands (idempotent).
struct RunEnd
{
    std::uint32_t groupId = 0;
    std::uint32_t serial = 0;
    std::string reason;
};

// A -> B: the group is disbanded; only now does B reset the instance (no ack within the timeout = disband_timeout, no reset).
struct Disbanded
{
    std::uint32_t groupId = 0;
    std::uint32_t serial = 0;
};

inline BoundedBox<Ready>& ReadyMailbox()
{
    static BoundedBox<Ready> box;
    return box;
}

inline BoundedBox<Started>& StartedMailbox()
{
    static BoundedBox<Started> box;
    return box;
}

inline BoundedBox<RunEnd>& RunEndMailbox()
{
    static BoundedBox<RunEnd> box;
    return box;
}

inline BoundedBox<Disbanded>& DisbandedMailbox()
{
    static BoundedBox<Disbanded> box;
    return box;
}

// twow-repo#751 v1.1 A3 (OB-10): the world thread never reads alive, map, instance or teleport state of a Player on another
// map thread. Each member of a group the driver tracks writes its own report from its own map thread (PlayerbotAI update
// pass, every ReportEverySeconds); the driver reads the copies with their timestamp and treats an old one as unknown.
constexpr std::uint32_t ReportEverySeconds = 2;

struct MemberReport
{
    std::uint32_t reportedAt = 0;   // seconds (time(nullptr)) when the bot wrote it
    std::uint32_t groupId = 0;
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
    std::uint32_t level = 0;
    bool alive = false;
    bool teleporting = false;
    bool inBattleground = false;
    bool lockoutSplit = false;      // on the dungeon map: a PERM bind for another copy (LockoutGuard::SplitToward)
};

class ReportStore
{
public:
    // The driver (world thread) marks the groups it tracks; only their members report.
    void Track(std::uint32_t groupId, std::uint32_t dungeonMap)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (dungeonMap)
            tracked[groupId] = dungeonMap;
        else
            tracked.erase(groupId);
    }
    // The dungeon map of a tracked group, 0 = not tracked.
    std::uint32_t Tracked(std::uint32_t groupId) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto const it = groupId ? tracked.find(groupId) : tracked.end();
        return it == tracked.end() ? 0 : it->second;
    }
    // Bot side: true when a report is due (at most one per ReportEverySeconds per bot).
    bool Due(std::uint32_t botLow, std::uint32_t now) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto const it = reports.find(botLow);
        return it == reports.end() || now >= it->second.reportedAt + ReportEverySeconds;
    }
    void Write(std::uint32_t botLow, MemberReport const& report)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (reports.size() >= MaxQueued * 8 && reports.find(botLow) == reports.end())
            return;
        reports[botLow] = report;
    }
    bool Read(std::uint32_t botLow, MemberReport& out) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto const it = reports.find(botLow);
        if (it == reports.end())
            return false;
        out = it->second;
        return true;
    }
    void Forget(std::uint32_t botLow)
    {
        std::lock_guard<std::mutex> lock(mutex);
        reports.erase(botLow);
    }
private:
    mutable std::mutex mutex;
    std::map<std::uint32_t, std::uint32_t> tracked;   // group id -> dungeon map
    std::map<std::uint32_t, MemberReport> reports;
};

inline ReportStore& Reports()
{
    static ReportStore store;
    return store;
}
}
