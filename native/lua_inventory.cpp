#include "item_definition.hpp"
#include "lua_inventory.hpp"
#include "mod_profiler.hpp"
#include "lua_item_visuals.hpp"
#include "actor_status.hpp"
#include "fork_world.hpp"
#include "lua_array_list.hpp"
#include "lua_game_entities.hpp"
#include "lua_grid.hpp"
#include "lua_mod_data.hpp"
#include "lua_registries.hpp"
#include "lua_script_item.hpp"
#include "lua_ui_assets.hpp"
#include "lua_wardrobe.hpp"
#include "survivor_equipment.hpp"
#include "ui_text.hpp"
#include "zombie_visuals.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <limits>
#include <unordered_set>

namespace pzre {
namespace {
std::unordered_set<uint32_t> zeroItemWeights;
// The native give command and inventory renderer use these tables.
struct InventoryLayout {
    uintptr_t player;
    uintptr_t containers;
    uintptr_t containerCapacities;
    uintptr_t itemDefinitions;
    uintptr_t itemOwners;
    uintptr_t itemContents;
    uintptr_t itemGenerations;
    uintptr_t itemLive;
    uintptr_t itemStates;
    uintptr_t definitions;
    uintptr_t containerWeight;
    uintptr_t itemWeight;
    uintptr_t playerCapacity;
};

constexpr InventoryLayout legacyInventory{
    0xb6c518, 0xbb64d8, 0xbb6460,
    0xbb62f0, 0xbb6318, 0xbb6340, 0xbb6368, 0xbb6390, 0xbb6410, 0xbb6218,
    0x408920, 0x4084d0, 0x2ca240
};
constexpr InventoryLayout de755Inventory{
    0xb797a8, 0x2bb7080, 0x2bb7008,
    0x2bb6e98, 0x2bb6ec0, 0x2bb6ee8, 0x2bb6f10, 0x2bb6f38, 0x2bb6fb8, 0x2bb6dc0,
    0x1be8a0, 0x1be450, 0x6de750
};
constexpr InventoryLayout ef4Inventory{
    0xba1910, 0x290ba78, 0x290ba00,
    0x290b890, 0x290b8b8, 0x290b8e0, 0x290b908, 0x290b930, 0x290b9b0, 0x290b7b8,
    0x5a51c0, 0x5a3960, 0x545490
};
constexpr InventoryLayout deb8Inventory{
    deb8PlayerRva, 0x2925398, 0x2925320,
    0x29251b0, 0x29251d8, 0x2925200, 0x2925228, 0x2925250, 0x29252d0, 0x29250d8,
    0x1e6100, 0x1e59e0, 0x3d0c30
};
constexpr InventoryLayout fiveAcInventory{
    fiveAcPlayerRva, 0xc132b0, 0xc13238,
    0xc130c8, 0xc130f0, 0xc13118, 0xc13140, 0xc13168, 0xc131e8, 0xc12ff0,
    0x5b59a0, 0x5b5280, 0x154c70
};
constexpr InventoryLayout f95Inventory{
    f95PlayerRva, 0xe78898, 0xe78820,
    0xe786b0, 0xe786d8, 0xe78700, 0xe78728, 0xe78750, 0xe787d0, 0xe785d8,
    0x363220, 0x3619c0, 0x70ffd0
};
// Offsets within world_items and world_containers come from pz_item.odin.
constexpr FamilyRva familyItems{0x2c2cbf8, 0x294b4b8, 0xf15158, 0x2bf5548, 0x2c71028};
constexpr FamilyRva familyContainers{0x2c2cd40, 0x294b600, 0xf152a0, 0x2bf5690, 0x2c71170};
constexpr InventoryLayout eightEInventory{
    familyPlayerRva.eightE, familyContainers.eightE + 0xa0, familyContainers.eightE + 0x28,
    familyItems.eightE, familyItems.eightE + 0x28, familyItems.eightE + 0x50, familyItems.eightE + 0x78, familyItems.eightE + 0xa0,
    familyItems.eightE + 0x120, 0x2c2cb20, 0x65e190, 0x65da70, 0x71fdf0
};
constexpr InventoryLayout d4Inventory{
    familyPlayerRva.d4, familyContainers.d4 + 0xa0, familyContainers.d4 + 0x28,
    familyItems.d4, familyItems.d4 + 0x28, familyItems.d4 + 0x50, familyItems.d4 + 0x78, familyItems.d4 + 0xa0,
    familyItems.d4 + 0x120, 0x294b3e0, 0x2f74d0, 0x2f6db0, 0x102500
};
constexpr InventoryLayout a56Inventory{
    familyPlayerRva.a56, familyContainers.a56 + 0xa0, familyContainers.a56 + 0x28,
    familyItems.a56, familyItems.a56 + 0x28, familyItems.a56 + 0x50, familyItems.a56 + 0x78, familyItems.a56 + 0xa0,
    familyItems.a56 + 0x120, 0xf15080, 0x4900b0, 0x48f990, 0x5b91b0
};
constexpr InventoryLayout b1Inventory{
    familyPlayerRva.b1, familyContainers.b1 + 0xa0, familyContainers.b1 + 0x28,
    familyItems.b1, familyItems.b1 + 0x28, familyItems.b1 + 0x50, familyItems.b1 + 0x78, familyItems.b1 + 0xa0,
    familyItems.b1 + 0x120, 0x2bf5470, 0x2aad70, 0x2aa830, 0x718080
};
constexpr InventoryLayout c7Inventory{
    familyPlayerRva.c7, familyContainers.c7 + 0xa0, familyContainers.c7 + 0x28,
    familyItems.c7, familyItems.c7 + 0x28, familyItems.c7 + 0x50, familyItems.c7 + 0x78, familyItems.c7 + 0xa0,
    familyItems.c7 + 0x120, 0x2c70f50, 0x1a2480, 0x1a0e10, 0x20c2d0
};

const InventoryLayout& layout() noexcept
{
    if (ef4Layout())
        return ef4Inventory;
    if (fiveAcLayout())
        return fiveAcInventory;
    if (f95Layout())
        return f95Inventory;
    if (eightELayout())
        return pzre::c7Layout() ? c7Inventory : pzre::b1Layout() ? b1Inventory : pzre::a56Layout() ? a56Inventory : pzre::d4Layout() ? d4Inventory : eightEInventory;
    if (deb8Layout())
        return deb8Inventory;
    return de755WorldLayout() ? de755Inventory : legacyInventory;
}

constexpr size_t playerInventoryOffset = 0x58;
constexpr size_t playerPrimaryHand = 0x5c;
constexpr size_t playerSecondaryHand = 0x60;
constexpr size_t containerStride = 0x28;
constexpr size_t instanceCondition = 0x14;
constexpr size_t instanceFlags = 0x30;
constexpr uint16_t instanceFavorite = 0x80;
constexpr size_t instanceWeight = 0x44;
constexpr size_t definitionKind = 0x30;
constexpr size_t definitionWeight = 0x34;
constexpr size_t definitionMaxCondition = 0x6c;
constexpr uint32_t itemSlotMask = 0xffffff;

struct InventoryOperations {
    uintptr_t findDefinition;
    uintptr_t createItem;
    uintptr_t touchContainer;
    uintptr_t containerHolders;
    uintptr_t containerRevisions;
};

constexpr InventoryOperations ef4Operations{0x5a0d00, 0x5a1a70, 0x2f0830, 0x290ba50, 0x290bb18};
constexpr InventoryOperations deb8Operations{0x1e1970, 0x1e26e0, 0x46cb40, 0x2925370, 0x2925438};
constexpr InventoryOperations fiveAcOperations{0x5b1210, 0x5b1f80, 0x791140, 0xc13288, 0xc13350};
constexpr InventoryOperations f95Operations{0x35ed60, 0x35fad0, 0x23d030, 0xe78870, 0xe78938};
constexpr InventoryOperations eightEOperations{
    0x659a00, 0x65a770, 0x284c40, familyContainers.eightE + 0x78, familyContainers.eightE + 0x140};
constexpr InventoryOperations d4Operations{
    0x2f2d40, 0x2f3ab0, 0x7a62e0, familyContainers.d4 + 0x78, familyContainers.d4 + 0x140};
constexpr InventoryOperations a56Operations{
    0x48b920, 0x48c690, 0x6f22c0, familyContainers.a56 + 0x78, familyContainers.a56 + 0x140};
constexpr InventoryOperations b1Operations{
    0x2a64f0, 0x2a7910, 0x5bf790, familyContainers.b1 + 0x78, familyContainers.b1 + 0x140};
constexpr InventoryOperations c7Operations{
    0x19ce60, 0x19eaa0, 0x2a54e0, familyContainers.c7 + 0x78, familyContainers.c7 + 0x140};

const InventoryOperations& inventoryOperations() noexcept
{
    if (f95Layout())
        return f95Operations;
    if (eightELayout())
        return pzre::c7Layout() ? c7Operations : pzre::b1Layout() ? b1Operations : pzre::a56Layout() ? a56Operations : pzre::d4Layout() ? d4Operations : eightEOperations;
    if (fiveAcLayout())
        return fiveAcOperations;
    return deb8Layout() ? deb8Operations : ef4Operations;
}

bool inventoryOperationsAvailable() noexcept
{
    return ef4Layout() || bridgeLayout() || f95Layout() || eightELayout();
}

constexpr const char* containerClass = "pzre.ItemContainer";
constexpr const char* floorViewClass = "pzre.FloorItemContainer";
constexpr const char* listClass = "pzre.InventoryItems";
constexpr const char* itemClass = "pzre.InventoryItem";
constexpr const char* itemSnapshotClass = "pzre.ConsumedInventoryItem";
constexpr const char* worldListClass = "pzre.WorldObjects";
constexpr const char* worldItemClass = "pzre.IsoWorldInventoryObject";

// Maps and hash functions used by the fork's dropped-item and town-container lookups.
struct TownInventoryAddresses {
    uintptr_t floorMap;
    uintptr_t townContainerMap;
    uintptr_t containerKinds;
    uintptr_t containerTiles;
    uintptr_t floorItemOffsets;
    uintptr_t mapSeed;
    uintptr_t hashBytes;
    uintptr_t spriteContainers = 0;
    uintptr_t containerDistributionTypes = 0;
    uintptr_t registeredTypeNames = 0;
    uintptr_t exploreTownContainer = 0;
    uintptr_t exploredCorpseInventories = 0;
};

constexpr TownInventoryAddresses de755TownInventory{
    0x2bb7170, 0x2ba4478, 0x2bb6fe0, 0x2bb70d0, 0x2bb6f90, 0x3c93c0, 0x3cbea0};
constexpr TownInventoryAddresses ef4TownInventory{
    0x290bb68, 0x28f8ce0, 0x290b9d8, 0x290bac8, 0x290b988, 0x6d22c0, 0x6d4da0};
constexpr TownInventoryAddresses deb8TownInventory{
    0x2925488, 0x2912600, 0x29252f8, 0x29253e8, 0x29252a8, 0x67bd50, 0x67e830,
    0x2912588, 0x29253c0, 0x29125d0, 0x5163e0, 0x2912840};
constexpr TownInventoryAddresses fiveAcTownInventory{
    0xc133a0, 0xbff9b0, 0xc13210, 0xc13300, 0xc131c0, 0x7b5120, 0x7b7c00,
    0xbff938, 0xc132d8, 0xbff980, 0x1bf5d0, 0xbffbf0};
constexpr TownInventoryAddresses f95TownInventory{
    0xe78988, 0xe65b00, 0xe787f8, 0xe788e8, 0xe787a8, 0x6a3a60, 0x6a6540,
    0xe65a88, 0xe788c0, 0, 0, 0xe65d40};
constexpr TownInventoryAddresses eightETownInventory{
    0x2c2ced0, 0x2c194d0, familyContainers.eightE, familyContainers.eightE + 0xf0, familyItems.eightE + 0xf8, 0x47e890, 0x481370,
    0x2c19458, familyContainers.eightE + 0xc8, 0, 0x294d0};
constexpr TownInventoryAddresses d4TownInventory{
    0x294b790, 0x2937d60, familyContainers.d4, familyContainers.d4 + 0xf0, familyItems.d4 + 0xf8, 0x361ba0, 0x364680,
    0x2937ce8, familyContainers.d4 + 0xc8, 0, 0x43b7b0};
constexpr TownInventoryAddresses a56TownInventory{
    0xf15430, 0xf01a00, familyContainers.a56, familyContainers.a56 + 0xf0, familyItems.a56 + 0xf8, 0x234a10, 0x2374f0,
    0xf01988, familyContainers.a56 + 0xc8, 0, 0x1e41b0};
constexpr TownInventoryAddresses b1TownInventory{
    0x2bf5820, 0x2be1d30, familyContainers.b1, familyContainers.b1 + 0xf0, familyItems.b1 + 0xf8, 0x11ad30, 0x11d810,
    0x2be1cb8, familyContainers.b1 + 0xc8, 0, 0x3fc2d0};
constexpr TownInventoryAddresses c7TownInventory{
    0x2c71300, 0x2c5d800, familyContainers.c7, familyContainers.c7 + 0xf0, familyItems.c7 + 0xf8, 0x7bd9b0, 0x7c0490,
    0x2c5d788, familyContainers.c7 + 0xc8, 0, 0x7c73c0};
constexpr FamilyRva familyContainerTypeNames{0x2c19478, 0x2937d08, 0xf019a8, 0x2be1cd8, 0x2c5d7a8};

bool stockInventoryViewsAvailable() noexcept
{
    return bridgeLayout() || f95Layout() || eightELayout();
}

bool stockInventoryTransactionsAvailable() noexcept { return f95Layout() || eightELayout(); }

const TownInventoryAddresses& townAddresses() noexcept
{
    if (fiveAcLayout())
        return fiveAcTownInventory;
    if (f95Layout())
        return f95TownInventory;
    if (eightELayout())
        return pzre::c7Layout() ? c7TownInventory : pzre::b1Layout() ? b1TownInventory : pzre::a56Layout() ? a56TownInventory : pzre::d4Layout() ? d4TownInventory : eightETownInventory;
    if (deb8Layout())
        return deb8TownInventory;
    return ef4Layout() ? ef4TownInventory : de755TownInventory;
}

constexpr uint8_t floorKind = 3;
constexpr uint8_t corpseContainerKind = 4;
constexpr uint8_t vehicleContainerKind = 5;
constexpr uint8_t townContainerKind = 2;
constexpr uint8_t playerContainerKind = 0;
constexpr uint8_t bagContainerKind = 1;
constexpr uint32_t suspendedHolder = 0x80000000;
constexpr int maxContainerCapacity = 10000;
constexpr uintptr_t fiveAcContainerWeightReductions = 0xc13260;
constexpr uintptr_t f95EnsureFloorContainerRva = 0x368660;
constexpr FamilyRva familyEnsureFloorContainerRva{0x663320, 0x2fc660, 0x4952d0, 0x2afea0, 0x1a5440};
constexpr FamilyRva familyNewContainerRva{0x659f90, 0x2f32d0, 0x48beb0, 0x2a6fc0, 0x19d3f0};
constexpr float eightEPlayerInventoryCapacity = 50.f;

struct Array {
    const unsigned char* data;
    int64_t size;
};

struct String {
    const char* data;
    int64_t size;
};

struct Handle {
    int64_t generation;
    uint32_t id;
    uint32_t floorOwner;
};

struct FloorView {
    int64_t generation;
    lua_Integer capacity = 50;
    bool explored = false;
    bool drawDirty = true;
    uint64_t drawnRevision = 0;
};

enum class FloorViewMethod {
    Items, Add, Clear, Empty, Contains, Capacity, SetCapacity, Weight, Explored, SetExplored,
    Type, Square, Parent, UnscheduleItems, Category, TypeItems, RecursiveTypeItems,
    NoOwner, NotSeat, DrawDirty, SetDrawDirty, Outermost
};

enum class ContainerProperty { Type, DisplayType, Parent, Square, Explored, VehiclePart, VehicleSeat, VehicleSeatOccupied };

struct TilePosition {
    int32_t x;
    int32_t y;
    int32_t z;
};
static_assert(sizeof(TilePosition) == 12);

struct FloorPlacement {
    float x, y, rotation;
};
static_assert(sizeof(FloorPlacement) == 12);

float correctedContainerWeight(float value) noexcept
{
    const float scaled = value * 100.f;
    const float whole = std::trunc(scaled);
    return (scaled - whole >= 0.5f ? whole + 1.f : whole) / 100.f;
}

struct TownContainerKey {
    TilePosition tile;
    uint32_t slot;
};
static_assert(sizeof(TownContainerKey) == 16);

struct TownContainerDefinition {
    unsigned char fields[6];
    uint16_t freezerCapacity;
    unsigned char rest[24];
};
static_assert(sizeof(TownContainerDefinition) == 32);

struct TownContainerReference {
    int32_t x, y;
    int8_t z;
    uint8_t slot;
    uint16_t padding;
    uint32_t sprite;
    uint8_t freezer;
    uint8_t reserved[3];
    uint32_t inventory;
};
static_assert(sizeof(TownContainerReference) == 0x18);
static_assert(offsetof(TownContainerReference, inventory) == 0x14);

struct FloorList {
    int64_t generation;
    TilePosition tile;
};

struct Details {
    std::string_view type;
    std::string_view displayName;
    uint32_t owner;
    uint32_t contents;
    uint16_t definition;
};

constexpr char radioDeviceClass[] = "pzre.DeviceData";
constexpr uintptr_t fiveAcItemRadioRva = 0x56c420;
constexpr uintptr_t fiveAcRadioDefinitionsRva = 0xf2f388;

struct RadioDeviceState {
    uint16_t definition;
    uint8_t on;
    uint8_t reserved;
    int32_t channel;
    float volume;
    float power;
    uint8_t battery;
    uint8_t headphones;
    uint8_t micMuted;
};
static_assert(offsetof(RadioDeviceState, channel) == 4 && offsetof(RadioDeviceState, micMuted) == 0x12);

struct RadioDefinition {
    uint16_t item;
    uint8_t twoWay;
    uint8_t reserved;
    int32_t transmitRange;
    std::array<unsigned char, 0x20> other;
};
static_assert(sizeof(RadioDefinition) == 0x28 && offsetof(RadioDefinition, transmitRange) == 4);

enum class RadioProperty { TwoWay, Powered, MicMuted, Channel, Range };

template<class T>
std::optional<T> read(const void* address) noexcept
{
    T value{};
    if (!readable(address, sizeof value))
        return std::nullopt;
    std::memcpy(&value, address, sizeof value);
    return value;
}

std::optional<RadioDeviceState> itemRadio(const unsigned char* image, void* context, uint32_t item) noexcept
{
    if (!fiveAcLayout() || !image || !context || !item)
        return std::nullopt;
    using GetRadio = const void* (*)(uint32_t, void*);
    const auto* device = reinterpret_cast<GetRadio>(image + fiveAcItemRadioRva)(item, context);
    return device ? read<RadioDeviceState>(device) : std::nullopt;
}

std::optional<RadioDefinition> radioDefinition(const unsigned char* image, uint16_t id) noexcept
{
    const auto definitions = read<Array>(image + fiveAcRadioDefinitionsRva);
    if (!definitions || !definitions->data || id == 0 || id > definitions->size)
        return std::nullopt;
    return read<RadioDefinition>(definitions->data + static_cast<size_t>(id - 1) * sizeof(RadioDefinition));
}

const unsigned char* entryAddress(const unsigned char* image, uintptr_t offset, size_t index,
    size_t stride, size_t field = 0) noexcept
{
    const auto array = read<Array>(image + offset);
    if (!array || !array->data || array->size <= 0 || index >= static_cast<uint64_t>(array->size))
        return nullptr;
    return array->data + index * stride + field;
}

template<class T>
std::optional<T> entry(const unsigned char* image, uintptr_t offset, size_t index,
    size_t stride = sizeof(T), size_t field = 0) noexcept
{
    return read<T>(entryAddress(image, offset, index, stride, field));
}

template<class T>
bool replaceMatchingValue(const unsigned char* slot, T previous, T value) noexcept
{
    if (previous == value || read<T>(slot) != previous || !readable(slot, sizeof(T), true))
        return false;
    std::memcpy(const_cast<unsigned char*>(slot), &value, sizeof(T));
    return true;
}

std::string_view nativeText(const String& text) noexcept
{
    if (text.size <= 0 || text.size > 4096 || !readable(text.data, static_cast<size_t>(text.size)))
        return {};
    return {text.data, static_cast<size_t>(text.size)};
}

std::optional<uint16_t> liveItemDefinition(const unsigned char* image, uint32_t id) noexcept
{
    const ReadableScope reads;
    const auto& inventory = layout();
    const uint32_t slot = id & itemSlotMask;
    if (!image || !slot || entry<uint8_t>(image, inventory.itemLive, slot - 1).value_or(0) == 0)
        return std::nullopt;
    const auto generation = entry<uint8_t>(image, inventory.itemGenerations, slot - 1);
    if (!generation || *generation != (id >> 24))
        return std::nullopt;
    return entry<uint16_t>(image, inventory.itemDefinitions, slot - 1);
}

std::string_view itemDefinitionType(const unsigned char* image, uint16_t index, const ItemEdits& items) noexcept
{
    const ReadableScope reads;
    const auto type = items.nativeName(index);
    if (!type.empty())
        return type;
    const auto name = entry<String>(image, layout().definitions, index, nativeItemDefinitionStride());
    return name ? nativeText(*name) : std::string_view{};
}

std::string_view liveItemType(const unsigned char* image, uint32_t id, const ItemEdits& items) noexcept
{
    const auto index = liveItemDefinition(image, id);
    return index ? itemDefinitionType(image, *index, items) : std::string_view{};
}

std::optional<Details> details(const unsigned char* image, uint32_t id) noexcept
{
    // Reuse memory checks only while reading this snapshot. Item handles
    // still validate their generation again on every call.
    const ReadableScope reads;
    const auto index = liveItemDefinition(image, id);
    if (!index)
        return std::nullopt;
    const auto& inventory = layout();
    const uint32_t slot = id & itemSlotMask;
    const auto owner = entry<uint32_t>(image, inventory.itemOwners, slot - 1);
    const auto contents = entry<uint32_t>(image, inventory.itemContents, slot - 1);
    if (!owner || !contents)
        return std::nullopt;
    const auto names = entry<std::array<String, 2>>(image, inventory.definitions, *index, nativeItemDefinitionStride());
    if (!names)
        return std::nullopt;
    const auto type = nativeText((*names)[0]);
    if (type.empty())
        return std::nullopt;
    return Details{type, nativeText((*names)[1]), *owner, *contents, *index};
}

uint32_t playerContainer(const unsigned char* image) noexcept
{
    if (!image)
        return 0;
    return read<uint32_t>(image + layout().player + playerInventoryOffset).value_or(0);
}

// Container zero identifies the player's inventory before native code allocates its first slot.
uint32_t containerId(const unsigned char* image, uint32_t handle) noexcept
{
    return handle ? handle : playerContainer(image);
}

uint32_t containerForAdd(const unsigned char* image, void* context, uint32_t handle) noexcept
{
    if (const auto id = containerId(image, handle))
        return id;
    if (!eightELayout() || !image || !context || networkRole() != NetworkRole::Standalone)
        return 0;

    // pz_item.odin: player_inventory creates a Player row using Player.who as its holder.
    const auto* player = image + familyPlayerRva.current();
    const auto holder = read<uint16_t>(player);
    auto* inventory = const_cast<unsigned char*>(player + playerInventoryOffset);
    if (!holder || !readable(inventory, sizeof(uint32_t), true))
        return 0;
    using NewContainer = uint32_t (*)(uint8_t, float, uint8_t, uint32_t, void*);
    const auto allocate = reinterpret_cast<NewContainer>(image + familyNewContainerRva.current());
    const auto id = allocate(playerContainerKind, eightEPlayerInventoryCapacity, 0, *holder, context);
    if (id)
        std::memcpy(inventory, &id, sizeof id);
    return id;
}

std::optional<Array> containerItems(const unsigned char* image, uint32_t id) noexcept
{
    if (!image || id == 0)
        return Array{};
    const ReadableScope reads;
    const auto items = entry<Array>(image, layout().containers, id - 1, containerStride);
    if (!items || items->size < 0 || items->size > itemSlotMask)
        return std::nullopt;
    if (items->size && !readable(items->data, static_cast<size_t>(items->size) * sizeof(uint32_t)))
        return std::nullopt;
    return items;
}

template<class Key, class Value>
struct InventoryMap {
    size_t capacity;
    const unsigned char* keys;
    const unsigned char* values;
    const unsigned char* hashes;
    static constexpr size_t keysPerBlock = 64 / sizeof(Key);

