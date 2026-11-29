#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <utility>
#include <vector>

// A3 step 3 planner PLAN-COST-01 C1 (twow-repo#776; DESIGN-PLAN-COST-01 v0.1 section 3, option (b); OB-00 29.11. Q2 (a);
// AiPlayerbot.Planner.QuestFetchByKey, default 0): the fetch by key. TravelMgr::GetDestinations with several asked quest ids walks
// every key of each matching purpose's inner map (an unordered_map, so hash order) and appends the lists of the asked keys. The
// fetch by key looks each asked key up instead and appends the same lists in the same order: the walk rank (each purpose's
// position in the outer walk, each key's position in its inner walk) is stored once at boot, and the asked keys are sorted by it.
// An unordered_map keeps its iteration order while nothing is inserted, erased or rehashed; the rank is stale (Fresh false, the
// walk runs) when the outer map's or a ranked inner map's size or bucket_count changed, or a ranked purpose's first key moved.
// The header names no game type: t/quest_fetch_key_policy_tests.cpp compiles it standalone and proves the equivalence against
// the walk on synthetic purpose maps.
namespace ai::fetch_key
{
// One planner fetch that asked for the fetch by key (TravelMgr.h tDestFetchByKey): used = it ran by key; stale = the rank was
// built but the walk order changed (a finding, OB-10 10c32f6a Q1 (2)); miss = no rank (key 0 at boot) or a refused call shape.
// used false: the fetch walked as before.
struct Counts
{
    bool used = false;
    bool stale = false;
    bool miss = false;
};

// The [PlanTime] part of one fetch stage: key (by key), stale, miss, or "-" (the stage did not ask).
inline char const* StageName(bool asked, Counts const& c)
{
    if (!asked)
        return "-";
    return c.used ? "key" : (c.stale ? "stale" : "miss");
}

// The [PlanFetchKey] verify line (OB-10 10c32f6a Q1 (2): mismatch = 0 in the DRY): the fetch by key against the walk of the same
// call, element by element. firstDiff -1 = the same list in the same order.
constexpr std::size_t kVerifyBuf = 160;
inline std::size_t FormatVerifyLine(char* buf, std::size_t n, std::uint32_t guid, char const* stage, std::uint32_t walkN,
    std::uint32_t keyN, long long firstDiff)
{
    if (!buf || n == 0)
        return 0;
    int const w = std::snprintf(buf, n, "[PlanFetchKey] bot=%u stage=%s walk_n=%u key_n=%u first_diff=%lld mismatch=%u", guid,
        stage ? stage : "-", walkN, keyN, firstDiff, firstDiff < 0 ? 0u : 1u);
    if (w < 0)
        return 0;
    return std::size_t(w) < n ? std::size_t(w) : n - 1;
}

struct PurposeRank
{
    std::uint32_t purpose = 0;       // the purpose bit
    std::size_t keys = 0;            // the inner map's size() at the build
    std::size_t buckets = 0;         // and its bucket_count()
    std::int32_t firstKey = 0;       // the first key of its walk (0 when empty)
    std::unordered_map<std::int32_t, std::uint32_t> rank;   // key -> position in the inner walk
};

struct Rank
{
    bool built = false;
    std::uint32_t mask = 0;          // the purposes ranked (QuestTaker | QuestAllObjective in TravelMgr)
    std::size_t outerKeys = 0;       // the outer map's size() and bucket_count() at the build
    std::size_t outerBuckets = 0;
    std::vector<PurposeRank> purposes;   // the ranked purposes in outer walk order
};

// Outer: an unordered_map<Purpose, unordered_map<int32, List>> whose Purpose converts to a uint32 bit by static_cast.
template <class Outer>
Rank BuildRank(Outer const& outer, std::uint32_t mask)
{
    Rank r;
    r.mask = mask;
    r.outerKeys = outer.size();
    r.outerBuckets = outer.bucket_count();
    for (auto const& [purpose, inner] : outer)
    {
        std::uint32_t const bit = static_cast<std::uint32_t>(purpose);
        if (!(bit & mask))
            continue;
        PurposeRank p;
        p.purpose = bit;
        p.keys = inner.size();
        p.buckets = inner.bucket_count();
        p.firstKey = inner.empty() ? 0 : inner.begin()->first;
        p.rank.reserve(inner.size());
        std::uint32_t i = 0;
        for (auto const& kv : inner)
            p.rank.emplace(kv.first, i++);
        r.purposes.push_back(std::move(p));
    }
    r.built = true;
    return r;
}

// The walk order is still the one the rank was built from.
template <class Outer>
bool Fresh(Rank const& r, Outer const& outer)
{
    if (!r.built || outer.size() != r.outerKeys || outer.bucket_count() != r.outerBuckets)
        return false;
    std::size_t i = 0;
    for (auto const& [purpose, inner] : outer)
    {
        std::uint32_t const bit = static_cast<std::uint32_t>(purpose);
        if (!(bit & r.mask))
            continue;
        if (i >= r.purposes.size())
            return false;
        PurposeRank const& p = r.purposes[i++];
        if (p.purpose != bit || inner.size() != p.keys || inner.bucket_count() != p.buckets ||
            (inner.empty() ? 0 : inner.begin()->first) != p.firstKey)
            return false;
    }
    return i == r.purposes.size();
}

// The reference: the old key walk of GetDestinations for a non-empty entries list (every purpose that matches purposeFlag, every
// key of it in inner walk order that is asked; each key once). append(list) gets each matching list.
template <class Outer, class Append>
void Walk(Outer const& outer, std::uint32_t purposeFlag, std::vector<std::int32_t> const& ids, Append&& append)
{
    for (auto const& [purpose, inner] : outer)
    {
        if (purposeFlag != 0 && !(static_cast<std::uint32_t>(purpose) & purposeFlag))
            continue;
        for (auto const& [key, list] : inner)
            if (std::find(ids.begin(), ids.end(), key) != ids.end())
                append(list);
    }
}

// The fetch by key: the same lists in the same order as Walk, or false (nothing appended; the caller walks) when the rank is
// stale, no id is asked, purposeFlag is 0 or names a purpose outside the ranked mask.
template <class Outer, class Append>
bool ByKey(Rank const& r, Outer const& outer, std::uint32_t purposeFlag, std::vector<std::int32_t> const& ids, Append&& append)
{
    if (ids.empty() || purposeFlag == 0 || (purposeFlag & ~r.mask) != 0 || !Fresh(r, outer))
        return false;
    std::vector<std::pair<std::uint32_t, std::int32_t>> asked;   // (rank, key) of one purpose
    for (PurposeRank const& p : r.purposes)
    {
        if (!(p.purpose & purposeFlag))
            continue;
        auto const inner = outer.find(static_cast<typename Outer::key_type>(p.purpose));
        if (inner == outer.end())
            return false;   // cannot happen while Fresh holds; never a partial list
        asked.clear();
        for (std::int32_t const id : ids)
        {
            auto const at = p.rank.find(id);
            if (at != p.rank.end())
                asked.emplace_back(at->second, id);
        }
        std::sort(asked.begin(), asked.end());
        asked.erase(std::unique(asked.begin(), asked.end()), asked.end());   // an id asked twice is one key in the walk
        for (auto const& [pos, key] : asked)
        {
            auto const list = inner->second.find(key);
            if (list != inner->second.end())
                append(list->second);
        }
    }
    return true;
}
}
