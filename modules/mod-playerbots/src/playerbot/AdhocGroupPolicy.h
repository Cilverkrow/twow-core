#pragma once

#include <cstdint>
#include <iterator>
#include <mutex>
#include <unordered_map>

namespace ai::adhoc_group
{
// twow-repo#365 step 2 (owner contract 2026-09-27, design docs/design/bot-groups.md
// section 3): roster bots working on the same quest objective close to each other
// form an ad-hoc group (up to BotGroups.MaxBots), share kill credit and leave as
// soon as their own objective is done. Nobody's quest log changes.

// The objective a bot works on: quest and objective index (0..3).
struct ObjectiveKey
{
    std::uint32_t questId = 0;
    std::uint8_t objective = 0;

    bool IsValid() const { return questId != 0; }
    bool operator==(ObjectiveKey const& other) const { return questId == other.questId && objective == other.objective; }
    bool operator!=(ObjectiveKey const& other) const { return !(*this == other); }
};

// Who sends the invite between bot A (scanning) and neighbour B. A bot in a group
// that is not an ad-hoc group it leads never invites or is invited; the leader of
// an ad-hoc group invites, and between two ungrouped bots the lower GUID invites,
// so two bots never invite each other at the same moment.
enum class Invite
{
    None,
    AInvitesB,
    BInvitesA,
};

inline Invite Decide(std::uint32_t aGuid, bool aGrouped, bool aLeadsAdhoc,
    std::uint32_t bGuid, bool bGrouped, bool bLeadsAdhoc)
{
    if ((aGrouped && !aLeadsAdhoc) || (bGrouped && !bLeadsAdhoc))
        return Invite::None;
    if (aGrouped && bGrouped)
        return Invite::None;  // two ad-hoc groups are not merged
    if (aLeadsAdhoc)
        return Invite::AInvitesB;
    if (bLeadsAdhoc)
        return Invite::BInvitesA;
    return aGuid < bGuid ? Invite::AInvitesB : Invite::BInvitesA;
}

// twow-repo#776 P3-AB2 (OB-00 01.12.2026; AiPlayerbot.BotGroups.AdHoc.SameCohort, default 0): with 2, an ad-hoc invite goes only
// between two bots of the same GUID parity (the cohort rule of Planner.WriteCohort 2: odd = B, even = A), so an A/B run has no
// ad-hoc group that holds bots of both arms. A group only grows by invites of its leader or into it, so every ad-hoc group stays
// within one parity. 0 = no filter (live, the behaviour before). Any other value is 0 with one error line at load (fail closed).
constexpr std::uint32_t kSameCohortParity = 2u;

inline bool ValidSameCohort(std::uint32_t value)
{
    return value == 0u || value == kSameCohortParity;
}

inline bool CohortPairOk(std::uint32_t sameCohort, std::uint32_t aGuid, std::uint32_t bGuid)
{
    return sameCohort != kSameCohortParity || (aGuid % 2u) == (bGuid % 2u);
}

inline bool LevelWindowOk(std::uint32_t minLevel, std::uint32_t maxLevel, std::uint32_t window)
{
    return maxLevel >= minLevel && maxLevel - minLevel <= window;
}

// Leave rules (design 3.2), in the order they are checked.
enum class Leave
{
    None,
    QuestTurnedIn,  // the quest is no longer in progress in the log
    ObjectiveDone,  // the own objective counter is complete
    Instance,       // the bot or its group entered an instance
    OutOfRange,     // more than 2 x Radius from the leader for OutOfRangeSeconds
    LevelWindow,    // the spread left the window for LevelWindowSeconds
    Idle,           // no objective progress for IdleSeconds
    GroupDone,      // HelpUntilDone: the own objective done and no member left with an open one
    LeaderOtherMap, // BOT-12 LeaderOtherMap: the leader on another map for LeaderOtherMapSeconds (checked before OutOfRange)
};

constexpr std::uint32_t OutOfRangeSeconds = 60;
constexpr std::uint32_t LevelWindowSeconds = 300;
constexpr std::uint32_t IdleSeconds = 600;

// BOT-12 (AiPlayerbot.BotGroups.LeaderOtherMap, OB-00 04.11.2026; cand4G u2: an ad-hoc member followed its leader on
// another continent for 10 h, twow-repo#677 / #628). "Another map": another map id, or another instance of a dungeon,
// raid or battleground map. Not another instance of a continent: with Continents.Instanciate a continent is split into
// regions that are instances of the same map, and a leader across a region border is still reachable on foot.
// The dungeon/raid/battleground instance arm matters for follow only: a bot on such a map leaves with Leave::Instance
// first, and battleground bots are not ad-hoc members; the leave fires on another map id.
inline bool OnOtherMap(bool otherMapId, bool otherInstanceId, bool instanceableMap)
{
    return otherMapId || (otherInstanceId && instanceableMap);
}

// With the rule on for the bot, a leader on another map runs its own clock (Leave::LeaderOtherMap) and OutOfRange keeps the
// distance on the same map; otherwise OutOfRange counts both, as before (another map id = out of range after 60 s).
inline bool OutOfRangeFact(bool otherMap, bool beyondRange, bool leaderOtherMapRule)
{
    return leaderOtherMapRule ? (!otherMap && beyondRange) : (otherMap || beyondRange);
}

// The leader_other_map clock (since, 0 = not running). leaderSeen: the leader is in the world (sObjectMgr.GetPlayer found
// it); otherMap: it was seen on another map, never true for the bot itself (the callers' `leader != bot`). A leader not in
// the world (far teleport, loading screen, short relog) is no observation: the clock keeps its value instead of restarting,
// so a leader that keeps far-teleporting cannot postpone the leave. Reset only on a same-map observation or with the rule off.
inline std::uint32_t LeaderOtherMapClock(bool ruleOn, bool leaderSeen, bool otherMap, std::uint32_t since, std::uint32_t now)
{
    if (!ruleOn)
        return 0;
    if (!leaderSeen)
        return since;
    return otherMap ? (since ? since : now) : 0;
}

// Follow (FollowAction::isUseful) with the rule on for the bot: a target on another map cannot be followed - Follow sent the
// bot into a cross-map route every update and reported OK, so nothing else ran. A bot with a real-player master, or a real
// player's character as the target, follows as before.
inline bool FollowUselessAcrossMaps(bool ruleOn, bool otherMap, bool realPlayerMaster, bool targetRealPlayer)
{
    return ruleOn && otherMap && !realPlayerMaster && !targetRealPlayer;
}

struct LeaveFacts
{
    bool questInProgress = true;
    bool objectiveDone = false;
    bool inInstance = false;
    std::uint32_t now = 0;
    std::uint32_t outOfRangeSince = 0;   // 0 = in range
    std::uint32_t levelWindowSince = 0;  // 0 = within the window
    std::uint32_t lastProgress = 0;      // last objective progress (or joining); a helper: the group's freshest
    // twow-repo#365 (AiPlayerbot.BotGroups.AdHoc.HelpUntilDone, owner 25.10.2026): whoever is done helps until the group is.
    bool helpUntilDone = false;
    bool groupOpen = false;              // another member still has the objective open
    // BOT-12 (AiPlayerbot.BotGroups.LeaderOtherMap): the leader on another map since (0 = same map), and after how many
    // seconds that is a leave (BotGroups.LeaderOtherMapSeconds; 0 = the rule is off for the bot, as before).
    std::uint32_t leaderOtherMapSince = 0;
    std::uint32_t leaderOtherMapSeconds = 0;
};

// The bot stays as a helper: its own objective is done, the switch is on and a member still works on it.
inline bool HelpsGroup(LeaveFacts const& f)
{
    return f.helpUntilDone && f.objectiveDone && f.groupOpen;
}

// twow-repo#365 HelpUntilDone, OB-10 review #660 B1: the manager keeps its own set of helpers (never "role == 1": S7 members
// carry the same role) and checks every helper it did not see helping in a pass - logged out, the S7 manager owns it now, its
// group ended or is no ad-hoc group any more, it is no candidate any more, it is in another group, or it stopped helping
// (its objective open again). A helper left behind as a follower without travel would be lost: PosStuck spares followers.
enum class HelperExit
{
    Keep,      // still helping, or briefly unsafe to touch (teleport, not in world): decided again on a later pass
    Forget,    // logged out (its AI is gone) or the S7 manager owns it (the role is S7's now): the role stays untouched
    RoleOnly,  // in another group or under a real player: that accept set the master and rebuilt the strategies
    Release,   // role 0, master back (the group leader in its group, none without a group), the leave reset posted
};

struct HelperFacts
{
    bool loggedOut = false;
    bool s7Owns = false;
    bool transient = false;
    bool helping = false;      // seen helping in this pass (its ad-hoc group, HelpsGroup)
    bool otherGroup = false;   // in a group other than the one it helped
    bool realMaster = false;
    bool managerOwns = false;  // T30-1 (G4): the group manager owns or holds the bot: no longer kept as a helper
};

inline HelperExit DecideHelperExit(HelperFacts const& f)
{
    if (f.loggedOut || f.s7Owns)
        return HelperExit::Forget;
    if (f.transient || (f.helping && !f.managerOwns))
        return HelperExit::Keep;
    if (f.otherGroup || f.realMaster)
        return HelperExit::RoleOnly;
    return HelperExit::Release;
}

inline char const* HelperExitName(HelperExit exit)
{
    switch (exit)
    {
        case HelperExit::Keep:     return "keep";
        case HelperExit::Forget:   return "forget";
        case HelperExit::RoleOnly: return "role_only";
        case HelperExit::Release:  return "release";
    }
    return "unknown";
}

inline Leave DecideLeave(LeaveFacts const& f)
{
    if (!f.questInProgress)
        return Leave::QuestTurnedIn;
    if (f.objectiveDone && !HelpsGroup(f))
        return f.helpUntilDone ? Leave::GroupDone : Leave::ObjectiveDone;
    if (f.inInstance)
        return Leave::Instance;
    if (f.leaderOtherMapSeconds && f.leaderOtherMapSince && f.now - f.leaderOtherMapSince >= f.leaderOtherMapSeconds)
        return Leave::LeaderOtherMap;
    if (f.outOfRangeSince && f.now - f.outOfRangeSince >= OutOfRangeSeconds)
        return Leave::OutOfRange;
    if (f.levelWindowSince && f.now - f.levelWindowSince >= LevelWindowSeconds)
        return Leave::LevelWindow;
    if (f.lastProgress && f.now - f.lastProgress >= IdleSeconds)
        return Leave::Idle;
    return Leave::None;
}

inline char const* LeaveName(Leave reason)
{
    switch (reason)
    {
        case Leave::None:          return "none";
        case Leave::QuestTurnedIn: return "quest_turned_in";
        case Leave::ObjectiveDone: return "objective_done";
        case Leave::Instance:      return "instance";
        case Leave::OutOfRange:    return "out_of_range";
        case Leave::LevelWindow:   return "level_window";
        case Leave::Idle:          return "idle";
        case Leave::GroupDone:     return "group_done";
        case Leave::LeaderOtherMap: return "leader_other_map";
    }
    return "unknown";
}

// Pair cooldown (design 3.3): bounded, mutex-protected (bots of different maps
// are updated on different threads, #351), no AI context values.
class PairCooldownStore
{
public:
    static constexpr std::size_t MaxPairs = 8192;

