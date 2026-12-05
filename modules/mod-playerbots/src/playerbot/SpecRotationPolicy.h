#pragma once

#include <atomic>
#include <cstdint>

// Spec rotations mage/warlock P1 (twow-repo#602 ROT-01; design DESIGN-SPECROT-MAGE-WARLOCK-v0.1 311704cb, OB-10 design OK 7cf2cbb5,
// input OB-50 spec-rotations v3 a2529fcc / v4 8938ff0d). AiPlayerbot.Rotation.SpecMage and AiPlayerbot.Rotation.SpecWarlock (0 off =
// default until a frozen-PREREG ADOPT, 1 on). The rules are read when a bot's strategies are built: with a key 0 the strategies
// carry exactly the old trigger nodes (contract pins them).
//
// SpecMage = 1:
// - M1 (G7): the frost AoE strategy gets no Flamestrike; enemies too close for spells: Cone of Cold (L26), Arcane Explosion (L14).
// - M2: "target critical health" -> Fire Blast only for fire and arcane (frost avoids Fire Blast).
// - M4: arcane casts Arcane Rupture (Turtle) when its buff is missing, and Arcane Surge (Turtle) only when the cast check passes
//   (no retry on a failed check).
// SpecWarlock = 1:
// - W2: demonology keeps Immolate up and funnels health into a hurt pet (guards: pet below 40 %, own health at or above medium,
//   no enemy targeting the bot, not mounted).
// - W3: affliction drains life below medium health while its Corruption and Curse of Agony are on the target.
//
// Pure: no project include, no lock, no allocation. The atomics are the minute counters (map threads write, world thread reads).
namespace ai::spec_rotation
{
// Turtle spells (OB-50 v3; core spell_mage.cpp: Arcane Rupture's buff 52502 modifies Arcane Missiles).
constexpr std::uint32_t ArcaneRuptureBuffId = 52502;
// Pet health in % below which demonology funnels health.
constexpr std::uint32_t FunnelPetHealthPct = 40;

// 0 or 1; anything else is 0 and the caller writes an error line (bad = true).
inline std::uint32_t ClampMode(std::int32_t value, bool& bad)
{
    bad = value != 0 && value != 1;
    return value == 1 ? 1u : 0u;
}

// M4: Arcane Rupture when known and ready, its buff is not on the bot and there is a target.
inline bool RuptureWanted(bool known, bool ready, bool buffUp, bool hasTarget)
{
    return known && ready && !buffUp && hasTarget;
}

// W2: Health Funnel start guards.
inline bool FunnelWanted(bool known, bool petAlive, std::uint32_t petHealthPct, std::uint32_t ownHealthPct, std::uint32_t mediumHealth,
    bool enemyTargetsBot, bool mounted)
{
    return known && petAlive && petHealthPct < FunnelPetHealthPct && ownHealthPct >= mediumHealth && !enemyTargetsBot && !mounted;
}

// W3: affliction Drain Life below medium health, only with its Corruption and Curse of Agony on the target (OB-10 Q2 (a)).
inline bool DrainLifeWanted(bool known, bool corruptionUp, bool agonyUp, std::uint32_t ownHealthPct, std::uint32_t mediumHealth)
{
    return known && corruptionUp && agonyUp && ownHealthPct < mediumHealth;
}

// Per-minute counts for "[SpecRotation] summary" (trigger checks that fired, over all bots; increments).
struct Counters
{
    std::atomic<std::uint64_t> rupture {};     // M4 Arcane Rupture fired
    std::atomic<std::uint64_t> surge {};       // M4 Arcane Surge fired (cast check passed)
    std::atomic<std::uint64_t> funnel {};      // W2 Health Funnel fired
    std::atomic<std::uint64_t> drainLife {};   // W3 Drain Life fired
};

inline Counters& Global()
{
    static Counters counters;
    return counters;
}

inline bool AnyCount(std::uint64_t rupture, std::uint64_t surge, std::uint64_t funnel, std::uint64_t drainLife)
{
    return rupture != 0 || surge != 0 || funnel != 0 || drainLife != 0;
}

// "[SpecRotation] summary" once per minute when a count moved (SpecRotation.cpp; called from RandomPlayerbotMgr).
void Report();
}
