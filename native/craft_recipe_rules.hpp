#pragma once

#include "craft_recipes.hpp"

namespace pzre {
std::optional<CraftRecipeSide> bakedCraftRuleSide(std::string_view row);
std::optional<CraftRecipeRule> readBakedCraftRule(std::string_view row, std::string_view block,
    const CraftItemResolver& resolve, CraftItemRegistry& registry, bool withItems);
std::optional<std::vector<std::string>> bakedCraftMapperInputs(std::string_view row, std::string_view block,
    const CraftItemResolver& resolve, std::string_view result);
std::optional<CraftRecipeRule> readNativeCraftRule(const unsigned char* recipe, CraftRecipeSide side,
    size_t index, CraftItemRegistry& registry, bool withItems);
std::optional<std::vector<std::string>> nativeCraftMapperInputs(const unsigned char* recipe, size_t index,
    const CraftItemRegistry& registry, std::string_view result);
}