    const unsigned char* keyAt(size_t slot) const noexcept
    {
        return keys + (slot / keysPerBlock) * 64 + (slot % keysPerBlock) * sizeof(Key);
    }
};

template<class Key, class Value>
std::optional<InventoryMap<Key, Value>> inventoryMap(const unsigned char* image, uintptr_t offset) noexcept
{
    struct MapHeader {
        uintptr_t taggedData;
        int64_t count;
    };
    const ReadableScope reads;
    const auto header = read<MapHeader>(image + offset);
    if (!header || header->count <= 0)
        return std::nullopt;
    const size_t logCapacity = header->taggedData & 63;
    if (logCapacity > 30)
        return std::nullopt;
    const size_t capacity = size_t{1} << logCapacity;
    if (static_cast<uint64_t>(header->count) > capacity)
        return std::nullopt;

    // Odin packs keys into cache lines, with a partial final line.
    constexpr size_t keysPerBlock = InventoryMap<Key, Value>::keysPerBlock;
    const auto* keys = reinterpret_cast<const unsigned char*>(header->taggedData & ~uintptr_t{63});
    const size_t keyBytes = (capacity / keysPerBlock) * 64 + (capacity % keysPerBlock) * sizeof(Key);
    if (!readable(keys, keyBytes + capacity * (sizeof(Value) + sizeof(uint64_t))))
        return std::nullopt;
    const auto* values = keys + keyBytes;
    return InventoryMap<Key, Value>{capacity, keys, values, values + capacity * sizeof(Value)};
}

template<class Value, class Key>
const unsigned char* inventoryMapSlot(const unsigned char* image, uintptr_t offset, const Key& key) noexcept
{
    const auto map = inventoryMap<Key, Value>(image, offset);
    if (!map)
        return nullptr;
    using Seed = uint64_t (*)(uintptr_t);
    using Hash = uint64_t (*)(const void*, uint64_t, size_t);
    const auto seed = reinterpret_cast<Seed>(image + townAddresses().mapSeed)(reinterpret_cast<uintptr_t>(map->keys));
    const auto hash = reinterpret_cast<Hash>(image + townAddresses().hashBytes)(&key, seed, sizeof key);

    const size_t mask = map->capacity - 1;
    for (size_t distance = 0; distance < map->capacity; ++distance) {
        const size_t slot = (hash + distance) & mask;
        uint64_t stored = 0;
        std::memcpy(&stored, map->hashes + slot * sizeof stored, sizeof stored);
        if (stored == hash) {
            if (std::memcmp(map->keyAt(slot), &key, sizeof key) == 0)
                return map->values + slot * sizeof(Value);
        } else if (stored == 0 || ((slot - stored) & mask) < distance) {
            break;
        }
    }
    return nullptr;
}

template<class Value, class Key>
std::optional<Value> inventoryMapValue(const unsigned char* image, uintptr_t offset, const Key& key) noexcept
{
    const auto* slot = inventoryMapSlot<Value>(image, offset, key);
    if (!slot)
        return std::nullopt;
    Value value{};
    std::memcpy(&value, slot, sizeof value);
    return value;
}

constexpr uintptr_t fiveAcEvolvedFoods = 0xc024c8;
constexpr uintptr_t fiveAcFoodOverrides = 0xc024e8;
constexpr uintptr_t fiveAcFoodDefaults = 0x649fd0;
constexpr uintptr_t fiveAcWriteFood = 0x65ffd0;
constexpr uintptr_t fiveAcFoodSourceLocation = 0x974c50;
constexpr uintptr_t fiveAcAgedItemState = 0x5c88d0;
constexpr size_t fiveAcFreshAge = 0x70;
constexpr size_t fiveAcRottenAge = 0x74;
constexpr size_t fiveAcFoodPoison = 0x2e;
constexpr size_t fiveAcSharpness = 0x49;
constexpr size_t fiveAcHasSharpness = 0x3c;
constexpr size_t fiveAcDefaultUses = 0x84;
constexpr size_t fiveAcItemUses = 0x10;
constexpr uintptr_t fiveAcItemFluidDefinitions = 0xc13438;
constexpr uintptr_t fiveAcPackFluidMixture = 0x272d00;
constexpr uintptr_t fiveAcTransferFluid = 0x26db20;
constexpr size_t itemFluidDefinitionIndex = 0x90;
constexpr size_t itemFluidDefinitionStride = 0x50;
constexpr size_t itemDefinitionFlags = 0x88;
constexpr uint32_t itemFluidSealed = 0x100;
constexpr size_t itemFluidAmount = 0x0c;
constexpr size_t itemFluidTypes = 0x16;
constexpr size_t itemFluidFractions = 0x1e;
constexpr size_t itemFluidMixtureSize = 24;
inline size_t itemFluidBonusOffset() noexcept { return (b1Layout() || c7Layout()) ? 0xa9 : 0xa5; }
constexpr float packedFluidFraction = 65535.f;
constexpr uint8_t foodKind = 3;
constexpr uint8_t drainableKind = 6;
constexpr uint16_t cookedFlag = 1;
constexpr uint16_t burntFlag = 2;

// Food_Own stores the same four channels as the native nutrition record.
enum class FoodProperty { Calories, Carbohydrates, Proteins, Lipids, Hunger, Cooked, Burnt, Rotten };

struct EvolvedFoodSlot {
    uint32_t recipe;
    NativeFoodValues values;
    // The 108-byte value has a 128-byte map slot in the pinned game.
    unsigned char remaining[92];
};
static_assert(sizeof(NativeFoodValues) == 32 && sizeof(EvolvedFoodSlot) == 128);

float& foodValue(NativeFoodValues& values, FoodProperty property) noexcept
{
    return property == FoodProperty::Hunger ? values.hunger : values.nutrition[static_cast<size_t>(property)];
}

std::optional<bool> foodRotten(const unsigned char* image, void* context, uint32_t id, uint32_t definition) noexcept
{
    const auto threshold = entry<float>(image, layout().definitions, definition, nativeItemDefinitionStride(), fiveAcRottenAge);
    const auto age = threshold && !std::isnan(*threshold) ? nativeInventoryAge(image, context, id) : std::nullopt;
    return age ? std::optional<bool>(*age >= *threshold) : std::nullopt;
}

std::optional<float> agedItem(const unsigned char* image, void* context, uint32_t id) noexcept
{
    alignas(16) std::array<unsigned char, 0xa8> state{};
    using ReadState = void (*)(unsigned char*, uint32_t, void*);
    reinterpret_cast<ReadState>(image + fiveAcAgedItemState)(state.data(), id, context);
    float age;
    std::memcpy(&age, state.data(), sizeof age);
    return std::isfinite(age) ? std::optional<float>(age) : std::nullopt;
}

unsigned char* writableQualityState(const unsigned char* image, void* context, uint32_t id, uint32_t owner) noexcept
{
    if (!fiveAcLayout() || !context || networkRole() != NetworkRole::Standalone ||
        !nativeInventoryWritableContainer(image, owner))
        return nullptr;
    const auto* state = entryAddress(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride());
    return readable(state, nativeItemStateStride(), true) ? const_cast<unsigned char*>(state) : nullptr;
}

struct ItemFluidStorage {
    const unsigned char* definition;
    const unsigned char* state;
    uint32_t owner;
    bool sealed;

    float capacity() const noexcept
    {
        return read<float>(definition).value_or(0.f) * (1.f + state[itemFluidBonusOffset()] / 100.f);
    }
};

std::optional<ItemFluidStorage> itemFluidStorage(const unsigned char* image, uint32_t id) noexcept
{
    const auto item = fiveAcLayout() ? details(image, id) : std::nullopt;
    if (!item)
        return std::nullopt;
    const auto index = entry<uint16_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), itemFluidDefinitionIndex);
    if (!index || !*index)
        return std::nullopt;
    const auto* definition = entryAddress(image, fiveAcItemFluidDefinitions, *index - 1, itemFluidDefinitionStride);
    const auto* state = entryAddress(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride());
    if (!readable(definition, itemFluidDefinitionStride) || !readable(state, nativeItemStateStride()))
        return std::nullopt;
    const auto flags = entry<uint32_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), itemDefinitionFlags);
    return ItemFluidStorage{definition, state, item->owner, (flags.value_or(0) & itemFluidSealed) != 0};
}

std::optional<NativeItemFluid> readItemFluid(const unsigned char* image, const ItemFluidStorage& storage) noexcept
{
    NativeItemFluid result{};
    result.amount = read<float>(storage.state + itemFluidAmount).value_or(0.f);
    result.capacity = storage.capacity();
    result.sealed = storage.sealed;
    if (!std::isfinite(result.amount) || result.amount < 0.f || !std::isfinite(result.capacity) || result.capacity <= 0.f)
        return std::nullopt;
    std::memcpy(result.types.data(), storage.state + itemFluidTypes, sizeof result.types);
    std::memcpy(result.fractions.data(), storage.state + itemFluidFractions, sizeof result.fractions);
    for (const auto type : result.types) {
        if (type && !nativeFluidType(image, type))
            return std::nullopt;
    }
    return result;
}

void adjustFluidVolume(unsigned char* state, float amount) noexcept
{
    std::memcpy(state + itemFluidAmount, &amount, sizeof amount);
    if (amount == 0.f)
        std::memset(state + itemFluidTypes, 0, itemFluidMixtureSize);
}

bool commitItemFluid(unsigned char* state, const unsigned char* staged) noexcept
{
    if (std::memcmp(state + itemFluidAmount, staged + itemFluidAmount, sizeof(float)) == 0 &&
        std::memcmp(state + itemFluidTypes, staged + itemFluidTypes, itemFluidMixtureSize) == 0)
        return false;
    std::memcpy(state + itemFluidAmount, staged + itemFluidAmount, sizeof(float));
    std::memcpy(state + itemFluidTypes, staged + itemFluidTypes, itemFluidMixtureSize);
    return true;
}

void adjustSpecificFluid(const unsigned char* image, void* context, const unsigned char* definition,
    unsigned char* state, const NativeItemFluid& fluid, uint8_t type, float amount) noexcept
{
    const auto selected = std::find(fluid.types.begin(), fluid.types.end(), type);
    if (!type || selected == fluid.types.end() || fluid.amount <= 0.f)
        return;
    std::array<float, 8> volumes{};
    for (size_t i = 0; i < volumes.size(); ++i)
        volumes[i] = fluid.amount * fluid.fractions[i] / packedFluidFraction;
    volumes[static_cast<size_t>(selected - fluid.types.begin())] = std::clamp(amount, 0.f, fluid.capacity);
    const struct Types { const uint8_t* data; int64_t size; } types{fluid.types.data(), 8};
    const struct Volumes { float* data; int64_t size; } amounts{volumes.data(), 8};
    using Pack = void (*)(const unsigned char*, unsigned char*, const Types*, const Volumes*, void*);
    reinterpret_cast<Pack>(image + fiveAcPackFluidMixture)(definition, state, &types, &amounts, context);
}

bool replaceNativeFoodValues(const unsigned char* image, void* context, uint32_t id, uint32_t owner,
    const NativeFoodValues& values) noexcept
{
    if (networkRole() != NetworkRole::Standalone || !nativeInventoryWritableContainer(image, owner))
        return false;

    // Native consumption uses an evolved entry when one exists for this exact Item_Id.
    if (const auto* evolved = inventoryMapSlot<EvolvedFoodSlot>(image, fiveAcEvolvedFoods, id)) {
        const auto* destination = evolved + offsetof(EvolvedFoodSlot, values);
        if (!readable(destination, sizeof(values), true))
            return false;
        std::memcpy(const_cast<unsigned char*>(destination), &values, sizeof(values));
    } else {
        const auto header = read<uintptr_t>(image + fiveAcFoodOverrides);
        if (!header)
            return false;
        using Seed = uint64_t (*)(uintptr_t);
        using Hash = uint64_t (*)(const void*, uint64_t, size_t);
        using Insert = void (*)(uint64_t, const uint32_t*, const NativeFoodValues*, const void*, void*);
        const auto seed = reinterpret_cast<Seed>(image + townAddresses().mapSeed)(*header & ~uintptr_t{63});
        const auto hash = reinterpret_cast<Hash>(image + townAddresses().hashBytes)(&id, seed, sizeof id);
        reinterpret_cast<Insert>(image + fiveAcWriteFood)(hash, &id, &values, image + fiveAcFoodSourceLocation, context);
        const auto saved = inventoryMapValue<NativeFoodValues>(image, fiveAcFoodOverrides, id);
        if (!saved || std::memcmp(&*saved, &values, sizeof(values)) != 0)
            return false;
    }
    nativeInventoryTouch(image, context, owner);
    return true;
}

template<class Key>
uint32_t containerAt(const unsigned char* image, uintptr_t map, const Key& key) noexcept
{
    return inventoryMapValue<uint32_t>(image, map, key).value_or(0);
}

std::optional<TownContainerDefinition> townContainerDefinition(const unsigned char* image, uint32_t sprite) noexcept
{
    const auto definitions = townAddresses().spriteContainers;
    return image && definitions ? inventoryMapValue<TownContainerDefinition>(image, definitions, sprite) : std::nullopt;
}

std::string_view nativeContainerType(const unsigned char* image, uint32_t id) noexcept
{
    const auto& town = townAddresses();
    if (!image || !id || (!town.registeredTypeNames && !eightELayout()))
        return {};
    const ReadableScope reads;
    const auto type = entry<uint16_t>(image, town.containerDistributionTypes, id - 1);
    if (!type)
        return {};
    if (eightELayout()) {
        const auto name = entry<String>(image, familyContainerTypeNames.current(), *type);
        return name ? nativeText(*name) : std::string_view{};
    }
    const auto names = inventoryMap<String, uint16_t>(image, town.registeredTypeNames);
    if (names) {
        for (size_t slot = 0; slot < names->capacity; ++slot) {
            uint16_t value;
            uint64_t hash;
            std::memcpy(&value, names->values + slot * sizeof value, sizeof value);
            std::memcpy(&hash, names->hashes + slot * sizeof hash, sizeof hash);
            if (value == *type && hash != 0) {
                String key;
                std::memcpy(&key, names->keyAt(slot), sizeof key);
                return nativeText(key);
            }
        }
    }
    return {};
}

uint32_t openTownContainer(const unsigned char* image, void* context, int x, int y, int z, uint8_t slot,
    uint32_t sprite, bool freezer) noexcept
{
    const auto open = townAddresses().exploreTownContainer;
    if (!context || !image || !open || de755NetworkRole(image) != NetworkRole::Standalone)
        return 0;
    const auto definition = townContainerDefinition(image, sprite);
    if (!definition || (freezer && !definition->freezerCapacity))
        return 0;
    TownContainerReference container{x, y, static_cast<int8_t>(z), slot, 0, sprite, static_cast<uint8_t>(freezer), {}, 0};
    using Explore = uint32_t (*)(TownContainerReference*, void*);
    return reinterpret_cast<Explore>(image + open)(&container, context);
}

uint32_t floorContainer(const unsigned char* image, const TilePosition& tile) noexcept
{
    return containerAt(image, townAddresses().floorMap, tile);
}

uint32_t ensureFloorContainer(const unsigned char* image, void* context, const TilePosition& tile) noexcept
{
    using Ensure = uint32_t (*)(const TilePosition*, void*);
    const auto address = eightELayout() ? familyEnsureFloorContainerRva.current() : f95EnsureFloorContainerRva;
    const auto id = reinterpret_cast<Ensure>(image + address)(&tile, context);
    return id && entry<uint8_t>(image, townAddresses().containerKinds, id - 1) == floorKind ? id : 0;
}

const unsigned char* itemFloorPlacement(const unsigned char* image, uint32_t item) noexcept
{
    return entryAddress(image, townAddresses().floorItemOffsets, (item & itemSlotMask) - 1, sizeof(FloorPlacement));
}

std::optional<TilePosition> floorTile(const unsigned char* image, uint32_t owner) noexcept
{
    const ReadableScope reads;
    if (!owner || entry<uint8_t>(image, townAddresses().containerKinds, owner - 1) != floorKind)
        return std::nullopt;
    const auto tile = entry<TilePosition>(image, townAddresses().containerTiles, owner - 1);
    if (!tile || floorContainer(image, *tile) != owner)
        return std::nullopt;
    return tile;
}

int64_t itemIndex(const Array& items, uint32_t id) noexcept
{
    if (items.size == 0)
        return -1;
    const auto* first = reinterpret_cast<const uint32_t*>(items.data);
    const auto* limit = first + items.size;
    const auto* found = std::find(first, limit, id);
    return found == limit ? -1 : found - first;
}

Handle checked(lua_State* l, const char* type, const unsigned char* image, int64_t generation)
{
    const auto result = *static_cast<const Handle*>(luaL_checkudata(l, 1, type));
    if (result.generation != generation || (!image && (nativeLayout() || townWorldLayout())))
        luaL_error(l, "Inventory is no longer active in the world");
    return result;
}

void pushHandle(lua_State* l, const char* type, int64_t generation, uint32_t id, uint32_t floorOwner = 0)
{
    luaL_getmetatable(l, type);
    lua_getfield(l, -1, "__bridge_instances");
    lua_remove(l, -2);
    lua_rawgeti(l, -1, id);
    const auto* cached = static_cast<const Handle*>(lua_touserdata(l, -1));
    if (!cached || cached->generation != generation || cached->floorOwner != floorOwner) {
        lua_pop(l, 1);
        int uservalues = 0;
        if (type == containerClass && inventoryOperationsAvailable())
            uservalues = stockInventoryViewsAvailable() ? 3 : 1;
        else if (type == itemClass && (f95Layout() || eightELayout()))
            uservalues = eightELayout() ? 2 : 1;
        auto* value = static_cast<Handle*>(lua_newuserdatauv(l, sizeof(Handle), uservalues));
        *value = {generation, id, floorOwner};
        luaL_setmetatable(l, type);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, id);
    }
    lua_remove(l, -2);
}

void pushWorldObject(lua_State* l, const unsigned char* image, int64_t generation, uint32_t owner,
    const Array& items, int64_t index)
{
    if (index >= 0 && index < items.size) {
        const auto id = read<uint32_t>(items.data + index * sizeof(uint32_t));
        const auto item = id ? details(image, *id) : std::nullopt;
        if (item && item->owner == owner) {
            pushHandle(l, worldItemClass, generation, *id, owner);
            return;
        }
    }
    lua_pushnil(l);
}

void pushText(lua_State* l, std::string_view text)
{
    lua_pushlstring(l, text.data(), text.size());
}

std::string fullType(const ItemEdits& items, std::string_view type)
{
    std::string name(items.moduleName(type));
    name += '.';
    name += items.typeName(type);
    return name;
}

std::string inventoryItemDataKey(uint32_t id, std::string_view type)
{
    return ("item:" + std::to_string(id) + ":").append(type);
}

// Visual instances wrap a script Item. Other builds use its canonical name directly.
void pushItemArgument(lua_State* l, int index)
{
    if (!luaL_testudata(l, index, "pzre.DetachedInventoryItem")) {
        lua_pushvalue(l, index);
        return;
    }
    if (lua_getiuservalue(l, index, 1) == LUA_TUSERDATA) {
        const auto name = checkScriptItemName(l, -1);
        lua_pushlstring(l, name.data(), name.size());
        lua_remove(l, -2);
    }
}

std::string itemPreferenceKey(lua_State* l, const ItemEdits& items, uint32_t id, std::string_view type)
{
    peekObjectModData(l, inventoryItemDataKey(id, type));
    if (lua_istable(l, -1)) {
        for (const auto* field : {"literatureTitle", "printMedia", "collectibleKey"}) {
            lua_pushstring(l, field);
            if (lua_rawget(l, -2) != LUA_TNIL) {
                size_t size;
                const auto* value = luaL_tolstring(l, -1, &size);
                std::string name(value, size);
                lua_pop(l, 3);
                return name;
            }
            lua_pop(l, 1);
        }
    }
    lua_pop(l, 1);
    return fullType(items, type);
}

std::string_view displayName(const UiText& text, const std::string& id, std::string_view label)
{
    if (const auto translated = text.itemName(id))
        return *translated;
    if (label.empty())
        return id;
    if (label.compare(0, 9, "ItemName_") == 0) {
        if (const auto translated = text.itemName(std::string(label)))
            return *translated;
    }
    return label;
}

std::string scriptDisplayName(const ItemEdits& items, const UiText& text, const std::string& id,
                              std::string_view label)
{
    const auto edit=items.scriptProperty(id,"displayname");
    if (edit.empty()) return std::string(displayName(text,id,label));
    if (edit.compare(0,9,"ItemName_")==0)
        if (const auto translated=text.itemName(edit)) return std::string(*translated);
    return edit;
}

int missingInventoryCall(lua_State* l)
{
    lua_pushnil(l);
    return 1;
}

int flexibleInventoryIndex(lua_State* l)
{
    lua_pushvalue(l, 2);
    lua_rawget(l, lua_upvalueindex(1));
    if (!lua_isnil(l, -1))
        return 1;
    lua_pop(l, 1);
    lua_pushcfunction(l, missingInventoryCall);
    return 1;
}

int capturedInventoryProperty(lua_State* l)
{
    luaL_checkudata(l, 1, itemSnapshotClass);
    lua_getiuservalue(l, 1, 1);
    lua_pushvalue(l, lua_upvalueindex(1));
    lua_rawget(l, -2);
    return 1;
}

enum class ListOp { Size, Empty, Get, Contains };
enum class Selection { All, FullType, Count, Contains, ContainsRecursive, Id, IdRecursive, ContainsId, First, FirstRecursive,
    FirstTag, FirstTagRecursive, TagEval, TagEvalRecursive };
enum CollectionFilter { FilterTag = 1, FilterType = 2, FilterPredicate = 4, IncludeBags = 8,
    FilterCategory = 16, CountMatches = 32, PredicateArgument = 64 };
enum class Property { Bite, Scratch, Bullet, Reduction, SetBite, SetScratch, SetBullet, SetReduction, RunSpeed, CombatSpeed, BagCapacity, Wear, ItemVisual, Clothing, Container, EquipSlot, ClothingAsset, Type, Category, DisplayCategory, BodyLocation, Module, FullType, Name, Id, Weight, HotbarWeight,
    Parent, Contents, ItemType, IsItemType, Icon, IsFood, Equipped, AttachedSlot, Favorite, SetFavorite,
    ModData, HasModData, BloodClothing, CanHaveHoles, Condition, ConditionMax,
    Broken, WorldItem, Unwanted, SetUnwanted, ScriptItem, DeviceData, DoubleClickRecipe, Tooltip };
enum class HotbarProperty { Type, Provided, Replacement, Slot, SlotType, Model, TwoHanded, Weapon };
enum class WorldProperty { Item, Square, Index, X, Y, Z, OffX, OffY, WorldX, WorldY, SquareIndex, Sprite, Container, ModData, HasModData };
}

uint32_t nativePlayerInventory(const unsigned char* image) noexcept
{
    return playerContainer(image);
}

uint32_t nativePlayerHand(const unsigned char* image, bool secondary) noexcept
{
    if (!image)
        return 0;
    const auto id = read<uint32_t>(image + layout().player + (secondary ? playerSecondaryHand : playerPrimaryHand));
    return id && details(image, *id) ? *id : 0;
}

std::optional<NativeInventoryItem> nativeInventoryItem(const unsigned char* image, uint32_t id) noexcept
{
    const auto row = details(image, id);
    if (!row)
        return std::nullopt;
    return NativeInventoryItem{row->type, row->owner, row->contents, row->definition};
}

std::optional<NativeFoodValues> nativeInventoryFoodValues(const unsigned char* image, void* context, uint32_t id) noexcept
{
    if (!fiveAcLayout() || !context)
        return std::nullopt;
    const auto item = details(image, id);
    if (!item || entry<uint8_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), definitionKind) != foodKind)
        return std::nullopt;
    if (const auto* evolved = inventoryMapSlot<EvolvedFoodSlot>(image, fiveAcEvolvedFoods, id)) {
        NativeFoodValues values{};
        std::memcpy(&values, evolved + offsetof(EvolvedFoodSlot, values), sizeof values);
        return values;
    }
    if (const auto own = inventoryMapValue<NativeFoodValues>(image, fiveAcFoodOverrides, id))
        return own;
    NativeFoodValues defaults{};
    using Defaults = void (*)(NativeFoodValues*, uint32_t, void*);
    reinterpret_cast<Defaults>(image + fiveAcFoodDefaults)(&defaults, item->definition, context);
    return defaults;
}

bool nativeInventorySetFoodHunger(const unsigned char* image, void* context, uint32_t id, float hunger) noexcept
{
    if (!fiveAcLayout() || !context || !std::isfinite(hunger))
        return false;
    const auto item = details(image, id);
    auto values = item ? nativeInventoryFoodValues(image, context, id) : std::nullopt;
    if (!values)
        return false;
    if (values->hunger == hunger)
        return true;
    values->hunger = hunger;
    return replaceNativeFoodValues(image, context, id, item->owner, *values);
}

std::optional<uint8_t> nativeInventoryFoodQuality(const unsigned char* image, void* context, uint32_t id) noexcept
{
    if (!fiveAcLayout() || !context)
        return std::nullopt;
    const auto item = details(image, id);
    if (!item || nativeItemKind(image, id) != foodKind)
        return std::nullopt;
    const auto flags = entry<uint16_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), instanceFlags);
    const auto age = agedItem(image, context, id);
    const auto fresh = entry<float>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), fiveAcFreshAge);
    const auto rotten = entry<float>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), fiveAcRottenAge);
    if (!flags || !age || !fresh || !rotten || std::isnan(*fresh) || std::isnan(*rotten))
        return std::nullopt;
    return static_cast<uint8_t>((*flags & (cookedFlag | burntFlag)) | (*age >= *rotten ? 4 : 0) |
        (*age < *fresh ? 8 : 0));
}

std::optional<uint8_t> nativeInventoryFoodPoison(const unsigned char* image, uint32_t id) noexcept
{
    if (!fiveAcLayout() || nativeItemKind(image, id) != foodKind)
        return std::nullopt;
    return entry<uint8_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), fiveAcFoodPoison);
}

bool nativeInventorySetFoodPoison(const unsigned char* image, void* context, uint32_t id, int power) noexcept
{
    const auto item = details(image, id);
    if (!item || nativeItemKind(image, id) != foodKind)
        return false;
    auto* state = writableQualityState(image, context, id, item->owner);
    if (!state)
        return false;
    const auto value = static_cast<uint8_t>(std::clamp(power, 0, 255));
    if (state[fiveAcFoodPoison] != value) {
        state[fiveAcFoodPoison] = value;
        nativeInventoryTouch(image, context, item->owner);
    }
    return true;
}

std::optional<float> nativeInventoryAge(const unsigned char* image, void* context, uint32_t id) noexcept
{
    return fiveAcLayout() && context && details(image, id) ? agedItem(image, context, id) : std::nullopt;
}

bool nativeInventorySetAge(const unsigned char* image, void* context, uint32_t id, float age) noexcept
{
    const auto item = details(image, id);
    if (!item || !std::isfinite(age))
        return false;
    auto* state = writableQualityState(image, context, id, item->owner);
    if (!state)
        return false;
    const auto player = de755Player(image, context);
    if (!player || !player->clock)
        return false;
    // The native craft finisher stores age and then restarts lazy aging at current world hours.
    const std::array values{age, static_cast<float>(player->clock->hours)};
    std::memcpy(state, values.data(), sizeof values);
    nativeInventoryTouch(image, context, item->owner);
    return true;
}

