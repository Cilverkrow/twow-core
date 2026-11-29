#include "QuestRewardBagPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace ai::reward_bags;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "check failed line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main()
{
    Book book;
    std::uint32_t held = 0;
    auto const none = [](std::uint32_t) { return false; };
    auto const onlyTwo = [](std::uint32_t i) { return i == 2; };

    // Not held: blocked only when no choice fits; a quest without a choice asks index 0.
    CHECK(Blocked(book, 7, 3, none));
    CHECK(!Blocked(book, 7, 3, onlyTwo));
    CHECK(!Blocked(book, 7, 0, [](std::uint32_t i) { return i == 0; }));
    CHECK(Blocked(book, 7, 0, none));

    // A refused pick holds that index, also when another one would fit.
    CHECK(Record(book, 7, 1, 100));
    CHECK(Blocked(book, 7, 3, onlyTwo));
    CHECK(!Blocked(book, 7, 3, [](std::uint32_t i) { return i == 1; }));

    // The start stays, AnyChoice never replaces a pick.
    CHECK(!Record(book, 7, AnyChoice, 200));
    CHECK(book[7].choice == 1 && book[7].since == 100);
    CHECK(Release(book, 7, 160, held));
    CHECK(held == 60);
    CHECK(!Release(book, 7, 160, held));

    // A hold before the pick takes the pick later.
    CHECK(Record(book, 8, AnyChoice, 300));
    CHECK(!Record(book, 8, 2, 310));
    CHECK(book[8].choice == 2);
    CHECK(Release(book, 8, 200, held));
    CHECK(held == 0);

    // Bounded.
    for (std::uint32_t q = 1; q <= MaxHolds + 5; ++q)
        Record(book, q, AnyChoice, 1);
    CHECK(book.size() <= MaxHolds);

    std::puts("quest_reward_bag_policy: ok");
    return 0;
}
