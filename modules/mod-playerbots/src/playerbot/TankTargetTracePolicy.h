#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>

// TankTargetTrace (twow-repo#602 T3, PREREG-T3-OVERLAY §3/§8/§9, design DESIGN-TANKTARGETTRACE-v0.2 5dce0501; OB-10 decision (a)
// 05.12.2026): AiPlayerbot.CombatRule.TankTargetTrace, log only. One "[CombatRule] part=TankTarget" line per group fight of free bots
// in a bot-only group with a tank kit ("tank assist") or a healer priest (tab 0/1).
//
// The fight is the union of the members' own combat episodes. Every bot fills its own accumulator (FightAcc) on its own thread and,
// on its exit edge, publishes it into its snapshot (FightSnapshot, relaxed atomics) and only then clears its inFight flag (release).
// Continents update players in parallel (cell thread pool, OB-10): a reader loads inFight (acquire) first and reads the snapshot
// only when the member is out - so the snapshot it reads is complete. The last member out writes the line; two members leaving in
// the same tick both compute the same key (group + earliest start), and only the first claim in Claims writes it.
//
// Pure: no project include, no log, no config. Unit test: t/tank_target_trace_policy_tests.cpp.

namespace ai::tank_target
{
// 1 = on; every other value = off (fails closed).
inline std::uint32_t ClampMode(std::int32_t value)
{
    return value == 1 ? 1u : 0u;
}

// One bot's own combat episode (own thread only).
struct FightAcc
{
    std::uint32_t start = 0;       // seconds, 0 = none
    std::uint32_t end = 0;
    bool tank = false;             // tank kit: "tank assist" on the combat engine
    bool priest = false;           // healer priest: tab 0 / 1
    bool cohortB = false;          // odd low guid
    bool died = false;
    std::uint32_t switches = 0;    // tank: target changes after the first target
    std::uint32_t switchOff = 0;   // tank: changes to a mob whose victim is neither the tank nor a group member
    std::uint32_t lost = 0;        // tank: a mob that had the tank as victim took a group member (once per mob and fight)
    std::uint32_t tankS = 0;       // tank: sampled combat seconds
    std::uint32_t heal = 0;        // healer priest: heal casts
    std::uint32_t dmg = 0;         // healer priest: damage casts
    std::uint32_t mfImp = 0;       // healer priest: mind flay IMPOSSIBLE
};

constexpr std::uint32_t FlagTank = 1;
constexpr std::uint32_t FlagPriest = 2;
constexpr std::uint32_t FlagCohortB = 4;
constexpr std::uint32_t FlagDied = 8;

// The published copy of the last finished episode; written by the bot before inFight.store(false, release), read by others after
// inFight.load(acquire) returned false.
struct FightSnapshot
{
    std::atomic<std::uint32_t> start {0};
    std::atomic<std::uint32_t> end {0};
    std::atomic<std::uint32_t> flags {0};
    std::atomic<std::uint32_t> switches {0};
    std::atomic<std::uint32_t> switchOff {0};
    std::atomic<std::uint32_t> lost {0};
    std::atomic<std::uint32_t> tankS {0};
    std::atomic<std::uint32_t> heal {0};
    std::atomic<std::uint32_t> dmg {0};
    std::atomic<std::uint32_t> mfImp {0};

    void Publish(FightAcc const& f)
    {
        constexpr auto r = std::memory_order_relaxed;
        start.store(f.start, r);
        end.store(f.end, r);
        flags.store((f.tank ? FlagTank : 0u) | (f.priest ? FlagPriest : 0u) | (f.cohortB ? FlagCohortB : 0u) | (f.died ? FlagDied : 0u), r);
        switches.store(f.switches, r);
        switchOff.store(f.switchOff, r);
        lost.store(f.lost, r);
        tankS.store(f.tankS, r);
        heal.store(f.heal, r);
        dmg.store(f.dmg, r);
        mfImp.store(f.mfImp, r);
    }

    FightAcc Read() const
    {
        constexpr auto r = std::memory_order_relaxed;
        FightAcc f;
        f.start = start.load(r);
        f.end = end.load(r);
        std::uint32_t const bits = flags.load(r);
        f.tank = (bits & FlagTank) != 0;
        f.priest = (bits & FlagPriest) != 0;
        f.cohortB = (bits & FlagCohortB) != 0;
        f.died = (bits & FlagDied) != 0;
        f.switches = switches.load(r);
        f.switchOff = switchOff.load(r);
        f.lost = lost.load(r);
        f.tankS = tankS.load(r);
        f.heal = heal.load(r);
        f.dmg = dmg.load(r);
        f.mfImp = mfImp.load(r);
        return f;
    }
};

// Mobs that had the tank as victim in this fight, and of those the ones already counted as lost. Bounded: a full list stops adding
// (the count can only be low, never double).
constexpr std::size_t MaxMobs = 8;

struct LostTracker
{
    std::uint64_t onTank[MaxMobs] {};
    std::size_t onTankCount = 0;
    std::uint64_t counted[MaxMobs] {};
    std::size_t countedCount = 0;

    void Clear()
    {
        onTankCount = 0;
        countedCount = 0;
    }

    bool HadTank(std::uint64_t guid) const
    {
        return std::find(onTank, onTank + onTankCount, guid) != onTank + onTankCount;
    }

    void NoteOnTank(std::uint64_t guid)
    {
        if (guid && !HadTank(guid) && onTankCount < MaxMobs)
            onTank[onTankCount++] = guid;
    }

