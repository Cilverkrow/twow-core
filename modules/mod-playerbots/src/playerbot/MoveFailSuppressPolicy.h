#pragma once

#include <cstdint>

namespace ai::move_fail_suppress
{
// AiPlayerbot.Path.MoveFailSuppress (twow-repo#575 F4-3, P2 review row 12, OB-00 05.12.2026; 0 = off, default).
//
// When the move retries of a travel target run out (MoveToTravelTargetAction: IsMaxRetry, six failed moves), the target goes
// into COOLDOWN and TravelTarget::OnMoveRetryCooldown runs. For a progress-aware turn-in that counts a failed turn-in (#485
// park); for every other destination (quest objective, giver, grind, rpg, ...) it left no record, so after the cooldown the
// same destination could be picked again (live 3s 04.12.: 47 % of the [RouteFailDetail] lines were cooldown re-asks, 113
// bot/target pairs with three or more searches, analysis 91afd1fd).
//
// With Max > 0 a roster bot on its own counts these cooldowns per destination. At Max it suppresses that destination for
// Seconds through TravelTarget::SuppressCurrentDestination (the per-bot table of the death rule, #307) with the source tag
// destination_death::SourceRoute: the quest search skips it as death_suppressed (a transient reject), shown as route:N in
// death_suppressed_by=. Pure rules here, no game types, no config reads.

constexpr std::uint32_t DefaultSeconds = 1800;

// Why a cooldown is not counted (the [MoveFailSuppress] state=exempt reason; Count = counted).
enum class Exempt : std::uint8_t
{
    Count,
    Off,           // Max 0
    NoDest,        // no destination / the null destination
    TurnIn,        // a progress-aware turn-in: the #485 park owns it
    Forced,        // a forced target (guild order, command)
    NotRoster,     // not a persistent roster bot
    RealMaster,    // a bot with a real player master
    Combat,        // held up for a good reason: in combat ...
    Dead,          // ... dead ...
    Taxi,          // ... on a flight ...
    Transport,     // ... on a ship / zeppelin / elevator ...
    Resting,       // ... resting (Rotation.RestGate)
};

inline char const* ExemptName(Exempt e)
{
    switch (e)
    {
        case Exempt::Count: return "count";
        case Exempt::Off: return "off";
        case Exempt::NoDest: return "no_dest";
        case Exempt::TurnIn: return "turn_in";
        case Exempt::Forced: return "forced";
        case Exempt::NotRoster: return "not_roster";
        case Exempt::RealMaster: return "real_master";
        case Exempt::Combat: return "combat";
        case Exempt::Dead: return "dead";
        case Exempt::Taxi: return "taxi";
        case Exempt::Transport: return "transport";
        case Exempt::Resting: return "resting";
    }
    return "count";
}

struct Facts
{
    std::uint32_t max = 0;
    bool destination = false;       // a real destination (not null / NullTravelDestination)
    bool progressTurnIn = false;    // TravelTarget::IsProgressAwareTurnIn()
    bool forced = false;
    bool roster = false;
    bool realMaster = false;
    bool inCombat = false;
    bool alive = true;
    bool taxi = false;
    bool transport = false;
    bool resting = false;
};

// The first reason in this order, else Count.
inline Exempt ExemptOf(Facts const& f)
{
    if (!f.max)
        return Exempt::Off;
    if (!f.destination)
        return Exempt::NoDest;
    if (f.progressTurnIn)
        return Exempt::TurnIn;
    if (f.forced)
        return Exempt::Forced;
    if (!f.roster)
        return Exempt::NotRoster;
    if (f.realMaster)
        return Exempt::RealMaster;
    if (f.inCombat)
        return Exempt::Combat;
    if (!f.alive)
        return Exempt::Dead;
    if (f.taxi)
        return Exempt::Taxi;
    if (f.transport)
        return Exempt::Transport;
    if (f.resting)
        return Exempt::Resting;
    return Exempt::Count;
}

inline std::uint32_t ClampMax(int value)
{
    return value < 0 ? 0u : value > 10 ? 10u : std::uint32_t(value);
}

inline std::uint32_t ClampSeconds(int value)
{
    return value < 60 ? 60u : value > 86400 ? 86400u : std::uint32_t(value);
}
}
