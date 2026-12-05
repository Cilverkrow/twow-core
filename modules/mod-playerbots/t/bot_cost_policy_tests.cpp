// BOT-COST-01 (twow-repo#808, AiPlayerbot.BotCostTrace): BotCostPolicy.h - the switch, the bucket table, the record (sum,
// buckets + rest = total), the loop counter (space-saving: n_min is a lower bound, a heavy action holds a slot), the sampling
// rotation over odd and even guids, the bounded top list and every line at its widest below LineMax. Hand-rolled Require(),
// std::exit(1) on failure, no gtest.
#ifdef _WIN32
#include <windows.h>
#endif
#include "BotCostPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}
}

int main()
{
    using namespace ai::bot_cost;

    // 1) The switch fails closed.
    Require(Enabled(1) && !Enabled(0) && !Enabled(2) && !Enabled(-1), "switch: 1 on, every other value off");

    // 2) The bucket table: travel before move, the rest other_action; a null name is other_action.
    {
        Require(BucketOfName("move to travel target") == Travel, "move to travel target is travel");
        Require(BucketOfName("choose travel target") == Travel && BucketOfName("rpg") == Travel, "travel names");
        Require(BucketOfName("accept quest") == Travel && BucketOfName("grind") == Travel, "quest / grind choice is travel");
        Require(BucketOfName("move to loot") == Move && BucketOfName("follow") == Move && BucketOfName("flee") == Move, "move names");
        Require(BucketOfName("loot") == OtherAction && BucketOfName("food") == OtherAction, "the rest");
        Require(BucketOfName(nullptr) == OtherAction, "null name");
        Require(KeyOfName("follow") == KeyOfName("follow") && KeyOfName("follow") != KeyOfName("flee"), "name key");
        Require(KeyOfName("") != 0 && KeyOfName(nullptr) != 0, "the key is never 0 (0 = empty slot)");
    }

    // 3) The record: the sum, the max, buckets + rest = total, rest clamped.
    {
        Record r;
        r.AddUpdate(1000);
        r.AddUpdate(3000);
        Require(r.sumUs == 4000 && r.calls == 2 && r.maxUs == 3000, "sum, calls, max");
        r.AddBucket(Values, 500);
        r.AddBucket(Triggers, 700);
        r.AddBucket(Combat, 1000);
        r.AddBucket(Move, 300);
        r.AddBucket(Travel, 200);
        r.AddBucket(OtherAction, 100);
        Require(r.BucketSum() == 2800 && r.RestUs() == 1200, "rest = total - buckets");
        Require(r.BucketSum() + r.RestUs() == r.sumUs, "buckets + rest = total");
        r.AddBucket(Combat, 5000);
        Require(r.RestUs() == 0, "rest clamped at 0");
        r.AddBucket(BucketCount, 9);
        Require(r.BucketSum() == 7800, "an out-of-range bucket is ignored");
        r.AddUpdate(0x1FFFFFFFFull);
        Require(r.maxUs == 0xFFFFFFFFu, "max saturates at uint32");
        r.Reset(true);
        Require(r.sumUs == 0 && r.calls == 0 && r.BucketSum() == 0 && r.sampled, "reset keeps only the next sample flag");
    }

    // 4) The loop counter: a heavy action holds a slot, n_min = count - err is a lower bound, the flag needs n_min >= k.
    {
        Record r;
        r.sampled = true;
        std::uint32_t const loopKey = KeyOfName("reset_travel");
        std::uint32_t trueLoop = 0;
        for (std::uint32_t i = 0; i < 400; ++i)
        {
            if (i % 3 == 0)
            {
                r.NoteAction(loopKey, "reset_travel", 10, true);
                ++trueLoop;
            }
            else
            {
                char name[16];
                std::snprintf(name, sizeof(name), "noise%u", i);
                r.NoteAction(KeyOfName(name), name, 5, true);   // 267 distinct one-off actions
            }
        }
        Slot const* loop = r.LoopSlot(30);
        Require(loop != nullptr && loop->key == loopKey && std::strcmp(loop->name, "reset_travel") == 0, "the loop action is flagged");
        Require(loop->count - loop->err <= trueLoop && loop->count >= trueLoop, "n_min <= true count <= n_max");
        Require(r.LoopSlot(trueLoop + 1) == nullptr, "no flag above the true count (lower bound)");
        Require(r.executed == 400, "executed counts every executed action");

        Record q;
        q.sampled = true;
        for (std::uint32_t i = 0; i < 100; ++i)
            q.NoteAction(KeyOfName("cast"), "cast", 1, false);
        Require(q.LoopSlot(1) == nullptr && q.executed == 0, "evaluated but not executed: no loop count");
        Require(std::strcmp(q.slowName, "cast") == 0 && q.slowUs == 1, "the slowest action is noted for any outcome");
        q.NoteAction(KeyOfName("x"), "a_long_action_name_that_is_cut_at_thirty_one", 9, false);
        Require(std::strlen(q.slowName) == NameMax - 1 && q.slowUs == 9, "names are cut to fit");
    }

    // 5) Sampling: each minute odd and even guids alike; over `mod` minutes every guid exactly once; mod 0/1 = all.
    {
        std::uint32_t const mod = 8;
        for (std::uint32_t m = 0; m < 3; ++m)
        {
            std::uint32_t odd = 0, even = 0;
            for (std::uint32_t g = 1; g <= 1600; ++g)
                if (Sampled(g, m, mod))
                    ++(g % 2 ? odd : even);
            Require(odd == even && odd == 100, "one minute: 1 in 8 of odd and of even guids");
        }
        for (std::uint32_t g = 1; g <= 64; ++g)
        {
            std::uint32_t times = 0;
            for (std::uint32_t m = 0; m < mod; ++m)
                times += Sampled(g, m, mod) ? 1u : 0u;
            Require(times == 1, "every guid once in mod minutes");
        }
        Require(Sampled(5, 3, 0) && Sampled(5, 3, 1), "mod 0/1: every bot");
    }

    // 6) The top list: bounded at TopN, sorted descending, a bot below the list is not copied, ties keep the first.
    {
        TopList top;
        for (std::uint64_t v = 1; v <= 100; ++v)
            if (TopEntry* e = top.Insert((v * 37) % 101))
                e->guid = std::uint32_t(v);
        Require(top.count == TopN, "bounded at TopN");
        for (std::size_t i = 1; i < top.count; ++i)
            Require(top.entries[i - 1].rec.sumUs >= top.entries[i].rec.sumUs, "sorted descending");
        Require(top.entries[0].rec.sumUs == 100 && top.entries[TopN - 1].rec.sumUs == 86, "the 15 largest of 1..100");
        Require(top.Insert(0) == nullptr && top.Insert(86) == nullptr, "zero or not above the last: not inserted");
        TopList few;
        few.Insert(5);
        few.Insert(9);
        Require(few.count == 2 && few.entries[0].rec.sumUs == 9, "a short list");
    }

    // 7) No truncation: every line with every field at its widest stays below LineMax with room to spare.
    {
        char buf[LineMax];
        TopEntry e;
        e.guid = 0xFFFFFFFFu;
        CopyName(e.name, "Abcdefghijklmnopqrstu");
        e.map = e.inst = 0xFFFFFFFFu;
        e.goal = "PASSIVE";
        e.rec.sumUs = ~0ull;
        e.rec.calls = 0xFFFFFFFFu;
        e.rec.maxUs = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < BucketCount; ++i)
            e.rec.bucketUs[i] = 0x0FFFFFFFFFFFFFFFull;
        e.rec.plannerUs = ~0ull;
        e.rec.sampled = true;
        e.rec.slowUs = 0xFFFFFFFFu;
        CopyName(e.rec.slowName, "an_action_name_of_thirty_one_ch_and_more");
        int n = FormatTop(buf, sizeof(buf), 15, e);
        Require(n > 0 && std::size_t(n) + 64 < LineMax && std::strlen(buf) == std::size_t(n), "[BotCostTop] widest fits");
        Require(std::string(buf).rfind("[BotCostTop] rank=15 bot=4294967295 name=Abcdefghijklmno sum_us=", 0) == 0, "top head");
        Require(std::string(buf).find(" top_action=an_action_name_of_thirty_one_ch top_action_us=4294967295") != std::string::npos,
            "top tail");

        Totals t;
        t.bots = t.sampledBots = 0xFFFFFFFFu;
        t.calls = t.sumUs = t.restUs = t.plannerUs = ~0ull;
        for (std::size_t i = 0; i < BucketCount; ++i)
            t.bucketUs[i] = ~0ull;
        n = FormatSplit(buf, sizeof(buf), t);
        Require(n > 0 && std::size_t(n) + 64 < LineMax && std::strlen(buf) == std::size_t(n), "[BotCostSplit] widest fits");
        n = FormatRest(buf, sizeof(buf), t, TopList());
        Require(n > 0 && std::size_t(n) + 64 < LineMax && std::strlen(buf) == std::size_t(n), "[BotCostTop] rest widest fits");
        Slot s;
        s.count = 0xFFFFFFFFu;
        s.err = 0;
        CopyName(s.name, "an_action_name_of_thirty_one_ch_and_more");
        n = FormatLoop(buf, sizeof(buf), 0xFFFFFFFFu, "Abcdefghijkl", s, 0xFFFFFFFFu);
        Require(n > 0 && std::size_t(n) + 64 < LineMax && std::strlen(buf) == std::size_t(n), "[BotCostLoop] widest fits");
        n = FormatLoopSummary(buf, sizeof(buf), 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu);
        Require(n > 0 && std::size_t(n) + 64 < LineMax, "[BotCostLoop] summary widest fits");
    }

    // 8) A typical minute: the split adds up and the rest line subtracts the listed bots.
    {
        Record a, b;
        a.AddUpdate(9000);
        a.AddBucket(Values, 1000);
        a.AddBucket(Combat, 5000);
        b.AddUpdate(2000);
        b.AddBucket(Travel, 1500);
        Totals t;
        t.Add(a);
        t.Add(b);
        std::uint64_t split = t.restUs;
        for (std::size_t i = 0; i < BucketCount; ++i)
            split += t.bucketUs[i];
        Require(t.bots == 2 && t.sumUs == 11000 && split == t.sumUs, "realm split + rest = realm total");
        TopList top;
        top.Insert(9000)->rec = a;
        char buf[LineMax];
        FormatRest(buf, sizeof(buf), t, top);
        Require(std::string(buf) == "[BotCostTop] rest_bots=1 rest_sum_us=2000 bots=2 total_us=11000 calls=2", "rest line");
        FormatSplit(buf, sizeof(buf), t);
        Require(std::string(buf) == "[BotCostSplit] bots=2 total_us=11000 values=1000 triggers=0 combat=5000 move=0 travel=1500"
            " other_action=0 rest=3500 planner_of=0 sampled_bots=0", "split line");
    }

    std::cout << "bot_cost_policy_tests passed\n";
    return 0;
}
