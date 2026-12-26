#pragma once
#include <optional>
#include <string>
#include <vector>

#include "runtime.hpp"
#include <array>
#include <utility>

struct lua_State;

namespace pzre {
enum class PlayerEquipment;
class LuaGrid;
class LuaUiAssets;
class UiText;

struct NativeInventoryItem {
    std::string_view type;
    uint32_t owner;
    uint32_t contents;
    uint32_t definition;
};

struct NativeFoodValues {
    float hunger;
    float thirst;
    float unhappiness;
    float boredom;
    std::array<float, 4> nutrition;
};

struct NativeItemFluid {
    float amount;
    float capacity;
    std::array<uint8_t, 8> types;
    std::array<uint16_t, 8> fractions;
    bool sealed;
};

enum class ItemFluidChange { Adjust, AdjustSpecific, Add, Remove };

struct NativeInventoryItemSnapshot {
    uint32_t id;
    std::string type;
    std::string displayName;
    std::optional<float> weight;
    std::optional<uint8_t> condition;
    std::optional<NativeFoodValues> food;
    std::optional<bool> rotten;
    uint16_t flags;
};

struct NativeInventoryContainer {
    uint8_t kind;
    uint32_t containingItem;
    int32_t x;
    int32_t y;
    int32_t z;
};

struct NativeBagDefinitionEdit {
    std::optional<std::pair<uint16_t, uint16_t>> capacity;
    std::optional<std::pair<uint8_t, uint8_t>> weightReduction;
};

struct NativeFloorItem {
    uint32_t owner;
    int32_t x;
    int32_t y;
    int32_t z;
    int32_t index;
    float offsetX;
    float offsetY;
};

uint32_t nativePlayerInventory(const unsigned char* image) noexcept;
uint32_t nativePlayerHand(const unsigned char* image, bool secondary) noexcept;
std::optional<NativeInventoryItem> nativeInventoryItem(const unsigned char* image, uint32_t id) noexcept;
std::optional<NativeFoodValues> nativeInventoryFoodValues(const unsigned char* image, void* context, uint32_t id) noexcept;
bool nativeInventorySetFoodHunger(const unsigned char* image, void* context, uint32_t id, float hunger) noexcept;
std::optional<uint8_t> nativeInventoryFoodQuality(const unsigned char* image, void* context, uint32_t id) noexcept;
std::optional<uint8_t> nativeInventoryFoodPoison(const unsigned char* image, uint32_t id) noexcept;
bool nativeInventorySetFoodPoison(const unsigned char* image, void* context, uint32_t id, int power) noexcept;
std::optional<float> nativeInventoryAge(const unsigned char* image, void* context, uint32_t id) noexcept;
bool nativeInventorySetAge(const unsigned char* image, void* context, uint32_t id, float age) noexcept;
std::optional<float> nativeInventorySharpness(const unsigned char* image, uint32_t id) noexcept;
bool nativeInventorySetSharpness(const unsigned char* image, void* context, uint32_t id, float sharpness) noexcept;
std::optional<uint32_t> nativeInventoryUses(const unsigned char* image, uint32_t id, bool maximum) noexcept;
bool nativeInventorySetUses(const unsigned char* image, void* context, uint32_t id, int uses) noexcept;
std::optional<NativeItemFluid> nativeInventoryItemFluid(const unsigned char* image, uint32_t id) noexcept;
bool updateNativeInventoryFluid(const unsigned char* image, void* context, uint32_t id,
    ItemFluidChange change, uint8_t type, float amount) noexcept;
bool transferNativeInventoryFluid(const unsigned char* image, void* context, uint32_t source, uint32_t target,
    float amount, bool copy) noexcept;
std::optional<NativeFoodValues> nativeInventoryEat(const unsigned char* image, void* context,
    uint32_t id, uint32_t inventory, float fraction) noexcept;
std::optional<NativeInventoryItemSnapshot> captureNativeInventoryItem(const unsigned char* image, void* context, uint32_t id);
std::optional<uint8_t> nativeItemKind(const unsigned char* image, uint32_t id) noexcept;
std::optional<uint8_t> nativeItemCondition(const unsigned char* image, uint32_t id, bool maximum) noexcept;
std::optional<uint32_t> nativeInventoryDefinition(const unsigned char* image, std::string_view nativeType) noexcept;
std::optional<uint8_t> nativeInventoryDefinitionKind(const unsigned char* image, uint32_t definition) noexcept;
std::optional<uint8_t> nativeInventoryDefinitionCondition(const unsigned char* image, uint32_t definition) noexcept;
std::optional<float> nativeInventoryDefinitionWeight(const unsigned char* image, uint32_t definition) noexcept;
std::optional<NativeInventoryContainer> nativeInventoryContainer(const unsigned char* image, uint32_t id) noexcept;
std::optional<std::vector<uint32_t>> nativeInventoryItems(const unsigned char* image, uint32_t owner);
bool nativeInventoryContains(const unsigned char* image, uint32_t owner, uint32_t id) noexcept;
bool nativeInventoryWritableContainer(const unsigned char* image, uint32_t id, uint32_t excluded = 0) noexcept;
void nativeInventoryTouch(const unsigned char* image, void* context, uint32_t owner) noexcept;
uint32_t nativeInventoryAdd(const unsigned char* image, void* context, uint32_t owner, uint32_t definition) noexcept;
bool nativeInventoryMove(const unsigned char* image, void* context, uint32_t item, uint32_t source, uint32_t destination) noexcept;
bool nativeInventoryDelete(const unsigned char* image, void* context, uint32_t item, uint32_t owner) noexcept;
bool nativeInventorySetCondition(const unsigned char* image, void* context, uint32_t id, int64_t condition) noexcept;
uint32_t nativeFloorContainer(const unsigned char* image, int x, int y, int z) noexcept;
uint32_t nativeTownContainer(const unsigned char* image, int x, int y, int z, uint8_t slot, bool freezer = false) noexcept;
int nativeTownContainerCount(const unsigned char* image, int x, int y, int z, uint8_t slot, uint32_t sprite) noexcept;
uint32_t nativeCorpseContainer(const unsigned char* image, uint32_t corpse) noexcept;
std::optional<NativeFloorItem> nativeFloorItem(const unsigned char* image, uint32_t id) noexcept;
std::optional<float> nativeContainerWeight(const unsigned char* image, void* context, uint32_t id) noexcept;
std::optional<float> nativeContainerCapacity(const unsigned char* image, void* context, uint32_t id) noexcept;
bool nativeInventorySetCapacity(const unsigned char* image, void* context, uint32_t owner, int64_t capacity) noexcept;
std::optional<uint8_t> nativeBagWeightReduction(const unsigned char* image, uint32_t owner) noexcept;
void nativeInventoryRefreshBagDefinitions(const unsigned char* image, void* context,
    const std::unordered_map<uint16_t, NativeBagDefinitionEdit>& changes) noexcept;
std::optional<float> nativeItemWeight(const unsigned char* image, void* context, uint32_t id) noexcept;

class LuaInventory {
public:
    LuaInventory(const ItemEdits& items, const UiText& text, const LuaGrid& grid, const LuaUiAssets& assets)
        : items(items), text(text), grid(grid), assets(assets) {}
    void expose(lua_State* l);
    void beginFrame(const unsigned char* image, void* context, int64_t generation);
    void endFrame() noexcept { context = nullptr; image = nullptr; }
    void* gameContext() const noexcept { return context; }
    void pushPlayerInventory(lua_State* l) const;
    uint64_t playerInventoryStamp() const noexcept;
    void pushPlayerHand(lua_State* l, bool secondary) const;
    // The item id in a player hand, 0 when empty (for the stock equip events).
    uint32_t playerHandId(bool secondary) const noexcept;
    // Furniture containers the fork has made since `seen` container rows (8e26fe268). The fork makes one and rolls
    // its loot together, the first time it is explored (container_explore, loot_fill), so each is a filled
    // container. The first call only records the count: containers already in a loaded save were filled before.
    struct FilledContainer {
        uint32_t id;
        int32_t x, y, z;
        std::string type;
    };
    std::vector<FilledContainer> takeFilledContainers(std::optional<size_t>& seen) const;
    // A world container by id, as the stock event passes it (nil when it is gone).
    void pushFilledContainer(lua_State* l, uint32_t id) const { pushContainerById(l, id); }
    void pushPlayerWorn(lua_State* l) const;
    int changePlayerEquipment(lua_State* l, PlayerEquipment slot) const;
    int changePlayerAttachment(lua_State* l, bool remove) const;
    int pushPlayerAttachment(lua_State* l) const;
    int pushPlayerAttachments(lua_State* l) const;
    int removePlayerHeldItem(lua_State* l) const;
    void pushItemById(lua_State* l, uint32_t id) const;
    // Reserve a native handle so adding an instanced item can preserve its Lua identity.
    static void newDetachedItem(lua_State* l);
    std::optional<uint32_t> liveItemId(lua_State* l, int index) const noexcept;
    void pushItemSnapshot(lua_State* l, const NativeInventoryItemSnapshot& snapshot) const;
    void pushScriptItemDisplayName(lua_State* l, std::string_view item) const;
    void pushTownContainer(lua_State* l, int x, int y, int z, uint8_t slot, uint32_t sprite, bool freezer,
        int parent, std::string_view displayType) const;
    void pushCorpseInventory(lua_State* l, uint32_t id, bool female, int parent) const;
    void pushVehicleInventory(lua_State* l, uint32_t id, int vehicle, int part) const;
    int pushWorldObjects(lua_State* l, int x, int y, int z) const;
    int addWorldInventoryItem(lua_State* l, int x, int y, int z) const;
    int removeWorldInventoryItem(lua_State* l, int x, int y, int z, bool transmit) const;
    int transferStockItem(lua_State* l) const;
    float floorWeight(int x, int y, int z) const noexcept;
    int64_t worldObjectCount(int x, int y, int z) const noexcept;
    int64_t worldObjectIndex(lua_State* l, int argument, int x, int y, int z) const noexcept;
    bool pushWorldObjectAt(lua_State* l, int x, int y, int z, int64_t index) const;
    bool isContainerItem(lua_State* l, int index) const noexcept;
    std::string_view itemKind(lua_State* l, int index) const noexcept;
    bool playerItemEquipped(lua_State* l, int index) const noexcept;
    bool playerItemAttached(lua_State* l, int index) const;

private:
    void bindDetachedItem(lua_State* l, int index, uint32_t id) const;
    const ItemEdits& items;
    const UiText& text;
    const LuaGrid& grid;
    const LuaUiAssets& assets;
    const unsigned char* image = nullptr;
    void* context = nullptr;
    int64_t generation = 0;
    struct SearchContents {
        uint32_t revision = 0;
        std::vector<std::string> types;
        std::vector<uint32_t> bags;
    };
    std::unordered_map<uint32_t, SearchContents> inventorySearchCache;

