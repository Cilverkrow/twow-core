#include "PlayerParkPolicy.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

// twow-repo#561 OB15-PARK-MENU-01: which whispers are player park commands, their log names and the reply texts.

namespace
{
using namespace ai::player_park;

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
    // Exactly the three commands; trimmed, case-insensitive, inner spaces collapsed.
    Require(Parse("park") == Command::Park, "park");
    Require(Parse("  Park ") == Command::Park, "trim + case");
    Require(Parse("park here") == Command::ParkHere, "park here");
    Require(Parse("PARK   here") == Command::ParkHere, "inner spaces");
    Require(Parse("unpark") == Command::Unpark, "unpark");

    // Never a game_tele name, a count, "all" or plain chat from a player.
    Require(Parse("park Stormwind") == Command::None, "tele name");
    Require(Parse("park 5") == Command::None, "count");
    Require(Parse("unpark all") == Command::None, "all");
    Require(Parse("parking") == Command::None, "word prefix");
    Require(Parse("park here now") == Command::None, "extra word");
    Require(Parse("") == Command::None, "empty");
    Require(Parse("hello") == Command::None, "plain chat");

    Require(std::strcmp(Name(Command::Park), "park") == 0, "name park");
    Require(std::strcmp(Name(Command::ParkHere), "park_here") == 0, "name park_here");
    Require(std::strcmp(Name(Command::Unpark), "unpark") == 0, "name unpark");
    Require(Command(uint8_t(Command::Unpark)) == Command::Unpark, "queue round trip");

    // Replies: one per result and refusal reason; unknown reasons get the generic refusal.
    Require(std::string(ReplyText("not_friend")) == "Only a player who has me on the friend list can park me.", "not_friend");
    Require(std::string(ReplyText("group")) == "I'm in a group. Remove me from the group first.", "group");
    Require(std::string(ReplyText("combat")) == "Not now, I'm fighting.", "combat");
    Require(std::string(ReplyText("parked")).find("unpark") != std::string::npos, "parked names unpark");
    Require(std::string(ReplyText("unparked")) == "I'm awake again.", "unparked");
    Require(std::string(ReplyText("spot_full")) == ReplyText("no_spot"), "no spot");
    Require(std::string(ReplyText("whatever")) == "I can't park right now.", "fallback");
    Require(CooldownMs == 10000, "cooldown 10 s");

    std::cout << "player_park_policy_tests: all checks passed\n";
    return 0;
}
