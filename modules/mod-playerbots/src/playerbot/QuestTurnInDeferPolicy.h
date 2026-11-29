#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace ai::turnin_defer
{
// twow-repo#726 W4 (AiPlayerbot.QuestTurnIn.DeferCount, default 0): counting only. An episode is one (bot, quest) from a
// destination choice in which the finished quest's takers judged by that choice were all deferred for route danger, to the
// first of: a taker becomes the travel target, the turn-in is parked, the quest is rewarded, it is gone (left the log or no
// longer finished), the bot logs out. Open at run end = a start line without an end line. Pure rules, no game types, no
// locks, no config reads.
constexpr std::size_t MaxQuests = 25;   // a quest log holds fewer: per choice and per bot

enum class Reason : std::uint8_t { EnemyZone = 0, CrossMap = 1, ZoneLevel = 2, DangerMap = 3, Mixed = 4 };
constexpr std::size_t Reasons = 4;      // the counted ones; Mixed is an episode label only

inline char const* Name(Reason reason)
{
    switch (reason)
    {
        case Reason::EnemyZone: return "enemy_zone";
        case Reason::CrossMap: return "cross_map";
        case Reason::ZoneLevel: return "zone_level";
        case Reason::DangerMap: return "danger_map";
        default: return "mixed";
    }
}

enum class End : std::uint8_t { Targeted = 0, Parked = 1, Rewarded = 2, Gone = 3, Logout = 4 };
constexpr std::size_t Ends = 5;

inline char const* Name(End end)
{
    switch (end)
    {
        case End::Targeted: return "targeted";
        case End::Parked: return "parked";
        case End::Rewarded: return "rewarded";
        case End::Gone: return "gone";
        default: return "logout";
    }
}

// What one choice saw of a quest's taker points.
struct Note
{
    std::uint32_t quest = 0;
    std::uint32_t takers = 0;   // points deferred for route danger
    Reason reason = Reason::Mixed;
    bool other = false;         // a judged point was not deferred for route danger
};

struct Choice
{
    std::array<Note, MaxQuests> notes{};
    std::size_t size = 0;

    Note* Slot(std::uint32_t quest)
    {
        for (std::size_t i = 0; i < size; ++i)
            if (notes[i].quest == quest)
                return &notes[i];
        if (!quest || size >= MaxQuests)
            return nullptr;
        notes[size].quest = quest;
        return &notes[size++];
    }

    void Deferred(std::uint32_t quest, Reason reason)
    {
        if (Note* note = Slot(quest))
        {
            if (!note->takers)
                note->reason = reason;
            else if (note->reason != reason)
                note->reason = Reason::Mixed;
            ++note->takers;
        }
    }

    void NotDeferred(std::uint32_t quest)
    {
        if (Note* note = Slot(quest))
            note->other = true;
    }
};

inline bool OnlyRouteDanger(Note const& note) { return note.takers && !note.other; }

struct Episode
{
    std::uint32_t quest = 0;    // 0 = free
    std::uint32_t sinceSec = 0;
    Reason reason = Reason::Mixed;
};

struct Book
{
    std::array<Episode, MaxQuests> open{};

    bool Has(std::uint32_t quest) const
    {
        for (Episode const& episode : open)
            if (quest && episode.quest == quest)
                return true;
        return false;
    }

    // False: already open (the first start stays) or no free slot.
    bool Start(std::uint32_t quest, Reason reason, std::uint32_t nowSec)
    {
        if (!quest || Has(quest))
            return false;
        for (Episode& episode : open)
            if (!episode.quest)
            {
                episode = Episode{ quest, nowSec, reason };
                return true;
            }
        return false;
    }

    // False: none open for the quest. True: closed holds it and the slot is free.
    bool Close(std::uint32_t quest, Episode& closed)
    {
        for (Episode& episode : open)
            if (quest && episode.quest == quest)
            {
                closed = episode;
                episode = Episode{};
                return true;
            }
        return false;
    }
};

// A quest taker trip in its work phase. It counts as "no talk" when it ends with the quest still finished and unrewarded and
// the bot never processed the taker's quests meanwhile.
struct TakerWork
{
    std::uint32_t quest = 0;    // 0 = none
    std::int32_t entry = 0;     // the taker (negative: a game object)
    bool talked = false;

    bool Is(std::uint32_t questId, std::int32_t takerEntry) const { return quest && quest == questId && entry == takerEntry; }
    void Begin(std::uint32_t questId, std::int32_t takerEntry) { quest = questId; entry = takerEntry; talked = false; }
    void Talk(std::uint32_t npcEntry)
    {
        if (quest && npcEntry == static_cast<std::uint32_t>(std::abs(entry)))
            talked = true;
    }
    // Ends the trip; true when it counts. stillOpen: the quest is finished and not rewarded.
    bool End(bool stillOpen)
    {
        bool const counts = quest && !talked && stillOpen;
        *this = TakerWork();
        return counts;
    }
};

// Process-wide, per cohort (0 = A, 1 = B). The minute line takes the increments; open is a gauge.
struct Counters
{
    std::atomic<std::uint64_t> started{ 0 };
    std::atomic<std::uint64_t> ended[Ends] = {};
    std::atomic<std::uint64_t> takerDefer[Reasons] = {};
    std::atomic<std::int64_t> open{ 0 };
    std::atomic<std::uint64_t> rpgSameTarget{ 0 };   // the bot's taker skipped as an rpg target: too many bots on it
    std::atomic<std::uint64_t> workNoTalk{ 0 };      // TakerWork::End
    std::atomic<std::uint64_t> choicesFull{ 0 };     // completed full-list choices: the ones that can start an episode
};

inline Counters counters[2];
}
