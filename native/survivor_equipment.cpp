#include "item_definition.hpp"
#include "survivor_equipment.hpp"
#include "java_transactions.hpp"
#include "actor_status.hpp"
#include "fish_school.hpp"
#include "java_values.hpp"
#include "lua_inventory.hpp"
#include "native_survivors.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace pzre {
namespace {
// ef4deb575 Player, pz_item, and pz_hotbar layouts.
constexpr uintptr_t newContainerRva = 0x5a1290;
constexpr uintptr_t moveItemRva = 0x5a26f0;
constexpr uintptr_t deleteItemRva = 0x5a3380;
constexpr uintptr_t deb8MoveItemRva = 0x1e3be0;
constexpr uintptr_t deb8DeleteItemRva = 0x1e3ff0;
constexpr uintptr_t fiveAcMoveItemRva = 0x5b3480;
constexpr uintptr_t fiveAcDeleteItemRva = 0x5b3890;
constexpr uintptr_t f95MoveItemRva = 0x360750;
constexpr uintptr_t f95DeleteItemRva = 0x3613e0;
constexpr FamilyRva familyMoveItemRva{0x65bc70, 0x2f4fb0, 0x48db90, 0x2a8760, 0x19f430};
constexpr FamilyRva familyDeleteItemRva{0x65c080, 0x2f53c0, 0x48dfa0, 0x2a9f80, 0x19fe00};
constexpr uintptr_t itemWeightRva = 0x5a3960;
constexpr uintptr_t containerWeightRva = 0x5a51c0;
constexpr uintptr_t containerCapacitiesRva = 0x290ba00;
constexpr uintptr_t containerOwnersRva = 0x290ba50;
constexpr uintptr_t itemDefinitionsRva = 0x290b7b8;
constexpr uintptr_t itemDefinitionIndicesRva = 0x290b890;
constexpr uintptr_t itemStatesRva = 0x290b9b0;
constexpr uintptr_t defaultCapacityRva = 0x843e08;
constexpr uintptr_t islandRowsRva = 0x290b738;
constexpr uintptr_t localPlayerRva = 0xba1910;
constexpr uintptr_t hotbarSlotsRva = 0x290b610;
constexpr uintptr_t attachmentSpecsRva = 0x290b6a8;
constexpr uintptr_t attachableRva = 0x588690;
constexpr uintptr_t resolveAttachmentRva = 0x587930;
constexpr uintptr_t bodyLocationsRva = 0x2ce4378;
constexpr uintptr_t clothingLocationRva = 0x759f20;
constexpr uintptr_t equipModeRva = 0x250e20;
constexpr uintptr_t equipItemRva = 0x255720;
constexpr uintptr_t refreshHotbarRva = 0x5896a0;
constexpr uintptr_t refreshCarryRva = 0x207e80;
constexpr uintptr_t deb8RefreshHotbarRva = 0x1ca2f0;
constexpr uintptr_t deb8RefreshCarryRva = 0x69ad30;
constexpr uintptr_t fiveAcRefreshHotbarRva = 0x599c00;
constexpr uintptr_t fiveAcRefreshCarryRva = 0xa85b0;
constexpr uintptr_t f95ItemDefinitionsRva = 0xe785d8;
constexpr uintptr_t f95HotbarSlotsRva = 0xe78430;
constexpr uintptr_t f95AttachmentSpecsRva = 0xe784c8;
constexpr uintptr_t f95AttachableRva = 0x3466d0;
constexpr uintptr_t f95ResolveAttachmentRva = 0x345970;
constexpr uintptr_t f95EquipModeRva = 0x48e330;
constexpr uintptr_t f95EquipItemRva = 0x492c30;
constexpr uintptr_t f95QueueEquipRva = 0x612f90;
constexpr FamilyRva familyItemDefinitionsRva{0x2c2cb20, 0x294b3e0, 0xf15080, 0x2bf5470, 0x2c70f50};
constexpr FamilyRva familyHotbarSlotsRva{0x2c2c978, 0x294b238, 0xf14ed8, 0x2bf52c8, 0x2c70da8};
constexpr FamilyRva familyAttachmentSpecsRva{0x2c2ca10, 0x294b2d0, 0xf14f70, 0x2bf5360, 0x2c70e40};
constexpr FamilyRva familyAttachableRva{0x6413e0, 0x2da720, 0x473300, 0x28dbc0, 0x181b20};
constexpr FamilyRva familyResolveAttachmentRva{0x640680, 0x2d99c0, 0x4725a0, 0x28ce60, 0x180dc0};
constexpr FamilyRva familyEquipModeRva{0x320850, 0x3ad550, 0x7887f0, 0x6c9060, 0x5883c0};
constexpr FamilyRva familyEquipItemRva{0x3232c0, 0x3affc0, 0x78b260, 0x6cbad0, 0x58aee0};
constexpr FamilyRva familyQueueEquipRva{0x4b35b0, 0x21d9c0, 0x54c660, 0x4a6990, 0x3b1ea0};
constexpr uintptr_t f95RefreshHotbarRva = 0x3476e0;
constexpr uintptr_t f95RefreshCarryRva = 0x2eb8c0;
constexpr FamilyRva familyRefreshHotbarRva{0x6423f0, 0x2db730, 0x474310, 0x28ebd0, 0x182b30};
constexpr FamilyRva familyRefreshCarryRva{0x3ddfa0, 0x67ed90, 0x638200, 0x735d50, 0x27cb90};
constexpr size_t inventoryOffset = 0x58;
constexpr size_t primaryHandOffset = 0x5c;
constexpr size_t wornOffset = 0x64;
constexpr size_t clothesOffset = 0x94;
constexpr size_t equipmentSlotsSize = clothesOffset + 16 * sizeof(uint32_t) - primaryHandOffset;
constexpr size_t hotbarSlotOffset = 0xa848;
constexpr size_t hotbarCountOffset = 0xa852;
constexpr size_t hotbarItemOffset = 0xa854;
constexpr size_t deb8HotbarItemOffset = 0xa84c;
constexpr size_t eightEHotbarSlotOffset = 0xa840;
constexpr size_t eightEHotbarCountOffset = 0xa84a;
constexpr size_t retiredOffset = 0xe9cd;
constexpr size_t deb8RetiredOffset = 0xe9c5;
constexpr uintptr_t deb8IslandRowsRva = 0x2925058;
constexpr uintptr_t fiveAcIslandRowsRva = 0xc12f70;
constexpr uint8_t playerContainerKind = 0;
constexpr uint32_t suspendedBit = 0x80000000u;
constexpr uint32_t equipmentVersion = 1;
constexpr uint32_t itemSlotMask = 0xffffff;
constexpr size_t itemDefinitionKind = 0x30;
constexpr size_t definitionConditionMax = 0x6c;
constexpr size_t itemDefinitionAttachment = 0x82;
constexpr size_t itemCondition = 0x14;
constexpr size_t itemFlags = 0x30;
constexpr size_t clothingTint = 0x50;
constexpr size_t clothingVariant = 0x53;
constexpr uint8_t clothingTintFlag = 0x10;
constexpr uint16_t favoriteFlag = 0x80;
constexpr size_t hotbarSlotStride = 0x50;
constexpr uint32_t primaryMode = 1;
constexpr uint32_t secondaryMode = 2;
constexpr uint32_t linkedHandsMode = 3;
constexpr uint32_t firstWornMode = 4;
constexpr uint32_t garmentMode = 11;

std::map<std::string, std::string, std::less<>> qualifiedTypes;

struct NativeArray {
    unsigned char* data;
    int64_t count;
};

struct OdinString {
    const char* data;
    int64_t size;
};

struct Frame {
    const unsigned char* image = nullptr;
    void* context = nullptr;
    unsigned char* body = nullptr;