    // The mob is now on a group member: true once per mob and fight, and only for a mob that had the tank before.
    bool NoteOnMember(std::uint64_t guid)
    {
        if (!guid || !HadTank(guid) || std::find(counted, counted + countedCount, guid) != counted + countedCount ||
            countedCount >= MaxMobs)
            return false;
        counted[countedCount++] = guid;
        return true;
    }
};

// A member's last episode belongs to the fight that ends with the emitter's episode when the two overlap (JoinSlackSeconds covers
// the 1 s sampling of both edges).
constexpr std::uint32_t JoinSlackSeconds = 2;

inline bool Overlaps(FightAcc const& member, FightAcc const& self)
{
    return member.start != 0 && self.start != 0 && member.end + JoinSlackSeconds >= self.start && member.start <= self.end + JoinSlackSeconds;
}

// The line of one group fight; tank fields by the tank's cohort, priest fields by the priest's cohort (index 0 = A, 1 = B).
struct FightLine
{
    std::uint32_t fighters = 0;
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t tanks[2] {};
    std::uint32_t priests[2] {};
    std::uint32_t switches[2] {};
    std::uint32_t switchOff[2] {};
    std::uint32_t lost[2] {};
    std::uint32_t tankS[2] {};
    std::uint32_t heal[2] {};
    std::uint32_t dmg[2] {};
    std::uint32_t mfImp[2] {};
    std::uint32_t grpDeaths = 0;

    void Add(FightAcc const& f)
    {
        start = fighters ? std::min(start, f.start) : f.start;
        end = fighters ? std::max(end, f.end) : f.end;
        ++fighters;
        if (f.died)
            ++grpDeaths;
        unsigned const c = f.cohortB ? 1u : 0u;
        if (f.tank)
        {
            ++tanks[c];
            switches[c] += f.switches;
            switchOff[c] += f.switchOff;
            lost[c] += f.lost;
            tankS[c] += f.tankS;
        }
        if (f.priest)
        {
            ++priests[c];
            heal[c] += f.heal;
            dmg[c] += f.dmg;
            mfImp[c] += f.mfImp;
        }
    }

    bool HasKit() const
    {
        return tanks[0] + tanks[1] + priests[0] + priests[1] > 0;
    }

    // Tanks or priests of both cohorts in one fight (OB-10: out of P-P2; > 40 % in the smoke = P-P2 descriptive only).
    bool Mixed() const
    {
        return tanks[0] + priests[0] > 0 && tanks[1] + priests[1] > 0;
    }

    std::uint32_t Duration() const
    {
        return end >= start ? end - start : 0;
    }
};

// Spell kind of a successful healer-priest cast (cast counts, PREREG §3; OB-10 05.12. Q1 (a)): a spell may be both (holy nova).
inline bool IsHealCast(bool healEffect, bool periodicHeal)
{
    return healEffect || periodicHeal;
}

inline bool IsDamageCast(bool schoolDamage, bool periodicDamage)
{
    return schoolDamage || periodicDamage;
}

// One claim per group fight. Bounded (OB-10 05.12.): entries age out after MaxAgeSeconds (pruned in the minute report round) and the
// map never holds more than Cap entries (a new group evicts the oldest entry). The mutex is taken only at fight ends.
class Claims
{
public:
    static constexpr std::uint32_t MaxAgeSeconds = 600;
    static constexpr std::size_t Cap = 4096;

    // True for the first claim of (group, start); false for a repeat (the second emitter of the same fight).
    bool Claim(std::uint32_t group, std::uint32_t start, std::uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto const it = entries_.find(group);
        if (it != entries_.end())
        {
            if (it->second.start == start)
                return false;
            it->second = Entry {start, now};
            return true;
        }
        if (entries_.size() >= Cap)
            EvictOldest();
        entries_.emplace(group, Entry {start, now});
        return true;
    }

    void Prune(std::uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = entries_.begin(); it != entries_.end();)
        {
            if (now >= it->second.at && now - it->second.at > MaxAgeSeconds)
                it = entries_.erase(it);
            else
                ++it;
        }
    }

    std::size_t Size() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.size();
    }

private:
    struct Entry
    {
        std::uint32_t start;
        std::uint32_t at;
    };

    void EvictOldest()
    {
        auto oldest = entries_.begin();
        for (auto it = entries_.begin(); it != entries_.end(); ++it)
            if (it->second.at < oldest->second.at)
                oldest = it;
        if (oldest != entries_.end())
            entries_.erase(oldest);
    }

    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, Entry> entries_;
};

inline Claims& GlobalClaims()
{
    static Claims claims;
    return claims;
}

// The bot's own fight state (a PlayerbotAI member). inFight and last are read by group members on the same Map object; the rest is
// the bot's own thread only.
struct BotFight
{
    std::atomic<bool> inFight {false};
    FightSnapshot last;
    FightAcc cur;
    bool sampledIn = false;
    std::uint32_t lastSample = 0;
    std::uint64_t prevVictim = 0;
    LostTracker mobs;
};

// Per-minute counts for "[CombatRule] part=TankTargetSum" (key on), increments. ends = last-out decisions (one per group fight end);
// ends == emitted + dropped_disband + dropped_realplayer + dropped_nokit + dedup. exits = every bot exit edge.
struct Counters
{
    std::atomic<std::uint64_t> exits {0};
    std::atomic<std::uint64_t> ends {0};
    std::atomic<std::uint64_t> emitted {0};
    std::atomic<std::uint64_t> droppedDisband {0};
    std::atomic<std::uint64_t> droppedRealPlayer {0};
    std::atomic<std::uint64_t> droppedNoKit {0};
    std::atomic<std::uint64_t> dedup {0};
    std::atomic<std::uint64_t> mixed {0};
    std::atomic<std::uint64_t> offMapFights {0};
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}
}
