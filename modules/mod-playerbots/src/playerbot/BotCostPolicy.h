#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace ai::bot_cost
{
// BOT-COST-01 (twow-repo#808, AiPlayerbot.BotCostTrace, default 0): who or what costs bot-AI time, per bot and per subsystem.
// Pure rules, the per-bot record and the line formats; no game types, no locks, no config, no allocation.
//
// Where the numbers come from (no clock read of its own):
// - the per-bot sum is the `us` of the [BotUpdate] measurement around PlayerbotAI::UpdateAI (PlayerbotScripts.cpp);
// - the buckets reuse the Engine's values / triggers phase times and the per-action time of the BotUpdateTrace trail;
// - planner_of is the planner's own plan time in ms (always measured while the planner runs), an "of which" value: the plan
//   runs inside UpdateAI, so it is part of the total and must not be added to the buckets.
// So the key needs AiPlayerbot.BotUpdateTrace = 1; without it the config load switches it off (inert, logged, echo 0).
//
// Threads: a bot's record is written only by its own map thread (inside its UpdateAI); the minute report reads and resets
// it on the world thread in RandomPlayerbotMgr::UpdateAIInternal, which runs after MapManager::Update returned (all map
// threads joined: maps idle). No lock and no double buffer are needed.
//
// Scope and cost, stated plainly: the report walks the random-bot roster only, so a bot held by a player's bot manager is
// written but never reported or reset (its sums are simply not shown). Memory with the key off: about 470 bytes per bot (the
// record) and 40 bytes per created Action object (bucket, key, cut name). Sampled bots copy at most 31 characters on a fresh
// slowest action or a loop-slot eviction (bounded, no allocation).

// The switch fails closed: 1 = on; 0 and every other value = off.
inline bool Enabled(std::int32_t value)
{
    return value == 1;
}

// Exclusive buckets: values + triggers + combat + move + travel + other_action + rest = total (rest = total - the others,
// clamped at 0: the time of UpdateAI outside the timed engine phases and actions).
enum Bucket : std::uint8_t
{
    Values = 0,
    Triggers = 1,
    Combat = 2,       // every action evaluated by the combat engine (not "the bot is in combat": a stale non-combat pass counts below)
    Move = 3,         // non-combat movement actions (name table below)
    Travel = 4,       // non-combat travel / quest / rpg / grind choice actions (name table below)
    OtherAction = 5,  // every other non-combat action
    BucketCount = 6,
};

constexpr std::uint8_t Unset = 0xFF;

inline bool StartsWith(char const* name, char const* prefix)
{
    for (; *prefix; ++name, ++prefix)
        if (*name != *prefix)
            return false;
    return true;
}

// The non-combat bucket of an action name. Called ONCE per Action object (Action caches the result), never per update.
// Travel is checked first ("move to travel target" is travel, not movement). A heuristic table: other_action takes the rest.
inline Bucket BucketOfName(char const* name)
{
    if (!name)
        return OtherAction;
    char const* const travel[] = { "travel", "choose travel", "choose group travel", "choose async", "request travel",
        "request named travel", "refresh travel", "reset travel", "move to travel", "move to rpg", "rpg", "choose rpg",
        "quest", "accept quest", "talk to quest", "turn in", "drop quest", "grind", "new rpg", "go travel" };
    for (char const* p : travel)
        if (StartsWith(name, p))
            return Travel;
    char const* const move[] = { "move", "follow", "flee", "reach", "go ", "runaway", "run away", "return", "stay",
        "set facing", "jump", "mount", "dismount", "position", "guard", "free move", "check mount" };
    for (char const* p : move)
        if (StartsWith(name, p))
            return Move;
    return OtherAction;
}

// A 32-bit FNV-1a of the action name, once per Action object: the identity of an action across the minute (an Action*
// may die with an engine or context rebuild, its name key does not).
inline std::uint32_t KeyOfName(char const* name)
{
    std::uint32_t h = 2166136261u;
    for (; name && *name; ++name)
    {
        h ^= std::uint8_t(*name);
        h *= 16777619u;
    }
    return h ? h : 1u;   // 0 = empty slot
}

constexpr std::size_t NameMax = 32;   // action names are cut to 31 characters in the lines
constexpr std::size_t Slots = 8;      // loop counter slots per sampled bot (space-saving)

// A bounded copy into a fixed array; a space becomes '_' so the name is one token of the line.
template <std::size_t N>
inline void CopyName(char (&dst)[N], char const* src)
{
    std::size_t i = 0;
    for (; src && src[i] && i + 1 < N; ++i)
        dst[i] = (src[i] == ' ') ? '_' : src[i];   // one token in the line
    dst[i] = '\0';
}

// One action identity in the loop counter. Space-saving (Metwally et al.): an action not in the slots replaces the slot
// with the smallest count and starts at that count + 1 with err = that count, so count - err is a LOWER bound of its
// executions this minute and every action executed more than executions/Slots times holds a slot.
struct Slot
{
    std::uint32_t key = 0;
    std::uint32_t count = 0;
    std::uint32_t err = 0;
    char name[NameMax] = {};
};

struct Record
{
    std::uint64_t sumUs = 0;   // UpdateAI wall time this minute (the [BotUpdate] us)
    std::uint32_t calls = 0;
    std::uint32_t maxUs = 0;
    std::uint64_t bucketUs[BucketCount] = {};
    std::uint64_t plannerUs = 0;   // of which: the planner's plan time (ms * 1000)
    bool sampled = false;          // this minute: the per-action name work (slowest action, loop slots) runs
    std::uint32_t slowUs = 0;      // sampled: the slowest single evaluated action and its name
    char slowName[NameMax] = {};
    std::uint32_t executed = 0;    // sampled: executed actions noted in the slots
    Slot slots[Slots];

    void AddUpdate(std::uint64_t us)
    {
        sumUs += us;
        ++calls;
        std::uint32_t const us32 = us > 0xFFFFFFFFull ? 0xFFFFFFFFu : std::uint32_t(us);
        if (us32 > maxUs)
            maxUs = us32;
    }

    void AddBucket(Bucket b, std::uint64_t us)
    {
        if (b < BucketCount)
            bucketUs[b] += us;
    }

    // sampled bots only: the slowest action and, for an executed one, its loop slot. No allocation: fixed arrays.
    void NoteAction(std::uint32_t key, char const* name, std::uint64_t us, bool executedOk)
    {
        std::uint32_t const us32 = us > 0xFFFFFFFFull ? 0xFFFFFFFFu : std::uint32_t(us);
        if (us32 > slowUs || !slowName[0])
        {
            slowUs = us32;
            CopyName(slowName, name);
        }
        if (!executedOk || !key)
            return;
        ++executed;
        std::size_t minAt = 0;
        for (std::size_t i = 0; i < Slots; ++i)
        {
            if (slots[i].key == key)
            {
                ++slots[i].count;
                return;
            }
            if (slots[i].count < slots[minAt].count)
                minAt = i;
        }
        Slot& s = slots[minAt];
        s.err = s.count;
        s.count = s.count + 1;
        s.key = key;
        CopyName(s.name, name);
    }

    // The slot with the highest lower bound (count - err), when that bound is >= k; nullptr otherwise.
    Slot const* LoopSlot(std::uint32_t k) const
    {
        Slot const* best = nullptr;
        for (std::size_t i = 0; i < Slots; ++i)
        {
            Slot const& s = slots[i];
            if (!s.key || s.count - s.err < k)
                continue;
            if (!best || s.count - s.err > best->count - best->err)
                best = &s;
        }
        return best;
    }

    std::uint64_t BucketSum() const
    {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < BucketCount; ++i)
            sum += bucketUs[i];
        return sum;
    }

    // total - the buckets, clamped at 0
    std::uint64_t RestUs() const
    {
        std::uint64_t const sum = BucketSum();
        return sumUs > sum ? sumUs - sum : 0;
    }

    void Reset(bool sampleNext)
    {
        *this = Record();
        sampled = sampleNext;
    }
};