std::optional<float> nativeInventorySharpness(const unsigned char* image, uint32_t id) noexcept
{
    const auto item = fiveAcLayout() ? details(image, id) : std::nullopt;
    if (!item || entry<uint8_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), fiveAcHasSharpness).value_or(0) == 0)
        return std::nullopt;
    const auto value = entry<uint8_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), fiveAcSharpness);
    return value ? std::optional<float>(*value / 255.f) : std::nullopt;
}

bool nativeInventorySetSharpness(const unsigned char* image, void* context, uint32_t id, float sharpness) noexcept
{
    const auto item = details(image, id);
    if (!item || !std::isfinite(sharpness) || !nativeInventorySharpness(image, id))
        return false;
    auto* state = writableQualityState(image, context, id, item->owner);
    if (!state)
        return false;
    const auto value = static_cast<uint8_t>(std::lround(std::clamp(sharpness, 0.f, 1.f) * 255.f));
    if (state[fiveAcSharpness] != value) {
        state[fiveAcSharpness] = value;
        nativeInventoryTouch(image, context, item->owner);
    }
    return true;
}

// Item_State.uses is the u32 following the four floats in pz_item.odin.
// Only drainable items have this meaning. Do not expose writes to other kinds.
static bool setDrainableUses(const unsigned char* image, void* context, uint32_t id, uint32_t value)
{
    const auto item = details(image, id);
    if (!eightELayout() || !context || !item || networkRole() != NetworkRole::Standalone ||
        nativeItemKind(image, id) != drainableKind || !nativeInventoryWritableContainer(image, item->owner))
        return false;
    const auto* slot = entryAddress(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), fiveAcItemUses);
    if (!readable(slot, sizeof value, true))
        return false;
    if (read<uint32_t>(slot) != value) {
        std::memcpy(const_cast<unsigned char*>(slot), &value, sizeof value);
        nativeInventoryTouch(image, context, item->owner);
    }
    return true;
}

std::optional<uint32_t> nativeInventoryUses(const unsigned char* image, uint32_t id, bool maximum) noexcept
{
    const auto item = fiveAcLayout() ? details(image, id) : std::nullopt;
    if (!item)
        return std::nullopt;
    const auto kind = entry<uint8_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), definitionKind);
    if (!kind)
        return std::nullopt;
    // The other item kinds have single-use Java semantics. Their native slot may hold ammunition.
    if (*kind != drainableKind)
        return 1;
    return maximum ? entry<uint32_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), fiveAcDefaultUses) :
        entry<uint32_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), fiveAcItemUses);
}

bool nativeInventorySetUses(const unsigned char* image, void* context, uint32_t id, int uses) noexcept
{
    const auto item = details(image, id);
    if (!item || uses < 0)
        return false;
    auto* state = writableQualityState(image, context, id, item->owner);
    if (!state)
        return false;
    if (nativeItemKind(image, id) != drainableKind)
        return uses == 1;
    const auto value = static_cast<uint32_t>(uses);
    if (read<uint32_t>(state + fiveAcItemUses) != value) {
        std::memcpy(state + fiveAcItemUses, &value, sizeof value);
        nativeInventoryTouch(image, context, item->owner);
    }
    return true;
}

std::optional<NativeItemFluid> nativeInventoryItemFluid(const unsigned char* image, uint32_t id) noexcept
{
    const auto storage = itemFluidStorage(image, id);
    return storage ? readItemFluid(image, *storage) : std::nullopt;
}

bool updateNativeInventoryFluid(const unsigned char* image, void* context, uint32_t id,
    ItemFluidChange change, uint8_t type, float amount) noexcept
{
    if (!std::isfinite(amount))
        return false;
    const auto storage = itemFluidStorage(image, id);
    if (!storage)
        return false;
    const auto fluid = readItemFluid(image, *storage);
    auto* state = writableQualityState(image, context, id, storage->owner);
    if (!fluid || !state)
        return false;
    alignas(16) std::array<unsigned char, 0xa8> staged;
    std::memcpy(staged.data(), state, staged.size());
    switch (change) {
    case ItemFluidChange::Adjust:
        if (fluid->amount > 0.f)
            adjustFluidVolume(staged.data(), std::clamp(amount, 0.f, fluid->capacity));
        break;
    case ItemFluidChange::AdjustSpecific:
        adjustSpecificFluid(image, context, storage->definition, staged.data(), *fluid, type, amount);
        break;
    case ItemFluidChange::Add:
        if (!nativeFluidType(image, type))
            return false;
        addNativeFluidToState(image, storage->definition, staged.data(), type, amount, context);
        break;
    case ItemFluidChange::Remove:
        adjustFluidVolume(staged.data(), std::max(0.f, fluid->amount - std::max(0.f, amount)));
        break;
    }
    if (commitItemFluid(state, staged.data()))
        nativeInventoryTouch(image, context, storage->owner);
    return true;
}

bool transferNativeInventoryFluid(const unsigned char* image, void* context, uint32_t source, uint32_t target,
    float amount, bool copy) noexcept
{
    if (source == target)
        return true;
    if (!std::isfinite(amount) || amount < 0.f)
        return false;
    const auto from = itemFluidStorage(image, source);
    const auto to = itemFluidStorage(image, target);
    if (!from || !to || !readItemFluid(image, *from) || !readItemFluid(image, *to))
        return false;
    auto* sourceState = copy ? nullptr : writableQualityState(image, context, source, from->owner);
    auto* targetState = writableQualityState(image, context, target, to->owner);
    if ((!copy && !sourceState) || !targetState)
        return false;

    alignas(16) std::array<unsigned char, 0xa8> sourceStaged, targetStaged;
    std::memcpy(sourceStaged.data(), from->state, sourceStaged.size());
    std::memcpy(targetStaged.data(), to->state, targetStaged.size());
    using Transfer = float (*)(unsigned char*, const unsigned char*, unsigned char*, float, void*);
    reinterpret_cast<Transfer>(image + fiveAcTransferFluid)(sourceStaged.data(), to->definition,
        targetStaged.data(), amount, context);

    const bool changedSource = sourceState && commitItemFluid(sourceState, sourceStaged.data());
    const bool changedTarget = commitItemFluid(targetState, targetStaged.data());
    if (changedSource)
        nativeInventoryTouch(image, context, from->owner);
    if (changedTarget && (!changedSource || to->owner != from->owner))
        nativeInventoryTouch(image, context, to->owner);
    return true;
}

std::optional<NativeFoodValues> nativeInventoryEat(const unsigned char* image, void* context,
    uint32_t id, uint32_t inventory, float fraction) noexcept
{
    if (!fiveAcLayout() || networkRole() != NetworkRole::Standalone || !context || !inventory ||
        !std::isfinite(fraction) || fraction <= 0.f)
        return std::nullopt;

    const auto item = details(image, id);
    if (!item || !nativeInventoryContains(image, item->owner, id))
        return std::nullopt;
    uint32_t owner = item->owner;
    for (int depth = 0; owner && owner != inventory && depth < 7; ++depth) {
        const auto container = nativeInventoryContainer(image, owner);
        const auto bag = container ? details(image, container->containingItem) : std::nullopt;
        owner = bag ? bag->owner : 0;
    }
    if (owner != inventory)
        return std::nullopt;

    const auto ready = nativeInventoryFoodValues(image, context, id);
    if (!ready || !std::isfinite(ready->hunger) || !std::isfinite(ready->thirst) ||
        !std::isfinite(ready->unhappiness) || !std::isfinite(ready->boredom) ||
        !std::all_of(ready->nutrition.begin(), ready->nutrition.end(), [](float value) { return std::isfinite(value); }))
        return std::nullopt;
    const auto flags = entry<uint16_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), instanceFlags);
    // Spoiled portions need the fork's food sickness action.
    if (!flags || foodRotten(image, context, id, item->definition).value_or(true))
        return std::nullopt;

    const auto scaled = [](NativeFoodValues values, float scale) {
        values.hunger *= scale;
        values.thirst *= scale;
        values.unhappiness *= scale;
        values.boredom *= scale;
        for (auto& value : values.nutrition)
            value *= scale;
        return values;
    };
    const auto portion = std::min(fraction, 1.f);
    const bool applied = portion == 1.f ? nativeInventoryDelete(image, context, id, item->owner) :
        replaceNativeFoodValues(image, context, id, item->owner, scaled(*ready, 1.f - portion));
    if (!applied)
        return std::nullopt;
    auto consumed = scaled(*ready, portion);
    if ((*flags & burntFlag) != 0) {
        for (auto& value : consumed.nutrition)
            value *= 0.2f;
    }
    return consumed;
}

std::optional<NativeInventoryItemSnapshot> captureNativeInventoryItem(const unsigned char* image, void* context, uint32_t id)
{
    const auto row = details(image, id);
    if (!row || !context)
        return std::nullopt;
    const auto flags = entry<uint16_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), instanceFlags);
    if (!flags)
        return std::nullopt;
    auto food = nativeInventoryFoodValues(image, context, id);
    const auto rotten = food ? foodRotten(image, context, id, row->definition) : std::nullopt;
    return NativeInventoryItemSnapshot{id, std::string(row->type), std::string(row->displayName),
        nativeItemWeight(image, context, id), nativeItemCondition(image, id, false),
        std::move(food), rotten, *flags};
}

std::optional<uint8_t> nativeItemKind(const unsigned char* image, uint32_t id) noexcept
{
    const auto item = details(image, id);
    return item ? entry<uint8_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), definitionKind) : std::nullopt;
}

std::optional<uint8_t> nativeItemCondition(const unsigned char* image, uint32_t id, bool maximum) noexcept
{
    const auto item = details(image, id);
    if (!item)
        return std::nullopt;
    if (maximum)
        return entry<uint8_t>(image, layout().definitions, item->definition, nativeItemDefinitionStride(), definitionMaxCondition);
    return entry<uint8_t>(image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), instanceCondition);
}

std::optional<uint32_t> nativeInventoryDefinition(const unsigned char* image, std::string_view nativeType) noexcept
{
    if (!image || nativeType.empty() || !inventoryOperationsAvailable())
        return std::nullopt;
    const String name{nativeType.data(), static_cast<int64_t>(nativeType.size())};
    using Find = uint32_t (*)(const String*);
    const auto found = reinterpret_cast<Find>(image + inventoryOperations().findDefinition)(&name);
    return (found & 0x10000u) ? std::optional<uint32_t>(found) : std::nullopt;
}

std::optional<uint8_t> nativeInventoryDefinitionKind(const unsigned char* image, uint32_t definition) noexcept
{
    return image ? entry<uint8_t>(image, layout().definitions, static_cast<uint16_t>(definition),
        nativeItemDefinitionStride(), definitionKind) : std::nullopt;
}

std::optional<uint8_t> nativeInventoryDefinitionCondition(const unsigned char* image, uint32_t definition) noexcept
{
    return image ? entry<uint8_t>(image, layout().definitions, static_cast<uint16_t>(definition),
        nativeItemDefinitionStride(), definitionMaxCondition) : std::nullopt;
}

std::optional<float> nativeInventoryDefinitionWeight(const unsigned char* image, uint32_t definition) noexcept
{
    return image ? entry<float>(image, layout().definitions, static_cast<uint16_t>(definition),
        nativeItemDefinitionStride(), definitionWeight) : std::nullopt;
}

std::optional<NativeInventoryContainer> nativeInventoryContainer(const unsigned char* image, uint32_t id) noexcept
{
    const ReadableScope reads;
    if (!image || !id || !inventoryOperationsAvailable())
        return std::nullopt;
    const auto& addresses = townAddresses();
    const auto kind = entry<uint8_t>(image, addresses.containerKinds, id - 1);
    const auto tile = entry<TilePosition>(image, addresses.containerTiles, id - 1);
    if (!kind || !tile)
        return std::nullopt;
    // Container kind 1 is a bag. The payload is a different type for other containers.
    const uint32_t containingItem = *kind == bagContainerKind ?
        entry<uint32_t>(image, inventoryOperations().containerHolders, id - 1).value_or(0) : 0;
    return NativeInventoryContainer{*kind, containingItem, tile->x, tile->y, tile->z};
}

std::optional<std::vector<uint32_t>> nativeInventoryItems(const unsigned char* image, uint32_t owner)
{
    const auto items = containerItems(image, owner);
    if (!items || !image || !owner)
        return std::nullopt;
    if (items->size == 0)
        return std::vector<uint32_t>{};
    const auto* first = reinterpret_cast<const uint32_t*>(items->data);
    return std::vector<uint32_t>(first, first + items->size);
}

static bool matchesItemType(const ItemEdits& items, std::string_view type, std::string_view filter)
{
    const auto separator = filter.rfind('.');
    if (separator == std::string_view::npos)
        return items.typeName(type) == filter;
    return items.typeName(type) == filter.substr(separator + 1) && items.moduleName(type) == filter.substr(0, separator);
}

static bool matchesContainerType(const ItemEdits& items, std::string_view type, std::string_view filter)
{
    for (;;) {
        const auto separator = filter.find('/');
        auto term = filter.substr(0, separator);
        if (term.find("Type:") != std::string_view::npos) {
            std::string_view expected;
            if (term.find("Food") != std::string_view::npos)
                expected = "base:food";
            else if (term.find("Weapon") != std::string_view::npos)
                expected = "base:weapon";
            else if (term.find("AlarmClock") != std::string_view::npos)
                expected = "base:alarmclock";
            if (!expected.empty() && items.itemType(type) == expected)
                return true;
        } else {
            while (!term.empty() && static_cast<unsigned char>(term.front()) <= ' ')
                term.remove_prefix(1);
            while (!term.empty() && static_cast<unsigned char>(term.back()) <= ' ')
                term.remove_suffix(1);
            if (items.typeName(type) == term || matchesItemType(items, type, term))
                return true;
        }
        if (separator == std::string_view::npos)
            return false;
        filter.remove_prefix(separator + 1);
    }
}

template <class Accept>
static void collectNativeItems(const unsigned char* image, uint32_t owner, bool recurse,
    std::unordered_set<uint32_t>& visited, unsigned depth, const Accept& accept)
{
    if (depth > 64 || (recurse && !visited.insert(owner).second))
        return;
    // A Lua predicate can move items. Keep a snapshot of IDs and recheck ownership on use.
    const auto snapshot = nativeInventoryItems(image, owner);
    if (!snapshot)
        return;
    std::vector<uint32_t> bags;
    for (const auto id : *snapshot) {
        const auto item = details(image, id);
        if (!item || item->owner != owner)
            continue;
        if (recurse && item->contents != 0)
            bags.push_back(id);
        accept(id, *item);
    }
    // Stock visits the direct contents before descending into bags in encounter order.
    for (const auto id : bags) {
        const auto bag = details(image, id);
        if (bag && bag->owner == owner && bag->contents != 0)
            collectNativeItems(image, bag->contents, recurse, visited, depth + 1, accept);
    }
}

bool nativeInventoryContains(const unsigned char* image, uint32_t owner, uint32_t id) noexcept
{
    const auto items = containerItems(image, owner);
    return items && itemIndex(*items, id) >= 0;
}

bool nativeInventoryWritableContainer(const unsigned char* image, uint32_t id, uint32_t excluded) noexcept
{
    if (!image || !inventoryOperationsAvailable())
        return false;
    if (!id)
        return true;
    const ReadableScope reads;
    for (unsigned depth = 0; depth <= 7; ++depth) {
        const auto container = nativeInventoryContainer(image, id);
        if (!container || id == excluded)
            return false;
        if (container->kind == playerContainerKind) {
            const auto holder = entry<uint32_t>(image, inventoryOperations().containerHolders, id - 1);
            return holder && !(*holder & suspendedHolder);
        }
        if (container->kind != bagContainerKind)
            return true;
        const auto item = details(image, container->containingItem);
        if (!item)
            return false;
        if (!item->owner)
            return true;
        if (!nativeInventoryContains(image, item->owner, container->containingItem))
            return false;
        id = item->owner;
    }
    return false;
}

void nativeInventoryTouch(const unsigned char* image, void* context, uint32_t owner) noexcept
{
    if (!image || !context || !owner || !inventoryOperationsAvailable())
        return;
    using Touch = void (*)(uint32_t, void*);
    reinterpret_cast<Touch>(image + inventoryOperations().touchContainer)(owner, context);
}

uint32_t nativeInventoryAdd(const unsigned char* image, void* context, uint32_t owner, uint32_t definition) noexcept
{
    if (!context || !owner || networkRole() != NetworkRole::Standalone ||
        !nativeInventoryWritableContainer(image, owner) || !nativeInventoryDefinitionKind(image, definition))
        return 0;
    using Create = uint32_t (*)(uint32_t, uint32_t, void*);
    const auto item = reinterpret_cast<Create>(image + inventoryOperations().createItem)(definition, owner, context);
    return nativeInventoryContains(image, owner, item) ? item : 0;
}

bool nativeInventorySetCondition(const unsigned char* image, void* context, uint32_t id, int64_t condition) noexcept
{
    const auto item = details(image, id);
    if (!context || !item || networkRole() != NetworkRole::Standalone || !nativeInventoryWritableContainer(image, item->owner))
        return false;
    const auto maximum = nativeInventoryDefinitionCondition(image, item->definition);
    const auto* slot = entryAddress(image, layout().itemStates, (id & itemSlotMask) - 1,
        nativeItemStateStride(), instanceCondition);
    if (!maximum || !readable(slot, sizeof(uint8_t), true))
        return false;
    const auto value = static_cast<uint8_t>(std::clamp<int64_t>(condition, 0, *maximum));
    if (*slot != value) {
        *const_cast<unsigned char*>(slot) = value;
        nativeInventoryTouch(image, context, item->owner);
    }
    return true;
}

uint32_t nativeFloorContainer(const unsigned char* image, int x, int y, int z) noexcept
{
    return image && (townFrameLayout() || stockInventoryTransactionsAvailable()) ? floorContainer(image, {x, y, z}) : 0;
}

uint32_t nativeTownContainer(const unsigned char* image, int x, int y, int z, uint8_t slot, bool freezer) noexcept
{
    if (!image || (!townFrameLayout() && !stockInventoryTransactionsAvailable()))
        return 0;
    const auto& addresses = townAddresses();
    const uint32_t key = slot | (freezer ? 0x100u : 0u);
    const uint32_t id = containerAt(image, addresses.townContainerMap, TownContainerKey{{x, y, z}, key});
    return id && entry<uint8_t>(image, addresses.containerKinds, id - 1) == townContainerKind ? id : 0;
}

int nativeTownContainerCount(const unsigned char* image, int x, int y, int z, uint8_t slot, uint32_t sprite) noexcept
{
    const bool hasFreezers = bridgeLayout() || eightELayout();
    if (image && hasFreezers && de755NetworkRole(image) == NetworkRole::Standalone) {
        if (const auto definition = townContainerDefinition(image, sprite))
            return definition->freezerCapacity ? 2 : 1;
    }
    return (nativeTownContainer(image, x, y, z, slot) != 0) +
        (hasFreezers && nativeTownContainer(image, x, y, z, slot, true) != 0);
}

uint32_t nativeCorpseContainer(const unsigned char* image, uint32_t corpse) noexcept
{
    const auto& town = townAddresses();
    if (!image || !town.exploredCorpseInventories || !corpse)
        return 0;
    const auto id = containerAt(image, town.exploredCorpseInventories, corpse);
    return id && entry<uint8_t>(image, town.containerKinds, id - 1) == corpseContainerKind ? id : 0;
}

std::optional<NativeFloorItem> nativeFloorItem(const unsigned char* image, uint32_t id) noexcept
{
    const auto row = details(image, id);
    const auto tile = row ? floorTile(image, row->owner) : std::nullopt;
    if (!tile)
        return std::nullopt;
    const auto items = containerItems(image, row->owner);
    const auto index = items ? itemIndex(*items, id) : -1;
    if (index < 0 || index > INT32_MAX)
        return std::nullopt;
    const auto placement = read<FloorPlacement>(itemFloorPlacement(image, id));
    if (!placement)
        return std::nullopt;
    return NativeFloorItem{row->owner, tile->x, tile->y, tile->z, static_cast<int32_t>(index), placement->x, placement->y};
}

std::optional<float> nativeContainerWeight(const unsigned char* image, void* context, uint32_t id) noexcept
{
    if (!image || !context || !containerItems(image, id))
        return std::nullopt;
    using Weight = float (*)(uint32_t, void*);
    return reinterpret_cast<Weight>(image + layout().containerWeight)(id, context);
}

std::optional<float> nativeContainerCapacity(const unsigned char* image, void* context, uint32_t id) noexcept
{
    if (!image || !context)
        return std::nullopt;
    if (id == 0 || id == playerContainer(image)) {
        using Capacity = int64_t (*)(const unsigned char*, void*);
        return static_cast<float>(reinterpret_cast<Capacity>(image + layout().playerCapacity)(image + layout().player, context));
    }
    const auto available = entry<float>(image, layout().containerCapacities, id - 1);
    return available && std::isfinite(*available) && *available >= 0 && *available <= maxContainerCapacity ?
        available : std::nullopt;
}

bool nativeInventorySetCapacity(const unsigned char* image, void* context, uint32_t owner, int64_t capacity) noexcept
{
    const auto container = nativeInventoryContainer(image, owner);
    // Carry limits for characters and ground tiles are computed outside the stored capacity.
    if (!context || !container || container->kind == playerContainerKind || container->kind == floorKind ||
        capacity < 0 || capacity > maxContainerCapacity || networkRole() != NetworkRole::Standalone ||
        !nativeInventoryWritableContainer(image, owner))
        return false;
    const auto* slot = entryAddress(image, layout().containerCapacities, owner - 1, sizeof(float));
    const auto prior = read<float>(slot);
    if (!prior || !readable(slot, sizeof(float), true))
        return false;
    const auto value = static_cast<float>(capacity);
    if (value != *prior) {
        std::memcpy(const_cast<unsigned char*>(slot), &value, sizeof value);
        nativeInventoryTouch(image, context, owner);
    }
    return true;
}

std::optional<uint8_t> nativeBagWeightReduction(const unsigned char* image, uint32_t owner) noexcept
{
    if (!image || !owner || (!fiveAcLayout() && !eightELayout()) ||
        entry<uint8_t>(image, townAddresses().containerKinds, owner - 1) != bagContainerKind)
        return std::nullopt;
    const auto holder = entry<uint32_t>(image, inventoryOperations().containerHolders, owner - 1);
    const auto item = holder ? details(image, *holder) : std::nullopt;
    if (!item || item->contents != owner)
        return std::nullopt;
    const auto reductions = eightELayout() ? familyContainers.current() + 0x50 : fiveAcContainerWeightReductions;
    return entry<uint8_t>(image, reductions, owner - 1);
}

void nativeInventoryRefreshBagDefinitions(const unsigned char* image, void* context,
    const std::unordered_map<uint16_t, NativeBagDefinitionEdit>& changes) noexcept
{
    if (!image || !context || changes.empty() || !fiveAcLayout() || networkRole() != NetworkRole::Standalone)
        return;
    const auto kinds = read<Array>(image + fiveAcTownInventory.containerKinds);
    if (!kinds || kinds->size <= 0 || kinds->size > UINT32_MAX ||
        !readable(kinds->data, static_cast<size_t>(kinds->size)))
        return;

    for (uint32_t slot = 0, count = static_cast<uint32_t>(kinds->size); slot < count; ++slot) {
        if (kinds->data[slot] != bagContainerKind)
            continue;
        const auto holder = entry<uint32_t>(image, fiveAcOperations.containerHolders, slot);
        const auto item = holder ? details(image, *holder) : std::nullopt;
        const uint32_t owner = slot + 1;
        if (!item || item->contents != owner)
            continue;
        const auto change = changes.find(item->definition);
        if (change == changes.end() || !nativeInventoryWritableContainer(image, owner))
            continue;

        bool capacityChanged = false;
        if (const auto& capacity = change->second.capacity; capacity && capacity->second > 0 &&
            capacity->second <= maxContainerCapacity) {
            const auto* value = entryAddress(image, fiveAcInventory.containerCapacities, slot, sizeof(float));
            capacityChanged = replaceMatchingValue(value, static_cast<float>(capacity->first),
                static_cast<float>(capacity->second));
        }
        bool weightReductionChanged = false;
        if (const auto& reduction = change->second.weightReduction; reduction && reduction->second <= 100) {
            const auto* value = entryAddress(image, fiveAcContainerWeightReductions, slot, sizeof(uint8_t));
            weightReductionChanged = replaceMatchingValue(value, reduction->first, reduction->second);
        }
        if (capacityChanged || weightReductionChanged) {
            nativeInventoryTouch(image, context, owner);
            nativeInventoryTouch(image, context, item->owner);
        }
    }
}

std::optional<float> nativeItemWeight(const unsigned char* image, void* context, uint32_t id) noexcept
{
    if (!context || !details(image, id))
        return std::nullopt;
    using Weight = float (*)(uint32_t, void*);
    return reinterpret_cast<Weight>(image + layout().itemWeight)(id, context);
}

