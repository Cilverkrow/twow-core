#pragma once

#include <cstddef>
#include <cstdint>
#include <map>

// twow-repo#786 (AiPlayerbot.QuestTurnIn.BagSpaceGuard): a finished quest whose reward does not fit into the bags is held - not
// rewarded and not travelled to - until it fits. This is the book of the held quests of one bot; it decides nothing about which
// reward a bot picks. Pure rules, no game types.
namespace ai::reward_bags
{
constexpr std::uint32_t AnyChoice = 0xFFFFFFFFu;   // held before a reward was picked: open once any choice fits
constexpr std::size_t MaxHolds = 32;               // a quest log holds fewer; entries of dropped quests give way

struct Hold
{
    std::uint32_t since = 0;            // seconds
    std::uint32_t choice = AnyChoice;   // the picked reward index once a turn-in was refused
};

using Book = std::map<std::uint32_t, Hold>;

// True when the quest was not held before. A known pick replaces AnyChoice and never the other way round.
inline bool Record(Book& book, std::uint32_t questId, std::uint32_t choice, std::uint32_t now)
{
    auto const it = book.find(questId);
    if (it != book.end())
    {
        if (choice != AnyChoice)
            it->second.choice = choice;
        return false;
    }
    if (book.size() >= MaxHolds)
        book.clear();
    book[questId] = Hold{ now, choice };
    return true;
}

// True when the quest was held; heldSeconds is then the time since the hold began.
inline bool Release(Book& book, std::uint32_t questId, std::uint32_t now, std::uint32_t& heldSeconds)
{
    auto const it = book.find(questId);
    if (it == book.end())
        return false;
    heldSeconds = now > it->second.since ? now - it->second.since : 0;
    book.erase(it);
    return true;
}

// Blocked: the picked reward of a held quest does not fit, or (no pick yet) none of the choices does. A quest without a choice
// has the one index 0.
template <typename Fits>
inline bool Blocked(Book const& book, std::uint32_t questId, std::uint32_t choices, Fits fits)
{
    auto const it = book.find(questId);
    if (it != book.end() && it->second.choice != AnyChoice)
        return !fits(it->second.choice);
    std::uint32_t const count = choices ? choices : 1;
    for (std::uint32_t i = 0; i < count; ++i)
        if (fits(i))
            return false;
    return true;
}
}
