#pragma once

#include "zombie_visuals.hpp"

struct lua_State;

namespace pzre {
struct WardrobeItem {
    int16_t id;
    std::string name;
    std::string location;
    std::string hatCategory;
    std::array<int16_t, 2> meshes;
    std::vector<int32_t> baseTextures;
    std::vector<int32_t> modelTextures;
};

void exposeItemVisuals(lua_State* l, const ItemEdits& items);
int instanceVisualItem(lua_State* l);
void pushClothingAsset(lua_State* l, std::string_view name);
void pushInventoryVisual(lua_State* l, std::string_view canonical);
void registerWardrobeItem(lua_State* l, WardrobeItem item);
void pushItemVisuals(lua_State* l, const std::vector<ZombieGarment>& garments);
std::vector<ZombieGarment> readItemVisuals(lua_State* l, int list);
void separateModeledOverlays(lua_State* l, ZombieWardrobe& wardrobe, bool female);
void pushImmutableColor(lua_State* l, const std::array<float, 3>& color);
}
