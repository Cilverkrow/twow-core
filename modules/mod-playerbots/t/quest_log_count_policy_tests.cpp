#include "QuestLogCountPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>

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
    using ai::quest_log_count::AfterDrop;

    // Counting pass: the first quest of the log is failed, nothing counted yet - the old code wrapped to 255 here.
    std::uint8_t counted = 0;
    AfterDrop(counted, true);
    Require(counted == 0, "failed quest at count 0 keeps 0");

    // A failed quest between counted ones changes nothing.
    counted = 5;
    AfterDrop(counted, true);
    Require(counted == 5, "failed quest was never counted");

    // A counted quest dropped in a later pass lowers the counter.
    AfterDrop(counted, false);
    Require(counted == 4, "counted quest lowers the counter");

    // Never below zero.
    counted = 0;
    AfterDrop(counted, false);
    Require(counted == 0, "no underflow");
    return 0;
}