    explicit operator bool() const noexcept { return image && context; }
};

// Native save sections own the items and containers. This segment keeps only
// the actor's references into those sections and its equipment placement.
struct Equipment {
    uint32_t version = equipmentVersion;
    uint32_t container = 0;
    uint32_t owner = 0;
    std::array<uint32_t, 2> hands{};
    std::array<uint32_t, 12> worn{};
    std::array<uint32_t, 16> clothes{};
    uint32_t hotbarCount = 0;
    std::array<uint8_t, 10> hotbarSlots{};
    std::array<uint8_t, 2> reserved{};
    std::array<uint32_t, 10> hotbarItems{};
};
static_assert(sizeof(Equipment) == 188);

template<class T>
T read(const void* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<class T>
void write(void* address, const T& value) noexcept
{
    std::memcpy(address, &value, sizeof value);
}

unsigned char* row(const unsigned char* image, uintptr_t rva, uint32_t index, size_t stride) noexcept
{
    const auto array = read<NativeArray>(image + rva);
    if (!array.data || array.count <= 0 || index >= static_cast<uint64_t>(array.count))
        return nullptr;
    auto* address = array.data + index * stride;
    return readable(address, stride) ? address : nullptr;
}

unsigned char* containerOwner(const unsigned char* image, uint32_t id) noexcept
{
    const auto container = nativeInventoryContainer(image, id);
    auto* owner = container && container->kind == playerContainerKind ?
        row(image, containerOwnersRva, id - 1, sizeof(uint32_t)) : nullptr;
    return owner && readable(owner, sizeof(uint32_t), true) ? owner : nullptr;
}

bool belongsTo(const unsigned char* image, uint32_t item, uint32_t container) noexcept
{
    if (!item || !container)
        return false;
    for (unsigned depth = 0; depth <= 7; ++depth) {
        const auto entry = nativeInventoryItem(image, item);
        if (!entry || !entry->owner || !nativeInventoryContains(image, entry->owner, item))
            return false;
        if (entry->owner == container)
            return true;
        const auto parent = nativeInventoryContainer(image, entry->owner);
        if (!parent || parent->kind != 1 || !parent->containingItem)
            return false;
        item = parent->containingItem;
    }
    return false;
}

bool claimedElsewhere(const unsigned char* image, const unsigned char* body, uint32_t container) noexcept
{
    if (nativePlayerInventory(image) == container)
        return true;
    const auto islands = read<NativeArray>(image + islandRowsRva);
    if (islands.count < 0 || islands.count > std::numeric_limits<uint16_t>::max() ||
        (islands.count && !readable(islands.data, static_cast<size_t>(islands.count) * sizeof(void*))))
        return true;
    for (int64_t index = 0; index < islands.count; ++index) {
        const auto* other = read<const unsigned char*>(islands.data + index * sizeof(void*));
        if (other && other != body && read<uint8_t>(other + retiredOffset) == 0 &&
            read<uint32_t>(other + inventoryOffset) == container)
            return true;
    }
    return false;
}

template<size_t Count>
void clearUnowned(const unsigned char* image, uint32_t container, std::array<uint32_t, Count>& items) noexcept
{
    for (auto& id : items) {
        if (id && !belongsTo(image, id, container))
            id = 0;
    }
}

void writeEquipment(unsigned char* body, const Equipment& equipment) noexcept
{
    write(body + inventoryOffset, equipment.container);
    write(body + primaryHandOffset, equipment.hands);
    write(body + wornOffset, equipment.worn);
    write(body + clothesOffset, equipment.clothes);
    write(body + hotbarSlotOffset, equipment.hotbarSlots);
    write(body + hotbarCountOffset, static_cast<uint8_t>(equipment.hotbarCount));
    write(body + hotbarItemOffset, equipment.hotbarItems);
}

Frame inventoryFrame(jlong world, bool writable = false) noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto context = nativeSurvivorContext(static_cast<uint64_t>(world), writable);
    return context && image && ef4Layout() ? Frame{image, context} : Frame{};
}

Frame actorFrame(jlong world, jlong actor, bool writable = false) noexcept
{
    auto frame = inventoryFrame(world, writable);
    if (!frame)
        return {};
    frame.body = actor == 0 ? const_cast<unsigned char*>(frame.image + localPlayerRva) :
        nativeSurvivorBody(static_cast<uint64_t>(world), actor, writable);
    return frame.body ? frame : Frame{};
}

std::string_view text(const OdinString& value) noexcept
{
    return value.size > 0 && value.size <= 4096 && readable(value.data, static_cast<size_t>(value.size)) ?
        std::string_view(value.data, static_cast<size_t>(value.size)) : std::string_view{};
}

std::optional<uint16_t> itemDefinition(const Frame& frame, uint32_t item) noexcept
{
    if (f95Layout() || eightELayout()) {
        const auto info = nativeInventoryItem(frame.image, item);
        return info ? std::optional(static_cast<uint16_t>(info->definition)) : std::nullopt;
    }
    if (!frame || !nativeInventoryItem(frame.image, item))
        return std::nullopt;
    const auto* index = row(frame.image, itemDefinitionIndicesRva, (item & itemSlotMask) - 1, sizeof(uint16_t));
    return index ? std::optional<uint16_t>(read<uint16_t>(index)) : std::nullopt;
}

unsigned char* itemState(const Frame& frame, uint32_t item) noexcept
{
    return frame && nativeInventoryItem(frame.image, item) ?
        row(frame.image, itemStatesRva, (item & itemSlotMask) - 1, nativeItemStateStride()) : nullptr;
}

int conditionMax(const Frame& frame, uint16_t definition) noexcept
{
    const auto* record = row(frame.image, itemDefinitionsRva, definition, nativeItemDefinitionStride());
    return record ? read<uint8_t>(record + definitionConditionMax) : -1;
}

void markItemChanged(const Frame& frame, uint32_t item) noexcept
{
    const auto info = nativeInventoryItem(frame.image, item);
    if (info)
        nativeInventoryTouch(frame.image, frame.context, info->owner);
}

std::optional<uint32_t> definitionFor(const Frame& frame, std::string_view fullType) noexcept
{
    if (fullType.empty())
        return std::nullopt;
    if (const auto found = qualifiedTypes.find(fullType); found != qualifiedTypes.end()) {
        fullType = found->second;
    } else if (fullType.substr(0, 5) == "Base.") {
        fullType.remove_prefix(5);
    } else if (fullType.find('.') != std::string_view::npos) {
        return std::nullopt;
    }
    return nativeInventoryDefinition(frame.image, fullType);
}

std::string_view bodyLocation(const Frame& frame, uint16_t definition) noexcept
{
    using Location = uint32_t (*)(uint16_t, void*);
    const auto location = reinterpret_cast<Location>(frame.image + clothingLocationRva)(definition, frame.context);
    if (!(location & 0x100u))
        return {};
    const auto* name = row(frame.image, bodyLocationsRva, location & 0xffu, sizeof(OdinString));
    return name ? text(read<OdinString>(name)) : std::string_view{};
}

std::string_view itemLocation(const Frame& frame, uint32_t item) noexcept
{
    const auto index = itemDefinition(frame, item);
    return index ? bodyLocation(frame, *index) : std::string_view{};
}

std::string_view attachmentLocation(const Frame& frame, uint8_t slot, uint32_t item) noexcept
{
    const bool eightE = eightELayout();
    const bool current = f95Layout();
    const auto index = itemDefinition(frame, item);
    const auto definitions = eightE ? familyItemDefinitionsRva.current() : current ? f95ItemDefinitionsRva : itemDefinitionsRva;
    const auto* definition = index ? row(frame.image, definitions, *index, nativeItemDefinitionStride()) : nullptr;
    if (!definition || !slot)
        return {};
    const auto id = read<uint16_t>(definition + itemDefinitionAttachment);
    const auto specs = eightE ? familyAttachmentSpecsRva.current() : current ? f95AttachmentSpecsRva : attachmentSpecsRva;
    const auto* spec = id ? row(frame.image, specs, id - 1, 0x48) : nullptr;
    if (!spec)
        return {};
    using Resolve = OdinString* (*)(OdinString*, const unsigned char*, int64_t, const unsigned char*, void*);
    OdinString resolved{};
    const uintptr_t address = eightE ? familyResolveAttachmentRva.current() : current ? f95ResolveAttachmentRva : resolveAttachmentRva;
    reinterpret_cast<Resolve>(frame.image + address)(
        &resolved, frame.body, slot - 1, spec, frame.context);
    return text(resolved);
}

std::string_view withoutBase(std::string_view location) noexcept
{
    return location.substr(0, 5) == "base:" ? location.substr(5) : location;
}

char asciiLower(char character) noexcept
{
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character;
}

bool sameLocation(std::string_view left, std::string_view right) noexcept
{
    left = withoutBase(left);
    right = withoutBase(right);
    return !left.empty() && left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin(),
        [](char a, char b) { return asciiLower(a) == asciiLower(b); });
}

bool attachedLocationMatches(const Frame& frame, uint8_t slot, uint32_t item, std::string_view expected) noexcept
{
    const auto registry = eightELayout() ? familyHotbarSlotsRva.current() : f95Layout() ? f95HotbarSlotsRva : hotbarSlotsRva;
    const auto* entry = slot ? row(frame.image, registry, slot - 1, hotbarSlotStride) : nullptr;
    if (!entry)
        return false;
    return sameLocation(text(read<OdinString>(entry)), expected) ||
        sameLocation(text(read<OdinString>(entry + sizeof(OdinString))), expected) ||
        sameLocation(attachmentLocation(frame, slot, item), expected);
}

uint32_t inventoryId(const Frame& frame) noexcept { return read<uint32_t>(frame.body + inventoryOffset); }

uint32_t attachedItemInLocation(const Frame& frame, std::string_view location) noexcept
{
    const bool eightE = eightELayout();
    const auto slots = eightE ? eightEHotbarSlotOffset : hotbarSlotOffset;
    const auto count = read<uint8_t>(frame.body + (eightE ? eightEHotbarCountOffset : hotbarCountOffset));
    const auto attached = read<std::array<uint32_t, 10>>(frame.body + (eightE ? deb8HotbarItemOffset : hotbarItemOffset));
    if (count > attached.size())
        return 0;
    const auto owner = inventoryId(frame);
    for (size_t index = 0; index < count; ++index) {
        const auto item = attached[index];
        if (belongsTo(frame.image, item, owner)) {
            const auto slot = read<uint8_t>(frame.body + slots + index);
            if (attachedLocationMatches(frame, slot, item, location))
                return item;
        }
    }
    return 0;
}