void LuaInventory::expose(lua_State* l)
{
    auto add = [&](const char* name, lua_CFunction fn, int operation = 0) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, operation);
        lua_pushcclosure(l, fn, 2);
        lua_setfield(l, -2, name);
    };
    auto metatable = [&](const char* type, const char* name) {
        luaL_newmetatable(l, type);
        lua_newtable(l);
        lua_newtable(l);
        lua_pushliteral(l, "v");
        lua_setfield(l, -2, "__mode");
        lua_setmetatable(l, -2);
        lua_setfield(l, -2, "__bridge_instances");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_pushstring(l, name);
        lua_setfield(l, -2, "__metatable");
    };
    metatable(containerClass, "ItemContainer");
    add("getItems", containerItems);
    add("isEmpty", containerEmpty);
    add("isEmptyOrUnwanted", containerEmptyOrUnwanted);
    add("getCapacity", containerCapacity);
    add("getMaxWeight", containerCapacity);
    add("getEffectiveCapacity", containerCapacity);
    add("getContentsWeight", containerWeight);
    add("getCapacityWeight", containerWeight);
    add("getContainingItem", containerContainingItem);
    if (inventoryOperationsAvailable()) {
        add("setCapacity", containerSetCapacity);
        add("AddItem", containerAddItem);
        add("AddItems", containerAddItems);
        add("Remove", containerRemoveItem);
        add("isDrawDirty", containerDrawDirty);
        add("setDrawDirty", containerDrawDirty, 1);
        add("getOutermostContainer", containerOutermost);
        if (stockInventoryTransactionsAvailable()) {
            add("isInCharacterInventory", containerInCharacterInventory);
            add("isInside", containerContainsHolder);
            add("DoRemoveItem", containerRemoveItem);
            add("DoAddItemBlind", containerAddItem);
            add("hasRoomFor", containerHasRoomFor);
            add("isRemoveItemAllowed", containerCanRemove);
            lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
            lua_setfield(l, -2, "isExistYet");
            lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
            lua_setfield(l, -2, "isItemAllowed");
            lua_pushcfunction(l, [](lua_State* state) {
                const char* target = lua_tostring(state, 2);
                if (!target || !*target) { lua_pushinteger(state, 0); return 1; }
                int count = 0;
                lua_getfield(state, 1, "getItems");
                if (lua_isfunction(state, -1)) {
                    lua_pushvalue(state, 1);
                    if (lua_pcall(state, 1, 1, 0) == LUA_OK && !lua_isnil(state, -1)) {
                        const int listIdx = lua_gettop(state);
                        lua_getfield(state, listIdx, "size");
                        lua_pushvalue(state, listIdx);
                        if (lua_pcall(state, 1, 1, 0) == LUA_OK) {
                            const auto n = lua_tointeger(state, -1);
                            lua_pop(state, 1);
                            for (lua_Integer i = 0; i < n; ++i) {
                                lua_getfield(state, listIdx, "get");
                                lua_pushvalue(state, listIdx);
                                lua_pushinteger(state, i);
                                if (lua_pcall(state, 2, 1, 0) == LUA_OK && !lua_isnil(state, -1)) {
                                    const int itemIdx = lua_gettop(state);
                                    bool match = false;
                                    for (const char* getter : {"getFullType", "getType"}) {
                                        lua_getfield(state, itemIdx, getter);
                                        if (lua_isfunction(state, -1)) {
                                            lua_pushvalue(state, itemIdx);
                                            if (lua_pcall(state, 1, 1, 0) == LUA_OK) {
                                                const char* val = lua_tostring(state, -1);
                                                if (val && std::strcmp(val, target) == 0) match = true;
                                                lua_pop(state, 1);
                                            } else lua_pop(state, 1);
                                        } else lua_pop(state, 1);
                                        if (match) break;
                                    }
                                    if (match) ++count;
                                    lua_pop(state, 1);
                                } else lua_pop(state, 1);
                            }
                        } else lua_pop(state, 1);
                    }
                }
                lua_pushinteger(state, count);
                return 1;
            });
            lua_setfield(l, -2, "getItemCountRecurse");
        }
    }
    if (stockInventoryViewsAvailable()) {
        add("getType", containerProperty, static_cast<int>(ContainerProperty::Type));
        add("getDisplayType", containerProperty, static_cast<int>(ContainerProperty::DisplayType));
        add("getParent", containerProperty, static_cast<int>(ContainerProperty::Parent));
        add("getSourceGrid", containerProperty, static_cast<int>(ContainerProperty::Square));
        add("isExplored", containerProperty, static_cast<int>(ContainerProperty::Explored));
        add("getVehiclePart", containerProperty, static_cast<int>(ContainerProperty::VehiclePart));
        add("isVehicleSeat", containerProperty, static_cast<int>(ContainerProperty::VehicleSeat));
        add("isOccupiedVehicleSeat", containerProperty, static_cast<int>(ContainerProperty::VehicleSeatOccupied));
        add("isLockedToCharacter", containerLockedToCharacter);
    }
    add("getItemsFromType", containerSelect, static_cast<int>(Selection::All));
    add("getItemsFromFullType", containerSelect, static_cast<int>(Selection::FullType));
    add("getItemFromType", containerSelect, static_cast<int>(Selection::First));
    add("getItemCount", containerSelect, static_cast<int>(Selection::Count));
    add("contains", containerSelect, static_cast<int>(Selection::Contains));
    if (eightELayout()) {
        add("containsRecursive", containerSelect, static_cast<int>(Selection::ContainsRecursive));
        add("containsID", containerSelect, static_cast<int>(Selection::ContainsId));
        add("getFirstType", containerSelect, static_cast<int>(Selection::First));
        add("getFirstTypeRecurse", containerSelect, static_cast<int>(Selection::FirstRecursive));
        add("getItemWithID", containerSelect, static_cast<int>(Selection::Id));
        add("getItemWithIDRecursiv", containerSelect, static_cast<int>(Selection::IdRecursive));
        add("getItemWithIDRecursive", containerSelect, static_cast<int>(Selection::IdRecursive));
    }
    const auto addContainsMethods = [&] {
        add("containsType", containerHasItems);
        add("containsTypeRecurse", containerHasItems, IncludeBags);
        add("containsTag", containerHasItems, FilterTag);
        add("containsTagRecurse", containerHasItems, FilterTag | IncludeBags);
    };
    addContainsMethods();
    add("getFirstTag", containerSelect, static_cast<int>(Selection::FirstTag));
    add("getFirstTagRecurse", containerSelect, static_cast<int>(Selection::FirstTagRecursive));
    add("getFirstTagEval", containerSelect, static_cast<int>(Selection::TagEval));
    add("getFirstTagEvalRecurse", containerSelect, static_cast<int>(Selection::TagEvalRecursive));
    add("getAllEval", containerCollect, FilterPredicate);
    add("getAllEvalRecurse", containerCollect, FilterPredicate | IncludeBags);
    add("getAllTag", containerCollect, FilterTag);
    add("getAllTagRecurse", containerCollect, FilterTag | IncludeBags);
    add("getAllTagEval", containerCollect, FilterTag | FilterPredicate);
    add("getAllTagEvalRecurse", containerCollect, FilterTag | FilterPredicate | IncludeBags);
    add("getAllType", containerCollect, FilterType);
    add("getAllTypeRecurse", containerCollect, FilterType | IncludeBags);
    for (const int filter : {0, int(FilterType), int(FilterTag)}) {
        const std::string prefix = filter == FilterType ? "getCountType" : filter == FilterTag ? "getCountTag" : "getCount";
        for (const int test : {0, int(FilterPredicate), FilterPredicate | PredicateArgument}) {
            const auto name = prefix + (test & PredicateArgument ? "EvalArg" : test ? "Eval" : "");
            add(name.c_str(), containerCollect, CountMatches | filter | test);
            add((name + "Recurse").c_str(), containerCollect, CountMatches | filter | test | IncludeBags);
        }
    }
    add("getAllTypeEval", containerCollect, FilterType | FilterPredicate);
    add("getAllTypeEvalRecurse", containerCollect, FilterType | FilterPredicate | IncludeBags);
    add("getItemsFromCategory", containerCollect, FilterCategory);
    add("getAllCategory", containerCollect, FilterCategory);
    add("getAllCategoryRecurse", containerCollect, FilterCategory | IncludeBags);
    lua_pushvalue(l, -1);
    lua_pushcclosure(l, flexibleInventoryIndex, 1);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    if (stockInventoryViewsAvailable()) {
        metatable(floorViewClass, "ItemContainer");
        addContainsMethods();
        add("isEmptyOrUnwanted", containerEmptyOrUnwanted);
        add("isLockedToCharacter", containerLockedToCharacter);
        constexpr std::pair<const char*, FloorViewMethod> methods[] = {
            {"getItems", FloorViewMethod::Items}, {"AddItem", FloorViewMethod::Add}, {"clear", FloorViewMethod::Clear},
            {"isEmpty", FloorViewMethod::Empty}, {"contains", FloorViewMethod::Contains},
            {"getCapacity", FloorViewMethod::Capacity}, {"getMaxWeight", FloorViewMethod::Capacity},
            {"getEffectiveCapacity", FloorViewMethod::Capacity},
            {"setCapacity", FloorViewMethod::SetCapacity}, {"getContentsWeight", FloorViewMethod::Weight},
            {"getCapacityWeight", FloorViewMethod::Weight}, {"isExplored", FloorViewMethod::Explored},
            {"setExplored", FloorViewMethod::SetExplored}, {"getType", FloorViewMethod::Type},
            {"getDisplayType", FloorViewMethod::Type},
            {"getSourceGrid", FloorViewMethod::Square}, {"getParent", FloorViewMethod::Parent},
            {"getItemsFromCategory", FloorViewMethod::Category}, {"getAllCategory", FloorViewMethod::Category},
            {"getAllType", FloorViewMethod::TypeItems}, {"getAllTypeRecurse", FloorViewMethod::RecursiveTypeItems},
            {"getContainingItem", FloorViewMethod::NoOwner}, {"getVehiclePart", FloorViewMethod::NoOwner},
            {"isVehicleSeat", FloorViewMethod::NotSeat}, {"isOccupiedVehicleSeat", FloorViewMethod::NotSeat},
            {"getOutermostContainer", FloorViewMethod::Outermost},
            {"isDrawDirty", FloorViewMethod::DrawDirty}, {"setDrawDirty", FloorViewMethod::SetDrawDirty},
            {"removeItemsFromProcessItems", FloorViewMethod::UnscheduleItems}
        };
        for (const auto& [name, operation] : methods)
            add(name, floorContainerMethod, static_cast<int>(operation));
        if (stockInventoryTransactionsAvailable()) {
            add("isInCharacterInventory", containerInCharacterInventory);
            add("isInside", containerContainsHolder);
            add("isRemoveItemAllowed", containerCanRemove);
            lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
            lua_setfield(l, -2, "isExistYet");
            lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
            lua_setfield(l, -2, "isItemAllowed");
            lua_pushcfunction(l, [](lua_State* state) {
                const char* target = lua_tostring(state, 2);
                if (!target || !*target) { lua_pushinteger(state, 0); return 1; }
                int count = 0;
                lua_getfield(state, 1, "getItems");
                if (lua_isfunction(state, -1)) {
                    lua_pushvalue(state, 1);
                    if (lua_pcall(state, 1, 1, 0) == LUA_OK && !lua_isnil(state, -1)) {
                        const int listIdx = lua_gettop(state);
                        lua_getfield(state, listIdx, "size");
                        lua_pushvalue(state, listIdx);
                        if (lua_pcall(state, 1, 1, 0) == LUA_OK) {
                            const auto n = lua_tointeger(state, -1);
                            lua_pop(state, 1);
                            for (lua_Integer i = 0; i < n; ++i) {
                                lua_getfield(state, listIdx, "get");
                                lua_pushvalue(state, listIdx);
                                lua_pushinteger(state, i);
                                if (lua_pcall(state, 2, 1, 0) == LUA_OK && !lua_isnil(state, -1)) {
                                    const int itemIdx = lua_gettop(state);
                                    bool match = false;
                                    for (const char* getter : {"getFullType", "getType"}) {
                                        lua_getfield(state, itemIdx, getter);
                                        if (lua_isfunction(state, -1)) {
                                            lua_pushvalue(state, itemIdx);
                                            if (lua_pcall(state, 1, 1, 0) == LUA_OK) {
                                                const char* val = lua_tostring(state, -1);
                                                if (val && std::strcmp(val, target) == 0) match = true;
                                                lua_pop(state, 1);
                                            } else lua_pop(state, 1);
                                        } else lua_pop(state, 1);
                                        if (match) break;
                                    }
                                    if (match) ++count;
                                    lua_pop(state, 1);
                                } else lua_pop(state, 1);
                            }
                        } else lua_pop(state, 1);
                    }
                }
                lua_pushinteger(state, count);
                return 1;
            });
            lua_setfield(l, -2, "getItemCountRecurse");
        }
        lua_pop(l, 1);
        lua_newtable(l);
        add("new", newFloorContainer);
        if (stockInventoryTransactionsAvailable()) {
            add("chainContainsContainingItem", containerContainsHolder, 1);
            lua_pushcfunction(l, [](lua_State* current) {
                const auto value = static_cast<float>(luaL_checknumber(current, 1));
                lua_pushnumber(current, correctedContainerWeight(value));
                return 1;
            });
            lua_setfield(l, -2, "floatingPointCorrection");
        }
        lua_setglobal(l, "ItemContainer");
    }

    metatable(listClass, "List");
    add("size", listQuery, static_cast<int>(ListOp::Size));
    add("isEmpty", listQuery, static_cast<int>(ListOp::Empty));
    add("get", listQuery, static_cast<int>(ListOp::Get));
    add("contains", listQuery, static_cast<int>(ListOp::Contains));
    lua_pushvalue(l, -1);
    lua_pushcclosure(l, flexibleInventoryIndex, 1);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    metatable(itemClass, "InventoryItem");
    if (eightELayout()) {
        const auto usesMethods = [&]() {
            add("getCurrentUsesFloat", itemUses);
            add("setCurrentUsesFloat", itemUses, 1);
            add("getCurrentUses", itemUses, 2);
            add("setCurrentUses", itemUses, 5);
            add("getMaxUses", itemUses, 3);
            add("getUseDelta", itemUses, 4);
        };
        usesMethods();
        if (luaL_getmetatable(l, "pzre.DetachedInventoryItem") == LUA_TTABLE)
            usesMethods();
        lua_pop(l, 1);
    }
    add("getType", itemProperty, static_cast<int>(Property::Type));
    add("getCategory", itemProperty, static_cast<int>(Property::Category));
    add("getDisplayCategory", itemProperty, static_cast<int>(Property::DisplayCategory));
    if (fiveAcLayout() || nativeZombieAppearanceAvailable())
        add("getBodyLocation", itemProperty, static_cast<int>(Property::BodyLocation));
    if (eightELayout()) {
        add("getBiteDefense", itemProperty, static_cast<int>(Property::Bite));
        add("getScratchDefense", itemProperty, static_cast<int>(Property::Scratch));
        add("getBulletDefense", itemProperty, static_cast<int>(Property::Bullet));
        add("getWeightReduction", itemProperty, static_cast<int>(Property::Reduction));
        add("setBiteDefense", itemProperty, static_cast<int>(Property::SetBite));
        add("setScratchDefense", itemProperty, static_cast<int>(Property::SetScratch));
        add("setBulletDefense", itemProperty, static_cast<int>(Property::SetBullet));
        add("setWeightReduction", itemProperty, static_cast<int>(Property::SetReduction));
        add("getRunSpeedModifier", itemProperty, static_cast<int>(Property::RunSpeed));
        add("getCombatSpeedModifier", itemProperty, static_cast<int>(Property::CombatSpeed));
        add("getCapacity", itemProperty, static_cast<int>(Property::BagCapacity));
        add("IsClothing", itemProperty, static_cast<int>(Property::Clothing));
        add("IsInventoryContainer", itemProperty, static_cast<int>(Property::Container));
        add("canBeEquipped", itemProperty, static_cast<int>(Property::EquipSlot));
        if (nativeZombieAppearanceAvailable()) {
            add("getClothingItem", itemProperty, static_cast<int>(Property::ClothingAsset));
            add("getVisual", itemProperty, static_cast<int>(Property::ItemVisual));
        }
    }
    add("getModule", itemProperty, static_cast<int>(Property::Module));
    add("getFullType", itemProperty, static_cast<int>(Property::FullType));
    add("getName", itemProperty, static_cast<int>(Property::Name));
    add("getDisplayName", itemProperty, static_cast<int>(Property::Name));
    lua_pushcfunction(l, [](lua_State* state) {
        lua_getglobal(state, "pzre");
        if (lua_istable(state, -1)) {
            lua_getfield(state, -1, "doItemTooltip");
            if (lua_isfunction(state, -1)) {
                lua_pushvalue(state, 1);
                lua_pushvalue(state, 2);
                lua_pcall(state, 2, 0, 0);
                return 0;
            }
        }
        return 0;
    });
    lua_setfield(l, -2, "DoTooltip");
    add("getID", itemProperty, static_cast<int>(Property::Id));
    add("getActualWeight", itemProperty, static_cast<int>(Property::Weight));
    add("getWeight", itemProperty, static_cast<int>(Property::Weight));
    add("getHotbarEquippedWeight", itemProperty, static_cast<int>(Property::HotbarWeight));
    if (inventoryOperationsAvailable())
        add("getUnequippedWeight", itemProperty, static_cast<int>(Property::Weight));
    add("getContainer", itemProperty, static_cast<int>(Property::Parent));
    add("getInventory", itemProperty, static_cast<int>(Property::Contents));
    add("hasTag", itemHasTag);
    add("getItemType", itemProperty, static_cast<int>(Property::ItemType));
    add("isItemType", itemProperty, static_cast<int>(Property::IsItemType));
    add("getScriptItem", itemProperty, static_cast<int>(Property::ScriptItem));
    if (fiveAcLayout()) {
        add("getDeviceData", itemProperty, static_cast<int>(Property::DeviceData));
        add("getDoubleClickRecipe", itemProperty, static_cast<int>(Property::DoubleClickRecipe));
        add("getTooltip", itemProperty, static_cast<int>(Property::Tooltip));
    }
    add("getTex", itemProperty, static_cast<int>(Property::Icon));
    add("getIcon", itemProperty, static_cast<int>(Property::Icon));
    add("IsFood", itemProperty, static_cast<int>(Property::IsFood));
    if (fiveAcLayout()) {
        constexpr struct {
            const char* getter;
            const char* setter;
            FoodProperty property;
        } foodMethods[] = {
            {"getCalories", "setCalories", FoodProperty::Calories},
            {"getCarbohydrates", "setCarbohydrates", FoodProperty::Carbohydrates},
            {"getProteins", "setProteins", FoodProperty::Proteins},
            {"getLipids", "setLipids", FoodProperty::Lipids},
            {"getHungChange", "setHungChange", FoodProperty::Hunger},
            {"isCooked", nullptr, FoodProperty::Cooked},
            {"isBurnt", nullptr, FoodProperty::Burnt},
            {"isRotten", nullptr, FoodProperty::Rotten},
        };
        for (const auto& method : foodMethods) {
            const auto operation = static_cast<int>(method.property) + 1;
            add(method.getter, foodProperty, operation);
            if (method.setter)
                add(method.setter, foodProperty, -operation);
        }
        add("getBaseHunger", foodProperty, static_cast<int>(FoodProperty::Hunger) + 1);
        add("setBaseHunger", foodProperty, -static_cast<int>(FoodProperty::Hunger) - 1);
        add("setWeight", itemSetWeight);
        add("setActualWeight", itemSetWeight);
    }
    if (inventoryOperationsAvailable()) {
        add("isEquipped", itemProperty, static_cast<int>(Property::Equipped));
        if (!f95Layout() && !eightELayout()) {
            add("getAttachedSlot", itemProperty, static_cast<int>(Property::AttachedSlot));
        } else {
            lua_pushcfunction(l, [](lua_State* state) {
                const auto* handle = static_cast<const Handle*>(luaL_testudata(state, 1, itemClass));
                if (handle && lua_getfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedSlot") == LUA_TTABLE) {
                    if (lua_rawgeti(state, -1, static_cast<lua_Integer>(handle->id)) == LUA_TNUMBER)
                        return 1;
                }
                lua_pushinteger(state, -1);
                return 1;
            });
            lua_setfield(l, -2, "getAttachedSlot");
        }
        add("isFavorite", itemProperty, static_cast<int>(Property::Favorite));
        if (eightELayout())
            add("setFavorite", itemProperty, static_cast<int>(Property::SetFavorite));
    }
    if (f95Layout() || eightELayout()) {
        add("getAttachmentType", itemHotbarProperty, static_cast<int>(HotbarProperty::Type));
        add("getAttachmentsProvided", itemHotbarProperty, static_cast<int>(HotbarProperty::Provided));
        add("getAttachmentReplacement", itemHotbarProperty, static_cast<int>(HotbarProperty::Replacement));
        add("getTexture", itemProperty, static_cast<int>(Property::Icon));
    }
    if (eightELayout()) {
        // eightEInventory.itemWeight is the fork's item_weight, as f95's is.
        add("getEquippedWeight", itemProperty, static_cast<int>(Property::HotbarWeight));
        add("getAttachedSlot", itemHotbarProperty, static_cast<int>(HotbarProperty::Slot));
        add("getAttachedSlotType", itemHotbarProperty, static_cast<int>(HotbarProperty::SlotType));
        add("getAttachedToModel", itemHotbarProperty, static_cast<int>(HotbarProperty::Model));
        add("setAttachedSlot", itemHotbarProperty, -static_cast<int>(HotbarProperty::Slot));
        add("setAttachedSlotType", itemHotbarProperty, -static_cast<int>(HotbarProperty::SlotType));
        add("setAttachedToModel", itemHotbarProperty, -static_cast<int>(HotbarProperty::Model));
        add("isTwoHandWeapon", itemHotbarProperty, static_cast<int>(HotbarProperty::TwoHanded));
        add("IsWeapon", itemHotbarProperty, static_cast<int>(HotbarProperty::Weapon));
        add("isWeapon", itemHotbarProperty, static_cast<int>(HotbarProperty::Weapon));
    }
    if (f95Layout()) {
        constexpr std::pair<const char*, HotbarProperty> getters[] = {
            {"getAttachedSlot", HotbarProperty::Slot},
            {"getAttachedSlotType", HotbarProperty::SlotType}, {"getAttachedToModel", HotbarProperty::Model},
            {"isTwoHandWeapon", HotbarProperty::TwoHanded}, {"IsWeapon", HotbarProperty::Weapon},
            {"isWeapon", HotbarProperty::Weapon}
        };
        for (const auto& [name, field] : getters)
            add(name, itemHotbarProperty, static_cast<int>(field));
        add("setAttachedSlot", itemHotbarProperty, -static_cast<int>(HotbarProperty::Slot));
        add("setAttachedSlotType", itemHotbarProperty, -static_cast<int>(HotbarProperty::SlotType));
        add("setAttachedToModel", itemHotbarProperty, -static_cast<int>(HotbarProperty::Model));
    }
    if (f95Layout() || eightELayout()) {
        add("getJobDelta", itemJobProperty, 1);
        add("setJobDelta", itemJobProperty, -1);
        add("getJobType", itemJobProperty, 2);
        add("setJobType", itemJobProperty, -2);
        add("getIsCraftingConsumed", itemJobProperty, 3);
        add("setIsCraftingConsumed", itemJobProperty, -3);
    }
    if (f95Layout()) {
        add("isOnGroundOrInsideBagOnSquare", itemOnSquare);
        add("isHumanCorpse", [](lua_State* current) {
            const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(current, lua_upvalueindex(1)));
            const auto id = api.liveItemId(current, 1);
            const auto info = id ? details(api.image, *id) : std::nullopt;
            const auto name = info ? api.items.typeName(info->type) : std::string_view{};
            lua_pushboolean(current, name == "CorpseMale" || name == "CorpseFemale");
            return 1;
        });
        add("getWorldZRotation", itemWorldRotation);
        add("setWorldZRotation", itemWorldRotation, 1);
        add("getEquippedWeight", itemProperty, static_cast<int>(Property::HotbarWeight));
    }
    add("getModData", itemProperty, static_cast<int>(Property::ModData));
    add("hasModData", itemProperty, static_cast<int>(Property::HasModData));
    if (eightELayout()) {
        if (nativeZombieAppearanceAvailable()) {
            add("getWearValues", itemProperty, static_cast<int>(Property::Wear));
            if (luaL_loadstring(l, R"lua(
local item = ...
local function wear(self)
    local values={}
    for value in self:getWearValues():gmatch("[^;]+") do values[#values+1]=tonumber(value) end
    return values
end
function item:getInsulation() return wear(self)[5] or 0 end
function item:getWindresistance() return wear(self)[6] or 0 end
function item:getWaterResistance() return wear(self)[7] or 0 end
function item:getNeckProtectionModifier() return wear(self)[4] or 1 end
function item:getCoveredParts()
    local mask = wear(self)[8] or 0
    local result = ArrayList.new()
    for i=0,17 do
        if (mask & (1 << i)) ~= 0 then result:add(BloodBodyPartType.FromIndex(i)) end
    end
    return result
end
function item:getHolesNumber()
    local v = self:getVisual()
    return v and v:getHolesNumber() or 0
end
function item:getPatchType(part)
    local patches = self:hasModData() and self:getModData()["pzre.patches"]
    if patches then return patches[BloodBodyPartType.ToIndex(part)] end
end
function item:getPatchesNumber()
    local patches = self:hasModData() and self:getModData()["pzre.patches"]
    local count = 0
    if patches then for _ in pairs(patches) do count = count + 1 end end
    return count
end
function item:getDefForPart(part, bite, bullet)
    local v = self:getVisual()
    if v and v:getHole(part) > 0 then return 0 end
    local defense = bullet and self:getBulletDefense() or bite and self:getBiteDefense() or self:getScratchDefense()
    if part == BloodBodyPartType.Neck then defense = defense * self:getNeckProtectionModifier() end
    return defense
end
)lua") != LUA_OK) lua_error(l);
            lua_pushvalue(l, -2);
            lua_call(l, 1, 0);
        }
        add("getBloodClothingType", itemProperty, static_cast<int>(Property::BloodClothing));
        add("getCanHaveHoles", itemProperty, static_cast<int>(Property::CanHaveHoles));
    }
    add("isUnwanted", itemProperty, static_cast<int>(Property::Unwanted));
    add("setUnwanted", itemProperty, static_cast<int>(Property::SetUnwanted));
    add("getCondition", itemProperty, static_cast<int>(Property::Condition));
    add("getConditionMax", itemProperty, static_cast<int>(Property::ConditionMax));
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, -1); return 1; });
    lua_setfield(l, -2, "getLvlSkillTrained");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, -1); return 1; });
    lua_setfield(l, -2, "getMaxLevelTrained");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
    lua_setfield(l, -2, "getSkillTrained");
    auto pushEmptyList = [](lua_State* state) {
        lua_getglobal(state, "ArrayList");
        if (lua_istable(state, -1)) {
            lua_getfield(state, -1, "new");
            if (lua_isfunction(state, -1) && lua_pcall(state, 0, 1, 0) == LUA_OK)
                return 1;
        }
        lua_newtable(state);
        lua_pushcfunction(state, [](lua_State* s) { lua_pushinteger(s, 0); return 1; });
        lua_setfield(state, -2, "size");
        lua_pushcfunction(state, [](lua_State* s) { lua_pushboolean(s, 1); return 1; });
        lua_setfield(state, -2, "isEmpty");
        return 1;
    };
    lua_pushcfunction(l, pushEmptyList);
    lua_setfield(l, -2, "getDetachableWeaponParts");
    lua_pushcfunction(l, pushEmptyList);
    lua_setfield(l, -2, "getAllWeaponParts");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
    lua_setfield(l, -2, "getWeaponPart");
    lua_pushcfunction(l, [](lua_State* state) {
        const auto* handle = static_cast<const Handle*>(luaL_testudata(state, 1, itemClass));
        if (!handle) return 0;
        if (lua_getfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedSlot") != LUA_TTABLE) {
            lua_pop(state, 1);
            lua_newtable(state);
            lua_pushvalue(state, -1);
            lua_setfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedSlot");
        }
        const auto slot = lua_isnumber(state, 2) ? lua_tointeger(state, 2) : -1;
        if (slot < 0) lua_pushnil(state);
        else lua_pushinteger(state, slot);
        lua_rawseti(state, -2, static_cast<lua_Integer>(handle->id));
        return 0;
    });
    lua_setfield(l, -2, "setAttachedSlot");
    lua_pushcfunction(l, [](lua_State* state) {
        const auto* handle = static_cast<const Handle*>(luaL_testudata(state, 1, itemClass));
        if (handle && lua_getfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedSlotType") == LUA_TTABLE) {
            lua_rawgeti(state, -1, static_cast<lua_Integer>(handle->id));
            return 1;
        }
        lua_pushnil(state);
        return 1;
    });
    lua_setfield(l, -2, "getAttachedSlotType");
    lua_pushcfunction(l, [](lua_State* state) {
        const auto* handle = static_cast<const Handle*>(luaL_testudata(state, 1, itemClass));
        if (!handle) return 0;
        if (lua_getfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedSlotType") != LUA_TTABLE) {
            lua_pop(state, 1);
            lua_newtable(state);
            lua_pushvalue(state, -1);
            lua_setfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedSlotType");
        }
        if (lua_isstring(state, 2)) lua_pushvalue(state, 2);
        else lua_pushnil(state);
        lua_rawseti(state, -2, static_cast<lua_Integer>(handle->id));
        return 0;
    });
    lua_setfield(l, -2, "setAttachedSlotType");
    lua_pushcfunction(l, [](lua_State* state) {
        const auto* handle = static_cast<const Handle*>(luaL_testudata(state, 1, itemClass));
        if (handle && lua_getfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel") == LUA_TTABLE) {
            lua_rawgeti(state, -1, static_cast<lua_Integer>(handle->id));
            return 1;
        }
        lua_pushnil(state);
        return 1;
    });
    lua_setfield(l, -2, "getAttachedToModel");
    lua_pushcfunction(l, [](lua_State* state) {
        const auto* handle = static_cast<const Handle*>(luaL_testudata(state, 1, itemClass));
        if (!handle) return 0;
        if (lua_getfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel") != LUA_TTABLE) {
            lua_pop(state, 1);
            lua_newtable(state);
            lua_pushvalue(state, -1);
            lua_setfield(state, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel");
        }
        if (lua_isstring(state, 2)) lua_pushvalue(state, 2);
        else lua_pushnil(state);
        lua_rawseti(state, -2, static_cast<lua_Integer>(handle->id));
        return 0;
    });
    lua_setfield(l, -2, "setAttachedToModel");
    lua_pushcfunction(l, [](lua_State* state) {
        lua_newtable(state);
        lua_pushcfunction(state, [](lua_State* s) { lua_pushnumber(s, 1.0); return 1; });
        lua_setfield(state, -2, "getR");
        lua_pushcfunction(state, [](lua_State* s) { lua_pushnumber(s, 1.0); return 1; });
        lua_setfield(state, -2, "getG");
        lua_pushcfunction(state, [](lua_State* s) { lua_pushnumber(s, 1.0); return 1; });
        lua_setfield(state, -2, "getB");
        lua_pushcfunction(state, [](lua_State* s) { lua_pushnumber(s, 1.0); return 1; });
        lua_setfield(state, -2, "getA");
        return 1;
    });
    lua_setfield(l, -2, "getColor");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
    lua_setfield(l, -2, "getExplosionTimer");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
    lua_setfield(l, -2, "getSensorRange");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
    lua_setfield(l, -2, "canBePlaced");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
    lua_setfield(l, -2, "isRemoteController");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, -1); return 1; });
    lua_setfield(l, -2, "getRemoteControlID");
    if (!fiveAcLayout()) {
        lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 0.0); return 1; });
        lua_setfield(l, -2, "getHungChange");
        lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 0.0); return 1; });
        lua_setfield(l, -2, "getBaseHunger");
    }
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
    lua_setfield(l, -2, "getCustomMenuOption");
    lua_pushcfunction(l, [](lua_State* state) {
        lua_getfield(state, 1, "getScriptItem");
        if (lua_isfunction(state, -1)) {
            lua_pushvalue(state, 1);
            if (lua_pcall(state, 1, 1, 0) == LUA_OK && !lua_isnil(state, -1)) {
                lua_getfield(state, -1, "getOpeningRecipe");
                if (lua_isfunction(state, -1)) {
                    lua_pushvalue(state, -2);
                    if (lua_pcall(state, 1, 1, 0) == LUA_OK)
                        return 1;
                }
            }
        }
        lua_pushnil(state);
        return 1;
    });
    lua_setfield(l, -2, "getOpeningRecipe");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
    lua_setfield(l, -2, "getClothingExtraSubmenu");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
    lua_setfield(l, -2, "getAmmoType");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
    lua_setfield(l, -2, "getMagazineType");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
    lua_setfield(l, -2, "getMaxAmmo");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
    lua_setfield(l, -2, "getCurrentAmmoCount");
    for (const char* falseMethod : {"isContainsClip", "isJammed", "haveChamber", "canChamberRound"}) {
        lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
        lua_setfield(l, -2, falseMethod);
    }
    for (const char* zeroMethod : {"getWetness", "getDirtyness", "getBloodlevel", "getBloodLevel"}) {
        lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 0.0); return 1; });
        lua_setfield(l, -2, zeroMethod);
    }
    lua_pushcfunction(l, [](lua_State* state) { lua_pushboolean(state, 0); return 1; });
    lua_setfield(l, -2, "isActivated");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 1.0); return 1; });
    lua_setfield(l, -2, "getUsedDelta");
    lua_pushcfunction(l, [](lua_State* state) { lua_pushnumber(state, 1.0); return 1; });
    lua_setfield(l, -2, "getCurrentUsesFloat");
    if (inventoryOperationsAvailable()) {
        add("setCondition", itemSetCondition);
        add("setConditionNoSound", itemSetCondition);
    }
    add("isBroken", itemProperty, static_cast<int>(Property::Broken));
    if (townFrameLayout() || stockInventoryTransactionsAvailable())
        add("getWorldItem", itemProperty, static_cast<int>(Property::WorldItem));
    lua_pushvalue(l, -1);
    lua_pushcclosure(l, flexibleInventoryIndex, 1);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    if (fiveAcLayout()) {
        luaL_newmetatable(l, itemSnapshotClass);
        for (const char* getter : {"getID", "getType", "getModule", "getFullType", "getName", "getDisplayName",
            "getCondition", "getModData", "getWeight", "getActualWeight", "getCalories", "getCarbohydrates",
            "getProteins", "getLipids", "getHungChange", "getBaseHunger", "isCooked", "isBurnt", "isRotten"}) {
            lua_pushstring(l, getter);
            lua_pushcclosure(l, capturedInventoryProperty, 1);
            lua_setfield(l, -2, getter);
        }
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_pushliteral(l, "InventoryItem");
        lua_setfield(l, -2, "__metatable");
        lua_pop(l, 1);

        metatable(radioDeviceClass, "DeviceData");
        add("getIsTwoWay", radioProperty, static_cast<int>(RadioProperty::TwoWay));
        add("getIsTurnedOn", radioProperty, static_cast<int>(RadioProperty::Powered));
        add("getMicIsMuted", radioProperty, static_cast<int>(RadioProperty::MicMuted));
        add("getChannel", radioProperty, static_cast<int>(RadioProperty::Channel));
        add("getTransmitRange", radioProperty, static_cast<int>(RadioProperty::Range));
        lua_pop(l, 1);
    }

    if (townFrameLayout() || stockInventoryTransactionsAvailable()) {
        metatable(worldListClass, "ArrayList");
        add("size", worldObjectList, static_cast<int>(ListOp::Size));
        add("isEmpty", worldObjectList, static_cast<int>(ListOp::Empty));
        add("get", worldObjectList, static_cast<int>(ListOp::Get));
        add("contains", worldObjectList, static_cast<int>(ListOp::Contains));
        lua_pop(l, 1);

        metatable(worldItemClass, "IsoWorldInventoryObject");
        add("getItem", worldObjectProperty, static_cast<int>(WorldProperty::Item));
        add("getSquare", worldObjectProperty, static_cast<int>(WorldProperty::Square));
        add("getWorldObjectIndex", worldObjectProperty, static_cast<int>(WorldProperty::Index));
        add("getObjectIndex", worldObjectProperty, static_cast<int>(WorldProperty::SquareIndex));
        add("getSprite", worldObjectProperty, static_cast<int>(WorldProperty::Sprite));
        add("getContainer", worldObjectProperty, static_cast<int>(WorldProperty::Container));
        add("getModData", worldObjectProperty, static_cast<int>(WorldProperty::ModData));
        add("hasModData", worldObjectProperty, static_cast<int>(WorldProperty::HasModData));
        add("getX", worldObjectProperty, static_cast<int>(WorldProperty::X));
        add("getY", worldObjectProperty, static_cast<int>(WorldProperty::Y));
        add("getZ", worldObjectProperty, static_cast<int>(WorldProperty::Z));
        add("getOffX", worldObjectProperty, static_cast<int>(WorldProperty::OffX));
        add("getOffY", worldObjectProperty, static_cast<int>(WorldProperty::OffY));
        add("getWorldPosX", worldObjectProperty, static_cast<int>(WorldProperty::WorldX));
        add("getWorldPosY", worldObjectProperty, static_cast<int>(WorldProperty::WorldY));
        // A bag on the floor is its own loot container; the stock handlers then ask it these.
        LuaGrid::exposeNonFireObjectMethods(l);
        lua_pop(l, 1);
    }

    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, translatedName, 1);
    lua_setglobal(l, "getItemNameFromFullType");
}

