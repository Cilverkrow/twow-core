// U1 (AiPlayerbot.Food.EatAtCritical): the [EatCritical] counting episode.
#include "EatCriticalPolicy.h"

#include <cstdio>

using ai::eat_critical::Advance;
using ai::eat_critical::Episode;
using ai::eat_critical::Step;
using ai::eat_critical::kWindowMs;

static int failures = 0;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

int main()
{
    {   // no episode without a candidate or for a dead bot
        Episode e;
        CHECK(Advance(e, 1000, true, false, false) == Step::None);
        CHECK(Advance(e, 1000, false, true, false) == Step::None);
        CHECK(!e.started);
    }
    {   // start, eating seen once, end after the window, alive
        Episode e;
        CHECK(Advance(e, 1000, true, true, false) == Step::Start);
        CHECK(Advance(e, 3000, true, true, true) == Step::None);
        CHECK(Advance(e, 5000, true, false, true) == Step::None);
        CHECK(e.ateMs == 2000);
        CHECK(Advance(e, 1000 + kWindowMs, true, false, false) == Step::End);
        CHECK(e.ateMs == 2000 && !e.open);
    }
    {   // a death ends the episode at once; the next one waits for the window since the last start
        Episode e;
        CHECK(Advance(e, 1000, true, true, false) == Step::Start);
        CHECK(Advance(e, 4000, false, false, false) == Step::End);
        CHECK(e.ateMs == -1);
        CHECK(Advance(e, 10000, true, true, false) == Step::None);
        CHECK(Advance(e, 1000 + kWindowMs, true, true, false) == Step::Start);
    }
    {   // the first episode may start at timer value 0 and across the wrap
        Episode e;
        CHECK(Advance(e, 0, true, true, false) == Step::Start);
        Episode w;
        CHECK(Advance(w, 0xFFFFFF00u, true, true, false) == Step::Start);
        CHECK(Advance(w, 0x00000100u, true, true, true) == Step::None);
        CHECK(w.ateMs == 0x200);
    }
    return failures ? 1 : 0;
}
