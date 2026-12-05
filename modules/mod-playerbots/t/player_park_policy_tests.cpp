#include "ParkPolicy.h"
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
    Require(std::string(ReplyText("group")) == "I can't leave my group right now.", "group");
    Require(std::string(ReplyText("leaving")) == "Leaving my group, then I park.", "leaving");
    Require(std::string(ReplyText("group_leave_timeout")).find("didn't park") != std::string::npos, "leave timeout");
    Require(std::string(ReplyText("gm_parked")).find("game master") != std::string::npos, "gm_parked");
    Require(std::string(ReplyText("combat")) == "Not now, I'm fighting.", "combat");
    Require(std::string(ReplyText("parked")).find("unpark") != std::string::npos, "parked names unpark");
    Require(std::string(ReplyText("unparked")) == "I'm awake again.", "unparked");
    Require(std::string(ReplyText("spot_full")) == ReplyText("no_spot"), "no spot");
    Require(std::string(ReplyText("whatever")) == "I can't park right now.", "fallback");
    Require(CooldownMs == 10000, "cooldown 10 s");

    // Follow-up auto-leave (owner 05.12.2026, OB-10 design (b)): park after leave, 30 s, timeout = no park.
    uint32_t const now = 1000;
    uint32_t const deadline = now + LeaveWaitSeconds;
    Require(LeaveWaitSeconds == 30, "leave wait 30 s");
    Require(NextAfterLeave(true, true, deadline, now) == AfterLeave::Wait, "still grouped: wait");
    Require(NextAfterLeave(true, true, deadline, deadline - 1) == AfterLeave::Wait, "wait until the deadline");
    Require(NextAfterLeave(true, true, deadline, deadline) == AfterLeave::Timeout, "grouped at the deadline: timeout");
    Require(NextAfterLeave(true, false, deadline, now + 1) == AfterLeave::Park, "out of the group: park");
    Require(NextAfterLeave(true, false, deadline, deadline + 5) == AfterLeave::Park, "out of the group late: still park");
    Require(NextAfterLeave(false, true, deadline, now) == AfterLeave::Drop, "offline: drop");
    Require(std::strcmp(AfterLeaveName(AfterLeave::Timeout), "timeout") == 0, "step name");

    // c1 park source (owner 05.12.2026: GM/console > player > rotation), kept in the event value.
    using ai::park::Source;
    Require(ai::park::SourceOf(2) == Source::Player, "value 2 = player");
    Require(ai::park::SourceOf(1) == Source::Console && ai::park::SourceOf(0) == Source::Console && ai::park::SourceOf(7) == Source::Console,
        "old or unknown rows = console");
    Require(uint32_t(Source::Console) == 1 && uint32_t(Source::Player) == 2, "stored values");
    Require(ai::park::PlayerMayUnpark(Source::Player) && !ai::park::PlayerMayUnpark(Source::Console), "player wakes only a player park");
    Require(ai::park::TakesOver(Source::Console, Source::Player), "console takes a player park over");
    Require(!ai::park::TakesOver(Source::Player, Source::Console) && !ai::park::TakesOver(Source::Player, Source::Player) &&
        !ai::park::TakesOver(Source::Console, Source::Console), "no other take-over");
    Require(std::strcmp(ai::park::SourceName(Source::Player), "player") == 0, "source name");

    std::cout << "player_park_policy_tests: all checks passed\n";
    return 0;
}