void LuaInventory::beginFrame(const unsigned char* gameImage, void* gameContext, int64_t playerGeneration)
{
    image = gameImage;
    context = gameContext;
    generation = playerGeneration;
    inventorySearchCache.clear();
}

void LuaInventory::pushPlayerInventory(lua_State* l) const
{
    pushHandle(l, containerClass, generation, 0);
}

uint64_t LuaInventory::playerInventoryStamp() const noexcept
{
    if (!image || !inventoryOperationsAvailable())
        return 0;
    const auto owner = playerContainer(image);
    if (!owner)
        return 0;
    const auto revision = entry<uint32_t>(image, inventoryOperations().containerRevisions, owner - 1);
    return (static_cast<uint64_t>(owner) << 32) | revision.value_or(0);
}

uint32_t LuaInventory::playerHandId(bool secondary) const noexcept
{
    return image ? nativePlayerHand(image, secondary) : 0;
}

void LuaInventory::pushPlayerHand(lua_State* l, bool secondary) const
{
    pushItemById(l, nativePlayerHand(image, secondary));
}

void LuaInventory::pushPlayerWorn(lua_State* l) const
{
    int index = 1;
    std::vector<uint32_t> seen;
    seen.reserve(32);
    for (const auto item : nativePlayerWornItems(image)) {
        if (!item)
            break;
        seen.push_back(item);
        pushItemById(l, item);
        lua_rawseti(l, -2, index++);
    }
    if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.luaWornItems") == LUA_TTABLE) {
        const auto owner = playerContainer(image);
        lua_pushnil(l);
        while (lua_next(l, -2) != 0) {
            if (lua_isinteger(l, -1)) {
                const auto id = static_cast<uint32_t>(lua_tointeger(l, -1));
                if (id && owner && entry<uint32_t>(image, layout().itemOwners, (id & 0xffffffu) - 1).value_or(0) == owner &&
                    std::find(seen.begin(), seen.end(), id) == seen.end()) {
                    seen.push_back(id);
                    pushItemById(l, id);
                    if (!lua_isnil(l, -1)) {
                        lua_rawseti(l, -5, index++);
                    } else {
                        lua_pop(l, 1);
                    }
                }
            }
            lua_pop(l, 1);
        }
    }
    lua_pop(l, 1);
}

int LuaInventory::changePlayerEquipment(lua_State* l, PlayerEquipment slot) const
{
    const int index = slot == PlayerEquipment::Worn ? 3 : 2;
    const auto id = liveItemId(l, index);
    if (!id && !lua_isnoneornil(l, index))
        return luaL_argerror(l, index, "expected an item in the active inventory");
    if (slot == PlayerEquipment::RemoveWorn) {
        const uint32_t target = id.value_or(0);
        setNativePlayerEquipment(image, context, target, slot);
        if (target && lua_getfield(l, LUA_REGISTRYINDEX, "pzre.luaWornItems") == LUA_TTABLE) {
            std::vector<std::string> removeKeys;
            lua_pushnil(l);
            while (lua_next(l, -2) != 0) {
                if (lua_isstring(l, -2) && lua_isinteger(l, -1) &&
                    static_cast<uint32_t>(lua_tointeger(l, -1)) == target) {
                    removeKeys.emplace_back(lua_tostring(l, -2));
                }
                lua_pop(l, 1);
            }
            for (const auto& k : removeKeys) {
                lua_pushlstring(l, k.data(), k.size());
                lua_pushnil(l);
                lua_rawset(l, -3);
            }
        }
        lua_pop(l, 1);
        return 0;
    }
    if (slot == PlayerEquipment::Worn) {
        std::string locKey;
        if (lua_isstring(l, 2)) {
            locKey = lua_tostring(l, 2);
        } else if (!lua_isnoneornil(l, 2)) {
            const char* s = luaL_tolstring(l, 2, nullptr);
            if (s) locKey = s;
            lua_pop(l, 1);
        }
        if (!id) {
            if (!locKey.empty() && lua_getfield(l, LUA_REGISTRYINDEX, "pzre.luaWornItems") == LUA_TTABLE) {
                lua_pushlstring(l, locKey.data(), locKey.size());
                lua_pushnil(l);
                lua_rawset(l, -3);
            }
            lua_pop(l, 1);
            return 0;
        }
        const bool nativeOk = setNativePlayerEquipment(image, context, *id, slot);
        if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.luaWornItems") != LUA_TTABLE) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            lua_setfield(l, LUA_REGISTRYINDEX, "pzre.luaWornItems");
        }
        if (!locKey.empty()) {
            lua_pushlstring(l, locKey.data(), locKey.size());
            if (nativeOk)
                lua_pushnil(l);
            else
                lua_pushinteger(l, static_cast<lua_Integer>(*id));
            lua_rawset(l, -3);
        }
        lua_pop(l, 1);
        return 0;
    }
    if (!setNativePlayerEquipment(image, context, id.value_or(0), slot))
        return luaL_error(l, "the player could not equip this item");
    return 0;
}

int LuaInventory::changePlayerAttachment(lua_State* l, bool remove) const
{
    const int index = remove ? 2 : 3;
    const auto id = liveItemId(l, index);
    if (!id)
        return luaL_argerror(l, index, "expected an item in the active inventory");
    const auto location = remove ? std::string_view{} : std::string_view(luaL_checkstring(l, 2));
    // Modded hotbar slots (e.g. Back 2 / AuthenticZ / CSR / Belt Right) may not exist in the fork's native slot array;
    // always mirror in pzre.itemAttachedToModel so getAttachedItem() and getAttachedItems() stay consistent.
    changeNativePlayerAttachment(image, context, *id, location, remove);
    if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel") != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_setfield(l, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel");
    }
    if (!remove && !location.empty()) {
        std::vector<lua_Integer> clearIds;
        lua_pushnil(l);
        while (lua_next(l, -2) != 0) {
            if (lua_isinteger(l, -2) && lua_isstring(l, -1) &&
                std::string_view(lua_tostring(l, -1)) == location &&
                static_cast<uint32_t>(lua_tointeger(l, -2)) != *id) {
                clearIds.push_back(lua_tointeger(l, -2));
            }
            lua_pop(l, 1);
        }
        for (const auto oldId : clearIds) {
            lua_pushinteger(l, oldId);
            lua_pushnil(l);
            lua_rawset(l, -3);
        }
    }
    lua_pushinteger(l, static_cast<lua_Integer>(*id));
    if (remove || location.empty())
        lua_pushnil(l);
    else
        lua_pushlstring(l, location.data(), location.size());
    lua_rawset(l, -3);
    lua_pop(l, 1);
    return 0;
}

int LuaInventory::pushPlayerAttachment(lua_State* l) const
{
    if (!lua_isstring(l, 2)) {
        lua_pushnil(l);
        return 1;
    }
    const char* location = lua_tostring(l, 2);
    if (const auto native = nativePlayerAttachment(image, context, location)) {
        pushItemById(l, native);
        return 1;
    }
    if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel") == LUA_TTABLE) {
        lua_pushnil(l);
        while (lua_next(l, -2) != 0) {
            if (lua_isinteger(l, -2) && lua_isstring(l, -1) && std::strcmp(lua_tostring(l, -1), location) == 0) {
                const auto id = static_cast<uint32_t>(lua_tointeger(l, -2));
                lua_pop(l, 3);
                pushItemById(l, id);
                return 1;
            }
            lua_pop(l, 1);
        }
    }
    lua_pop(l, 1);
    lua_pushnil(l);
    return 1;
}

int LuaInventory::pushPlayerAttachments(lua_State* l) const
{
    lua_createtable(l, 10, 0);
    int index = 0;
    std::vector<uint32_t> seen;
    seen.reserve(16);
    const auto attached = nativePlayerAttachments(image, context);
    for (size_t slot = 0; slot < attached.size(); ++slot) {
        if (!attached[slot]) continue;
        seen.push_back(attached[slot]);
        const auto location = nativeItemAttachmentText(image, context, attached[slot], static_cast<int>(slot + 1), true);
        lua_createtable(l, 0, 2);
        pushItemById(l, attached[slot]);
        lua_setfield(l, -2, "item");
        if (!location.empty()) {
            lua_pushlstring(l, location.data(), location.size());
            lua_setfield(l, -2, "location");
        }
        lua_rawseti(l, -2, ++index);
    }
    if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.itemAttachedToModel") == LUA_TTABLE) {
        const auto owner = playerContainer(image);
        lua_pushnil(l);
        while (lua_next(l, -2) != 0) {
            if (lua_isinteger(l, -2) && lua_isstring(l, -1)) {
                const auto id = static_cast<uint32_t>(lua_tointeger(l, -2));
                const char* loc = lua_tostring(l, -1);
                if (id && loc && loc[0] && owner &&
                    entry<uint32_t>(image, layout().itemOwners, (id & 0xffffffu) - 1).value_or(0) == owner &&
                    std::find(seen.begin(), seen.end(), id) == seen.end()) {
                    seen.push_back(id);
                    lua_createtable(l, 0, 2);
                    pushItemById(l, id);
                    if (!lua_isnil(l, -1)) {
                        lua_setfield(l, -2, "item");
                        lua_pushstring(l, loc);
                        lua_setfield(l, -2, "location");
                        lua_rawseti(l, -5, ++index);
                    } else {
                        lua_pop(l, 2);
                    }
                }
            }
            lua_pop(l, 1);
        }
    }
    lua_pop(l, 1);
    return 1;
}

int LuaInventory::removePlayerHeldItem(lua_State* l) const
{
    const auto item = liveItemId(l, 2);
    if (!item)
        return luaL_argerror(l, 2, "expected an item in the active inventory");
    if ((nativePlayerHand(image, false) == *item && !setNativePlayerEquipment(image, context, 0, PlayerEquipment::Primary)) ||
        (nativePlayerHand(image, true) == *item && !setNativePlayerEquipment(image, context, 0, PlayerEquipment::Secondary)))
        return luaL_error(l, "The player could not put down this item");
    lua_pushboolean(l, true);
    return 1;
}

std::vector<LuaInventory::FilledContainer> LuaInventory::takeFilledContainers(std::optional<size_t>& seen) const
{
    // world_containers (pz_item.odin Containers): kind at +0, square at +0xf0; Container_Kind.Object is 2.
    constexpr uint8_t objectKind = 2;
    std::vector<FilledContainer> filled;
    if (!image || !eightELayout())
        return filled;
    const auto kinds = read<Array>(image + familyContainers.current());
    if (!kinds || kinds->size < 0)
        return filled;
    const auto count = static_cast<size_t>(kinds->size);
    if (!seen || count < *seen) {
        seen = count;
        return filled;
    }
    for (size_t row = *seen; row < count; ++row) {
        const auto kind = entry<uint8_t>(image, familyContainers.current(), row);
        const auto square = entry<std::array<int32_t, 3>>(image, familyContainers.current() + 0xf0, row);
        if (!kind || *kind != objectKind || !square)
            continue;
        const auto id = static_cast<uint32_t>(row + 1);
        const auto type = nativeContainerType(image, id);
        if (!type.empty())
            filled.push_back({id, (*square)[0], (*square)[1], (*square)[2], std::string(type)});
    }
    seen = count;
    return filled;
}

void LuaInventory::pushContainerById(lua_State* l, uint32_t id) const
{
    if (!nativeInventoryContainer(image, id)) {
        lua_pushnil(l);
        return;
    }
    pushHandle(l, containerClass, generation, id == playerContainer(image) ? 0 : id);
}

void LuaInventory::pushCorpseInventory(lua_State* l, uint32_t id, bool female, int parent) const
{
    parent = lua_absindex(l, parent);
    pushContainerById(l, id);
    if (lua_isnil(l, -1))
        return;
    lua_pushvalue(l, parent);
    lua_setiuservalue(l, -2, 2);
    lua_pushboolean(l, female);
    lua_setiuservalue(l, -2, 3);
}

void LuaInventory::pushVehicleInventory(lua_State* l, uint32_t id, int vehicle, int part) const
{
    vehicle = lua_absindex(l, vehicle);
    part = lua_absindex(l, part);
    pushContainerById(l, id);
    if (lua_isnil(l, -1))
        return;
    lua_pushvalue(l, vehicle);
    lua_setiuservalue(l, -2, 2);
    lua_pushvalue(l, part);
    lua_setiuservalue(l, -2, 3);
}

void LuaInventory::pushItemById(lua_State* l, uint32_t id) const
{
    if (id && details(image, id))
        pushHandle(l, itemClass, generation, id);
    else
        lua_pushnil(l);
}

void LuaInventory::newDetachedItem(lua_State* l)
{
    auto* value = static_cast<Handle*>(lua_newuserdatauv(l, sizeof(Handle), 5));
    *value = {};
    luaL_setmetatable(l, "pzre.DetachedInventoryItem");
}

void LuaInventory::bindDetachedItem(lua_State* l, int index, uint32_t id) const
{
    auto* handle = static_cast<Handle*>(luaL_testudata(l, index, "pzre.DetachedInventoryItem"));
    if (!handle || lua_rawlen(l, index) != sizeof(Handle) || !id)
        return;
    const auto info = details(image, id);
    if (!info)
        return;
    // Keep the very same ModData table even if a mod retained it before AddItem.
    if (lua_getiuservalue(l, index, 3) == LUA_TTABLE)
        setObjectModData(l, inventoryItemDataKey(id, info->type), -1);
    lua_pop(l, 1);
    if (eightELayout()) {
        if (lua_getiuservalue(l, index, 4) == LUA_TNUMBER)
            nativeInventorySetCondition(image, context, id, lua_tointeger(l, -1));
        lua_pop(l, 1);
        if (lua_getiuservalue(l, index, 5) == LUA_TNUMBER &&
            !setDrainableUses(image, context, id, static_cast<uint32_t>(lua_tointeger(l, -1))))
            log("Could not transfer detached drainable uses to the inventory");
        lua_pop(l, 1);
    }
    *handle = {generation, id, 0};
    lua_pushnil(l);
    lua_setiuservalue(l, index, 1);
    luaL_getmetatable(l, itemClass);
    lua_pushvalue(l, -1);
    lua_setmetatable(l, index);
    lua_getfield(l, -1, "__bridge_instances");
    lua_pushvalue(l, index);
    lua_rawseti(l, -2, id);
    lua_pop(l, 2);
}

std::optional<uint32_t> LuaInventory::liveItemId(lua_State* l, int index) const noexcept
{
    const auto* handle = static_cast<const Handle*>(luaL_testudata(l, index, itemClass));
    if (!image || !handle || handle->generation != generation || !details(image, handle->id))
        return std::nullopt;
    return handle->id;
}