    void pushContainerById(lua_State* l, uint32_t id) const;
    static int containerItems(lua_State* l);
    static int containerEmpty(lua_State* l);
    static int containerEmptyOrUnwanted(lua_State* l);
    static int containerLockedToCharacter(lua_State* l);
    static int containerWeight(lua_State* l);
    static int containerCapacity(lua_State* l);
    static int containerHasRoomFor(lua_State* l);
    static int containerCanRemove(lua_State* l);
    static int containerContainingItem(lua_State* l);
    static int containerOutermost(lua_State* l);
    static int containerInCharacterInventory(lua_State* l);
    static int containerContainsHolder(lua_State* l);
    static int containerDrawDirty(lua_State* l);
    static int containerProperty(lua_State* l);
    static int containerSetCapacity(lua_State* l);
    static int containerAddItem(lua_State* l);
    static int containerAddItems(lua_State* l);
    static int containerRemoveItem(lua_State* l);
    static int containerHasItems(lua_State* l);
    static int containerSelect(lua_State* l);
    static int containerCollect(lua_State* l);
    static int newFloorContainer(lua_State* l);
    static int floorContainerMethod(lua_State* l);
    static int listQuery(lua_State* l);
    static int itemHasTag(lua_State* l);
    static int itemProperty(lua_State* l);
    static int itemUses(lua_State* l);
    static int itemHotbarProperty(lua_State* l);
    static int itemJobProperty(lua_State* l);
    static int itemWorldRotation(lua_State* l);
    static int itemOnSquare(lua_State* l);
    static int foodProperty(lua_State* l);
    static int itemSetWeight(lua_State* l);
    static int radioProperty(lua_State* l);
    static int itemSetCondition(lua_State* l);
    static int worldObjectList(lua_State* l);
    static int worldObjectProperty(lua_State* l);
    static int translatedName(lua_State* l);
};
}