void updateEquipment(const Frame& frame) noexcept
{
    using Update = void (*)(unsigned char*, void*);
    const auto hotbar = eightELayout() ? familyRefreshHotbarRva.current() : f95Layout() ? f95RefreshHotbarRva :
        fiveAcLayout() ? fiveAcRefreshHotbarRva : deb8Layout() ? deb8RefreshHotbarRva : refreshHotbarRva;
    const auto carry = eightELayout() ? familyRefreshCarryRva.current() : f95Layout() ? f95RefreshCarryRva :
        fiveAcLayout() ? fiveAcRefreshCarryRva : deb8Layout() ? deb8RefreshCarryRva : refreshCarryRva;
    reinterpret_cast<Update>(frame.image + hotbar)(frame.body, frame.context);
    reinterpret_cast<Update>(frame.image + carry)(frame.body, frame.context);
}

bool isWorn(const unsigned char* body, uint32_t item) noexcept
{
    if (!item)
        return false;
    for (size_t index = firstWornMode; index < garmentMode; ++index) {
        if (read<uint32_t>(body + wornOffset + index * sizeof(uint32_t)) == item)
            return true;
    }
    const auto clothes = read<std::array<uint32_t, 16>>(body + clothesOffset);
    return std::find(clothes.begin(), clothes.end(), item) != clothes.end();
}

template<class Matches>
bool clearWorn(const Frame& frame, Matches matches) noexcept
{
    const auto clear = [&](size_t offset, size_t first, size_t count) {
        bool changed = false;
        for (size_t index = first; index < count; ++index) {
            auto* address = frame.body + offset + index * sizeof(uint32_t);
            const auto item = read<uint32_t>(address);
            if (item && matches(item)) {
                write(address, uint32_t{});
                changed = true;
            }
        }
        return changed;
    };
    const bool bagsChanged = clear(wornOffset, firstWornMode, garmentMode);
    const bool clothesChanged = clear(clothesOffset, 0, 16);
    return bagsChanged || clothesChanged;
}

void clearMovedEquipment(const Frame& frame, uint32_t item) noexcept
{
    const auto removed = [&](uint32_t id) { return id && (id == item || !belongsTo(frame.image, id, inventoryId(frame))); };
    bool changed = clearWorn(frame, removed);
    auto hands = read<std::array<uint32_t, 2>>(frame.body + primaryHandOffset);
    const auto hotbarItems = bridgeLayout() || eightELayout() ? deb8HotbarItemOffset : hotbarItemOffset;
    auto attached = read<std::array<uint32_t, 10>>(frame.body + hotbarItems);
    const auto clear = [&](auto& entries, size_t field) {
        bool removedEntries = false;
        for (auto& id : entries) {
            if (removed(id)) {
                id = 0;
                removedEntries = true;
            }
        }
        if (removedEntries) {
            write(frame.body + field, entries);
            changed = true;
        }
    };
    clear(hands, primaryHandOffset);
    clear(attached, hotbarItems);
    if (changed)
        updateEquipment(frame);
}

uint32_t inventoryRoot(const unsigned char* image, uint32_t id) noexcept
{
    for (unsigned depth = 0; depth <= 7; ++depth) {
        const auto container = nativeInventoryContainer(image, id);
        if (!container || container->kind != 1)
            return container ? id : 0;
        const auto item = nativeInventoryItem(image, container->containingItem);
        if (!item)
            return 0;
        id = item->owner;
    }
    return 0;
}

Frame actorOwning(const Frame& frame, uint32_t container) noexcept
{
    container = inventoryRoot(frame.image, container);
    if (!container)
        return {};
    if (nativePlayerInventory(frame.image) == container) {
        const auto player = eightELayout() ? familyPlayerRva.current() : f95Layout() ? f95PlayerRva :
            fiveAcLayout() ? fiveAcPlayerRva : deb8Layout() ? deb8PlayerRva : localPlayerRva;
        return {frame.image, frame.context, const_cast<unsigned char*>(frame.image + player)};
    }
    if (f95Layout() || eightELayout())
        return {};
    const auto islandRows = fiveAcLayout() ? fiveAcIslandRowsRva : deb8Layout() ? deb8IslandRowsRva : islandRowsRva;
    const auto islands = read<NativeArray>(frame.image + islandRows);
    if (!islands.data || islands.count <= 0 || islands.count > std::numeric_limits<uint16_t>::max() ||
        !readable(islands.data, static_cast<size_t>(islands.count) * sizeof(void*)))
        return {};
    const auto vacant = bridgeLayout() ? deb8RetiredOffset : retiredOffset;
    for (int64_t index = 0; index < islands.count; ++index) {
        auto* body = read<unsigned char*>(islands.data + index * sizeof(void*));
        if (body && readable(body + vacant, 1) && !read<uint8_t>(body + vacant) && read<uint32_t>(body + inventoryOffset) == container)
            return {frame.image, frame.context, body};
    }
    return {};
}

void equipmentItemMoved(const Frame& frame, uint32_t item, uint32_t source) noexcept
{
    const auto actor = actorOwning(frame, source);
    if (!actor)
        return;
    const auto inventory = inventoryId(actor);
    const bool remainsEquipped = eightELayout() ? nativeInventoryContains(frame.image, inventory, item) :
        belongsTo(frame.image, item, inventory);
    if (!remainsEquipped)
        clearMovedEquipment(actor, item);
}

Frame inventoryOperationsFrame(jlong world, bool writable = false) noexcept
{
    const auto eightE = eightELayout();
    if (!bridgeLayout() && !eightE)
        return inventoryFrame(world, writable);
    if (static_cast<uint64_t>(world) != worldSaveState().revision ||
        (writable && (eightE || networkRole() != NetworkRole::Standalone)))
        return {};
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    auto* context = NativeFishFrame::gridContextFor(image);
    return context ? Frame{image, context} : Frame{};
}

jint JNICALL getHand(JNIEnv*, jclass, jlong world, jlong actor, jboolean secondary) noexcept
{
    if (bridgeLayout() || eightELayout())
        return actor == 0 ? static_cast<jint>(nativePlayerHand(inventoryOperationsFrame(world).image, secondary != JNI_FALSE)) : 0;
    const auto frame = actorFrame(world, actor);
    if (!frame)
        return 0;
    const auto item = read<uint32_t>(frame.body + primaryHandOffset + (secondary ? sizeof(uint32_t) : 0));
    return belongsTo(frame.image, item, inventoryId(frame)) ? static_cast<jint>(item) : 0;
}

jboolean JNICALL setHand(JNIEnv*, jclass, jlong world, jlong actor, jboolean secondary, jint id) noexcept
{
    const auto frame = actorFrame(world, actor, true);
    const auto item = static_cast<uint32_t>(id);
    if (!frame || (item && !belongsTo(frame.image, item, inventoryId(frame))))
        return JNI_FALSE;
    const auto hands = read<std::array<uint32_t, 2>>(frame.body + primaryHandOffset);
    const size_t hand = secondary ? 1 : 0;
    if (hands[hand] == item)
        return JNI_TRUE;
    const auto mode = item && hands[1 - hand] == item ? linkedHandsMode :
        (secondary ? secondaryMode : primaryMode);
    using Equip = void (*)(unsigned char*, uint32_t, uint32_t, void*);
    reinterpret_cast<Equip>(frame.image + equipItemRva)(frame.body, item, mode, frame.context);
    updateEquipment(frame);
    return JNI_TRUE;
}

jintArray JNICALL readWorn(JNIEnv* env, jclass, jlong world, jlong actor) noexcept
{
    std::array<jint, 23> result{};
    jsize count = 0;
    if (eightELayout()) {
        const auto frame = inventoryOperationsFrame(world);
        if (!frame || actor != 0)
            return nullptr;
        for (const auto item : nativePlayerWornItems(frame.image)) {
            if (item)
                result[count++] = static_cast<jint>(item);
        }
    } else {
        const auto frame = actorFrame(world, actor);
        if (!frame)
            return nullptr;
        const auto append = [&](uint32_t item) {
            if (belongsTo(frame.image, item, inventoryId(frame)))
                result[count++] = static_cast<jint>(item);
        };
        for (size_t index = firstWornMode; index < garmentMode; ++index)
            append(read<uint32_t>(frame.body + wornOffset + index * sizeof(uint32_t)));
        for (const auto item : read<std::array<uint32_t, 16>>(frame.body + clothesOffset))
            append(item);
    }
    const auto values = env->NewIntArray(count);
    if (values && count)
        env->SetIntArrayRegion(values, 0, count, result.data());
    return values;
}

