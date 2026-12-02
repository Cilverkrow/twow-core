// twow-repo#627 keep-together lever (AiPlayerbot.QuestGroups.Manager.KeepTogether, default 0; OB-10 7b38e913): KeepTogetherPolicy.h
// pure parts - the mode check, the K-a hold rule and the K-b leash step (waits, early ends, self-defence, the off switch after
// 3 full waits and its reset), plus the counter harvest.
#include "KeepTogetherPolicy.h"

#include <cstdlib>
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

ai::keep_together::LeashMember M(std::uint32_t low, bool away)
{
    ai::keep_together::LeashMember m;
    m.low = low;
    m.away = away;
    return m;
}
}

int main()
{
    using namespace ai::keep_together;

    // ---- the key ----
    Require(ModeValid(0) && ModeValid(1) && ModeValid(2) && ModeValid(3), "0..3 are modes");
    Require(!ModeValid(4) && !ModeValid(-1) && !ModeValid(100), "anything else is not (loader: 0 + error line)");

    // ---- K-a hold ----
    Require(Hold(true, true, false, true), "keep on, own goal complete, not excluded, another member open: hold");
    Require(!Hold(false, true, false, true), "key off / other cohort: no hold");
    Require(!Hold(true, false, false, true), "own goal not complete: no hold (an ordinary member)");
    Require(!Hold(true, true, true, true), "timed or escort quest: no hold (OB-10 (2))");
    Require(!Hold(true, true, false, false), "nobody else open on the map object: no hold");
    Require(std::string(HoldEndName(HoldEnd::NoneOpen)) == "none_open" && std::string(HoldEndName(HoldEnd::GroupEnd)) == "group_end",
        "end reason names");

    // ---- K-b leash ----
    {
        LeashState s;
        LeashMember inRange[1] = { M(7, false) };
        LeashStep r = Step(s, inRange, 1, false, 1000);
        Require(!r.wait && !r.waitStarted && !r.waitedMs && !r.leashOff, "member in range: the attack goes, nothing counted");
        r = Step(s, nullptr, 0, false, 1000);
        Require(!r.wait, "no member passed (other map / dead / ghost): the attack goes");
    }
    {
        LeashState s;
        LeashMember distant[1] = { M(7, true) };
        LeashStep r = Step(s, distant, 1, false, 1000);
        Require(r.wait && r.waitStarted, "far member: the wait starts");
        r = Step(s, distant, 1, false, 5000);
        Require(r.wait && !r.waitStarted && !r.waitedMs, "still within 20 s: wait on, not counted again");
        r = Step(s, distant, 1, true, 6000);
        Require(!r.wait && r.waitedMs == 5000, "self-defence: never held, the running wait ends early (5 s counted)");
        r = Step(s, distant, 1, false, 7000);
        Require(r.wait && r.waitStarted, "after self-defence a new wait starts");
        LeashMember back[1] = { M(7, false) };
        r = Step(s, back, 1, false, 9000);
        Require(!r.wait && r.waitedMs == 2000, "member back in range: the wait ends early (2 s counted)");
    }
    {
        // three full waits in a row on the same member: the third switches its leash off
        LeashState s;
        LeashMember distant[1] = { M(7, true) };
        std::uint32_t t = 0;
        int offs = 0;
        for (int i = 0; i < 3; ++i)
        {
            LeashStep r = Step(s, distant, 1, false, t);
            Require(r.wait && r.waitStarted, "each round starts a wait");
            r = Step(s, distant, 1, false, t + kLeashWaitMs);
            Require(!r.wait && r.waitedMs == kLeashWaitMs, "a full wait: the attack goes, 20 s counted");
            offs += r.leashOff ? 1 : 0;
            Require(r.leashOff == (i == 2), "the leash goes off only at the third full wait");
            t += kLeashWaitMs + 1000;
        }
        Require(offs == 1, "one keep_leash_off");
        LeashStep r = Step(s, distant, 1, false, t);
        Require(!r.wait && !r.waitStarted, "leash off: the far member is not waited for");
        LeashMember back[1] = { M(7, false) };
        Step(s, back, 1, false, t + 1000);
        r = Step(s, distant, 1, false, t + 2000);
        Require(r.wait && r.waitStarted, "back in range once: the leash is on again");
    }
    {
        // an early end resets nothing but the clock; a near check resets the consecutive count
        LeashState s;
        LeashMember distant[1] = { M(7, true) };
        Step(s, distant, 1, false, 0);
        Step(s, distant, 1, false, kLeashWaitMs);   // full wait 1
        Step(s, distant, 1, false, kLeashWaitMs + 100);
        Step(s, distant, 1, false, 2 * kLeashWaitMs + 100);   // full wait 2
        LeashMember back[1] = { M(7, false) };
        Step(s, back, 1, false, 2 * kLeashWaitMs + 200);   // in range: count back to 0
        Step(s, distant, 1, false, 2 * kLeashWaitMs + 300);
        LeashStep r = Step(s, distant, 1, false, 3 * kLeashWaitMs + 300);   // full wait 1 again
        Require(!r.leashOff, "not consecutive: no leash off");
    }
    {
        // two members: the first far one with its leash on is waited for; a member that leaves frees its slot
        LeashState s;
        LeashMember two[2] = { M(7, false), M(9, true) };
        LeashStep r = Step(s, two, 2, false, 0);
        Require(r.wait && s.waitLow == 9, "wait on the far member 9");
        LeashMember one[1] = { M(7, false) };
        r = Step(s, one, 1, false, 3000);
        Require(!r.wait && r.waitedMs == 3000 && FindSlot(s, 9) == nullptr, "member 9 gone: the wait ends, its slot is free");
        LeashMember many[4] = { M(1, false), M(2, false), M(3, false), M(4, true) };
        r = Step(s, many, 4, false, 4000);
        Require(r.wait && s.waitLow == 4 && FindSlot(s, 4) && FindSlot(s, 1), "four members fit the four slots");
    }
    {
        // the clock wraps (game ms is uint32)
        LeashState s;
        LeashMember distant[1] = { M(7, true) };
        std::uint32_t const t0 = 0xFFFFFFFFu - 5000u;
        Step(s, distant, 1, false, t0);
        LeashStep r = Step(s, distant, 1, false, t0 + kLeashWaitMs);
        Require(!r.wait && r.waitedMs == kLeashWaitMs, "a full wait across the wrap");
    }

    // ---- counters ----
    Harvest();
    NoteHold();
    NoteHoldEnd(HoldEnd::GroupEnd);
    NoteHoldSkip();
    LeashStep w;
    w.waitStarted = true;
    w.waitedMs = 1500;
    w.leashOff = true;
    NoteLeash(w);
    Counts c = Harvest();
    Require(c.holds == 1 && c.holdEnd[std::size_t(HoldEnd::GroupEnd)] == 1 && c.holdEnd[std::size_t(HoldEnd::NoneOpen)] == 0 &&
        c.holdSkip == 1 && c.waits == 1 && c.waitMs == 1500 && c.leashOff == 1, "the harvest takes every count");
    c = Harvest();
    Require(c.holds == 0 && c.waits == 0 && c.waitMs == 0, "and zeroes them");

    std::cout << "keep_together_policy: ok\n";
    return 0;
}
