#pragma once

#include <cmath>

namespace LootRecipeRatePolicy
{
inline float SanitizeMultiplier(float configuredMultiplier)
{
    // This policy only makes ordinary recipe drops rarer. An invalid value
    // fails safe to the default rather than silently suppressing all recipes.
    if (!std::isfinite(configuredMultiplier) || configuredMultiplier < 0.0f || configuredMultiplier > 1.0f)
        return 1.0f;
    return configuredMultiplier;
}

inline float Apply(float finalChance, bool isRecipe, bool isQuestDrop, bool isReference, bool isGrouped,
    float configuredMultiplier)
{
    // Guaranteed, quest, reference, and grouped entries keep their existing
    // Core semantics. Group selection does not use LootStoreItem::Roll().
    if (!isRecipe || isQuestDrop || isReference || isGrouped || finalChance >= 100.0f)
        return finalChance;
    return finalChance * SanitizeMultiplier(configuredMultiplier);
}
}
