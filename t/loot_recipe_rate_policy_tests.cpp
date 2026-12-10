#include "LootRecipeRatePolicy.h"

#include <cstdlib>
#include <iostream>

namespace
{
int failures = 0;
#define CHECK(expression) do { if (!(expression)) { std::cerr << "CHECK failed at line " << __LINE__ << ": " #expression "\n"; ++failures; } } while (false)

void TestConfiguredRecipeRates()
{
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, false, false, false, 1.0f) == 80.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, false, false, false, 0.65f) == 52.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, false, false, false, 0.0f) == 0.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, false, false, false, -0.1f) == 80.0f);
}

void TestProtectedContexts()
{
    CHECK(LootRecipeRatePolicy::Apply(100.0f, true, false, false, false, 0.65f) == 100.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, true, false, false, 0.65f) == 80.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, false, true, false, 0.65f) == 80.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, true, false, false, true, 0.65f) == 80.0f);
    CHECK(LootRecipeRatePolicy::Apply(80.0f, false, false, false, false, 0.65f) == 80.0f);
}
}

int main()
{
    TestConfiguredRecipeRates();
    TestProtectedContexts();
    if (failures)
        return EXIT_FAILURE;
    std::cout << "LOOT_RECIPE_RATE_POLICY_TESTS=PASS\n";
    return EXIT_SUCCESS;
}