jboolean JNICALL setWorn(JNIEnv* env, jclass, jlong world, jlong actor, jstring name, jint id) noexcept
{
    const auto frame = actorFrame(world, actor, true);
    if (!frame || !name)
        return JNI_FALSE;
    try {
        const auto location = luaString(env, name);
        const auto item = static_cast<uint32_t>(id);
        if (!item) {
            if (clearWorn(frame, [&](uint32_t current) { return sameLocation(location, itemLocation(frame, current)); }))
                updateEquipment(frame);
            return JNI_TRUE;
        }
        const auto definition = itemDefinition(frame, item);
        if (!definition || !belongsTo(frame.image, item, inventoryId(frame)) ||
            !sameLocation(location, bodyLocation(frame, *definition)))
            return JNI_FALSE;
        if (isWorn(frame.body, item))
            return JNI_TRUE;
        auto* record = row(frame.image, itemDefinitionsRva, *definition, nativeItemDefinitionStride());
        if (!record)
            return JNI_FALSE;
        // The f95 routine returns an Odin byte enum in AL.
        using FindMode = uint8_t (*)(const unsigned char*, void*);
        const auto mode = reinterpret_cast<FindMode>(frame.image + equipModeRva)(record, frame.context);
        if (mode < firstWornMode || mode > garmentMode)
            return JNI_FALSE;
        const auto previous = read<std::array<unsigned char, equipmentSlotsSize>>(frame.body + primaryHandOffset);
        using Equip = void (*)(unsigned char*, uint32_t, uint32_t, void*);
        reinterpret_cast<Equip>(frame.image + equipItemRva)(frame.body, item, mode, frame.context);
        if (!isWorn(frame.body, item)) {
            write(frame.body + primaryHandOffset, previous);
            return JNI_FALSE;
        }
        updateEquipment(frame);
        return JNI_TRUE;
    } catch (const std::exception& failure) {
        log("Could not change native survivor clothing", failure.what());
        return JNI_FALSE;
    }
}

jboolean JNICALL removeWorn(JNIEnv*, jclass, jlong world, jlong actor, jint id) noexcept
{
    const auto frame = actorFrame(world, actor, true);
    if (!frame)
        return JNI_FALSE;
    if (clearWorn(frame, [id](uint32_t current) { return id == 0 || current == static_cast<uint32_t>(id); }))
        updateEquipment(frame);
    return JNI_TRUE;
}

jboolean JNICALL refreshEquipment(JNIEnv*, jclass, jlong world, jlong actor) noexcept
{
    const auto frame = actorFrame(world, actor, true);
    if (!frame)
        return JNI_FALSE;
    updateEquipment(frame);
    return JNI_TRUE;
}

jstring JNICALL readBodyLocation(JNIEnv* env, jclass, jlong world, jint id) noexcept
{
    const auto frame = inventoryFrame(world);
    if (!frame)
        return nullptr;
    try {
        const auto location = itemLocation(frame, static_cast<uint32_t>(id));
        return location.empty() ? nullptr : javaString(env, location);
    } catch (const std::exception& failure) {
        log("Could not read the native item body location", failure.what());
        return nullptr;
    }
}

jstring JNICALL readDefinitionBodyLocation(JNIEnv* env, jclass, jlong world, jstring name) noexcept
{
    const auto frame = inventoryFrame(world);
    if (!frame || !name)
        return nullptr;
    try {
        const auto definition = definitionFor(frame, luaString(env, name));
        const auto location = definition ? bodyLocation(frame, static_cast<uint16_t>(*definition)) : std::string_view{};
        return location.empty() ? nullptr : javaString(env, location);
    } catch (const std::exception& failure) {
        log("Could not resolve the native clothing definition", failure.what());
        return nullptr;
    }
}

jint JNICALL readDefinitionKind(JNIEnv* env, jclass, jlong world, jstring name) noexcept
{
    const auto frame = inventoryOperationsFrame(world);
    if (!frame || !name)
        return -1;
    try {
        const auto definition = definitionFor(frame, luaString(env, name));
        const auto kind = definition ? nativeInventoryDefinitionKind(frame.image, *definition) : std::nullopt;
        return kind ? *kind : -1;
    } catch (const std::exception& failure) {
        log("Could not resolve the native item definition", failure.what());
        return -1;
    }
}

jint JNICALL readItemKind(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    if (bridgeLayout() || eightELayout()) {
        const auto kind = nativeItemKind(inventoryOperationsFrame(world).image, static_cast<uint32_t>(id));
        return kind ? *kind : -1;
    }
    const auto frame = inventoryFrame(world);
    const auto definition = itemDefinition(frame, static_cast<uint32_t>(id));
    const auto* record = definition ? row(frame.image, itemDefinitionsRva, *definition, nativeItemDefinitionStride()) : nullptr;
    return record ? read<uint8_t>(record + itemDefinitionKind) : -1;
}

jlong JNICALL readClothingAppearance(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto frame = inventoryFrame(world);
    const auto item = static_cast<uint32_t>(id);
    const auto* state = itemState(frame, item);
    if (!state || itemLocation(frame, item).empty()) return -1;
    uint32_t tint = 0;
    if (state[itemFlags] & clothingTintFlag) {
        const uint32_t rgb = (static_cast<uint32_t>(state[clothingTint]) << 16) |
            (static_cast<uint32_t>(state[clothingTint + 1]) << 8) | state[clothingTint + 2];
        tint = rgb + 1;
    }
    return static_cast<jlong>((static_cast<uint64_t>(state[clothingVariant]) << 32) | tint);
}

jboolean JNICALL writeClothingAppearance(JNIEnv*, jclass, jlong world, jint id, jint tint, jint variant) noexcept
{
    // The fork's setting writer at 0x5b7270 stores a tint-presence bit and a one-based texture index.
    if (tint < -2 || tint > 0xffffff || variant < -2 || variant > 127) return JNI_FALSE;
    const auto frame = inventoryFrame(world, true);
    const auto item = static_cast<uint32_t>(id);
    const auto info = frame ? nativeInventoryItem(frame.image, item) : std::nullopt;
    auto* state = itemState(frame, item);
    if (!info || !state || !nativeInventoryWritableContainer(frame.image, info->owner) ||
        !readable(state, nativeItemStateStride(), true) || itemLocation(frame, item).empty()) return JNI_FALSE;

    if (tint >= 0) {
        state[itemFlags] |= clothingTintFlag;
        state[clothingTint] = static_cast<uint8_t>(tint >> 16);
        state[clothingTint + 1] = static_cast<uint8_t>(tint >> 8);
        state[clothingTint + 2] = static_cast<uint8_t>(tint);
    } else if (tint == -1) {
        state[itemFlags] &= static_cast<uint8_t>(~clothingTintFlag);
        std::fill_n(state + clothingTint, 3, static_cast<uint8_t>(0));
    }
    if (variant >= -1) state[clothingVariant] = static_cast<uint8_t>(variant + 1);
    markItemChanged(frame, item);
    return JNI_TRUE;
}

jint JNICALL addItem(JNIEnv* env, jclass, jlong world, jint owner, jstring type) noexcept
{
    const auto frame = inventoryOperationsFrame(world, true);
    if (!frame || !type || !owner)
        return 0;
    try {
        const auto definition = definitionFor(frame, luaString(env, type));
        return definition ? static_cast<jint>(nativeInventoryAdd(frame.image, frame.context, static_cast<uint32_t>(owner),
            *definition)) : 0;
    } catch (const std::exception& failure) {
        log("Could not create the native inventory item", failure.what());
        return 0;
    }
}