// Sampling of the per-action name work: 1 in `mod` bots per minute, rotating. It keys on guid >> 1, so each minute samples
// odd AND even guids alike (cohorts A/B are guid parity), and over `mod` minutes every bot is sampled once. mod 0/1 = all.
inline bool Sampled(std::uint32_t guidLow, std::uint32_t minuteIndex, std::uint32_t mod)
{
    if (mod <= 1)
        return true;
    return ((guidLow >> 1) + minuteIndex) % mod == 0;
}

// Realm sums of one minute.
struct Totals
{
    std::uint32_t bots = 0;
    std::uint32_t sampledBots = 0;
    std::uint64_t calls = 0;
    std::uint64_t sumUs = 0;
    std::uint64_t bucketUs[BucketCount] = {};
    std::uint64_t restUs = 0;
    std::uint64_t plannerUs = 0;

    void Add(Record const& r)
    {
        ++bots;
        if (r.sampled)
            ++sampledBots;
        calls += r.calls;
        sumUs += r.sumUs;
        for (std::size_t i = 0; i < BucketCount; ++i)
            bucketUs[i] += r.bucketUs[i];
        restUs += r.RestUs();
        plannerUs += r.plannerUs;
    }
};

constexpr std::size_t TopN = 15;              // [BotCostTop] lines per minute
constexpr std::size_t LoopLinesPerMinute = 20;   // [BotCostLoop] lines per minute (the summary line counts the rest)

