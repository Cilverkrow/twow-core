#pragma once

#include <cctype>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>

namespace ai::stranger_reply
{
// twow-repo#778 OB15-CMD-STRANGER-REPLY (AiPlayerbot.StrangerReply.Enable, default 0): a persistent roster bot used to drop
// a whispered command from a player who is not its master without a word (PlayerbotMgr::HandleCommand passes a whisper
// only to the bot's own master). With the switch on it answers once per bot and player within StrangerReply.Seconds.
// Who may command a bot does not change; chat that is not a command gets no reply. Pure, so stranger_reply_policy_tests
// pins it.

constexpr int32_t DefaultSeconds = 60;
constexpr int32_t MinSeconds = 10;
constexpr int32_t MaxSeconds = 3600;

// AiPlayerbot.StrangerReply.Seconds: 10..3600, anything else falls back to 60.
inline uint32_t ClampSeconds(int32_t seconds)
{
    return uint32_t((seconds >= MinSeconds && seconds <= MaxSeconds) ? seconds : DefaultSeconds);
}

// Trimmed (spaces, tabs) and lower-cased ASCII.
inline std::string Normalize(std::string const& text)
{
    std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
        return std::string();
    std::size_t last = text.find_last_not_of(" \t");
    std::string out = text.substr(first, last - first + 1);
    for (char& c : out)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The chat command key the whisper starts with ("" = no command): the whole text is the key, or the key followed by a
// space. The longest match wins ("corpse run" before a shorter key). Only the key is logged, never the player's text.
inline std::string MatchCommand(std::string const& text, std::set<std::string> const& keys)
{
    std::string const t = Normalize(text);
    std::string best;
    if (t.empty())
        return best;
    for (std::string const& key : keys)
    {
        if (key.empty() || key.size() <= best.size())
            continue;
        if (t == key || (t.size() > key.size() && t.compare(0, key.size(), key) == 0 && t[key.size()] == ' '))
            best = key;
    }
    return best;
}

// The reply: a group member who is not the bot's master hears the second text.
inline char const* ReplyText(bool sameGroup)
{
    return sameGroup ? "I only take orders from my master." : "I'm not in your group.";
}

// One reply per (bot, player) within windowMs. Called from the chat threads of several sessions, hence the lock.
class RateGate
{
public:
    bool Allow(uint32_t bot, uint32_t player, uint64_t nowMs, uint64_t windowMs)
    {
        std::lock_guard<std::mutex> guard(lock);
        auto const key = std::make_pair(bot, player);
        auto const it = last.find(key);
        if (it != last.end() && nowMs - it->second < windowMs)
            return false;
        last[key] = nowMs;
        if (last.size() > PruneAbove)
        {
            for (auto i = last.begin(); i != last.end();)
                i = (nowMs - i->second >= windowMs) ? last.erase(i) : std::next(i);
        }
        return true;
    }

    std::size_t Size()
    {
        std::lock_guard<std::mutex> guard(lock);
        return last.size();
    }

    static constexpr std::size_t PruneAbove = 4096;

private:
    std::mutex lock;
    std::map<std::pair<uint32_t, uint32_t>, uint64_t> last;
};

inline RateGate& SharedGate()
{
    static RateGate gate;
    return gate;
}
}
