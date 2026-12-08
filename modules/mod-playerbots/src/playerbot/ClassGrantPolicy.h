#pragma once

#include <array>
#include <cstdint>

namespace ai::class_grant
{
// #356 (owner 2026-09-26): roster bots get the rewards of quest-bound class
// abilities at the right level; players keep doing the quests. Quest spells
// already arrive through AutoLearnSpellAction::LearnQuestSpells (all class
// quests with RequiredClasses). The shaman totems slip through it: the water
// totem's final quest (96) carries no class requirement and the air totem
// quest only casts Swift Wind, so the tools are handed out explicitly here.
struct Grant
{
    std::uint32_t level;
    std::uint32_t item;         // totem item
    std::uint32_t teachSpell;   // LEARN_SPELL of the quest reward, 0 = none
};

inline std::array<Grant, 4> const& ShamanTotems()
{
    static std::array<Grant, 4> const grants =
    {{
        {  4, 5175, 8073 },     // Earth Totem, Stoneskin Totem (Call of Earth)
        { 10, 5176, 2075 },     // Fire Totem, Searing Totem (Call of Fire)
        { 20, 5177, 5396 },     // Water Totem, Healing Stream Totem (Call of Water, quest 96)
        { 30, 5178, 0 },        // Air Totem (Call of Air: Swift Wind is a one-off cast)
    }};
    return grants;
}

inline bool IsDue(Grant const& grant, std::uint32_t botLevel)
{
    return botLevel >= grant.level;
}

// twow-repo#813 V1 (#379 design 3.6, table A): paladin class spells of the Alliance-only quests, for paladins who cannot
// take the canonical quest (race). Riding comes with the mount teach spells (D5), as for Alliance paladins.
struct SpellGrant
{
    std::uint32_t level;
    std::uint32_t teachSpell;   // LEARN_SPELL of the quest reward
    std::uint32_t quest;        // canonical quest: granted only when the bot's race cannot take it
};

inline std::array<SpellGrant, 4> const& PaladinQuestSpells()
{
    static std::array<SpellGrant, 4> const grants =
    {{
        { 12, 7329, 1785 },     // Redemption r1
        { 20, 5503, 1652 },     // Sense Undead
        { 40, 13820, 1661 },    // Summon Warhorse and Apprentice Riding
        { 60, 23215, 7647 },    // Summon Charger and Journeyman Riding
    }};
    return grants;
}

// Table B (owner D7): Turtle shaman racials at 40 without a quest gate. Race ids: 3 dwarf, 4 night elf, 10 high elf get
// all three; the troll gets Hex and the tauren Ethereal Form (their quest scripts do not work for bots). The orc keeps
// its quest.
constexpr std::uint32_t RacialLevel = 40;

struct RacialGrant
{
    std::uint8_t race;
    std::uint32_t teachSpell;
};

inline std::array<RacialGrant, 11> const& ShamanRacials()
{
    static std::array<RacialGrant, 11> const grants =
    {{
        {  3, 47263 }, {  3, 47341 }, {  3, 45519 },    // Hex 45504, Ethereal Form 45502, Feral Spirit 45505
        {  4, 47263 }, {  4, 47341 }, {  4, 45519 },
        { 10, 47263 }, { 10, 47341 }, { 10, 45519 },
        {  8, 47263 },                                  // troll: Hex
        {  6, 47341 },                                  // tauren: Ethereal Form
    }};
    return grants;
}

}