    void Block(std::uint32_t a, std::uint32_t b, std::uint32_t until, std::uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (pairs.size() >= MaxPairs)
        {
            for (auto it = pairs.begin(); it != pairs.end();)
                it = it->second <= now ? pairs.erase(it) : std::next(it);
            if (pairs.size() >= MaxPairs)
                pairs.clear();
        }
        pairs[Key(a, b)] = until;
    }

    bool IsBlocked(std::uint32_t a, std::uint32_t b, std::uint32_t now) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto const it = pairs.find(Key(a, b));
        return it != pairs.end() && it->second > now;
    }

    std::size_t Size() const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return pairs.size();
    }

private:
    static std::uint64_t Key(std::uint32_t a, std::uint32_t b)
    {
        return a < b ? (std::uint64_t(a) << 32) | b : (std::uint64_t(b) << 32) | a;
    }

    mutable std::mutex mutex;
    std::unordered_map<std::uint64_t, std::uint32_t> pairs;
};

// Which groups are ad-hoc groups, and for which objective (design 3.1). In memory
// only: after a restart a leftover group is an ordinary bot group.
class Registry
{
public:
    static constexpr std::size_t MaxGroups = 4096;
    static constexpr std::uint32_t MaxAgeSeconds = 4 * 3600;

    struct Entry
    {
        ObjectiveKey key;
        std::uint32_t created = 0;
    };

