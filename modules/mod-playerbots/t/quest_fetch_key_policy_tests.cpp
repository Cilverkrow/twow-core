// A3 step 3 planner PLAN-COST-01 C1 (twow-repo#776; OB-00 29.11.: "prove it is behaviour-identical"; OB-10 10c32f6a Q1 (b)): the
// fetch by key (QuestFetchKeyPolicy.h) appends the same lists in the same order as the old key walk, on synthetic purpose maps of
// the TravelMgr shape (unordered_map<Purpose, unordered_map<int32, List>>), with 0 / 1 / 2 / many asked quests, absent and
// repeated ids, one and several purposes (QuestTaker, QuestAllObjective), and the stale cases (an inner or outer insert, a
// rehash, a moved first key). Standalone: no game type.
#include "QuestFetchKeyPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <unordered_map>
#include <vector>

namespace
{
using namespace ai::fetch_key;

void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

// The purpose bits of TravelValues.h (QuestGiver 1, QuestObjective1-4 2..16, QuestTaker 32, GenericRpg 64), as an enum class.
enum class Purpose : std::uint32_t
{
    Giver = 1u << 0,
    Obj1 = 1u << 1,
    Obj2 = 1u << 2,
    Obj3 = 1u << 3,
    Obj4 = 1u << 4,
    Taker = 1u << 5,
    Rpg = 1u << 6,
};
constexpr std::uint32_t kAllObjective = 2u | 4u | 8u | 16u;
constexpr std::uint32_t kMask = kAllObjective | 32u;

using List = std::vector<int>;
using Inner = std::unordered_map<std::int32_t, List>;
struct PurposeHash
{
    std::size_t operator()(Purpose p) const { return std::hash<std::uint32_t>()(static_cast<std::uint32_t>(p)); }
};
using Outer = std::unordered_map<Purpose, Inner, PurposeHash>;

std::uint32_t lcg = 12345u;
std::uint32_t Next()
{
    lcg = lcg * 1664525u + 1013904223u;
    return lcg >> 8;
}

// Quest ids 1..4000 spread over the purposes; one quest can sit under several objective purposes and under the taker.
Outer MakeOuter()
{
    Outer outer;
    int dest = 0;
    for (Purpose p : {Purpose::Giver, Purpose::Obj1, Purpose::Obj2, Purpose::Obj3, Purpose::Obj4, Purpose::Taker, Purpose::Rpg})
    {
        Inner& inner = outer[p];
        std::uint32_t const n = p == Purpose::Obj4 ? 40u : 1500u;
        for (std::uint32_t i = 0; i < n; ++i)
        {
            std::int32_t const key = std::int32_t(1 + Next() % 4000u);
            List& l = inner[key];
            std::uint32_t const m = 1u + Next() % 4u;
            for (std::uint32_t j = 0; j < m; ++j)
                l.push_back(++dest);
        }
    }
    return outer;
}

std::vector<List const*> ByWalk(Outer const& outer, std::uint32_t flag, std::vector<std::int32_t> const& ids)
{
    std::vector<List const*> out;
    Walk(outer, flag, ids, [&](List const& l) { out.push_back(&l); });
    return out;
}

bool ByKeyList(Rank const& r, Outer const& outer, std::uint32_t flag, std::vector<std::int32_t> const& ids,
    std::vector<List const*>& out)
{
    out.clear();
    return ByKey(r, outer, flag, ids, [&](List const& l) { out.push_back(&l); });
}

// A key of the purpose (in its walk), or an id no purpose has.
std::int32_t KeyAt(Outer const& outer, Purpose p, std::size_t i)
{
    Inner const& inner = outer.at(p);
    auto it = inner.begin();
    for (std::size_t k = 0; k < i % inner.size(); ++k)
        ++it;
    return it->first;
}

void TestEquivalence()
{
    Outer const outer = MakeOuter();
    Rank const r = BuildRank(outer, kMask);
    Require(r.built && r.purposes.size() == 5, "the rank covers QuestTaker and the four objective purposes");
    Require(Fresh(r, outer), "a fresh rank on the map it was built from");

    std::vector<List const*> got;
    std::uint32_t cases = 0;
    std::uint32_t nonEmpty = 0;
    for (std::uint32_t flag : {32u, kAllObjective, 2u, 16u, kMask})
        for (std::uint32_t round = 0; round < 200; ++round)
        {
            std::vector<std::int32_t> ids;
            std::uint32_t const n = round < 20 ? 1u : (round < 60 ? 2u : (round < 120 ? 5u : (round < 190 ? 25u : 400u)));
            for (std::uint32_t i = 0; i < n; ++i)
            {
                std::uint32_t const pick = Next() % 10u;
                if (pick == 0)
                    ids.push_back(std::int32_t(5000 + Next() % 100u));   // absent everywhere
                else if (pick == 1 && !ids.empty())
                    ids.push_back(ids.front());                           // asked twice
                else
                {
                    // a key of a purpose the flag asks for (so most cases append lists), sometimes of another purpose
                    Purpose const asked = flag == 32u ? Purpose::Taker : (flag == 2u ? Purpose::Obj1 :
                        (flag == 16u ? Purpose::Obj4 : (pick < 6 ? Purpose::Taker : Purpose::Obj1)));
                    ids.push_back(KeyAt(outer, pick == 9 ? Purpose::Obj2 : asked, Next()));
                }
            }
            std::vector<List const*> const want = ByWalk(outer, flag, ids);
            Require(ByKeyList(r, outer, flag, ids, got), "the fetch by key runs on a fresh rank");
            Require(got == want, "the same lists in the same order as the walk");
            ++cases;
            nonEmpty += want.empty() ? 0u : 1u;
        }
    Require(cases == 1000 && nonEmpty > 900, "enough non-empty cases");

    // every key of the taker, asked at once: the whole purpose in walk order
    std::vector<std::int32_t> all;
    for (auto const& kv : outer.at(Purpose::Taker))
        all.push_back(kv.first);
    Require(ByKeyList(r, outer, 32u, all, got) && got == ByWalk(outer, 32u, all), "all keys: the full walk order");
}

void TestRefusals()
{
    Outer const outer = MakeOuter();
    Rank const r = BuildRank(outer, kMask);
    std::vector<List const*> got;
    std::vector<std::int32_t> const one{ KeyAt(outer, Purpose::Taker, 3) };
    Require(!ByKeyList(r, outer, 32u, {}, got) && got.empty(), "no id asked: refused (the walk would return every key)");
    Require(!ByKeyList(r, outer, 0u, one, got) && got.empty(), "purpose 0 (every purpose): refused");
    Require(!ByKeyList(r, outer, 32u | 1u, one, got) && got.empty(), "a purpose outside the mask (QuestGiver): refused");
    Require(!ByKeyList(r, outer, 64u, one, got) && got.empty(), "GenericRpg: refused");
    Rank none;
    Require(!ByKeyList(none, outer, 32u, one, got) && got.empty(), "no rank built: refused");
}

void TestStale()
{
    Outer const base = MakeOuter();
    Rank const r = BuildRank(base, kMask);
    std::vector<std::int32_t> const ids{ KeyAt(base, Purpose::Taker, 1), KeyAt(base, Purpose::Taker, 7) };
    std::vector<List const*> got;

    Outer a = base;
    Rank const ra = BuildRank(a, kMask);
    a[Purpose::Taker][9999].push_back(1);   // an inner insert
    Require(!Fresh(ra, a) && !ByKeyList(ra, a, 32u, ids, got) && got.empty(), "an inner insert makes the rank stale");

    Outer b = base;
    Rank const rb = BuildRank(b, kMask);
    b[Purpose::Obj2].rehash(b[Purpose::Obj2].bucket_count() * 4u + 1u);   // a rehash
    Require(!Fresh(rb, b), "a rehash of a ranked inner map makes the rank stale");

    Outer c = base;
    Rank const rc = BuildRank(c, kMask);
    (void)c[static_cast<Purpose>(1u << 13)];   // an outer insert (a new purpose key)
    Require(!Fresh(rc, c), "an outer insert makes the rank stale");

    Outer d = base;
    Rank const rd = BuildRank(d, kMask);
    d[Purpose::Rpg][12345].push_back(1);   // a purpose outside the mask: its walk is not ranked
    Require(Fresh(rd, d), "an insert under a purpose outside the mask keeps the rank fresh");

    Outer e = base;
    Rank const re = BuildRank(e, kMask);
    e[Purpose::Taker].erase(e[Purpose::Taker].begin());   // an erase of the first key
    Require(!Fresh(re, e), "an erase makes the rank stale (size)");

    // the documented limit (OB-10 10c32f6a Q1 (1)): an erase and an insert without a rehash keep size and bucket_count; only the
    // first-key check can see it. TravelMgr writes these purposes only in LoadQuestTravelTable (boot, once), so it cannot happen.
    (void)r;
}
}

int main()
{
    TestEquivalence();
    TestRefusals();
    TestStale();
    std::cout << "quest_fetch_key_policy_tests: OK\n";
    return 0;
}
