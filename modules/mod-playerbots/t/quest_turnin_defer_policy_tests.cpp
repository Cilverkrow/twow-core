#include "QuestTurnInDeferPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ai::turnin_defer;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "check failed line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main()
{
    Choice choice;
    choice.Deferred(7, Reason::CrossMap);
    choice.Deferred(7, Reason::CrossMap);
    CHECK(choice.size == 1 && choice.notes[0].takers == 2 && choice.notes[0].reason == Reason::CrossMap);
    CHECK(OnlyRouteDanger(choice.notes[0]));
    choice.Deferred(7, Reason::DangerMap);
    choice.Deferred(7, Reason::DangerMap);
    CHECK(choice.notes[0].reason == Reason::Mixed);   // stays mixed
    choice.NotDeferred(7);
    CHECK(!OnlyRouteDanger(choice.notes[0]));

    // A point that was not deferred disqualifies the quest, whichever comes first.
    choice.NotDeferred(8);
    choice.Deferred(8, Reason::EnemyZone);
    CHECK(!OnlyRouteDanger(*choice.Slot(8)));

    // Bounded, and quest 0 is nothing.
    for (std::uint32_t quest = 100; quest < 200; ++quest)
        choice.Deferred(quest, Reason::ZoneLevel);
    CHECK(choice.size == MaxQuests);
    CHECK(!choice.Slot(0));

    Book book;
    Episode closed;
    CHECK(!book.Close(7, closed));
    CHECK(book.Start(7, Reason::CrossMap, 10));
    CHECK(!book.Start(7, Reason::DangerMap, 20));   // the first start stays
    CHECK(!book.Start(0, Reason::CrossMap, 10));
    CHECK(book.Has(7) && !book.Has(0));
    CHECK(book.Close(7, closed) && closed.sinceSec == 10 && closed.reason == Reason::CrossMap);
    CHECK(!book.Has(7) && !book.Close(7, closed));
    for (std::uint32_t quest = 1; quest <= MaxQuests; ++quest)
        CHECK(book.Start(quest, Reason::ZoneLevel, 1));
    CHECK(!book.Start(1000, Reason::ZoneLevel, 1));

    TakerWork work;
    CHECK(!work.End(true));                      // nothing running
    work.Begin(7, 100);
    CHECK(work.Is(7, 100) && !work.Is(7, 101) && !work.Is(8, 100));
    work.Talk(101);
    CHECK(work.End(true) && !work.quest);        // another npc is no talk
    work.Begin(7, -100);
    work.Talk(100);                              // a game object taker: entry without sign
    CHECK(!work.End(true));
    work.Begin(7, 100);
    CHECK(!work.End(false));                     // handed in or gone

    CHECK(!std::strcmp(Name(Reason::EnemyZone), "enemy_zone") && !std::strcmp(Name(Reason::Mixed), "mixed"));
    CHECK(!std::strcmp(Name(End::Targeted), "targeted") && !std::strcmp(Name(End::Logout), "logout"));
    CHECK(static_cast<std::size_t>(End::Logout) + 1 == Ends && static_cast<std::size_t>(Reason::Mixed) == Reasons);
    std::puts("quest turn-in defer policy tests passed");
    return 0;
}
