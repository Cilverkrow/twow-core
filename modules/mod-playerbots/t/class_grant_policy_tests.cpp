#include "ClassGrantPolicy.h"

#include <cstdlib>
#include <iostream>
#include <vector>


namespace
{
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
    using namespace ai::class_grant;
    auto const& totems = ShamanTotems();

    // Turtle quest levels (tw_world, OB-00 26.09.): Earth 4, Fire 10, Water 20, Air 30.
    Require(totems[0].level == 4 && totems[0].item == 5175 && totems[0].teachSpell == 8073, "earth totem at 4");
    Require(totems[1].level == 10 && totems[1].item == 5176 && totems[1].teachSpell == 2075, "fire totem at 10");
    Require(totems[2].level == 20 && totems[2].item == 5177 && totems[2].teachSpell == 5396, "water totem at 20");
    Require(totems[3].level == 30 && totems[3].item == 5178 && totems[3].teachSpell == 0, "air totem at 30, no spell");

    Require(!IsDue(totems[0], 3) && IsDue(totems[0], 4), "earth due from level 4");
    Require(!IsDue(totems[2], 19) && IsDue(totems[2], 20), "water due from level 20");
    Require(IsDue(totems[3], 60), "all due at 60");

    // twow-repo#813 V1 table A: paladin class spells and their canonical quests.
    auto const& paladin = PaladinQuestSpells();
    Require(paladin[0].level == 12 && paladin[0].teachSpell == 7329 && paladin[0].quest == 1785, "redemption at 12");
    Require(paladin[1].level == 20 && paladin[1].teachSpell == 5503 && paladin[1].quest == 1652, "sense undead at 20");
    Require(paladin[2].level == 40 && paladin[2].teachSpell == 13820 && paladin[2].quest == 1661, "warhorse at 40");
    Require(paladin[3].level == 60 && paladin[3].teachSpell == 23215 && paladin[3].quest == 7647, "charger at 60");

    // Table B: racials at 40; dwarf, night elf, high elf all three; troll Hex only; tauren Ethereal Form only.
    Require(RacialLevel == 40, "racials at 40");
    auto const spellsOf = [](std::uint8_t race) {
        std::vector<std::uint32_t> out;
        for (RacialGrant const& g : ShamanRacials())
            if (g.race == race)
                out.push_back(g.teachSpell);
        return out;
    };
    std::vector<std::uint32_t> const all = { 47263, 47341, 45519 };
    Require(spellsOf(3) == all && spellsOf(4) == all && spellsOf(10) == all, "alliance shamans get all three");
    Require(spellsOf(8) == std::vector<std::uint32_t>{ 47263 }, "troll Hex only");
    Require(spellsOf(6) == std::vector<std::uint32_t>{ 47341 }, "tauren Ethereal Form only");
    Require(spellsOf(2).empty() && spellsOf(1).empty(), "orc keeps its quest, no others");

    return 0;
}