void LuaInventory::pushItemSnapshot(lua_State* l, const NativeInventoryItemSnapshot& snapshot) const
{
    lua_newuserdatauv(l, 0, 1);
    luaL_setmetatable(l, itemSnapshotClass);
    lua_createtable(l, 0, 18);
    const auto field = [l](const char* name, std::string_view value) {
        pushText(l, value);
        lua_setfield(l, -2, name);
    };
    const auto number = [l](const char* name, lua_Number value) {
        lua_pushnumber(l, value);
        lua_setfield(l, -2, name);
    };
    const auto boolean = [l](const char* name, bool value) {
        lua_pushboolean(l, value);
        lua_setfield(l, -2, name);
    };
    lua_pushinteger(l, static_cast<int32_t>(snapshot.id));
    lua_setfield(l, -2, "getID");
    const auto itemType = fullType(items, snapshot.type);
    field("getType", items.typeName(snapshot.type));
    field("getModule", items.moduleName(snapshot.type));
    field("getFullType", itemType);
    const auto name = scriptDisplayName(items, text, itemType, snapshot.displayName);
    field("getName", name);
    field("getDisplayName", name);
    if (snapshot.condition) {
        lua_pushinteger(l, *snapshot.condition);
        lua_setfield(l, -2, "getCondition");
    }
    if (snapshot.weight) {
        number("getWeight", *snapshot.weight);
        number("getActualWeight", *snapshot.weight);
    }
    if (snapshot.food) {
        constexpr const char* nutritionFields[]{"getCalories", "getCarbohydrates", "getProteins", "getLipids"};
        for (size_t index = 0; index < std::size(nutritionFields); ++index)
            number(nutritionFields[index], snapshot.food->nutrition[index]);
        number("getHungChange", snapshot.food->hunger);
        number("getBaseHunger", snapshot.food->hunger);
        boolean("isCooked", (snapshot.flags & cookedFlag) != 0);
        boolean("isBurnt", (snapshot.flags & burntFlag) != 0);
        if (snapshot.rotten)
            boolean("isRotten", *snapshot.rotten);
    }
    pushObjectModData(l, inventoryItemDataKey(snapshot.id, snapshot.type));
    lua_setfield(l, -2, "getModData");
    lua_setiuservalue(l, -2, 1);
}

void LuaInventory::pushTownContainer(lua_State* l, int x, int y, int z, uint8_t slot, uint32_t sprite, bool freezer,
    int parent, std::string_view displayType) const
{
    parent = lua_absindex(l, parent);
    auto id = nativeTownContainer(image, x, y, z, slot, freezer);
    if (!id)
        id = openTownContainer(image, context, x, y, z, slot, sprite, freezer);
    if (!id) {
        lua_pushnil(l);
        return;
    }
    pushHandle(l, containerClass, generation, id);
    if (bridgeLayout() || eightELayout()) {
        lua_pushvalue(l, parent);
        lua_setiuservalue(l, -2, 2);
        if (!displayType.empty())
            pushText(l, displayType);
        else
            lua_pushnil(l);
        lua_setiuservalue(l, -2, 3);
    }
}

int LuaInventory::pushWorldObjects(lua_State* l, int x, int y, int z) const
{
    if (lua_getiuservalue(l, 1, 1) == LUA_TUSERDATA)
        return 1;
    lua_pop(l, 1);
    auto* list = static_cast<FloorList*>(lua_newuserdatauv(l, sizeof(FloorList), 1));
    *list = {generation, {x, y, z}};
    luaL_setmetatable(l, worldListClass);
    // The list keeps its square alive while Lua holds either handle.
    lua_pushvalue(l, 1);
    lua_setiuservalue(l, -2, 1);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, 1);
    return 1;
}

float LuaInventory::floorWeight(int x, int y, int z) const noexcept
{
    const auto owner = nativeFloorContainer(image, x, y, z);
    return owner ? nativeContainerWeight(image, context, owner).value_or(0.f) : 0.f;
}

int LuaInventory::addWorldInventoryItem(lua_State* l, int x, int y, int z) const
{
    const auto offsetX = static_cast<float>(luaL_checknumber(l, 3));
    const auto offsetY = static_cast<float>(luaL_checknumber(l, 4));
    const auto offsetZ = static_cast<float>(luaL_checknumber(l, 5));
    luaL_argcheck(l, offsetX >= 0.f && offsetX <= 1.f, 3, "expected an offset within the floor tile");
    luaL_argcheck(l, offsetY >= 0.f && offsetY <= 1.f, 4, "expected an offset within the floor tile");
    luaL_argcheck(l, std::isfinite(offsetZ) && std::abs(offsetZ) <= 0.0001f, 5,
        "this native floor placement requires the tile surface");
    if (!stockInventoryTransactionsAvailable() || !image || !context || networkRole() != NetworkRole::Standalone) {
        lua_pushnil(l);
        return 1;
    }

    auto item = liveItemId(l, 2).value_or(0);
    uint32_t source = 0;
    std::optional<uint32_t> definition;
    if (item) {
        const auto info = details(image, item);
        if (!info || !nativeInventoryWritableContainer(image, info->owner) ||
            (info->owner && !nativeInventoryContains(image, info->owner, item))) {
            lua_pushnil(l);
            return 1;
        }
        source = info->owner;
    } else {
        pushItemArgument(l, 2);
        size_t length = 0;
        const auto* key = lua_tolstring(l, -1, &length);
        if (key) {
            const auto name = items.name(std::string_view(key, length));
            if (name)
                definition = nativeInventoryDefinition(image, *name);
        }
        lua_pop(l, 1);
        if (!definition) {
            lua_pushnil(l);
            return 1;
        }
    }

    const auto owner = ensureFloorContainer(image, context, {x, y, z});
    if (!owner) {
        lua_pushnil(l);
        return 1;
    }
    if (item) {
        if (!nativeInventoryMove(image, context, item, source, owner)) {
            lua_pushnil(l);
            return 1;
        }
    } else {
        item = nativeInventoryAdd(image, context, owner, *definition);
        bindDetachedItem(l, 2, item);
    }
    if (item) {
        // item_move initializes the native placement. The Lua call supplies the two horizontal offsets.
        const auto* address = itemFloorPlacement(image, item);
        const float offsets[]{offsetX, offsetY};
        if (readable(address, sizeof offsets, true))
            std::memcpy(const_cast<unsigned char*>(address), offsets, sizeof offsets);
    }
    pushItemById(l, item);
    return 1;
}

int LuaInventory::removeWorldInventoryItem(lua_State* l, int x, int y, int z, bool transmit) const
{
    const auto* object = static_cast<const Handle*>(luaL_checkudata(l, 2, worldItemClass));
    const auto index = worldObjectIndex(l, 2, x, y, z);
    if (index >= 0 && !nativeInventoryMove(image, context, object->id, object->floorOwner, 0))
        return luaL_error(l, "The native floor could not release this item");
    if (!transmit)
        return 0;
    lua_pushinteger(l, index);
    return 1;
}

int LuaInventory::transferStockItem(lua_State* l) const
{
    if (!stockInventoryTransactionsAvailable() || !image || !context || networkRole() != NetworkRole::Standalone)
        return 0;
    const auto item = liveItemId(l, 3);
    const auto row = item ? details(image, *item) : std::nullopt;
    if (!row)
        return 0;
    const auto* from = static_cast<const Handle*>(luaL_testudata(l, 4, containerClass));
    const auto* to = static_cast<const Handle*>(luaL_testudata(l, 5, containerClass));
    const bool fromFloorView = luaL_testudata(l, 4, floorViewClass) != nullptr;
    const bool toFloorView = luaL_testudata(l, 5, floorViewClass) != nullptr;
    if ((!from && !fromFloorView) || (!to && !toFloorView))
        return 0;
    if ((from && from->generation != generation) || (to && to->generation != generation))
        return luaL_error(l, "Transfer containers belong to a different world");
    const auto source = row->owner;
    if (!source || (from ? containerId(image, from->id) != source : !floorTile(image, source)) ||
        !nativeInventoryContains(image, source, *item))
        return luaL_error(l, "The source no longer contains this item");

    const auto fromContainer = nativeInventoryContainer(image, source);
    uint32_t destination = to ? containerId(image, to->id) : 0;
    const auto toContainer = nativeInventoryContainer(image, destination);
    const bool fromFloor = fromFloorView || (fromContainer && fromContainer->kind == floorKind);
    const bool toFloor = toFloorView || (toContainer && toContainer->kind == floorKind);
    const auto type = items.typeName(row->type);
    const auto itemType = items.itemType(row->type);
    if (type == "CandleLit" || type == "Lantern_HurricaneLit" || type == "CorpseMale" || type == "CorpseFemale" ||
        type == "CorpseAnimal" || itemType == "base:animal" || ((fromFloor || toFloor) && itemType == "base:radio"))
        return luaL_error(l, "This item needs its specialized native transfer before it can be moved");
    if ((fromContainer && fromContainer->kind == vehicleContainerKind) ||
        (toContainer && toContainer->kind == vehicleContainerKind))
        return luaL_error(l, "This transfer needs the native vehicle storage binding");
    if (toFloor) {
        const auto floor = grid.inventoryFloor(l, 6);
        if (!floor)
            return luaL_error(l, "The transfer has no valid floor square");
        destination = ensureFloorContainer(image, context, {(*floor)[0], (*floor)[1], (*floor)[2]});
    } else if (to && !destination && nativeInventoryWritableContainer(image, source)) {
        destination = containerForAdd(image, context, to->id);
    }
    const bool equipped = nativeItemEquipped(image, context, *item, true);
    if (!destination || !nativeInventoryMove(image, context, *item, source, destination))
        return luaL_error(l, "The native inventory could not transfer this item");
    if (equipped && !nativeItemEquipped(image, context, *item, true)) {
        lua_getglobal(l, "triggerEvent");
        lua_pushliteral(l, "OnClothingUpdated");
        lua_pushvalue(l, 2);
        lua_call(l, 2, 0);
    }
    lua_pushvalue(l, 3);
    return 1;
}

int64_t LuaInventory::worldObjectCount(int x, int y, int z) const noexcept
{
    const auto owner = image ? floorContainer(image, {x, y, z}) : 0;
    return pzre::containerItems(image, owner).value_or(Array{}).size;
}

int64_t LuaInventory::worldObjectIndex(lua_State* l, int argument, int x, int y, int z) const noexcept
{
    const auto* object = static_cast<const Handle*>(luaL_testudata(l, argument, worldItemClass));
    if (!image || !object || object->generation != generation || !object->floorOwner ||
        floorContainer(image, {x, y, z}) != object->floorOwner)
        return -1;
    const auto floorItems = pzre::containerItems(image, object->floorOwner);
    return floorItems ? itemIndex(*floorItems, object->id) : -1;
}

bool LuaInventory::pushWorldObjectAt(lua_State* l, int x, int y, int z, int64_t index) const
{
    const auto owner = image ? floorContainer(image, {x, y, z}) : 0;
    const auto floorItems = pzre::containerItems(image, owner).value_or(Array{});
    if (index < 0 || index >= floorItems.size)
        return false;
    pushWorldObject(l, image, generation, owner, floorItems, index);
    return true;
}

int LuaInventory::worldObjectList(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto& list = *static_cast<const FloorList*>(luaL_checkudata(l, 1, worldListClass));
    if (!api.image || list.generation != api.generation)
        return luaL_error(l, "The world object list belongs to a world that is no longer active");

    const uint32_t owner = floorContainer(api.image, list.tile);
    const auto items = pzre::containerItems(api.image, owner).value_or(Array{});
    switch (static_cast<ListOp>(lua_tointeger(l, lua_upvalueindex(2)))) {
        case ListOp::Size:
            lua_pushinteger(l, items.size);
            break;
        case ListOp::Empty:
            lua_pushboolean(l, items.size == 0);
            break;
        case ListOp::Get: {
            const auto index = luaL_checkinteger(l, 2);
            if (index < 0 || index >= items.size)
                return luaL_argerror(l, 2, "list index out of bounds");
            pushWorldObject(l, api.image, api.generation, owner, items, index);
            break;
        }
        case ListOp::Contains: {
            const auto* object = static_cast<const Handle*>(luaL_testudata(l, 2, worldItemClass));
            lua_pushboolean(l, object && object->generation == api.generation && object->floorOwner == owner &&
                itemIndex(items, object->id) >= 0);
            break;
        }
    }
    return 1;
}

int LuaInventory::worldObjectProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (!api.image)
        return luaL_error(l, "The world object belongs to a world that is no longer active");
    const auto object = checked(l, worldItemClass, api.image, api.generation);
    const auto item = details(api.image, object.id);
    const auto property = static_cast<WorldProperty>(lua_tointeger(l, lua_upvalueindex(2)));
    if (property == WorldProperty::Item && item) {
        pushHandle(l, itemClass, api.generation, object.id);
        return 1;
    }
    const auto tile = item && item->owner == object.floorOwner ? floorTile(api.image, object.floorOwner) : std::nullopt;
    if (property == WorldProperty::Index || property == WorldProperty::SquareIndex) {
        const auto items = tile ? pzre::containerItems(api.image, object.floorOwner) : std::nullopt;
        auto index = items ? itemIndex(*items, object.id) : -1;
        if (tile && index >= 0 && property == WorldProperty::SquareIndex)
            index += static_cast<int64_t>(api.grid.tileSprites(tile->x, tile->y, tile->z).size());
        lua_pushinteger(l, index);
    } else if (property == WorldProperty::HasModData) {
        bool present = false;
        if (tile) {
            peekObjectModData(l, "world-item:" + std::to_string(object.id) + ":" + std::to_string(object.floorOwner));
            present = modDataTableHasEntries(l, -1);
            lua_pop(l, 1);
        }
        lua_pushboolean(l, present);
    } else if (!tile || property == WorldProperty::Sprite || property == WorldProperty::Container) {
        lua_pushnil(l);
    } else if (property == WorldProperty::ModData) {
        pushObjectModData(l, "world-item:" + std::to_string(object.id) + ":" + std::to_string(object.floorOwner));
    } else if (property == WorldProperty::Square) {
        api.grid.pushKnownSquare(l, tile->x, tile->y, tile->z);
    } else if (property == WorldProperty::X || property == WorldProperty::Y || property == WorldProperty::Z) {
        const int position[] = {tile->x, tile->y, tile->z};
        lua_pushinteger(l, position[static_cast<int>(property) - static_cast<int>(WorldProperty::X)]);
    } else {
        const bool x = property == WorldProperty::OffX || property == WorldProperty::WorldX;
        const size_t field = x ? 0 : sizeof(float);
        const auto offset = entry<float>(api.image, townAddresses().floorItemOffsets, (object.id & itemSlotMask) - 1, 12, field);
        if (!offset)
            return luaL_error(l, "Native world item position is unavailable");
        lua_pushnumber(l, property == WorldProperty::WorldX || property == WorldProperty::WorldY
            ? (x ? tile->x : tile->y) + static_cast<double>(*offset) : *offset);
    }
    return 1;
}

bool LuaInventory::isContainerItem(lua_State* l, int index) const noexcept
{
    const auto* item = static_cast<const Handle*>(luaL_testudata(l, index, itemClass));
    if (!item || item->generation != generation)
        return false;
    const auto row = details(image, item->id);
    return row && row->contents != 0;
}

std::string_view LuaInventory::itemKind(lua_State* l, int index) const noexcept
{
    const auto* item = static_cast<const Handle*>(luaL_testudata(l, index, itemClass));
    if (!item || item->generation != generation)
        return {};
    const auto row = details(image, item->id);
    return row ? items.itemType(row->type) : std::string_view{};
}

bool LuaInventory::playerItemEquipped(lua_State* l, int index) const noexcept
{
    const auto* item = static_cast<const Handle*>(luaL_testudata(l, index, itemClass));
    return item && item->generation == generation && nativeItemEquipped(image, context, item->id, true);
}

bool LuaInventory::playerItemAttached(lua_State* l, int index) const
{
    const auto* item = static_cast<const Handle*>(luaL_testudata(l, index, itemClass));
    if (!item || item->generation != generation || !item->id) return false;
    const auto slots = nativePlayerAttachments(image, context);
    return std::find(slots.begin(), slots.end(), item->id) != slots.end();
}

int LuaInventory::containerItems(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto inventory = checked(l, containerClass, api.image, api.generation);
    pushHandle(l, listClass, api.generation, inventory.id);
    return 1;
}

int LuaInventory::containerEmpty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto inventory = checked(l, containerClass, api.image, api.generation);
    const auto data = pzre::containerItems(api.image, containerId(api.image, inventory.id));
    if (!data)
        return luaL_error(l, "Native inventory is unavailable");
    lua_pushboolean(l, data->size == 0);
    return 1;
}

int LuaInventory::containerEmptyOrUnwanted(lua_State* l)
{
    const int arguments = lua_gettop(l);
    lua_getfield(l, 1, "getItems");
    lua_pushvalue(l, 1);
    lua_call(l, 1, 1);
    const int list = lua_gettop(l);
    if (!lua_isnil(l, list)) {
        lua_getfield(l, list, "size");
        lua_pushvalue(l, list);
        lua_call(l, 1, 1);
        const auto size = lua_tointeger(l, -1);
        lua_pop(l, 1);
        lua_getfield(l, list, "get");
        const int get = lua_gettop(l);
        for (lua_Integer i = 0; i < size; ++i) {
            lua_pushvalue(l, get);
            lua_pushvalue(l, list);
            lua_pushinteger(l, i);
            lua_call(l, 2, 1);
            if (lua_isnil(l, -1)) {
                lua_pop(l, 1);
                continue;
            }
            lua_getfield(l, -1, "isUnwanted");
            lua_pushvalue(l, -2);
            if (arguments >= 2)
                lua_pushvalue(l, 2);
            else
                lua_pushnil(l);
            lua_call(l, 2, 1);
            const bool unwanted = lua_toboolean(l, -1) != 0;
            lua_pop(l, 2);
            if (!unwanted) {
                lua_pushboolean(l, false);
                return 1;
            }
        }
    }
    lua_pushboolean(l, true);
    return 1;
}

int LuaInventory::containerLockedToCharacter(lua_State* l)
{
    lua_settop(l, 2);
    lua_getfield(l, 1, "getParent");
    lua_pushvalue(l, 1);
    lua_call(l, 1, 1);
    const int parent = lua_gettop(l);
    lua_getglobal(l, "instanceof");
    lua_pushvalue(l, parent);
    lua_pushliteral(l, "IsoThumpable");
    lua_call(l, 2, 1);
    if (!lua_toboolean(l, -1))
        return 1;
    lua_getfield(l, parent, "isLockedToCharacter");
    lua_pushvalue(l, parent);
    lua_pushvalue(l, 2);
    lua_call(l, 2, 1);
    return 1;
}

int LuaInventory::containerWeight(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto inventory = checked(l, containerClass, api.image, api.generation);
    if (!api.image) {
        lua_pushnumber(l, 0);
        return 1;
    }
    const uint32_t id = containerId(api.image, inventory.id);
    const auto weight = nativeContainerWeight(api.image, api.context, id);
    if (!weight)
        return luaL_error(l, "Native inventory is unavailable");
    lua_pushnumber(l, *weight);
    return 1;
}

int LuaInventory::containerCapacity(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto inventory = checked(l, containerClass, api.image, api.generation);
    if (!api.image) {
        lua_pushinteger(l, 0);
        return 1;
    }
    const auto available = nativeContainerCapacity(api.image, api.context, inventory.id);
    if (!available)
        return luaL_error(l, "Native inventory capacity is unavailable");
    lua_pushinteger(l, static_cast<lua_Integer>(*available));
    return 1;
}

int LuaInventory::containerContainingItem(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto owner = checked(l, containerClass, api.image, api.generation);
    const auto container = nativeInventoryContainer(api.image, containerId(api.image, owner.id));
    api.pushItemById(l, container ? container->containingItem : 0);
    return 1;
}

int LuaInventory::containerHasRoomFor(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto handle = checked(l, containerClass, api.image, api.generation);
    const auto owner = containerId(api.image, handle.id);
    const int argument = lua_gettop(l) == 2 ? 2 : 3;
    std::optional<float> weight;
    if (lua_type(l, argument) == LUA_TNUMBER) {
        weight = static_cast<float>(lua_tonumber(l, argument));
    } else if (const auto item = api.liveItemId(l, argument)) {
        const auto info = details(api.image, *item);
        if (info && nativeInventoryWritableContainer(api.image, owner, info->contents))
            weight = info->owner == owner ? std::optional<float>(0.f) : nativeItemWeight(api.image, api.context, *item);
    }
    const auto capacity = nativeContainerCapacity(api.image, api.context, owner);
    const auto used = nativeContainerWeight(api.image, api.context, owner);
    lua_pushboolean(l, capacity && used && weight && std::isfinite(*weight) && *weight >= 0.f &&
        correctedContainerWeight(*used) + *weight <= *capacity);
    return 1;
}

int LuaInventory::containerCanRemove(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto live = api.liveItemId(l, 2);
    const auto item = live ? details(api.image, *live) : std::nullopt;
    if (luaL_testudata(l, 1, floorViewClass)) {
        lua_pushboolean(l, item && floorTile(api.image, item->owner) && nativeInventoryContains(api.image, item->owner, *live));
        return 1;
    }
    const auto handle = checked(l, containerClass, api.image, api.generation);
    const auto owner = containerId(api.image, handle.id);
    lua_pushboolean(l, item && owner && item->owner == owner && nativeInventoryWritableContainer(api.image, owner) &&
        nativeInventoryContains(api.image, owner, *live));
    return 1;
}

int LuaInventory::containerOutermost(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto handle = checked(l, containerClass, api.image, api.generation);
    const auto initial = containerId(api.image, handle.id);
    auto owner = initial;
    for (int depth = 0; depth < 16; ++depth) {
        const auto container = nativeInventoryContainer(api.image, owner);
        const auto item = container ? details(api.image, container->containingItem) : std::nullopt;
        if (!item || !item->owner || item->owner == initial || floorTile(api.image, item->owner) ||
            !nativeInventoryContainer(api.image, item->owner))
            break;
        owner = item->owner;
    }
    if (owner == initial)
        lua_pushvalue(l, 1);
    else
        api.pushContainerById(l, owner);
    return 1;
}

int LuaInventory::containerInCharacterInventory(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (luaL_testudata(l, 1, floorViewClass)) {
        lua_pushboolean(l, false);
        return 1;
    }
    const auto handle = checked(l, containerClass, api.image, api.generation);
    api.grid.pushLocalPlayer(l);
    if (!lua_isnil(l, -1) && lua_rawequal(l, 2, -1)) {
        const auto player = playerContainer(api.image);
        auto owner = containerId(api.image, handle.id);
        for (int depth = 0; owner && depth < 16; ++depth) {
            if (owner == player) {
                lua_pushboolean(l, true);
                return 1;
            }
            const auto container = nativeInventoryContainer(api.image, owner);
            const auto bag = container ? details(api.image, container->containingItem) : std::nullopt;
            owner = bag ? bag->owner : 0;
        }
    }
    lua_pushboolean(l, false);
    return 1;
}

int LuaInventory::containerContainsHolder(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (luaL_testudata(l, 1, floorViewClass)) {
        lua_pushboolean(l, false);
        return 1;
    }
    const auto handle = checked(l, containerClass, api.image, api.generation);
    auto owner = containerId(api.image, handle.id);
    const auto requested = lua_tointeger(l, lua_upvalueindex(2)) ? luaL_checkinteger(l, 2) :
        static_cast<lua_Integer>(api.liveItemId(l, 2).value_or(0));
    for (int depth = 0; requested && owner && depth < 16; ++depth) {
        const auto container = nativeInventoryContainer(api.image, owner);
        if (!container || !container->containingItem)
            break;
        if (container->containingItem == requested) {
            lua_pushboolean(l, true);
            return 1;
        }
        const auto bag = details(api.image, container->containingItem);
        owner = bag ? bag->owner : 0;
    }
    lua_pushboolean(l, false);
    return 1;
}

int LuaInventory::containerDrawDirty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto handle = checked(l, containerClass, api.image, api.generation);
    const auto owner = containerId(api.image, handle.id);
    // The fork increments this counter whenever its inventory code touches the container.
    const auto revision = owner ? entry<uint32_t>(api.image, inventoryOperations().containerRevisions, owner - 1)
                                : std::optional<uint32_t>(0);
    const auto stamp = static_cast<lua_Integer>((static_cast<uint64_t>(owner) << 32) | revision.value_or(0));
    if (lua_tointeger(l, lua_upvalueindex(2)) != 0) {
        if (revision && !lua_toboolean(l, 2))
            lua_pushinteger(l, stamp);
        else
            lua_pushnil(l);
        lua_setiuservalue(l, 1, 1);
        return 0;
    }
    lua_getiuservalue(l, 1, 1);
    lua_pushboolean(l, !revision || !lua_isinteger(l, -1) || lua_tointeger(l, -1) != stamp);
    return 1;
}

