#pragma once

#include <cctype>
#include <cstdint>
#include <string>

// twow-repo#561 OB15-PARK-MENU-01 (AiPlayerbot.Park.PlayerCommand.Enable): a player parks or wakes a persistent roster bot
// that is on the player's friend list (owner 08.10.2026: ownership = friend list) by whispering it exactly "park",
// "park here" or "unpark". Only these three texts; never a game_tele name, a count or "all" from a player.
namespace ai::player_park
{
enum class Command : uint8_t { None = 0, Park = 1, ParkHere = 2, Unpark = 3 };

// One request per (bot, player) within this window; later whispers are dropped without a reply.
constexpr uint64_t CooldownMs = 10000;

inline Command Parse(std::string const& text)
{
    size_t begin = 0, end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    std::string word;
    bool space = false;
    for (size_t i = begin; i < end; ++i)
    {
        unsigned char const c = static_cast<unsigned char>(text[i]);
        if (std::isspace(c))
        {
            space = true;
            continue;
        }
        if (space)
            word += ' ';
        space = false;
        word += char(std::tolower(c));
    }
    if (word == "park")
        return Command::Park;
    if (word == "park here")
        return Command::ParkHere;
    if (word == "unpark")
        return Command::Unpark;
    return Command::None;
}

inline char const* Name(Command command)
{
    switch (command)
    {
        case Command::Park: return "park";
        case Command::ParkHere: return "park_here";
        case Command::Unpark: return "unpark";
        default: return "none";
    }
}

// The bot's whisper back to the player for a result or a refusal reason (ParkBot reasons included).
inline char const* ReplyText(std::string const& result)
{
    if (result == "parked") return "Parked. Whisper me \"unpark\" to wake me.";
    if (result == "unparked") return "I'm awake again.";
    if (result == "not_friend") return "Only a player who has me on the friend list can park me.";
    if (result == "group") return "I can't leave my group right now.";
    if (result == "leaving") return "Leaving my group, then I park.";
    if (result == "group_leave_timeout") return "I couldn't leave my group, so I didn't park.";
    if (result == "gm_parked") return "A game master parked me; only a game master can wake me.";
    if (result == "combat") return "Not now, I'm fighting.";
    if (result == "not_parked") return "I'm not parked.";
    if (result == "already_parked") return "I'm already parked.";
    if (result == "busy") return "I can't park right now.";
    if (result == "spot_full" || result == "no_spot") return "There is no free place to park me.";
    return "I can't park right now.";
}
}

// twow-repo#561 follow-up (owner 05.12.2026 "ja", OB-10 design (b)): a park request for a grouped bot. The world thread asks
// the bot to leave on its own thread (its normal leave, LeaveGroupAction) and keeps the request until the bot is out of the
// group: then the park runs; still grouped after LeaveWaitSeconds = group_leave_timeout, no park, the bot stays grouped (never a
// forced removal). While waiting the bot accepts no invite and the group manager skips it (PlayerbotAI::IsParkLeavePending).
namespace ai::player_park
{
constexpr uint32_t LeaveWaitSeconds = 30;

enum class AfterLeave : uint8_t { Wait, Park, Timeout, Drop };

inline AfterLeave NextAfterLeave(bool botOnline, bool inGroup, uint32_t deadline, uint32_t now)
{
    if (!botOnline)
        return AfterLeave::Drop;
    if (!inGroup)
        return AfterLeave::Park;
    return now >= deadline ? AfterLeave::Timeout : AfterLeave::Wait;
}

inline char const* AfterLeaveName(AfterLeave step)
{
    switch (step)
    {
        case AfterLeave::Wait: return "wait";
        case AfterLeave::Park: return "park";
        case AfterLeave::Timeout: return "timeout";
        default: return "drop";
    }
}
}
