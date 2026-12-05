#include "StrangerReplyPolicy.h"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

// twow-repo#778 OB15-CMD-STRANGER-REPLY: which whispers count as a command, the reply texts, the Seconds clamp and the
// one-reply-per-(bot, player)-window gate.

namespace
{
using namespace ai::stranger_reply;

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
    std::set<std::string> const keys = { "summon", "leave", "follow", "stay", "corpse run", "q", "attack" };

    // Commands: the key alone or followed by a space; trimmed, case-insensitive; the longest key wins.
    Require(MatchCommand("summon", keys) == "summon", "summon");
    Require(MatchCommand("  Summon  ", keys) == "summon", "trim + case");
    Require(MatchCommand("leave", keys) == "leave", "leave");
    Require(MatchCommand("follow Garrick", keys) == "follow", "key + argument");
    Require(MatchCommand("corpse run", keys) == "corpse run", "two-word key");
    Require(MatchCommand("q 123", keys) == "q", "short key with argument");

    // Not commands: plain chat, a key as a word prefix, empty text.
    Require(MatchCommand("hello there", keys).empty(), "plain chat");
    Require(MatchCommand("summoning stone?", keys).empty(), "key as word prefix");
    Require(MatchCommand("stayed", keys).empty(), "key as word prefix 2");
    Require(MatchCommand("quick question", keys).empty(), "short key as word prefix");
    Require(MatchCommand("", keys).empty(), "empty");
    Require(MatchCommand("   ", keys).empty(), "blank");
    Require(MatchCommand("summon", {}).empty(), "no keys");

    // Reply texts.
    Require(std::string(ReplyText(false)) == "I'm not in your group.", "stranger text");
    Require(std::string(ReplyText(true)) == "I only take orders from my master.", "group member text");

    // Seconds: 10..3600, else 60.
    Require(ClampSeconds(60) == 60, "60");
    Require(ClampSeconds(10) == 10, "min");
    Require(ClampSeconds(3600) == 3600, "max");
    Require(ClampSeconds(9) == 60, "below min");
    Require(ClampSeconds(3601) == 60, "above max");
    Require(ClampSeconds(0) == 60, "zero");
    Require(ClampSeconds(-5) == 60, "negative");

    // Gate: one reply per (bot, player) within the window; other pairs are independent; after the window again.
    RateGate gate;
    uint64_t const w = 60000;
    Require(gate.Allow(1, 100, 1000, w), "first reply");
    Require(!gate.Allow(1, 100, 1000 + w - 1, w), "inside the window");
    Require(gate.Allow(1, 200, 1500, w), "other player");
    Require(gate.Allow(2, 100, 1500, w), "other bot");
    Require(gate.Allow(1, 100, 1000 + w, w), "window over");

    // Pruning keeps the map bounded: old entries go once the map grows past PruneAbove.
    RateGate big;
    for (uint32_t i = 0; i <= RateGate::PruneAbove; ++i)
        big.Allow(i, 1, 0, w);
    Require(big.Size() == RateGate::PruneAbove + 1, "no prune inside the window");
    big.Allow(999999, 1, w, w);
    Require(big.Size() == 1, "prune after the window");

    std::cout << "stranger_reply_policy_tests: all checks passed\n";
    return 0;
}