int LuaInventory::containerProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto handle = checked(l, containerClass, api.image, api.generation);
    uint32_t id = 0;
    std::optional<NativeInventoryContainer> container;
    {
        // Share region checks across the container reads. The scope ends
        // before the switch below, which makes Lua calls.
        const ReadableScope reads;
        id = containerId(api.image, handle.id);
        container = nativeInventoryContainer(api.image, id);
    }
    // container was resolved with id under the scope above.
    const auto kind = handle.id ? (container ? container->kind : UINT8_MAX) : playerContainerKind;
    const auto property = static_cast<ContainerProperty>(lua_tointeger(l, lua_upvalueindex(2)));
    switch (property) {
    case ContainerProperty::DisplayType:
        if (kind == townContainerKind && lua_getiuservalue(l, 1, 3) == LUA_TSTRING)
            return 1;
        if (container && kind == bagContainerKind) {
            if (const auto item = details(api.image, container->containingItem)) {
                pushText(l, scriptDisplayName(api.items, api.text, fullType(api.items, item->type), item->displayName));
                return 1;
            }
        }
        [[fallthrough]];
    case ContainerProperty::Type:
        if (kind == corpseContainerKind && lua_getiuservalue(l, 1, 3) == LUA_TBOOLEAN)
            lua_pushstring(l, lua_toboolean(l, -1) ? "inventoryfemale" : "inventorymale");
        else if (kind == townContainerKind || kind == vehicleContainerKind)
            pushText(l, nativeContainerType(api.image, id));
        else if (kind == floorKind)
            lua_pushliteral(l, "floor");
        else if (kind == playerContainerKind)
            lua_pushliteral(l, "inventory");
        else
            lua_pushnil(l);
        break;
    case ContainerProperty::Parent:
        if (kind == corpseContainerKind || kind == townContainerKind || kind == vehicleContainerKind)
            lua_getiuservalue(l, 1, 2);
        else if (kind == playerContainerKind)
            api.grid.pushLocalPlayer(l);
        else
            lua_pushnil(l);
        break;
    case ContainerProperty::Square:
        if (container && (kind == corpseContainerKind || kind == floorKind || kind == townContainerKind))
            api.grid.pushSquare(l, container->x, container->y, container->z);
        else if (kind == vehicleContainerKind && lua_getiuservalue(l, 1, 2) == LUA_TUSERDATA) {
            lua_getfield(l, -1, "getSquare");
            lua_pushvalue(l, -2);
            lua_call(l, 1, 1);
        }
        else
            lua_pushnil(l);
        break;
    case ContainerProperty::Explored:
        lua_pushboolean(l, container.has_value() || kind == playerContainerKind);
        break;
    case ContainerProperty::VehiclePart:
        if (kind == vehicleContainerKind)
            lua_getiuservalue(l, 1, 3);
        else
            lua_pushnil(l);
        break;
    case ContainerProperty::VehicleSeat:
    case ContainerProperty::VehicleSeatOccupied: {
        bool result = false;
        if (kind == vehicleContainerKind && lua_getiuservalue(l, 1, 3) == LUA_TUSERDATA) {
            lua_getfield(l, -1, "getContainerSeatNumber");
            lua_pushvalue(l, -2);
            lua_call(l, 1, 1);
            int hasSeat = 0;
            const auto seat = lua_tointegerx(l, -1, &hasSeat);
            result = hasSeat && seat >= 0;
            if (result && property == ContainerProperty::VehicleSeatOccupied) {
                result = false;
                if (lua_getiuservalue(l, 1, 2) == LUA_TUSERDATA) {
                    lua_getfield(l, -1, "getCharacter");
                    lua_pushvalue(l, -2);
                    lua_pushinteger(l, seat);
                    lua_call(l, 2, 1);
                    result = !lua_isnil(l, -1);
                }
            }
        }
        lua_pushboolean(l, result);
        break;
    }
    }
    return 1;
}

int LuaInventory::containerSetCapacity(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto container = checked(l, containerClass, api.image, api.generation);
    const auto capacity = luaL_checkinteger(l, 2);
    if (!nativeInventorySetCapacity(api.image, api.context, container.id, capacity))
        return luaL_error(l, "The native container could not accept this capacity");
    return 0;
}

int LuaInventory::containerAddItem(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto container = checked(l, containerClass, api.image, api.generation);
    if (const auto* handle = static_cast<const Handle*>(luaL_testudata(l, 2, itemClass))) {
        const auto item = handle->generation == api.generation ? details(api.image, handle->id) : std::nullopt;
        const auto owner = item && nativeInventoryWritableContainer(api.image, item->owner) &&
            (!item->owner || nativeInventoryContains(api.image, item->owner, handle->id)) ?
            containerForAdd(api.image, api.context, container.id) : 0;
        if (owner && nativeInventoryMove(api.image, api.context, handle->id, item->owner, owner))
            lua_pushvalue(l, 2);
        else
            lua_pushnil(l);
        return 1;
    }
    pushItemArgument(l, 2);
    size_t length = 0;
    const char* name = luaL_checklstring(l, -1, &length);
    const auto type = api.items.name(std::string_view(name, length));
    const auto definition = type ? nativeInventoryDefinition(api.image, *type) : std::nullopt;
    const auto owner = definition ? containerForAdd(api.image, api.context, container.id) : 0;
    const auto item = definition ? nativeInventoryAdd(api.image, api.context, owner, *definition) : 0;
    api.bindDetachedItem(l, 2, item);
    api.pushItemById(l, item);
    return 1;
}

int LuaInventory::containerAddItems(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto container = checked(l, containerClass, api.image, api.generation);
    pushItemArgument(l, 2);
    size_t length = 0;
    const char* name = luaL_checklstring(l, -1, &length);
    const int count = static_cast<int>(std::clamp<lua_Integer>(luaL_optinteger(l, 3, 1), 0, 1000));
    const auto type = api.items.name(std::string_view(name, length));
    const auto definition = type ? nativeInventoryDefinition(api.image, *type) : std::nullopt;
    const auto owner = definition ? containerForAdd(api.image, api.context, container.id) : 0;
    pushArrayList(l);
    if (definition && owner) {
        for (int i = 0; i < count; ++i) {
            const auto item = nativeInventoryAdd(api.image, api.context, owner, *definition);
            if (!item) break;
            api.pushItemById(l, item);
            if (!lua_isnil(l, -1))
                appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        }
    }
    return 1;
}

int LuaInventory::containerRemoveItem(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto container = checked(l, containerClass, api.image, api.generation);
    const auto* handle = static_cast<const Handle*>(luaL_checkudata(l, 2, itemClass));
    const auto owner = containerId(api.image, container.id);
    if (owner && handle->generation == api.generation && nativeInventoryContains(api.image, owner, handle->id) &&
        !nativeInventoryMove(api.image, api.context, handle->id, owner, 0))
        return luaL_error(l, "The native container could not release this item");
    return 0;
}

int LuaInventory::newFloorContainer(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const std::string_view type = luaL_checkstring(l, 1);
    if (type != "floor")
        return luaL_argerror(l, 1, "the native bridge supports the floor view constructor");

    const int arguments = lua_gettop(l);
    *static_cast<FloorView*>(lua_newuserdatauv(l, sizeof(FloorView), 3)) = {api.generation};
    const int view = lua_gettop(l);
    luaL_setmetatable(l, floorViewClass);
    pushArrayList(l);
    lua_setiuservalue(l, view, 1);
    for (int slot = 2; slot <= std::min(3, arguments); ++slot) {
        lua_pushvalue(l, slot);
        lua_setiuservalue(l, view, slot);
    }
    return 1;
}

int LuaInventory::floorContainerMethod(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    auto& view = *static_cast<FloorView*>(luaL_checkudata(l, 1, floorViewClass));
    const auto method = static_cast<FloorViewMethod>(lua_tointeger(l, lua_upvalueindex(2)));
    const bool hasResult = !lua_isnoneornil(l, 3);
    if (lua_gettop(l) < 2)
        lua_settop(l, 2);
    lua_getiuservalue(l, 1, 1);
    const int list = lua_gettop(l);
    const auto clear = [&] {
        lua_getfield(l, list, "clear");
        lua_pushvalue(l, list);
        lua_call(l, 1, 0);
    };
    if (view.generation != api.generation) {
        clear();
        view.generation = api.generation;
        view.drawDirty = true;
    }

    switch (method) {
    case FloorViewMethod::Items:
        return 1;
    case FloorViewMethod::Add: {
        const auto* item = static_cast<const Handle*>(luaL_testudata(l, 2, itemClass));
        const auto row = item && item->generation == api.generation ? details(api.image, item->id) : std::nullopt;
        if (!row || !floorTile(api.image, row->owner)) {
            lua_pushnil(l);
            return 1;
        }
        lua_getfield(l, list, "contains");
        lua_pushvalue(l, list);
        lua_pushvalue(l, 2);
        lua_call(l, 2, 1);
        if (!lua_toboolean(l, -1))
            appendArrayList(l, list, 2);
        lua_pushvalue(l, 2);
        return 1;
    }
    case FloorViewMethod::Clear:
        clear();
        return 0;
    case FloorViewMethod::Empty:
        lua_pushboolean(l, arrayListSize(l, list) == 0);
        return 1;
    case FloorViewMethod::Contains:
        lua_getfield(l, list, "contains");
        lua_pushvalue(l, list);
        lua_pushvalue(l, 2);
        lua_call(l, 2, 1);
        return 1;
    case FloorViewMethod::Capacity:
        lua_pushinteger(l, view.capacity);
        return 1;
    case FloorViewMethod::SetCapacity:
        view.capacity = luaL_checkinteger(l, 2);
        return 0;
    case FloorViewMethod::Category:
    case FloorViewMethod::TypeItems:
    case FloorViewMethod::RecursiveTypeItems:
    case FloorViewMethod::Weight: {
        const bool byCategory = method == FloorViewMethod::Category;
        const bool byType = method == FloorViewMethod::TypeItems || method == FloorViewMethod::RecursiveTypeItems;
        const std::string_view filter = byCategory || byType ? luaL_checkstring(l, 2) : "";
        if (byCategory || byType) {
            if (hasResult) {
                luaL_argcheck(l, isArrayList(l, 3), 3, "expected an ArrayList result");
                lua_pushvalue(l, 3);
            } else
                pushArrayList(l);
        }
        const int result = lua_gettop(l);
        const auto count = arrayListSize(l, list);
        lua_getfield(l, list, "get");
        const int get = lua_gettop(l);
        double weight = 0;
        std::vector<uint32_t> bagContents;
        for (size_t i = 0; i < count; ++i) {
            lua_pushvalue(l, get);
            lua_pushvalue(l, list);
            lua_pushinteger(l, static_cast<lua_Integer>(i));
            lua_call(l, 2, 1);
            const auto* item = static_cast<const Handle*>(luaL_testudata(l, -1, itemClass));
            const auto row = item && item->generation == api.generation ? details(api.image, item->id) : std::nullopt;
            if (row && floorTile(api.image, row->owner)) {
                if (method == FloorViewMethod::RecursiveTypeItems && row->contents != 0)
                    bagContents.push_back(row->contents);
                if (!byCategory && !byType)
                    weight += nativeItemWeight(api.image, api.context, item->id).value_or(0.f);
                else if (byCategory ? api.items.category(row->type) == filter : matchesItemType(api.items, row->type, filter))
                    appendArrayList(l, result, -1);
            }
            lua_pop(l, 1);
        }
        if (!bagContents.empty()) {
            std::unordered_set<uint32_t> visited;
            const auto appendMatchingType = [&](uint32_t id, const Details& detail) {
                if (matchesItemType(api.items, detail.type, filter)) {
                    pushHandle(l, itemClass, api.generation, id);
                    appendArrayList(l, result, -1);
                    lua_pop(l, 1);
                }
            };
            for (const auto owner : bagContents)
                collectNativeItems(api.image, owner, true, visited, 0, appendMatchingType);
        }
        if (byCategory || byType)
            lua_pushvalue(l, result);
        else
            lua_pushnumber(l, weight);
        return 1;
    }
    case FloorViewMethod::Explored:
        lua_pushboolean(l, view.explored);
        return 1;
    case FloorViewMethod::SetExplored:
        view.explored = lua_toboolean(l, 2) != 0;
        return 0;
    case FloorViewMethod::DrawDirty:
        lua_pushboolean(l, view.drawDirty || view.drawnRevision != arrayListContentRevision(l, list));
        return 1;
    case FloorViewMethod::SetDrawDirty:
        view.drawDirty = lua_toboolean(l, 2) != 0;
        view.drawnRevision = arrayListContentRevision(l, list);
        return 0;
    case FloorViewMethod::Type:
        lua_pushliteral(l, "floor");
        return 1;
    case FloorViewMethod::Square:
    case FloorViewMethod::Parent:
        lua_getiuservalue(l, 1, method == FloorViewMethod::Square ? 2 : 3);
        return 1;
    case FloorViewMethod::NoOwner:
        lua_pushnil(l);
        return 1;
    case FloorViewMethod::NotSeat:
        lua_pushboolean(l, false);
        return 1;
    case FloorViewMethod::Outermost:
        lua_pushvalue(l, 1);
        return 1;
    case FloorViewMethod::UnscheduleItems:
        // The native floor owns item updates. A loot view only holds references.
        return 0;
    }
    return 0;
}

int LuaInventory::listQuery(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto list = checked(l, listClass, api.image, api.generation);
    const auto data = pzre::containerItems(api.image, containerId(api.image, list.id));
    if (!data)
        return luaL_error(l, "Native inventory is unavailable");
    switch (static_cast<ListOp>(lua_tointeger(l, lua_upvalueindex(2)))) {
        case ListOp::Size:
            lua_pushinteger(l, data->size);
            break;
        case ListOp::Empty:
            lua_pushboolean(l, data->size == 0);
            break;
        case ListOp::Get: {
            const auto index = luaL_checkinteger(l, 2);
            if (index < 0 || index >= data->size)
                return luaL_argerror(l, 2, "list index out of bounds");
            uint32_t id = 0;
            // containerItems validated the full native list before this indexed read.
            bool live = false;
            {
                const ReadableScope reads;
                std::memcpy(&id, data->data + index * sizeof id, sizeof id);
                live = !liveItemType(api.image, id, api.items).empty();
            }
            if (live)
            // live was resolved under the scope above.
                pushHandle(l, itemClass, api.generation, id);
            else
                lua_pushnil(l);
            break;
        }
        case ListOp::Contains: {
            const auto* target = static_cast<const Handle*>(luaL_testudata(l, 2, itemClass));
            lua_pushboolean(l, target && target->generation == api.generation && itemIndex(*data, target->id) >= 0);
            break;
        }
    }
    return 1;
}

int LuaInventory::containerHasItems(lua_State* l)
{
    auto& api = *static_cast<LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto* floor = static_cast<const FloorView*>(luaL_testudata(l, 1, floorViewClass));
    const auto owner = floor ? 0u : containerId(api.image, checked(l, containerClass, api.image, api.generation).id);
    const auto filter = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    const bool byTag = (filter & FilterTag) != 0;
    const bool recursive = (filter & IncludeBags) != 0;
    size_t length = 0;
    const char* type = byTag ? nullptr : luaL_checklstring(l, 2, &length);
    const auto requested = byTag ? checkItemTag(l, 2) : std::string_view(type, length);
    const auto matches = [&](std::string_view candidate) {
        return byTag ? api.items.hasTag(candidate, requested) : matchesContainerType(api.items, candidate, requested);
    };
    const auto children = [&](uint32_t id) {
        return entry<uint32_t>(api.image, layout().itemContents, (id & itemSlotMask) - 1).value_or(0);
    };
    // The 8e standalone container version tracks same-frame item mutations.
    // Nested searches validate each visited bag's own version.
    const bool canCache = api.image && eightELayout() && de755NetworkRole(api.image) == NetworkRole::Standalone;
    std::vector<uint32_t> visited;
    const auto visit = [&](auto&& search, uint32_t container, unsigned depth) -> bool {
        if (!container || depth > 64)
            return false;
        if (recursive) {
            if (std::find(visited.begin(), visited.end(), container) != visited.end())
                return false;
            visited.push_back(container);
        }

        // Share region checks across this container's item reads. This path
        // makes no Lua calls, so a Lua error cannot skip the scope destructor.
        const ReadableScope reads;
        const auto revision = canCache ? entry<uint32_t>(api.image, inventoryOperations().containerRevisions,
            container - 1) : std::nullopt;
        const auto searchBags = [&](const SearchContents& contents) {
            return recursive && std::any_of(contents.bags.begin(), contents.bags.end(),
                [&](uint32_t bag) { return search(search, bag, depth + 1); });
        };
        if (revision) {
            const auto cached = api.inventorySearchCache.find(container);
            if (cached != api.inventorySearchCache.end() && cached->second.revision == *revision) {
                const auto& contents = cached->second;
                return std::any_of(contents.types.begin(), contents.types.end(), matches) || searchBags(contents);
            }
        }

        const auto entries = pzre::containerItems(api.image, container);
        if (!entries)
            return false;
        SearchContents contents;
        const bool saveContents = revision && api.inventorySearchCache.size() < 128;
        bool found = false;
        for (int64_t index = 0; index < entries->size; ++index) {
            uint32_t id = 0;
            std::memcpy(&id, entries->data + index * sizeof id, sizeof id);
            const auto name = liveItemType(api.image, id, api.items);
            if (name.empty())
                continue;
            found = found || matches(name);
            if (!saveContents && found)
                return true;
            if (saveContents && std::find(contents.types.begin(), contents.types.end(), name) == contents.types.end())
                contents.types.emplace_back(name);
            if (recursive || saveContents) {
                const auto bag = children(id);
                if (bag)
                    contents.bags.push_back(bag);
            }
        }
        if (saveContents) {
            contents.revision = *revision;
            const auto result = api.inventorySearchCache.insert_or_assign(container, std::move(contents));
            return found || searchBags(result.first->second);
        }
        return found || searchBags(contents);
    };

    bool found = false;
    if (!floor) {
        found = visit(visit, owner, 0);
    } else if (api.image && floor->generation == api.generation) {
        lua_getiuservalue(l, 1, 1);
        const int list = lua_gettop(l);
        const auto count = arrayListSize(l, list);
        lua_getfield(l, list, "get");
        const int get = lua_gettop(l);
        for (size_t index = 0; !found && index < count; ++index) {
            lua_pushvalue(l, get);
            lua_pushvalue(l, list);
            lua_pushinteger(l, static_cast<lua_Integer>(index));
            lua_call(l, 2, 1);
            const auto* item = static_cast<const Handle*>(luaL_testudata(l, -1, itemClass));
            if (item && item->generation == api.generation) {
                const auto name = liveItemType(api.image, item->id, api.items);
                found = !name.empty() && (matches(name) || (recursive && visit(visit, children(item->id), 0)));
            }
            lua_pop(l, 1);
        }
    }
    lua_pushboolean(l, found);
    return 1;
}

int LuaInventory::containerSelect(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto inventory = checked(l, containerClass, api.image, api.generation);
    const auto operation = static_cast<Selection>(lua_tointeger(l, lua_upvalueindex(2)));
    const bool contains = operation == Selection::Contains || operation == Selection::ContainsRecursive;
    const bool byId = operation == Selection::Id || operation == Selection::IdRecursive || operation == Selection::ContainsId;
    const auto requestedId = byId ? luaL_checkinteger(l, 2) : 0;
    if (contains && luaL_testudata(l, 2, "pzre.DetachedInventoryItem")) {
        lua_pushboolean(l, 0);
        return 1;
    }
    const auto* item = contains
        ? static_cast<const Handle*>(luaL_testudata(l, 2, itemClass)) : nullptr;
    const bool byTag = operation >= Selection::FirstTag;
    const bool eval = operation == Selection::TagEval || operation == Selection::TagEvalRecursive;
    if (eval)
        luaL_checktype(l, 3, LUA_TFUNCTION);
    std::string_view requested;
    if (byTag) {
        requested = checkItemTag(l, 2);
    } else if (!item && !byId) {
        size_t length = 0;
        const char* type = luaL_checklstring(l, 2, &length);
        requested = {type, length};
    }
    const auto dot = requested.rfind('.');
    const bool qualified = dot != std::string_view::npos;
    const bool recurse = byTag ? operation == Selection::FirstTagRecursive || operation == Selection::TagEvalRecursive
        : operation == Selection::ContainsRecursive || operation == Selection::IdRecursive ||
          operation == Selection::FirstRecursive || lua_toboolean(l, 3) != 0;
    const bool first = byTag || byId || operation == Selection::First || operation == Selection::FirstRecursive || contains;
    std::vector<uint32_t> matches;
    std::unordered_set<uint32_t> visited;
    const auto collect = [&](auto&& visit, uint32_t container, unsigned depth) -> bool {
        if (depth > 64 || !visited.insert(container).second)
            return false;
        const auto entries = pzre::containerItems(api.image, container);
        if (!entries || !entries->size)
            return false;
        const auto* ids = reinterpret_cast<const uint32_t*>(entries->data);
        for (int64_t i = 0; i < entries->size; ++i) {
            const auto row = details(api.image, ids[i]);
            if (!row)
                continue;
            bool same = item ? item->generation == api.generation && item->id == ids[i]
                : byId ? requestedId == static_cast<int32_t>(ids[i])
                : byTag ? api.items.hasTag(row->type, requested)
                : qualified ? api.items.typeName(row->type) == requested.substr(dot + 1) &&
                    api.items.moduleName(row->type) == requested.substr(0, dot)
                : api.items.typeName(row->type) == requested;
            if (same && eval) {
                lua_pushvalue(l, 3);
                pushHandle(l, itemClass, api.generation, ids[i]);
                lua_call(l, 1, 1);
                same = lua_toboolean(l, -1) != 0;
                lua_pop(l, 1);
            }
            if (same) {
                matches.push_back(ids[i]);
                if (first)
                    return true;
            }
            if (recurse && row->contents && visit(visit, row->contents, depth + 1))
                return true;
        }
        return false;
    };
    if (operation != Selection::FullType || qualified)
        collect(collect, containerId(api.image, inventory.id), 0);
    if (contains || operation == Selection::ContainsId) {
        lua_pushboolean(l, !matches.empty());
    } else if (operation == Selection::Count) {
        lua_pushinteger(l, static_cast<lua_Integer>(matches.size()));
    } else if (first) {
        if (matches.empty())
            lua_pushnil(l);
        else
            pushHandle(l, itemClass, api.generation, matches.front());
    } else {
        lua_newuserdatauv(l, 0, 1);
        luaL_setmetatable(l, "pzre.List");
        lua_createtable(l, static_cast<int>(matches.size()), 0);
        lua_Integer index = 1;
        for (const uint32_t id : matches) {
            pushHandle(l, itemClass, api.generation, id);
            lua_rawseti(l, -2, index++);
        }
        lua_setiuservalue(l, -2, 1);
    }
    return 1;
}

int LuaInventory::containerCollect(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto inventory = checked(l, containerClass, api.image, api.generation);
    const auto flags = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    int argument = 2;
    std::string_view filter;
    if (flags & FilterTag)
        filter = checkItemTag(l, argument++);
    if (flags & (FilterType | FilterCategory)) {
        size_t length = 0;
        const auto* type = luaL_checklstring(l, argument++, &length);
        filter = {type, length};
    }
    const int predicate = flags & FilterPredicate ? argument++ : 0;
    if (predicate)
        luaL_checktype(l, predicate, LUA_TFUNCTION);
    if (flags & PredicateArgument)
        luaL_checkany(l, argument);
    const bool counting = (flags & CountMatches) != 0;
    lua_Integer count = 0;
    if (counting) {
        // A count needs neither a temporary Java-style list nor item wrappers
        // unless the caller provided a predicate.
    } else if (lua_isnoneornil(l, argument)) {
        pushArrayList(l);
    } else {
        luaL_argcheck(l, isArrayList(l, argument), argument, "expected an ArrayList result");
        lua_pushvalue(l, argument);
    }
    const int result = lua_gettop(l);
    std::unordered_set<uint32_t> visited;
    const auto appendMatchingItem = [&](uint32_t id, const Details& item) {
        if ((flags & FilterTag) && !api.items.hasTag(item.type, filter))
            return;
        if ((flags & FilterCategory) && api.items.category(item.type) != filter)
            return;
        if ((flags & FilterType) && !matchesItemType(api.items, item.type, filter))
            return;
        if (counting && !predicate) {
            ++count;
            return;
        }
        pushHandle(l, itemClass, api.generation, id);
        if (predicate) {
            lua_pushvalue(l, predicate);
            lua_pushvalue(l, -2);
            if (flags & PredicateArgument)
                lua_pushvalue(l, argument);
            lua_call(l, flags & PredicateArgument ? 2 : 1, 1);
            const bool matches = lua_toboolean(l, -1) != 0;
            lua_pop(l, 1);
            if (!matches) {
                lua_pop(l, 1);
                return;
            }
        }
        if (counting)
            ++count;
        else
            appendArrayList(l, result, -1);
        lua_pop(l, 1);
    };
    collectNativeItems(api.image, containerId(api.image, inventory.id), (flags & IncludeBags) != 0, visited, 0, appendMatchingItem);
    if (counting)
        lua_pushinteger(l, count);
    return 1;
}

int LuaInventory::foodProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    const auto operation = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    const auto property = static_cast<FoodProperty>(std::abs(operation) - 1);

    const auto row = details(api.image, item.id);
    if (!row || entry<uint8_t>(api.image, layout().definitions, row->definition, nativeItemDefinitionStride(), definitionKind) != foodKind)
        return luaL_error(l, "Native food is unavailable");
    if (property == FoodProperty::Rotten) {
        const auto rotten = foodRotten(api.image, api.context, item.id, row->definition);
        if (!rotten)
            return luaL_error(l, "Native food spoilage state is unavailable");
        lua_pushboolean(l, *rotten);
        return 1;
    }
    if (property == FoodProperty::Cooked || property == FoodProperty::Burnt) {
        const auto flags = entry<uint16_t>(api.image, layout().itemStates,
            (item.id & itemSlotMask) - 1, nativeItemStateStride(), instanceFlags);
        if (!flags)
            return luaL_error(l, "Native food cooking state is unavailable");
        const auto mask = property == FoodProperty::Cooked ? cookedFlag : burntFlag;
        lua_pushboolean(l, (*flags & mask) != 0);
        return 1;
    }

    auto values = nativeInventoryFoodValues(api.image, api.context, item.id);
    if (!values)
        return luaL_error(l, "Native food nutrition is unavailable");
    auto& selected = foodValue(*values, property);
    if (operation > 0) {
        lua_pushnumber(l, selected);
        return 1;
    }

    const auto value = luaL_checknumber(l, 2);
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        return luaL_argerror(l, 2, "expected a finite food value");
    const auto converted = static_cast<float>(value);
    if (selected != converted) {
        selected = converted;
        if (!replaceNativeFoodValues(api.image, api.context, item.id, row->owner, *values))
            return luaL_error(l, "Native food nutrition could not be changed");
    }
    return 0;
}