struct TopEntry
{
    Record rec;
    std::uint32_t guid = 0;
    char name[16] = {};
    std::uint32_t map = 0;
    std::uint32_t inst = 0;
    char const* goal = "-";   // a string literal (the supervisor mode name) or "-"
};

// The TopN bots by sumUs, descending; bounded, no allocation. Qualifies() first, so a bot below the list costs no copy.
struct TopList
{
    TopEntry entries[TopN];
    std::size_t count = 0;

    bool Qualifies(std::uint64_t sumUs) const
    {
        return sumUs > 0 && (count < TopN || sumUs > entries[TopN - 1].rec.sumUs);
    }

    // The slot for a qualifying bot, in sorted place (the last one drops out when full); nullptr if it does not qualify.
    TopEntry* Insert(std::uint64_t sumUs)
    {
        if (!Qualifies(sumUs))
            return nullptr;
        std::size_t at = count < TopN ? count : TopN - 1;
        while (at > 0 && entries[at - 1].rec.sumUs < sumUs)
        {
            entries[at] = entries[at - 1];
            --at;
        }
        if (count < TopN)
            ++count;
        entries[at] = TopEntry();
        entries[at].rec.sumUs = sumUs;
        return &entries[at];
    }
};

constexpr std::size_t LineMax = 768;

inline unsigned long long U(std::uint64_t v)
{
    return static_cast<unsigned long long>(v);
}

inline int FormatTop(char* buf, std::size_t size, std::uint32_t rank, TopEntry const& e)
{
    Record const& r = e.rec;
    return std::snprintf(buf, size,
        "[BotCostTop] rank=%u bot=%u name=%s sum_us=%llu calls=%u avg_us=%llu max_us=%u map=%u region=%u.%u goal=%s"
        " values_us=%llu triggers_us=%llu combat_us=%llu move_us=%llu travel_us=%llu other_action_us=%llu rest_us=%llu"
        " planner_of_us=%llu sampled=%u top_action=%s top_action_us=%u",
        rank, e.guid, e.name, U(r.sumUs), r.calls, U(r.calls ? r.sumUs / r.calls : 0), r.maxUs, e.map, e.map, e.inst,
        e.goal ? e.goal : "-", U(r.bucketUs[Values]), U(r.bucketUs[Triggers]), U(r.bucketUs[Combat]), U(r.bucketUs[Move]),
        U(r.bucketUs[Travel]), U(r.bucketUs[OtherAction]), U(r.RestUs()), U(r.plannerUs), r.sampled ? 1u : 0u,
        r.sampled && r.slowName[0] ? r.slowName : "-", r.sampled ? r.slowUs : 0u);
}

// The bots below the top list and the minute total (to check against [BotUpdate] calls * avg_us; bots that logged out
// during the minute are in [BotUpdate] but not here).
inline int FormatRest(char* buf, std::size_t size, Totals const& t, TopList const& top)
{
    std::uint64_t topSum = 0;
    for (std::size_t i = 0; i < top.count; ++i)
        topSum += top.entries[i].rec.sumUs;
    std::uint32_t const restBots = t.bots > top.count ? t.bots - std::uint32_t(top.count) : 0;
    return std::snprintf(buf, size, "[BotCostTop] rest_bots=%u rest_sum_us=%llu bots=%u total_us=%llu calls=%llu",
        restBots, U(t.sumUs > topSum ? t.sumUs - topSum : 0), t.bots, U(t.sumUs), U(t.calls));
}

inline int FormatSplit(char* buf, std::size_t size, Totals const& t)
{
    return std::snprintf(buf, size,
        "[BotCostSplit] bots=%u total_us=%llu values=%llu triggers=%llu combat=%llu move=%llu travel=%llu other_action=%llu"
        " rest=%llu planner_of=%llu sampled_bots=%u",
        t.bots, U(t.sumUs), U(t.bucketUs[Values]), U(t.bucketUs[Triggers]), U(t.bucketUs[Combat]), U(t.bucketUs[Move]),
        U(t.bucketUs[Travel]), U(t.bucketUs[OtherAction]), U(t.restUs), U(t.plannerUs), t.sampledBots);
}

inline int FormatLoop(char* buf, std::size_t size, std::uint32_t guid, char const* name, Slot const& s, std::uint32_t k)
{
    return std::snprintf(buf, size, "[BotCostLoop] bot=%u name=%s action=%s n_min=%u n_max=%u k=%u", guid, name ? name : "",
        s.name, s.count - s.err, s.count, k);
}

inline int FormatLoopSummary(char* buf, std::size_t size, std::uint32_t flagged, std::uint32_t logged, std::uint32_t k,
    std::uint32_t sampledBots)
{
    return std::snprintf(buf, size, "[BotCostLoop] summary flagged=%u logged=%u k=%u sampled_bots=%u", flagged, logged, k,
        sampledBots);
}
}