jboolean JNICALL moveItem(JNIEnv*, jclass, jlong world, jint from, jint to, jint id) noexcept
{
    const auto frame = inventoryOperationsFrame(world, true);
    return nativeInventoryMove(frame.image, frame.context, static_cast<uint32_t>(id), static_cast<uint32_t>(from),
        static_cast<uint32_t>(to)) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL deleteItem(JNIEnv*, jclass, jlong world, jint owner, jint id) noexcept
{
    const auto frame = inventoryOperationsFrame(world, true);
    return nativeInventoryDelete(frame.image, frame.context, static_cast<uint32_t>(id),
        static_cast<uint32_t>(owner)) ? JNI_TRUE : JNI_FALSE;
}

jint JNICALL getCondition(JNIEnv*, jclass, jlong world, jint id, jboolean maximum) noexcept
{
    if (bridgeLayout() || eightELayout()) {
        const auto condition = nativeItemCondition(inventoryOperationsFrame(world).image, static_cast<uint32_t>(id), maximum != JNI_FALSE);
        return condition ? *condition : -1;
    }
    const auto frame = inventoryFrame(world);
    const auto item = static_cast<uint32_t>(id);
    if (maximum) {
        const auto definition = itemDefinition(frame, item);
        return definition ? conditionMax(frame, *definition) : -1;
    }
    const auto* data = itemState(frame, item);
    return data ? read<uint8_t>(data + itemCondition) : -1;
}

jint JNICALL getDefinitionCondition(JNIEnv* env, jclass, jlong world, jstring type) noexcept
{
    const auto frame = inventoryOperationsFrame(world);
    if (!frame || !type)
        return -1;
    try {
        const auto definition = definitionFor(frame, luaString(env, type));
        const auto condition = definition ? nativeInventoryDefinitionCondition(frame.image, *definition) : std::nullopt;
        return condition ? *condition : -1;
    } catch (const std::exception&) {
        return -1;
    }
}

jboolean JNICALL setCondition(JNIEnv*, jclass, jlong world, jint id, jint condition) noexcept
{
    const auto frame = inventoryOperationsFrame(world, true);
    return nativeInventorySetCondition(frame.image, frame.context, static_cast<uint32_t>(id), condition) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL isFavorite(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto frame = inventoryFrame(world);
    const auto* data = itemState(frame, static_cast<uint32_t>(id));
    return data && (read<uint16_t>(data + itemFlags) & favoriteFlag) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL setFavorite(JNIEnv*, jclass, jlong world, jint id, jboolean favorite) noexcept
{
    const auto frame = inventoryFrame(world, true);
    const auto item = static_cast<uint32_t>(id);
    const auto nativeItem = nativeInventoryItem(frame.image, item);
    auto* data = itemState(frame, item);
    if (!data || !nativeItem || !nativeInventoryWritableContainer(frame.image, nativeItem->owner))
        return JNI_FALSE;
    const auto prior = read<uint16_t>(data + itemFlags);
    const auto changed = static_cast<uint16_t>(favorite ? prior | favoriteFlag : prior & ~favoriteFlag);
    if (prior != changed) {
        write(data + itemFlags, changed);
        markItemChanged(frame, item);
    }
    return JNI_TRUE;
}

jboolean JNICALL isEquipped(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto frame = eightELayout() ? inventoryOperationsFrame(world) : inventoryFrame(world);
    return nativeItemEquipped(frame.image, frame.context, static_cast<uint32_t>(id)) ? JNI_TRUE : JNI_FALSE;
}

jfloat JNICALL readCapacity(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    if (bridgeLayout() || eightELayout()) {
        const auto frame = inventoryOperationsFrame(world);
        return nativeContainerCapacity(frame.image, frame.context, static_cast<uint32_t>(id))
            .value_or(std::numeric_limits<float>::quiet_NaN());
    }
    const auto frame = inventoryFrame(world);
    const auto* capacity = frame && id > 0 ? row(frame.image, containerCapacitiesRva, id - 1, sizeof(float)) : nullptr;
    return capacity ? read<float>(capacity) : std::numeric_limits<float>::quiet_NaN();
}

jboolean JNICALL setCapacity(JNIEnv*, jclass, jlong world, jint id, jint capacity) noexcept
{
    const auto frame = inventoryOperationsFrame(world, true);
    return nativeInventorySetCapacity(frame.image, frame.context, static_cast<uint32_t>(id), capacity) ? JNI_TRUE : JNI_FALSE;
}

jfloat JNICALL readContainerWeight(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    if (bridgeLayout() || eightELayout()) {
        const auto frame = inventoryOperationsFrame(world);
        return nativeContainerWeight(frame.image, frame.context, static_cast<uint32_t>(id))
            .value_or(std::numeric_limits<float>::quiet_NaN());
    }
    const auto frame = inventoryFrame(world);
    if (!frame || !nativeInventoryContainer(frame.image, static_cast<uint32_t>(id)))
        return std::numeric_limits<float>::quiet_NaN();
    using Weight = float (*)(uint32_t, void*);
    return reinterpret_cast<Weight>(frame.image + containerWeightRva)(static_cast<uint32_t>(id), frame.context);
}

jfloat JNICALL readItemWeight(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    if (bridgeLayout() || eightELayout()) {
        const auto frame = inventoryOperationsFrame(world);
        return nativeItemWeight(frame.image, frame.context, static_cast<uint32_t>(id))
            .value_or(std::numeric_limits<float>::quiet_NaN());
    }
    const auto frame = inventoryFrame(world);
    if (!frame || !nativeInventoryItem(frame.image, static_cast<uint32_t>(id)))
        return std::numeric_limits<float>::quiet_NaN();
    using Weight = float (*)(uint32_t, void*);
    return reinterpret_cast<Weight>(frame.image + itemWeightRva)(static_cast<uint32_t>(id), frame.context);
}

jfloat JNICALL readDefinitionWeight(JNIEnv* env, jclass, jlong world, jstring type) noexcept
{
    const auto frame = inventoryOperationsFrame(world);
    if (!frame || !type)
        return std::numeric_limits<float>::quiet_NaN();
    try {
        const auto definition = definitionFor(frame, luaString(env, type));
        const auto weight = definition ? nativeInventoryDefinitionWeight(frame.image, *definition) : std::nullopt;
        return weight.value_or(std::numeric_limits<float>::quiet_NaN());
    } catch (const std::exception&) {
        return std::numeric_limits<float>::quiet_NaN();
    }
}

jobjectArray stringArray(JNIEnv* env, const std::set<std::string_view>& names)
{
    const auto type = env->FindClass("java/lang/String");
    if (!type)
        return nullptr;
    const auto result = env->NewObjectArray(static_cast<jsize>(names.size()), type, nullptr);
    env->DeleteLocalRef(type);
    if (!result)
        return nullptr;
    jsize index = 0;
    for (const auto name : names) {
        const auto value = javaString(env, name);
        if (!value)
            return nullptr;
        env->SetObjectArrayElement(result, index++, value);
        env->DeleteLocalRef(value);
        if (env->ExceptionCheck())
            return nullptr;
    }
    return result;
}

jobjectArray JNICALL readBodyLocationCatalog(JNIEnv* env, jclass, jlong world) noexcept
{
    const auto frame = inventoryFrame(world);
    if (!frame)
        return nullptr;
    try {
        std::set<std::string_view> result;
        const auto locations = read<NativeArray>(frame.image + bodyLocationsRva);
        if (locations.count < 0 || locations.count > 256)
            return nullptr;
        for (uint32_t index = 0; index < locations.count; ++index) {
            const auto* entry = row(frame.image, bodyLocationsRva, index, sizeof(OdinString));
            const auto name = entry ? text(read<OdinString>(entry)) : std::string_view{};
            if (!name.empty())
                result.insert(name);
        }
        return stringArray(env, result);
    } catch (const std::exception& failure) {
        log("Could not read native body locations", failure.what());
        return nullptr;
    }
}

jobjectArray JNICALL readAttachmentCatalog(JNIEnv* env, jclass, jlong world) noexcept
{
    const auto frame = inventoryFrame(world);
    if (!frame)
        return nullptr;
    try {
        std::set<std::string_view> result;
        const auto slots = read<NativeArray>(frame.image + hotbarSlotsRva);
        if (slots.count < 0 || slots.count > 255)
            return nullptr;
        const auto admit = [&](const OdinString& entry) {
            const auto name = text(entry);
            if (!name.empty())
                result.insert(name);
        };
        for (uint32_t index = 0; index < slots.count; ++index) {
            const auto* entry = row(frame.image, hotbarSlotsRva, index, hotbarSlotStride);
            if (!entry)
                return nullptr;
            admit(read<OdinString>(entry));
            admit(read<OdinString>(entry + sizeof(OdinString)));
            const auto mappings = read<NativeArray>(entry + 0x40);
            if (mappings.count < 0 || mappings.count > 256 || (mappings.count &&
                !readable(mappings.data, static_cast<size_t>(mappings.count) * sizeof(OdinString))))
                return nullptr;
            for (int64_t mapping = 0; mapping < mappings.count; ++mapping)
                admit(read<OdinString>(mappings.data + mapping * sizeof(OdinString)));
        }
        return stringArray(env, result);
    } catch (const std::exception& failure) {
        log("Could not read native attachment locations", failure.what());
        return nullptr;
    }
}

jintArray JNICALL readAttachedItems(JNIEnv* env, jclass, jlong world, jlong actor) noexcept
{
    const auto frame = actorFrame(world, actor);
    if (!frame)
        return nullptr;
    const auto count = read<uint8_t>(frame.body + hotbarCountOffset);
    if (count > 10)
        return nullptr;
    std::array<jint, 10> ids{};
    for (size_t index = 0; index < count; ++index) {
        const auto item = read<uint32_t>(frame.body + hotbarItemOffset + index * sizeof(uint32_t));
        if (belongsTo(frame.image, item, inventoryId(frame)))
            ids[index] = static_cast<jint>(item);
    }
    const auto result = env->NewIntArray(count);
    if (result && count)
        env->SetIntArrayRegion(result, 0, count, ids.data());
    return result;
}

jobjectArray JNICALL readAttachedLocations(JNIEnv* env, jclass, jlong world, jlong actor) noexcept
{
    const auto frame = actorFrame(world, actor);
    if (!frame)
        return nullptr;
    const auto count = read<uint8_t>(frame.body + hotbarCountOffset);
    if (count > 10)
        return nullptr;
    const auto type = env->FindClass("java/lang/String");
    if (!type)
        return nullptr;
    const auto result = env->NewObjectArray(count, type, nullptr);
    env->DeleteLocalRef(type);
    if (!result)
        return nullptr;
    try {
        for (jsize index = 0; index < count; ++index) {
            const auto item = read<uint32_t>(frame.body + hotbarItemOffset + index * sizeof(uint32_t));
            if (!belongsTo(frame.image, item, inventoryId(frame)))
                continue;
            const auto slot = read<uint8_t>(frame.body + hotbarSlotOffset + index);
            const auto name = attachmentLocation(frame, slot, item);
            if (name.empty())
                continue;
            const auto converted = javaString(env, name);
            if (!converted)
                return nullptr;
            env->SetObjectArrayElement(result, index, converted);
            env->DeleteLocalRef(converted);
            if (env->ExceptionCheck())
                return nullptr;
        }
        return result;
    } catch (const std::exception& failure) {
        log("Could not read native survivor attachments", failure.what());
        return nullptr;
    }
}

jint JNICALL getAttachedItem(JNIEnv* env, jclass, jlong world, jlong actor, jstring name) noexcept
{
    const auto frame = actorFrame(world, actor);
    if (!frame || !name)
        return 0;
    try {
        return static_cast<jint>(attachedItemInLocation(frame, luaString(env, name)));
    } catch (const std::exception& failure) {
        log("Could not query the native attachment", failure.what());
        return 0;
    }
}

jboolean JNICALL setAttached(JNIEnv* env, jclass, jlong world, jlong actor, jstring name, jint id) noexcept
{
    const auto frame = actorFrame(world, actor, true);
    const auto item = static_cast<uint32_t>(id);
    if (!frame || !name || (item && !belongsTo(frame.image, item, inventoryId(frame))))
        return JNI_FALSE;
    try {
        const auto expected = luaString(env, name);
        if (expected.empty())
            return JNI_FALSE;
        using Refresh = void (*)(unsigned char*, void*);
        if (item)
            reinterpret_cast<Refresh>(frame.image + refreshHotbarRva)(frame.body, frame.context);
        const auto count = read<uint8_t>(frame.body + hotbarCountOffset);
        if (count > 10)
            return JNI_FALSE;
        auto attached = read<std::array<uint32_t, 10>>(frame.body + hotbarItemOffset);
        for (size_t index = 0; index < count; ++index) {
            const auto slot = read<uint8_t>(frame.body + hotbarSlotOffset + index);
            if (!attachedLocationMatches(frame, slot, item ? item : attached[index], expected))
                continue;
            using Attachable = bool (*)(const unsigned char*, uint64_t, uint32_t, void*);
            if (item && !reinterpret_cast<Attachable>(frame.image + attachableRva)(frame.body, index, item, frame.context))
                continue;
            if (item)
                std::replace(attached.begin(), attached.end(), item, uint32_t{});
            attached[index] = item;
            write(frame.body + hotbarItemOffset, attached);
            return JNI_TRUE;
        }
        return item ? JNI_FALSE : JNI_TRUE;
    } catch (const std::exception& failure) {
        log("Could not change native survivor attachments", failure.what());
        return JNI_FALSE;
    }
}
}

bool nativeItemEquipped(const unsigned char* image, void* context, uint32_t item, bool localOnly) noexcept
{
    if (!image || !context || (!ef4Layout() && !bridgeLayout() && !f95Layout() && !eightELayout()))
        return false;
    const auto info = nativeInventoryItem(image, item);
    if (!info)
        return false;
    const auto owner = actorOwning({image, context}, info->owner);
    if (!owner || !readable(owner.body + primaryHandOffset, equipmentSlotsSize) ||
        (localOnly && inventoryId(owner) != nativePlayerInventory(image)))
        return false;
    const auto held = read<std::array<uint32_t, 2>>(owner.body + primaryHandOffset);
    return held[0] == item || held[1] == item || isWorn(owner.body, item);
}

int nativeItemAttachedSlot(const unsigned char* image, void* context, uint32_t item,
    std::optional<uint32_t> knownOwner) noexcept
{
    const bool eightE = eightELayout();
    if (!image || !context || (!ef4Layout() && !bridgeLayout() && !f95Layout() && !eightE))
        return -1;
    if (!knownOwner) {
        const auto info = nativeInventoryItem(image, item);
        if (!info)
            return -1;
        knownOwner = info->owner;
    }
    Frame owner;
    if (eightE && *knownOwner && *knownOwner == nativePlayerInventory(image))
        owner = {image, context, const_cast<unsigned char*>(image + familyPlayerRva.current())};
    else if (!eightE)
        owner = actorOwning({image, context}, *knownOwner);
    if (!owner)
        return -1;
    const auto offset = bridgeLayout() || eightE ? deb8HotbarItemOffset : hotbarItemOffset;
    constexpr size_t slotCount = 10;
    if (!readable(owner.body + offset, slotCount * sizeof(uint32_t)))
        return -1;
    const auto attached = read<std::array<uint32_t, slotCount>>(owner.body + offset);
    const auto count = eightE ? read<uint8_t>(owner.body + eightEHotbarCountOffset) : slotCount;
    if (count > attached.size())
        return -1;
    const auto end = attached.begin() + count;
    const auto found = std::find(attached.begin(), end, item);
    return found == end ? -1 : static_cast<int>(found - attached.begin()) + 1;
}

std::string_view nativeItemAttachmentText(const unsigned char* image, void* context, uint32_t item,
    int attachedSlot, bool model) noexcept
{
    if (!eightELayout() || !image || !context || attachedSlot < 1 || attachedSlot > 10)
        return {};
    const Frame frame{image, context, const_cast<unsigned char*>(image + familyPlayerRva.current())};
    const auto slot = read<uint8_t>(frame.body + eightEHotbarSlotOffset + attachedSlot - 1);
    if (!slot)
        return {};
    if (model)
        return attachmentLocation(frame, slot, item);
    const auto* definition = row(image, familyHotbarSlotsRva.current(), slot - 1, hotbarSlotStride);
    return definition ? text(read<OdinString>(definition)) : std::string_view{};
}

std::array<uint32_t, 23> nativePlayerWornItems(const unsigned char* image) noexcept
{
    std::array<uint32_t, 23> result{};
    if (!image || (!f95Layout() && !eightELayout()))
        return result;
    const auto* body = image + (eightELayout() ? familyPlayerRva.current() : f95PlayerRva);
    const auto owner = nativePlayerInventory(image);
    const auto add = [&](uint32_t item, auto& next) {
        if (belongsTo(image, item, owner) && std::find(result.begin(), next, item) == next)
            *next++ = item;
    };
    auto next = result.begin();
    for (size_t index = firstWornMode; index < garmentMode; ++index)
        add(read<uint32_t>(body + wornOffset + index * sizeof(uint32_t)), next);
    for (const auto item : read<std::array<uint32_t, 16>>(body + clothesOffset))
        add(item, next);
    return result;
}

bool setNativePlayerEquipment(const unsigned char* image, void* context, uint32_t item,
    PlayerEquipment slot) noexcept
{
    const bool eightE = eightELayout();
    if ((!f95Layout() && !eightE) || !image || !context || networkRole() != NetworkRole::Standalone ||
        (!eightE && !de755InPlay()))
        return false;
    const auto inventory = nativePlayerInventory(image);
    const bool canEquip = !item || (eightE ? nativeInventoryContains(image, inventory, item) : belongsTo(image, item, inventory));
    if (!canEquip)
        return false;
    const Frame frame{image, context, const_cast<unsigned char*>(image + (eightE ? familyPlayerRva.current() : f95PlayerRva))};
    if (slot == PlayerEquipment::RemoveWorn) {
        if (item && clearWorn(frame, [item](uint32_t current) { return item == current; }))
            updateEquipment(frame);
        return true;
    }
    uint32_t mode = slot == PlayerEquipment::Secondary ? secondaryMode : primaryMode;
    if (slot == PlayerEquipment::Worn) {
        const auto definition = itemDefinition(frame, item);
        const auto definitions = eightE ? familyItemDefinitionsRva.current() : f95ItemDefinitionsRva;
        const auto* record = definition ? row(image, definitions, *definition, nativeItemDefinitionStride()) : nullptr;
        if (!record)
            return false;
        using FindMode = uint8_t (*)(const unsigned char*, void*);
        mode = reinterpret_cast<FindMode>(image + (eightE ? familyEquipModeRva.current() : f95EquipModeRva))(record, context);
        if (mode < firstWornMode || mode > garmentMode)
            return false;
    } else if (item && item == nativePlayerHand(image, slot == PlayerEquipment::Primary)) {
        mode = linkedHandsMode;
    }
    using Equip = void (*)(unsigned char*, uint32_t, uint32_t, void*);
    reinterpret_cast<Equip>(image + (eightE ? familyEquipItemRva.current() : f95EquipItemRva))(frame.body, item, mode, context);
    updateEquipment(frame);
    return slot == PlayerEquipment::Worn ? isWorn(frame.body, item) :
        nativePlayerHand(image, slot == PlayerEquipment::Secondary) == item;
}

bool queueNativeHotbarEquipment(const unsigned char* image, void* context, uint32_t item,
    bool primary, bool twoHands) noexcept
{
    const bool eightE = eightELayout();
    if ((!f95Layout() && !eightE) || !image || !context || !item || (!eightE && !de755InPlay()) ||
        networkRole() != NetworkRole::Standalone || !belongsTo(image, item, nativePlayerInventory(image)))
        return false;
    const bool held = nativePlayerHand(image, false) == item || nativePlayerHand(image, true) == item;
    const uint32_t mode = held ? 0 : twoHands ? linkedHandsMode : primary ? primaryMode : secondaryMode;
    // The native inventory defers mode zero for unequip, and modes one through three for equip.
    using Queue = void (*)(unsigned char*, uint32_t, uint32_t, void*);
    const auto address = eightE ? familyQueueEquipRva.current() : f95QueueEquipRva;
    reinterpret_cast<Queue>(image + address)(const_cast<unsigned char*>(image + (eightE ? familyPlayerRva.current() : f95PlayerRva)),
        item, mode, context);
    return true;
}

bool changeNativePlayerAttachment(const unsigned char* image, void* context, uint32_t item,
    std::string_view location, bool remove) noexcept
{
    const bool eightE = eightELayout();
    if ((!f95Layout() && !eightE) || !image || !context || !item || networkRole() != NetworkRole::Standalone ||
        (!eightE && !de755InPlay()))
        return false;
    const auto owner = nativePlayerInventory(image);
    const bool owned = eightE ? nativeInventoryContains(image, owner, item) : belongsTo(image, item, owner);
    if (!remove && (location.empty() || !owned))
        return false;
    const auto player = eightE ? familyPlayerRva.current() : f95PlayerRva;
    const auto slots = eightE ? eightEHotbarSlotOffset : hotbarSlotOffset;
    const auto items = eightE ? deb8HotbarItemOffset : hotbarItemOffset;
    const Frame frame{image, context, const_cast<unsigned char*>(image + player)};
    using Attached = std::array<uint32_t, 10>;
    if (!readable(frame.body + items, sizeof(Attached), true))
        return false;
    using Refresh = void (*)(unsigned char*, void*);
    reinterpret_cast<Refresh>(image + (eightE ? familyRefreshHotbarRva.current() : f95RefreshHotbarRva))(frame.body, context);
    auto attached = read<Attached>(frame.body + items);
    if (remove) {
        if (std::find(attached.begin(), attached.end(), item) != attached.end()) {
            std::replace(attached.begin(), attached.end(), item, uint32_t{});
            write(frame.body + items, attached);
            if (eightE)
                nativeInventoryTouch(image, context, owner);
        }
        return true;
    }
    const auto count = read<uint8_t>(frame.body + (eightE ? eightEHotbarCountOffset : hotbarCountOffset));
    if (count > attached.size())
        return false;
    size_t fallbackMatch = attached.size();
    for (size_t index = 0; index < count; ++index) {
        const auto slot = read<uint8_t>(frame.body + slots + index);
        if (!attachedLocationMatches(frame, slot, item, location))
            continue;
        if (fallbackMatch == attached.size())
            fallbackMatch = index;
        using Attachable = bool (*)(const unsigned char*, uint64_t, uint32_t, void*);
        const auto fits = reinterpret_cast<Attachable>(image + (eightE ? familyAttachableRva.current() : f95AttachableRva));
        if (!fits(frame.body, index, item, context))
            continue;
        fallbackMatch = index;
        break;
    }
    if (fallbackMatch < count) {
        const size_t index = fallbackMatch;
        auto hands = read<std::array<uint32_t, 2>>(frame.body + primaryHandOffset);
        const bool wasHeld = hands[0] == item || hands[1] == item;
        if (eightE && wasHeld) {
            if (!readable(frame.body + primaryHandOffset, sizeof hands, true))
                return false;
            // pz_hotbar.odin hotbar_done clears either hand before committing the attachment.
            std::replace(hands.begin(), hands.end(), item, uint32_t{});
            write(frame.body + primaryHandOffset, hands);
        }
        const auto wasAttached = attached[index] == item;
        std::replace(attached.begin(), attached.end(), item, uint32_t{});
        attached[index] = item;
        write(frame.body + items, attached);
        if (eightE && (!wasAttached || wasHeld))
            nativeInventoryTouch(image, context, owner);
        return true;
    }
    return false;
}

std::array<uint32_t, 10> nativePlayerAttachments(const unsigned char* image, void* context) noexcept
{
    if (!eightELayout() || !image || !context)
        return {};
    const Frame frame{image, context, const_cast<unsigned char*>(image + familyPlayerRva.current())};
    const auto count = read<uint8_t>(frame.body + eightEHotbarCountOffset);
    auto items = read<std::array<uint32_t, 10>>(frame.body + deb8HotbarItemOffset);
    if (count > items.size()) return {};
    const auto owner = inventoryId(frame);
    for (size_t i = 0; i < items.size(); ++i)
        if (i >= count || !belongsTo(image, items[i], owner)) items[i] = 0;
    return items;
}

uint32_t nativePlayerAttachment(const unsigned char* image, void* context, std::string_view location) noexcept
{
    if ((!f95Layout() && !eightELayout()) || !image || !context || location.empty())
        return 0;
    const auto player = eightELayout() ? familyPlayerRva.current() : f95PlayerRva;
    return attachedItemInLocation({image, context, const_cast<unsigned char*>(image + player)}, location);
}

bool nativeInventoryMove(const unsigned char* image, void* context, uint32_t item, uint32_t source, uint32_t destination) noexcept
{
    const auto before = nativeInventoryItem(image, item);
    if (!context || !before || before->owner != source || networkRole() != NetworkRole::Standalone ||
        !nativeInventoryWritableContainer(image, source) || (source && !nativeInventoryContains(image, source, item)) ||
        !nativeInventoryWritableContainer(image, destination, before->contents))
        return false;
    if (source == destination)
        return true;
    if (!allowJavaInventoryTransfer(image, context, source, destination))
        return false;
    using Move = void (*)(uint32_t, uint32_t, void*);
    const auto move = eightELayout() ? familyMoveItemRva.current() : f95Layout() ? f95MoveItemRva :
        fiveAcLayout() ? fiveAcMoveItemRva : deb8Layout() ? deb8MoveItemRva : moveItemRva;
    reinterpret_cast<Move>(image + move)(item, destination, context);
    const auto after = nativeInventoryItem(image, item);
    if (!after || after->owner != destination || (destination && !nativeInventoryContains(image, destination, item)))
        return false;
    equipmentItemMoved({image, context}, item, source);
    return true;
}

bool nativeInventoryDelete(const unsigned char* image, void* context, uint32_t item, uint32_t owner) noexcept
{
    const auto before = nativeInventoryItem(image, item);
    if (!context || !owner || !before || before->owner != owner || networkRole() != NetworkRole::Standalone ||
        !nativeInventoryWritableContainer(image, owner) || !nativeInventoryContains(image, owner, item))
        return false;
    using Delete = void (*)(uint32_t, void*);
    const auto remove = eightELayout() ? familyDeleteItemRva.current() : f95Layout() ? f95DeleteItemRva :
        fiveAcLayout() ? fiveAcDeleteItemRva : deb8Layout() ? deb8DeleteItemRva : deleteItemRva;
    reinterpret_cast<Delete>(image + remove)(item, context);
    if (nativeInventoryItem(image, item))
        return false;
    equipmentItemMoved({image, context}, item, owner);
    return true;
}

std::optional<NativeEquipmentDefinition> nativeEquipmentDefinition(uint64_t world, std::string_view fullType) noexcept
{
    const auto frame = inventoryFrame(static_cast<jlong>(world));
    const auto found = frame ? definitionFor(frame, fullType) : std::nullopt;
    if (!found)
        return std::nullopt;
    const auto index = static_cast<uint16_t>(*found);
    const auto* record = row(frame.image, itemDefinitionsRva, index, nativeItemDefinitionStride());
    return record ? std::optional<NativeEquipmentDefinition>{{record, index}} : std::nullopt;
}

std::optional<NativeEquipmentItem> nativeEquipmentItem(uint64_t world, uint32_t item, bool writable) noexcept
{
    const auto frame = inventoryFrame(static_cast<jlong>(world), writable);
    const auto entry = frame ? nativeInventoryItem(frame.image, item) : std::nullopt;
    if (!entry || (writable && !nativeInventoryWritableContainer(frame.image, entry->owner)))
        return std::nullopt;
    const auto index = itemDefinition(frame, item);
    auto* state = itemState(frame, item);
    const auto* record = index ? row(frame.image, itemDefinitionsRva, *index, nativeItemDefinitionStride()) : nullptr;
    if (!state || !record || (writable && !readable(state, nativeItemStateStride(), true)))
        return std::nullopt;
    return NativeEquipmentItem{{record, *index}, state, entry->owner};
}

std::string nativeEquipmentType(uint64_t world, uint16_t index)
{
    const auto frame = inventoryFrame(static_cast<jlong>(world));
    const auto* record = frame ? row(frame.image, itemDefinitionsRva, index, nativeItemDefinitionStride()) : nullptr;
    if (!record)
        return {};
    const auto name = text(read<OdinString>(record));
    if (name.empty())
        return {};
    for (const auto& [qualified, native] : qualifiedTypes) {
        if (native == name)
            return qualified;
    }
    return "Base." + std::string(name);
}

void notifyNativeEquipmentChanged(uint64_t world, uint32_t item) noexcept
{
    const auto frame = inventoryFrame(static_cast<jlong>(world), true);
    if (frame)
        markItemChanged(frame, item);
}

uint32_t ensureSurvivorInventory(const unsigned char* image, unsigned char* body, void* context) noexcept
{
    if (!image || !body || !context || !ef4Layout())
        return 0;
    const auto existing = read<uint32_t>(body + inventoryOffset);
    const auto slot = read<uint16_t>(body);
    if (!slot)
        return 0;
    if (existing) {
        const auto* owner = containerOwner(image, existing);
        return owner && read<uint32_t>(owner) == slot ? existing : 0;
    }
    using NewContainer = uint32_t (*)(uint8_t, float, uint8_t, uint32_t, void*);
    const auto create = reinterpret_cast<NewContainer>(image + newContainerRva);
    const auto id = create(playerContainerKind, read<float>(image + defaultCapacityRva), 0, slot, context);
    const auto* owner = containerOwner(image, id);
    if (!owner || read<uint32_t>(owner) != slot)
        return 0;
    write(body + inventoryOffset, id);
    return id;
}

bool suspendSurvivorEquipment(const unsigned char* image, unsigned char* body, void* context) noexcept
{
    if (!image || !body || !context || !ef4Layout())
        return false;
    const auto id = read<uint32_t>(body + inventoryOffset);
    if (!id)
        return true;
    auto* owner = containerOwner(image, id);
    if (!owner || (id & suspendedBit) || read<uint32_t>(owner) != read<uint16_t>(body))
        return false;
    write(owner, suspendedBit | id);
    writeEquipment(body, Equipment{});
    return true;
}

std::string captureSurvivorEquipment(const unsigned char* image, const unsigned char* body)
{
    if (!image || !body || !ef4Layout())
        return {};
    Equipment equipment;
    equipment.container = read<uint32_t>(body + inventoryOffset);
    if (!equipment.container)
        return {};
    const auto* owner = containerOwner(image, equipment.container);
    if (!owner || read<uint32_t>(owner) != read<uint16_t>(body))
        throw std::runtime_error("Native survivor inventory has an invalid owner");
    equipment.owner = read<uint32_t>(owner);
    equipment.hands = read<decltype(equipment.hands)>(body + primaryHandOffset);
    equipment.worn = read<decltype(equipment.worn)>(body + wornOffset);
    equipment.clothes = read<decltype(equipment.clothes)>(body + clothesOffset);
    equipment.hotbarSlots = read<decltype(equipment.hotbarSlots)>(body + hotbarSlotOffset);
    equipment.hotbarItems = read<decltype(equipment.hotbarItems)>(body + hotbarItemOffset);
    equipment.hotbarCount = read<uint8_t>(body + hotbarCountOffset);
    if (equipment.hotbarCount > equipment.hotbarSlots.size())
        throw std::runtime_error("Native survivor has more attachment slots than the fork allows");
    clearUnowned(image, equipment.container, equipment.hands);
    clearUnowned(image, equipment.container, equipment.worn);
    clearUnowned(image, equipment.container, equipment.clothes);
    clearUnowned(image, equipment.container, equipment.hotbarItems);
    return {reinterpret_cast<const char*>(&equipment), sizeof equipment};
}

bool restoreSurvivorEquipment(const unsigned char* image, unsigned char* body, void* context,
    std::string_view payload) noexcept
{
    if (!image || !body || !context || !ef4Layout())
        return false;
    if (payload.empty())
        return true;
    if (payload.size() != sizeof(Equipment))
        return false;
    auto equipment = read<Equipment>(payload.data());
    const auto slot = read<uint16_t>(body);
    const auto current = read<uint32_t>(body + inventoryOffset);
    if (equipment.version != equipmentVersion || !slot || !equipment.container ||
        (equipment.container & suspendedBit) || !equipment.owner ||
        equipment.owner > std::numeric_limits<uint16_t>::max() ||
        equipment.hotbarCount > equipment.hotbarSlots.size() ||
        (current && current != equipment.container))
        return false;
    auto* owner = containerOwner(image, equipment.container);
    if (!owner || claimedElsewhere(image, body, equipment.container))
        return false;
    const auto savedOwner = read<uint32_t>(owner);
    if (savedOwner != equipment.owner && savedOwner != (suspendedBit | equipment.container) &&
        !(current == equipment.container && savedOwner == slot))
        return false;
    const auto hotbar = read<NativeArray>(image + hotbarSlotsRva);
    for (size_t index = 0; index < equipment.hotbarCount; ++index) {
        const auto id = equipment.hotbarSlots[index];
        if (!id || id > hotbar.count)
            return false;
    }
    clearUnowned(image, equipment.container, equipment.hands);
    clearUnowned(image, equipment.container, equipment.worn);
    clearUnowned(image, equipment.container, equipment.clothes);
    clearUnowned(image, equipment.container, equipment.hotbarItems);
    write(owner, static_cast<uint32_t>(slot));
    writeEquipment(body, equipment);
    return true;
}

bool bindSurvivorEquipment(JNIEnv* env, const ItemModules& modules) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return true;
    try {
        std::map<std::string, std::string, std::less<>> names;
        for (const auto& [native, identity] : modules)
            names.emplace(identity.module + '.' + identity.type, native);
        qualifiedTypes = std::move(names);
        const auto type = env->FindClass("pzre/bridge/NativeSurvivorEquipment");
        if (!type)
            return false;
        const JNINativeMethod inventory[] = {
            {const_cast<char*>("getHand"), const_cast<char*>("(JJZ)I"), reinterpret_cast<void*>(getHand)},
            {const_cast<char*>("readDefinitionKind"), const_cast<char*>("(JLjava/lang/String;)I"),
                reinterpret_cast<void*>(readDefinitionKind)},
            {const_cast<char*>("readItemKind"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readItemKind)},
            {const_cast<char*>("addItem"), const_cast<char*>("(JILjava/lang/String;)I"), reinterpret_cast<void*>(addItem)},
            {const_cast<char*>("moveItem"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(moveItem)},
            {const_cast<char*>("deleteItem"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(deleteItem)},
            {const_cast<char*>("getCondition"), const_cast<char*>("(JIZ)I"), reinterpret_cast<void*>(getCondition)},
            {const_cast<char*>("getDefinitionCondition"), const_cast<char*>("(JLjava/lang/String;)I"), reinterpret_cast<void*>(getDefinitionCondition)},
            {const_cast<char*>("setCondition"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(setCondition)},
            {const_cast<char*>("readCapacity"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readCapacity)},
            {const_cast<char*>("setCapacity"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(setCapacity)},
            {const_cast<char*>("readContainerWeight"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readContainerWeight)},
            {const_cast<char*>("readItemWeight"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readItemWeight)},
            {const_cast<char*>("readDefinitionWeight"), const_cast<char*>("(JLjava/lang/String;)F"), reinterpret_cast<void*>(readDefinitionWeight)},
        };
        const JNINativeMethod equipment[] = {
            {const_cast<char*>("setHand"), const_cast<char*>("(JJZI)Z"), reinterpret_cast<void*>(setHand)},
            {const_cast<char*>("readWorn"), const_cast<char*>("(JJ)[I"), reinterpret_cast<void*>(readWorn)},
            {const_cast<char*>("setWorn"), const_cast<char*>("(JJLjava/lang/String;I)Z"), reinterpret_cast<void*>(setWorn)},
            {const_cast<char*>("removeWorn"), const_cast<char*>("(JJI)Z"), reinterpret_cast<void*>(removeWorn)},
            {const_cast<char*>("refreshEquipment"), const_cast<char*>("(JJ)Z"), reinterpret_cast<void*>(refreshEquipment)},
            {const_cast<char*>("readBodyLocation"), const_cast<char*>("(JI)Ljava/lang/String;"), reinterpret_cast<void*>(readBodyLocation)},
            {const_cast<char*>("readDefinitionBodyLocation"), const_cast<char*>("(JLjava/lang/String;)Ljava/lang/String;"),
                reinterpret_cast<void*>(readDefinitionBodyLocation)},
            {const_cast<char*>("readClothingAppearance"), const_cast<char*>("(JI)J"), reinterpret_cast<void*>(readClothingAppearance)},
            {const_cast<char*>("writeClothingAppearance"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(writeClothingAppearance)},
            {const_cast<char*>("isFavorite"), const_cast<char*>("(JI)Z"), reinterpret_cast<void*>(isFavorite)},
            {const_cast<char*>("setFavorite"), const_cast<char*>("(JIZ)Z"), reinterpret_cast<void*>(setFavorite)},
            {const_cast<char*>("isEquipped"), const_cast<char*>("(JI)Z"), reinterpret_cast<void*>(isEquipped)},
            {const_cast<char*>("readBodyLocationCatalog"), const_cast<char*>("(J)[Ljava/lang/String;"), reinterpret_cast<void*>(readBodyLocationCatalog)},
            {const_cast<char*>("readAttachmentCatalog"), const_cast<char*>("(J)[Ljava/lang/String;"), reinterpret_cast<void*>(readAttachmentCatalog)},
            {const_cast<char*>("readAttachedItems"), const_cast<char*>("(JJ)[I"), reinterpret_cast<void*>(readAttachedItems)},
            {const_cast<char*>("readAttachedLocations"), const_cast<char*>("(JJ)[Ljava/lang/String;"), reinterpret_cast<void*>(readAttachedLocations)},
            {const_cast<char*>("getAttachedItem"), const_cast<char*>("(JJLjava/lang/String;)I"), reinterpret_cast<void*>(getAttachedItem)},
            {const_cast<char*>("setAttached"), const_cast<char*>("(JJLjava/lang/String;I)Z"), reinterpret_cast<void*>(setAttached)},
        };
        const bool bound = env->RegisterNatives(type, inventory, static_cast<jint>(std::size(inventory))) == JNI_OK &&
            ((!ef4Layout() && !eightELayout()) || env->RegisterNatives(type, equipment, static_cast<jint>(std::size(equipment))) == JNI_OK);
        env->DeleteLocalRef(type);
        return bound;
    } catch (const std::exception& failure) {
        log("Could not bind native survivor equipment", failure.what());
        return false;
    }
}
}