int LuaInventory::itemSetWeight(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    const auto value = luaL_checknumber(l, 2);
    if (!std::isfinite(value) || value < 0 || value > std::numeric_limits<float>::max())
        return luaL_argerror(l, 2, "expected a nonnegative finite weight");

    const auto row = details(api.image, item.id);
    if (!row || !api.context || networkRole() != NetworkRole::Standalone ||
        !nativeInventoryWritableContainer(api.image, row->owner))
        return luaL_error(l, "Native item weight cannot be changed here");
    const auto weight = static_cast<float>(value);
    if (weight <= 0) {
        zeroItemWeights.insert(item.id);
        return 0;
    }
    zeroItemWeights.erase(item.id);
    if (nativeItemWeight(api.image, api.context, item.id) == weight)
        return 0;

    const auto* state = entryAddress(api.image, layout().itemStates, (item.id & itemSlotMask) - 1, nativeItemStateStride());
    const auto* slot = state ? state + instanceWeight : nullptr;
    const auto previous = read<float>(slot);
    if (!previous || !readable(slot, sizeof(weight), true))
        return luaL_error(l, "Native item weight is unavailable");
    std::memcpy(const_cast<unsigned char*>(slot), &weight, sizeof(weight));
    if (nativeItemWeight(api.image, api.context, item.id) != weight) {
        std::memcpy(const_cast<unsigned char*>(slot), &*previous, sizeof(weight));
        return luaL_error(l, "The native item could not use the requested weight override");
    }
    nativeInventoryTouch(api.image, api.context, row->owner);
    return 0;
}

int LuaInventory::itemHotbarProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    const auto info = details(api.image, item.id);
    if (!info)
        return luaL_error(l, "Inventory item no longer exists");
    const auto operation = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    const auto field = static_cast<HotbarProperty>(std::abs(operation));
    switch (field) {
    case HotbarProperty::Type:
    case HotbarProperty::Replacement: {
        const auto text = api.items.scriptProperty(info->type,
            field == HotbarProperty::Type ? "attachmenttype" : "attachmentreplacement");
        if (text.empty())
            lua_pushnil(l);
        else
            pushText(l, text);
        return 1;
    }
    case HotbarProperty::Provided: {
        const auto values = api.items.scriptProperty(info->type, "attachmentsprovided");
        pushArrayList(l);
        auto names = std::string_view(values);
        while (!names.empty()) {
            const auto next = names.find(';');
            pushText(l, names.substr(0, next));
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
            if (next == std::string_view::npos)
                break;
            names.remove_prefix(next + 1);
        }
        return 1;
    }
    case HotbarProperty::TwoHanded: {
        const auto value = api.items.scriptProperty(info->type, "twohandweapon");
        lua_pushboolean(l, value == "1" || value == "true");
        return 1;
    }
    case HotbarProperty::Weapon:
        lua_pushboolean(l, eightELayout() ? api.items.itemType(info->type) == "base:weapon" : api.items.category(info->type) == "Weapon");
        return 1;
    case HotbarProperty::Slot:
    case HotbarProperty::SlotType:
    case HotbarProperty::Model:
        break;
    }
    const char* key = field == HotbarProperty::Slot ? "__pzreHotbarSlot" :
        field == HotbarProperty::SlotType ? "__pzreHotbarSlotType" : "__pzreHotbarModel";
    if (operation < 0) {
        if (field == HotbarProperty::Slot)
            luaL_argcheck(l, lua_isinteger(l, 2) && lua_tointeger(l, 2) >= -1 &&
                lua_tointeger(l, 2) <= 64, 2, "invalid hotbar slot");
        else if (!lua_isnoneornil(l, 2))
            luaL_checktype(l, 2, LUA_TSTRING);
        if (lua_gettop(l) < 2)
            lua_settop(l, 2);
        pushObjectModData(l, inventoryItemDataKey(item.id, info->type));
        lua_pushvalue(l, 2);
        lua_setfield(l, -2, key);
        return 0;
    }
    const int nativeSlot = nativeItemAttachedSlot(api.image, api.context, item.id, info->owner);
    if (eightELayout()) {
        const auto value = nativeItemAttachmentText(api.image, api.context, item.id, nativeSlot, field == HotbarProperty::Model);
        if (field == HotbarProperty::Slot) {
            // Stock ISHotbar can order its visible slots independently of native equipment,
            // and modded slots (e.g. Back 2 / Belt Right / AuthenticZ / CSR) may live only in Lua mod data.
            peekObjectModData(l, inventoryItemDataKey(item.id, info->type));
            if (lua_istable(l, -1)) {
                if (!value.empty()) {
                    lua_getfield(l, -1, "__pzreHotbarSlotType");
                    const bool sameType = lua_type(l, -1) == LUA_TSTRING && value == lua_tostring(l, -1);
                    lua_pop(l, 1);
                    if (sameType && lua_getfield(l, -1, key) == LUA_TNUMBER && lua_isinteger(l, -1)) {
                        const auto visibleSlot = lua_tointeger(l, -1);
                        if (visibleSlot > 0 && visibleSlot <= 64)
                            return 1;
                    }
                    lua_pop(l, 1);
                } else if (lua_getfield(l, -1, key) == LUA_TNUMBER && lua_isinteger(l, -1)) {
                    const auto luaSlot = lua_tointeger(l, -1);
                    if (luaSlot > 0 && luaSlot <= 64)
                        return 1;
                } else {
                    lua_pop(l, 1);
                }
            }
            lua_pop(l, 1);
            lua_pushinteger(l, nativeSlot);
        } else if (value.empty()) {
            peekObjectModData(l, inventoryItemDataKey(item.id, info->type));
            if (lua_istable(l, -1)) {
                lua_getfield(l, -1, "__pzreHotbarSlot");
                const bool attached = lua_isinteger(l, -1) && lua_tointeger(l, -1) > 0;
                lua_pop(l, 1);
                if (attached && lua_getfield(l, -1, key) == LUA_TSTRING)
                    return 1;
            }
            lua_pushnil(l);
        } else {
            pushText(l, value);
        }
        return 1;
    }
    if (nativeSlot > 0) {
        peekObjectModData(l, inventoryItemDataKey(item.id, info->type));
        if (lua_istable(l, -1) && lua_getfield(l, -1, key) != LUA_TNIL)
            return 1;
    }
    if (field == HotbarProperty::Slot)
        lua_pushinteger(l, nativeSlot);
    else
        lua_pushnil(l);
    return 1;
}

int LuaInventory::itemJobProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    const lua_Integer operation = lua_tointeger(l, lua_upvalueindex(2));
    const bool delta = operation == 1 || operation == -1;
    const bool consumed = operation == 3 || operation == -3;
    if (!details(api.image, item.id)) {
        if (operation != 3)
            return luaL_error(l, "Inventory item no longer exists");
        lua_pushboolean(l, true);
        return 1;
    }
    if (operation < 0) {
        if (consumed) {
            luaL_checktype(l, 2, LUA_TBOOLEAN);
            lua_pushvalue(l, 2);
        } else if (delta) {
            const auto value = static_cast<float>(luaL_checknumber(l, 2));
            luaL_argcheck(l, std::isfinite(value), 2, "expected a finite job delta");
            lua_pushnumber(l, value);
        } else {
            if (!lua_isnoneornil(l, 2))
                luaL_checktype(l, 2, LUA_TSTRING);
            lua_settop(l, 2);
            lua_pushvalue(l, 2);
        }
        if (lua_getiuservalue(l, 1, 1) != LUA_TTABLE) {
            lua_pop(l, 1);
            if (lua_isnil(l, -1) || (delta && lua_tonumber(l, -1) == 0))
                return 0;
            lua_createtable(l, 3, 0);
            lua_pushvalue(l, -1);
            lua_setiuservalue(l, 1, 1);
        }
        lua_insert(l, -2);
        lua_rawseti(l, -2, -operation);
        return 0;
    }
    if (lua_getiuservalue(l, 1, 1) == LUA_TTABLE)
        lua_rawgeti(l, -1, operation);
    if (delta && lua_isnil(l, -1))
        lua_pushnumber(l, 0);
    else if (consumed && lua_isnil(l, -1))
        lua_pushboolean(l, false);
    return 1;
}

int LuaInventory::itemOnSquare(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto handle = checked(l, itemClass, api.image, api.generation);
    const auto square = api.grid.inventoryFloor(l, 2);
    auto item = details(api.image, handle.id);
    for (int depth = 0; square && item && item->owner && depth < 16; ++depth) {
        if (const auto tile = floorTile(api.image, item->owner)) {
            lua_pushboolean(l, tile->x == (*square)[0] && tile->y == (*square)[1] && tile->z == (*square)[2]);
            return 1;
        }
        const auto container = nativeInventoryContainer(api.image, item->owner);
        item = container ? details(api.image, container->containingItem) : std::nullopt;
    }
    lua_pushboolean(l, false);
    return 1;
}

int LuaInventory::itemWorldRotation(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto handle = checked(l, itemClass, api.image, api.generation);
    if (!details(api.image, handle.id))
        return luaL_error(l, "Inventory item no longer exists");
    const auto* address = itemFloorPlacement(api.image, handle.id);
    if (!address)
        return luaL_error(l, "Native item placement is unavailable");
    const auto* rotation = address + offsetof(FloorPlacement, rotation);
    if (lua_tointeger(l, lua_upvalueindex(2))) {
        const auto value = static_cast<float>(luaL_checknumber(l, 2));
        luaL_argcheck(l, std::isfinite(value), 2, "expected a finite world rotation");
        if (!api.context || networkRole() != NetworkRole::Standalone || !readable(rotation, sizeof value, true))
            return luaL_error(l, "Native item placement is not writable");
        std::memcpy(const_cast<unsigned char*>(rotation), &value, sizeof value);
        return 0;
    }
    lua_pushnumber(l, read<float>(rotation).value_or(-1.f));
    return 1;
}

int LuaInventory::itemHasTag(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    const auto type = liveItemType(api.image, item.id, api.items);
    if (type.empty())
        return luaL_error(l, "Inventory item no longer exists");
    lua_pushboolean(l, api.items.hasTag(type, checkItemTag(l, 2)));
    return 1;
}

int LuaInventory::itemUses(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto operation = lua_tointeger(l, lua_upvalueindex(2));
    const bool detached = luaL_testudata(l, 1, "pzre.DetachedInventoryItem") != nullptr;
    uint32_t id = 0;
    std::string_view type;
    if (detached) {
        pushItemArgument(l, 1);
        type = luaL_checkstring(l, -1);
        lua_pop(l, 1);
    } else {
        id = checked(l, itemClass, api.image, api.generation).id;
        const auto item = details(api.image, id);
        if (!item)
            return luaL_error(l, "Inventory item no longer exists");
        type = item->type;
    }
    const bool drainable = api.items.itemType(type) == "base:drainable";
    uint32_t maximum = 1;
    if (drainable) {
        const auto text = api.items.scriptProperty(type, "maxuses");
        const auto result = std::from_chars(text.data(), text.data() + text.size(), maximum);
        if (result.ec != std::errc() || result.ptr != text.data() + text.size() || !maximum)
            return luaL_error(l, "Missing baked use count for this drainable");
    }
    if (operation == 1 || operation == 5) {
        const double ratio = operation == 5 ? static_cast<double>(luaL_checkinteger(l, 2)) / maximum : luaL_checknumber(l, 2);
        if (!std::isfinite(ratio) || !drainable)
            return luaL_error(l, "Expected a finite charge on a drainable item");
        const auto count = static_cast<uint32_t>(std::round(std::clamp(ratio, 0.0, 1.0) * maximum));
        if (detached) {
            lua_pushinteger(l, count);
            lua_setiuservalue(l, 1, 5);
        } else if (!setDrainableUses(api.image, api.context, id, count))
            return luaL_error(l, "Drainable item is not writable");
        return 0;
    }
    uint32_t uses = maximum;
    if (drainable && detached) {
        if (lua_getiuservalue(l, 1, 5) == LUA_TNUMBER)
            uses = static_cast<uint32_t>(lua_tointeger(l, -1));
        lua_pop(l, 1);
    } else if (drainable) {
        const auto value = entry<uint32_t>(api.image, layout().itemStates, (id & itemSlotMask) - 1, nativeItemStateStride(), fiveAcItemUses);
        if (!value || nativeItemKind(api.image, id) != drainableKind)
            return luaL_error(l, "Could not read native drainable uses");
        uses = *value;
    }
    if (operation == 2 || operation == 3)
        lua_pushinteger(l, operation == 2 ? uses : maximum);
    else
        lua_pushnumber(l, (operation == 4 ? 1.0 : static_cast<double>(uses)) / maximum);
    return 1;
}

int LuaInventory::itemProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    std::optional<uint16_t> definition;
    std::string_view type;
    {
        // Share region checks across the definition and type reads. The scope
        // ends before any Lua call below, so a Lua error cannot skip its destructor.
        const ReadableScope reads;
        definition = liveItemDefinition(api.image, item.id);
        if (definition)
            type = itemDefinitionType(api.image, *definition, api.items);
    }
    if (!definition)
        return luaL_error(l, "Inventory item no longer exists");
    // type was resolved with definition under the scope above.
    if (type.empty())
        return luaL_error(l, "Inventory item no longer exists");
    const auto slot = (item.id & itemSlotMask) - 1;
    const auto property = static_cast<Property>(lua_tointeger(l, lua_upvalueindex(2)));
    switch (property) {
        case Property::Type: pushText(l, api.items.typeName(type)); break;
        case Property::Category: pushText(l, api.items.category(type)); break;
        case Property::DisplayCategory: {
            const auto display = api.items.displayCategory(type);
            if (display.empty()) lua_pushnil(l);
            else pushText(l, display);
            break;
        }
        case Property::DoubleClickRecipe:
        case Property::Tooltip: {
            const bool tooltip = property == Property::Tooltip;
            if (tooltip) {
                peekObjectModData(l, inventoryItemDataKey(item.id, type));
                if (lua_istable(l, -1)) {
                    lua_pushliteral(l, "Tooltip");
                    lua_rawget(l, -2);
                    if (lua_type(l, -1) == LUA_TSTRING)
                        return 1;
                    lua_pop(l, 1);
                }
                lua_pop(l, 1);
            }
            const auto value = api.items.scriptText(type,
                tooltip ? ItemTextField::Tooltip : ItemTextField::DoubleClickRecipe);
            if (value.empty())
                lua_pushnil(l);
            else
                pushText(l, value);
            break;
        }
        case Property::Module: pushText(l, api.items.moduleName(type)); break;
        case Property::FullType: pushText(l, fullType(api.items, type)); break;
        case Property::Name: {
            const auto nativeName = entry<String>(api.image, layout().definitions, *definition,
                nativeItemDefinitionStride(), sizeof(String));
            if (!nativeName)
                return luaL_error(l, "Inventory item no longer exists");
            pushText(l, scriptDisplayName(api.items, api.text, fullType(api.items, type), nativeText(*nativeName)));
            break;
        }
        case Property::Id: lua_pushinteger(l, static_cast<int32_t>(item.id)); break;
        case Property::Weight: {
            if (zeroItemWeights.count(item.id)) {
                lua_pushnumber(l, 0);
                break;
            }
            const auto weight = nativeItemWeight(api.image, api.context, item.id);
            if (!weight)
                return luaL_error(l, "Native item weight is unavailable");
            lua_pushnumber(l, *weight);
            break;
        }
        case Property::HotbarWeight: {
            // Outside a live frame (OnCreatePlayer, OnGameStart) there is no game context for the native
            // weight; the definition's weight is what stock reports for an item with no contents then.
            auto weight = nativeItemWeight(api.image, api.context, item.id);
            if (!weight)
                weight = api.items.get(type);
            if (!weight)
                return luaL_error(l, "Native item weight is unavailable");
            lua_Number multiplier = 1.0;
            if (api.items.hasTag(type, "base:lightwhenattached")) {
                lua_getglobal(l, "ZomboidGlobals");
                multiplier = 0.3;
                if (lua_istable(l, -1)) {
                    lua_getfield(l, -1, "EquippedOrWornEncumbranceMultiplier");
                    multiplier = luaL_optnumber(l, -1, multiplier);
                }
            }
            lua_pushnumber(l, *weight * multiplier);
            break;
        }
        case Property::Parent: {
            const auto owner = entry<uint32_t>(api.image, layout().itemOwners, slot);
            if (!owner)
                return luaL_error(l, "Inventory item no longer exists");
            if (*owner == 0 || (townFrameLayout() && floorTile(api.image, *owner)))
                lua_pushnil(l);
            else
                pushHandle(l, containerClass, api.generation, *owner == playerContainer(api.image) ? 0 : *owner);
            break;
        }
        case Property::Contents: {
            const auto contents = entry<uint32_t>(api.image, layout().itemContents, slot);
            if (!contents)
                return luaL_error(l, "Inventory item no longer exists");
            if (*contents == 0)
                lua_pushnil(l);
            else
                pushHandle(l, containerClass, api.generation, *contents);
            break;
        }
        case Property::ItemType: pushItemType(l, api.items.itemType(type)); break;
        case Property::Wear: pushText(l, api.items.scriptProperty(type, "wear")); break;
        case Property::RunSpeed:
        case Property::CombatSpeed:
        case Property::BagCapacity: {
            const auto field = property == Property::RunSpeed ? ItemNumberField::RunSpeedModifier :
                property == Property::CombatSpeed ? ItemNumberField::CombatSpeedModifier : ItemNumberField::Capacity;
            lua_pushnumber(l, api.items.scriptNumber(type, field).value_or(property == Property::BagCapacity ? 0 : 1));
            break;
        }
        case Property::Bite: case Property::Scratch: case Property::Bullet: case Property::Reduction:
        case Property::SetBite: case Property::SetScratch: case Property::SetBullet: case Property::SetReduction: {
            // Per-instance Lua overrides must survive a reload without mutating every copy of the script.
            static constexpr const char* fields[] = {"bitedefense","scratchdefense","bulletdefense","weightreduction"};
            const bool writing = property >= Property::SetBite;
            const auto index = static_cast<int>(property) - static_cast<int>(writing ? Property::SetBite : Property::Bite);
            const auto key = inventoryItemDataKey(item.id, type);
            const auto field = std::string("pzre.") + fields[index];
            if (writing) {
                const auto value = luaL_checknumber(l, 2);
                if (!std::isfinite(value)) return luaL_error(l, "Expected a finite item modifier");
                pushObjectModData(l, key);
                lua_pushnumber(l, value);
                lua_setfield(l, -2, field.c_str());
                return 0;
            }
            peekObjectModData(l, key);
            if (lua_istable(l, -1) && lua_getfield(l, -1, field.c_str()) == LUA_TNUMBER) return 1;
            double value = 0;
            const auto text = api.items.scriptProperty(type, fields[index]);
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data()+text.size() || !std::isfinite(value))
                value = property == Property::Reduction ? api.items.scriptNumber(type, ItemNumberField::WeightReduction).value_or(0) : 0;
            lua_pushnumber(l, value);
            break;
        }
        case Property::Clothing: lua_pushboolean(l, api.items.itemType(type) == "base:clothing"); break;
        case Property::Container: lua_pushboolean(l, api.items.itemType(type) == "base:container"); break;
        case Property::ItemVisual:
            if (lua_getiuservalue(l, 1, 2) != LUA_TUSERDATA) {
                lua_pop(l, 1);
                pushInventoryVisual(l, type);
                lua_pushvalue(l, -1);
                lua_setiuservalue(l, 1, 2);
            }
            break;
        case Property::ClothingAsset: pushClothingAsset(l, api.items.clothingName(type)); break;
        case Property::EquipSlot:
        case Property::BodyLocation: {
            const bool body = property == Property::BodyLocation;
            const auto location = api.items.scriptProperty(type, body ? "bodylocation" : "canbeequipped");
            if (!location.empty() && eightELayout()) pushBodyLocation(l, location);
            else if (!location.empty()) pushText(l, location);
            else if (body) pushWardrobeBodyLocation(l, api.items.clothingName(type));
            else lua_pushnil(l);
            break;
        }
        case Property::IsItemType:
            lua_pushboolean(l, !lua_isnoneornil(l, 2) && api.items.itemType(type) == checkItemType(l, 2));
            break;
        case Property::ScriptItem: pushScriptItem(l, type); break;
        case Property::DeviceData:
            if (api.items.itemType(type) == "base:radio" && itemRadio(api.image, api.context, item.id))
                pushHandle(l, radioDeviceClass, api.generation, item.id);
            else
                lua_pushnil(l);
            break;
        case Property::Icon: return api.assets.pushItemIcon(l, type);
        case Property::IsFood: lua_pushboolean(l, api.items.itemType(type) == "base:food"); break;
        case Property::Equipped: lua_pushboolean(l, nativeItemEquipped(api.image, api.context, item.id)); break;
        case Property::AttachedSlot: lua_pushinteger(l, nativeItemAttachedSlot(api.image, api.context, item.id)); break;
        case Property::Favorite: {
            const auto flags = entry<uint16_t>(api.image, layout().itemStates, slot, nativeItemStateStride(), instanceFlags);
            lua_pushboolean(l, (flags.value_or(0) & instanceFavorite) != 0);
            break;
        }
        case Property::SetFavorite: {
            const auto owner = entry<uint32_t>(api.image, layout().itemOwners, slot);
            if (!owner)
                return luaL_error(l, "Inventory item no longer exists");
            luaL_checktype(l, 2, LUA_TBOOLEAN);
            const auto* flagsAddress = entryAddress(api.image, layout().itemStates, slot, nativeItemStateStride(), instanceFlags);
            const auto flags = read<uint16_t>(flagsAddress);
            if (!api.context || networkRole() != NetworkRole::Standalone ||
                !nativeInventoryWritableContainer(api.image, *owner) || !flags || !readable(flagsAddress, sizeof(uint16_t), true))
                return luaL_error(l, "The native item could not change its favorite flag");
            const auto value = static_cast<uint16_t>(lua_toboolean(l, 2) ?
                *flags | instanceFavorite : *flags & ~instanceFavorite);
            if (replaceMatchingValue(flagsAddress, *flags, value))
                nativeInventoryTouch(api.image, api.context, *owner);
            return 0;
        }
        case Property::BloodClothing: return pushBloodClothing(l, api.items, type);
        case Property::CanHaveHoles: return pushCanHaveHoles(l, api.items, type);
        case Property::HasModData:
        case Property::ModData: {
            const auto key = inventoryItemDataKey(item.id, type);
            peekObjectModData(l, key);
            if (lua_isnil(l, -1)) {
                lua_pop(l, 1);
                pushObjectModData(l, key);
                if (eightELayout()) api.items.applyModDefaults(l, type);
            }
            if (property == Property::HasModData)
                lua_pushboolean(l, modDataTableHasEntries(l, -1));
            break;
        }
        case Property::Unwanted:
        case Property::SetUnwanted: {
            const auto generation = *static_cast<const lua_Integer*>(luaL_checkudata(l, 2, "pzre.Player"));
            if (generation != api.generation)
                return luaL_argerror(l, 2, "player is no longer active in the world");
            const auto name = itemPreferenceKey(l, api.items, item.id, type);
            if (property == Property::SetUnwanted) {
                luaL_checktype(l, 3, LUA_TBOOLEAN);
                setPlayerItemUnwanted(l, name, lua_toboolean(l, 3) != 0);
                return 0;
            }
            lua_pushboolean(l, playerItemUnwanted(l, name));
            break;
        }
        case Property::Condition:
        case Property::ConditionMax:
        case Property::Broken: {
            const auto condition = nativeItemCondition(api.image, item.id, property == Property::ConditionMax);
            if (!condition)
                return luaL_error(l, "Native item condition is unavailable");
            if (property == Property::Broken)
                lua_pushboolean(l, *condition == 0);
            else
                lua_pushinteger(l, *condition);
            break;
        }
        case Property::WorldItem: {
            const auto owner = entry<uint32_t>(api.image, layout().itemOwners, slot);
            if (!owner)
                return luaL_error(l, "Inventory item no longer exists");
            if (floorTile(api.image, *owner))
                pushHandle(l, worldItemClass, api.generation, item.id, *owner);
            else
                lua_pushnil(l);
            break;
        }
    }
    return 1;
}

int LuaInventory::radioProperty(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto item = checked(l, radioDeviceClass, api.image, api.generation);
    const auto device = itemRadio(api.image, api.context, item.id);
    const auto property = static_cast<RadioProperty>(lua_tointeger(l, lua_upvalueindex(2)));
    if (property == RadioProperty::TwoWay || property == RadioProperty::Range) {
        const auto definition = device ? radioDefinition(api.image, device->definition) : std::nullopt;
        if (property == RadioProperty::TwoWay)
            lua_pushboolean(l, definition && definition->twoWay != 0);
        else
            lua_pushinteger(l, definition ? definition->transmitRange : 0);
    } else if (property == RadioProperty::Channel) {
        lua_pushinteger(l, device ? device->channel : 0);
    } else if (property == RadioProperty::Powered) {
        lua_pushboolean(l, device && device->on != 0);
    } else {
        lua_pushboolean(l, device && device->micMuted != 0);
    }
    return 1;
}

int LuaInventory::itemSetCondition(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    if (modApiCounts) ++modApiCounts->items;
    const auto item = checked(l, itemClass, api.image, api.generation);
    const auto condition = luaL_checkinteger(l, 2);
    if (!nativeInventorySetCondition(api.image, api.context, item.id, condition))
        return luaL_error(l, "The native item could not accept this condition");
    return 0;
}

int LuaInventory::translatedName(lua_State* l)
{
    const auto& api = *static_cast<const LuaInventory*>(lua_touserdata(l, lua_upvalueindex(1)));
    const std::string full = luaL_checkstring(l, 1);
    if (full.find('.') == std::string::npos)
        return luaL_argerror(l, 1, "fullType must contain a module and type");
    pushText(l, displayName(api.text, full, api.items.displayName(full).value_or(std::string_view{})));
    return 1;
}

void LuaInventory::pushScriptItemDisplayName(lua_State* l, std::string_view item) const
{
    const auto full = fullType(items, item);
    pushText(l, scriptDisplayName(items, text, full, items.displayName(item).value_or(std::string_view{})));
}
}
