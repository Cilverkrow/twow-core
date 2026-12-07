#pragma once

// twow-repo#308: own weight scales for the shaman tank and rogue tank paths, only with AiPlayerbot.Loot.RoleWeights >= 2.
// Code only (no migration): all 32 scale ids and item cache columns are taken, so the two scales use the in-memory slots
// of two death knight scales (16, 17), a class this classic realm does not have. Each starts as a copy of its base
// scale and follows the base spec in the numeric spec-id rules.

#include <cstdint>
#include <string>

namespace ai::loot_tank
{
    struct Scale
    {
        std::uint8_t id;
        std::uint8_t cls;
        char const* name;
        char const* base;      // ai_playerbot_weightscales name it is copied from
        std::uint8_t baseId;
    };

    inline constexpr Scale Scales[] = {
        { 16, 7, "tank_sham", "enhance", 21 },
        { 17, 4, "tank_rogue", "combat", 11 },
    };

    // The spec id the numeric rules see for a scale name; every other scale keeps its own id.
    inline std::uint8_t RuleSpec(std::string const& name, std::uint8_t id)
    {
        for (Scale const& scale : Scales)
            if (name == scale.name)
                return scale.baseId;
        return id;
    }

    // The same by id, for the factory: its gear lists come from the persisted equip cache, which has no tank rows.
    inline std::uint32_t BaseSpecId(std::uint32_t id)
    {
        for (Scale const& scale : Scales)
            if (id == scale.id)
                return scale.baseId;
        return id;
    }

    inline std::string BaseName(std::string const& name)
    {
        for (Scale const& scale : Scales)
            if (name == scale.name)
                return scale.base;
        return name;
    }
}