    void Register(std::uint32_t groupId, ObjectiveKey key, std::uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (groups.size() >= MaxGroups)
        {
            for (auto it = groups.begin(); it != groups.end();)
                it = now - it->second.created > MaxAgeSeconds ? groups.erase(it) : std::next(it);
            if (groups.size() >= MaxGroups)
                groups.clear();
        }
        groups[groupId] = { key, now };
    }

    bool Find(std::uint32_t groupId, Entry& entry) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto const it = groups.find(groupId);
        if (it == groups.end())
            return false;
        entry = it->second;
        return true;
    }

    void Forget(std::uint32_t groupId)
    {
        std::lock_guard<std::mutex> lock(mutex);
        groups.erase(groupId);
    }

    // twow-repo#628: drop the entries whose group is gone (disbanded outside the
    // leave rules: logout, core disband). Returns how many went.
    template <typename Exists>
    std::size_t ForgetGone(Exists exists)
    {
        std::lock_guard<std::mutex> lock(mutex);
        std::size_t const before = groups.size();
        for (auto it = groups.begin(); it != groups.end();)
            it = exists(it->first) ? std::next(it) : groups.erase(it);
        return before - groups.size();
    }

private:
    mutable std::mutex mutex;
    std::unordered_map<std::uint32_t, Entry> groups;
};

inline PairCooldownStore& PairCooldowns()
{
    static PairCooldownStore store;
    return store;
}

inline Registry& Groups()
{
    static Registry registry;
    return registry;
}
}
