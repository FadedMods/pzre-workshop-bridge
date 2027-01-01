#include "weapon_bridge.hpp"
#include "dev_debug.hpp"
#include "ui_sound.hpp"
#include "fork_world.hpp"
#include "java_values.hpp"
#include "lua_body_damage.hpp"
#include "lua_grid.hpp"
#include "lua_inventory.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "survivor_equipment.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <windows.h>

namespace pzre {
namespace {
constexpr uintptr_t weaponDefinitionsRva = 0x28f8b90;
constexpr uintptr_t firearmDefinitionRva = 0x5eecf0;
constexpr uintptr_t magazineDefinitionsRva = 0x28fafa0;
constexpr uintptr_t zombieShoveRva = 0x4ec6d0;
constexpr uintptr_t zombieHitRva = 0x4ed460;
constexpr uintptr_t localPlayerRva = 0xba1910;
constexpr uintptr_t partDefinitionsRva = 0x2cdaa00;
constexpr uintptr_t mountedPartsRva = 0x2cdaa20;
constexpr uintptr_t partFitsRva = 0x62a410;
constexpr uintptr_t partModifierRva = 0x6288a0;
constexpr uintptr_t applyPartRva = 0x62e7f0;
constexpr uintptr_t createItemRva = 0x5a1a70;
constexpr uintptr_t deleteItemRva = 0x5a3380;
constexpr uintptr_t mapSeedRva = 0x6d22c0;
constexpr uintptr_t mapHashRva = 0x6d4da0;
constexpr uintptr_t playWorldSoundRva = 0x101fb0;
constexpr uintptr_t standardSoundParamsRva = 0x940420;
constexpr uintptr_t bodyRandomPartRva = 0x2a5a10;
constexpr uintptr_t bodyCutRva = 0x2a5fb0;
constexpr uintptr_t bodyPartDamageRva = 0x2a63f0;
constexpr uintptr_t bodyDeepWoundRva = 0x2a6830;
constexpr uintptr_t bodyPartWeightsRva = 0x8e10f0;
constexpr uintptr_t actorHitReactionRva = 0x543cb0;
constexpr uintptr_t actorDeathRva = 0x543d10;
constexpr uintptr_t readAnimationFlagRva = 0x0fdd80;
constexpr uintptr_t writeAnimationFlagRva = 0x0fd5a0;
constexpr size_t weaponDefinitionStride = 0xf0;
constexpr size_t itemKind = 0x30;
constexpr size_t itemWeapon = 0x6a;
constexpr size_t itemDefaultUses = 0x84;
constexpr uint8_t weaponKind = 1;
constexpr uint8_t weaponPartKind = 11;
constexpr size_t actorInventory = 0x58;
constexpr size_t actorPrimary = 0x5c;
constexpr size_t actorSecondary = 0x60;
constexpr size_t actorPosition = 0x165c;
constexpr size_t actorFloor = 0x167c;
constexpr size_t actorDead = 0x2170;
constexpr size_t actorBodyDamage = 0x16b0;
constexpr size_t actorHealth = 0x1de8;
constexpr size_t actorIgnoreDamage = 0x2199;
constexpr size_t actorAnimation = 0x24a0;
constexpr size_t actorTraits = 0xac68;
constexpr size_t bodyPartCount = 17;
constexpr size_t bodyPartStride = 0x6c;
constexpr size_t bodyPartMax = 0x730;
constexpr float unitsPerTile = 16.f;
constexpr size_t partSlotCount = 6;

constexpr size_t stateUses = 0x10;
constexpr size_t stateGunFlags = 0xa2;
constexpr uint8_t chambered = 1;
constexpr uint8_t spentChambered = 2;
constexpr uint8_t jammed = 4;
constexpr uint8_t containsClip = 8;
constexpr uint8_t supportedGunFlags = chambered | spentChambered | jammed | containsClip;

constexpr size_t gunAmmo = 0;
constexpr size_t gunMagazine = 2;
constexpr size_t gunMaxAmmo = 0x38;
constexpr size_t gunAmmoPerShot = 0x40;
constexpr size_t gunAimed = 0x48;
constexpr size_t gunChamber = 0x49;
constexpr size_t gunRack = 0x4a;
constexpr size_t gunReloadType = 0x4e;
constexpr size_t gunRecoil = 0x58;
constexpr size_t gunAimingTime = 0x60;
constexpr size_t gunHitChance = 0x70;
constexpr size_t gunAimingRange = 0x80;
constexpr size_t gunProjectileCount = 0x90;
constexpr size_t gunSoundRadius = 0xa8;
constexpr size_t gunSoundVolume = 0xb0;
constexpr size_t gunRackSound = 0xd8;

constexpr jint isWeapon = 1;
constexpr jint isRanged = 2;
constexpr jint aimed = 4;
constexpr jint hasChamber = 8;
constexpr jint rackAfterShot = 16;
constexpr jint twoHands = 32;
constexpr jint requiresBothHands = 64;

template<typename T>
T read(const unsigned char* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<typename T>
void write(unsigned char* address, T value) noexcept
{
    std::memcpy(address, &value, sizeof value);
}

struct Frame {
    const unsigned char* image;
    void* context;
    uint64_t world;
};

struct OdinString {
    const char* data;
    int64_t size;
};

std::optional<Frame> frameFor(jlong world, bool writable = false) noexcept
{
    if (!ef4Layout())
        return std::nullopt;
    const auto revision = static_cast<uint64_t>(world);
    auto* context = nativeSurvivorContext(revision, writable);
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return context && image ? std::optional<Frame>{Frame{image, context, revision}} : std::nullopt;
}

jboolean JNICALL hasNativeDefinitions(JNIEnv*, jclass) noexcept { return ef4Layout() ? JNI_TRUE : JNI_FALSE; }

const unsigned char* weaponFor(const Frame& frame, const NativeEquipmentDefinition& definition) noexcept
{
    const auto index = read<uint16_t>(definition.record + itemWeapon);
    const auto* records = read<const unsigned char*>(frame.image + weaponDefinitionsRva);
    const auto count = read<int64_t>(frame.image + weaponDefinitionsRva + sizeof records);
    if (!records || !index || index > count)
        return nullptr;
    const auto* record = records + (index - 1) * weaponDefinitionStride;
    return readable(record, weaponDefinitionStride) ? record : nullptr;
}

const unsigned char* gunFor(const Frame& frame, const NativeEquipmentDefinition& definition) noexcept
{
    if (read<uint8_t>(definition.record + itemKind) != weaponKind)
        return nullptr;
    // firearms.def_for_item_def resolves the item definition through weapons into the gun definition array.
    using Resolve = const unsigned char* (*)(uint16_t, void*);
    const auto* gun = reinterpret_cast<Resolve>(frame.image + firearmDefinitionRva)(definition.index, frame.context);
    return readable(gun, 0x178) ? gun : nullptr;
}

struct Magazine {
    uint16_t ammo;
    uint16_t capacity;
};

Magazine magazineFor(const Frame& frame, uint16_t index) noexcept
{
    const auto* header = frame.image + magazineDefinitionsRva;
    const auto tagged = read<uintptr_t>(header);
    const auto count = read<int64_t>(header + sizeof tagged);
    const auto scale = tagged & 63;
    if (count <= 0 || scale > 16)
        return {};
    const auto capacity = size_t{1} << scale;
    const auto* keys = reinterpret_cast<const unsigned char*>(tagged & ~uintptr_t{63});
    if (static_cast<uint64_t>(count) > capacity || !readable(keys, capacity * 14))
        return {};
    // Odin stores the three groups consecutively: uint16 keys, packed gun info, and hashes.
    const auto* values = keys + capacity * sizeof(uint16_t);
    const auto* hashes = values + capacity * sizeof(uint32_t);
    for (size_t slot = 0; slot < capacity; ++slot) {
        if (read<uint64_t>(hashes + slot * sizeof(uint64_t)) &&
            read<uint16_t>(keys + slot * sizeof(uint16_t)) == index)
            return read<Magazine>(values + slot * sizeof(Magazine));
    }
    return {};
}

template<typename Key>
const unsigned char* findPartMap(const Frame& frame, uintptr_t rva, Key key, size_t stride,
    size_t valuesPerLine = 0) noexcept
{
    const auto* header = frame.image + rva;
    const auto tagged = read<uintptr_t>(header);
    const auto count = read<int64_t>(header + sizeof tagged);
    const auto scale = tagged & 63;
    if (count <= 0 || scale > 24)
        return nullptr;
    const auto capacity = size_t{1} << scale;
    const auto valueOffset = [stride, valuesPerLine](size_t slot) {
        return valuesPerLine ? slot / valuesPerLine * 64 + slot % valuesPerLine * stride : slot * stride;
    };
    const auto* keys = reinterpret_cast<const unsigned char*>(tagged & ~uintptr_t{63});
    if (static_cast<uint64_t>(count) > capacity || !keys)
        return nullptr;
    const auto* values = keys + capacity * sizeof(Key);
    const auto* hashes = values + valueOffset(capacity);
    if (!readable(hashes, capacity * sizeof(uint64_t)))
        return nullptr;
    using Seed = uint64_t (*)(uintptr_t);
    using Hash = uint64_t (*)(const void*, uint64_t, size_t);
    const auto seed = reinterpret_cast<Seed>(frame.image + mapSeedRva)(reinterpret_cast<uintptr_t>(keys));
    const auto hash = reinterpret_cast<Hash>(frame.image + mapHashRva)(&key, seed, sizeof key);
    const auto mask = capacity - 1;
    for (size_t distance = 0; distance < capacity; ++distance) {
        const auto slot = (hash + distance) & mask;
        const auto stored = read<uint64_t>(hashes + slot * sizeof(uint64_t));
        if (!stored || (stored != hash && ((slot - stored) & mask) < distance))
            break;
        if (stored == hash) {
            const auto* entry = keys + slot * sizeof(Key);
            const auto* value = values + valueOffset(slot);
            if (readable(entry, sizeof(Key)) && read<Key>(entry) == key)
                return readable(value, stride) ? value : nullptr;
        }
    }
    return nullptr;
}

using Parts = std::array<uint16_t, partSlotCount>;

Parts mountedParts(const Frame& frame, uint32_t weapon) noexcept
{
    const auto* entry = findPartMap(frame, mountedPartsRva, weapon, sizeof(Parts), 5);
    return entry ? read<Parts>(entry) : Parts{};
}

const unsigned char* partDefinition(const Frame& frame, uint16_t definition) noexcept
{
    return findPartMap(frame, partDefinitionsRva, definition, 0x80);
}

jint nonnegativeInt(int64_t value) noexcept
{
    return static_cast<jint>(std::clamp(value, int64_t{0}, static_cast<int64_t>(std::numeric_limits<jint>::max())));
}

int ammoCapacity(const Frame& frame, const NativeEquipmentDefinition& definition, const unsigned char* gun) noexcept
{
    return gun ? nonnegativeInt(read<int64_t>(gun + gunMaxAmmo)) : magazineFor(frame, definition.index).capacity;
}

std::optional<NativeEquipmentDefinition> definitionFor(const Frame& frame, uint32_t id, JNIEnv* env, jstring type)
{
    if (!id)
        return type ? nativeEquipmentDefinition(frame.world, luaString(env, type)) : std::nullopt;
    const auto item = nativeEquipmentItem(frame.world, id, false);
    return item ? std::optional<NativeEquipmentDefinition>{item->definition} : std::nullopt;
}

jintArray JNICALL readPart(JNIEnv* env, jclass, jlong world, jint id, jstring type) noexcept
{
    try {
        const auto frame = frameFor(world);
        const auto definition = frame ? definitionFor(*frame, static_cast<uint32_t>(id), env, type) :
            std::nullopt;
        if (!definition || read<uint8_t>(definition->record + itemKind) != weaponPartKind)
            return nullptr;
        const auto* part = partDefinition(*frame, definition->index);
        if (!part || read<uint8_t>(part) >= partSlotCount)
            return nullptr;
        const auto* mounts = read<const uint16_t*>(part + 0x28);
        const auto count = read<int64_t>(part + 0x30);
        if (count < 0 || count > 512 || (count != 0 && !readable(mounts, static_cast<size_t>(count) * sizeof(uint16_t))))
            return nullptr;
        std::vector<jint> result;
        result.reserve(static_cast<size_t>(count) + 1);
        result.push_back(read<uint8_t>(part));
        for (int64_t i = 0; i < count; ++i)
            result.push_back(static_cast<jint>(mounts[i]) + 1);
        const auto size = static_cast<jsize>(result.size());
        const auto data = env->NewIntArray(size);
        if (data)
            env->SetIntArrayRegion(data, 0, size, result.data());
        return data;
    } catch (const std::exception& failure) {
        log("Could not read native weapon part definition", failure.what());
        return nullptr;
    }
}

jintArray JNICALL readParts(JNIEnv* env, jclass, jlong world, jint weapon) noexcept
{
    const auto frame = frameFor(world);
    const auto id = static_cast<uint32_t>(weapon);
    const auto item = frame ? nativeEquipmentItem(frame->world, id, false) : std::nullopt;
    if (!item || !gunFor(*frame, item->definition))
        return nullptr;
    const auto parts = mountedParts(*frame, id);
    std::array<jint, partSlotCount> values{};
    std::copy(parts.begin(), parts.end(), values.begin());
    const auto result = env->NewIntArray(static_cast<jsize>(values.size()));
    if (result)
        env->SetIntArrayRegion(result, 0, static_cast<jsize>(values.size()), values.data());
    return result;
}

jfloat JNICALL readPartModifier(JNIEnv*, jclass, jlong world, jint weapon, jint stat) noexcept
{
    if (stat != 0 && stat != 1 && stat != 4)
        return 0.f;
    const auto frame = frameFor(world);
    const auto id = static_cast<uint32_t>(weapon);
    const auto item = frame ? nativeEquipmentItem(frame->world, id, false) : std::nullopt;
    if (!item || !gunFor(*frame, item->definition))
        return 0.f;
    using Modifier = float (*)(uint32_t, uint64_t, void*);
    return reinterpret_cast<Modifier>(frame->image + partModifierRva)(id, static_cast<uint64_t>(stat), frame->context);
}

unsigned char* actorBody(const Frame& frame, jlong actor) noexcept
{
    return actor == 0 ? const_cast<unsigned char*>(frame.image + localPlayerRva) :
        nativeSurvivorBody(frame.world, actor, true);
}

void applyPart(const Frame& frame, unsigned char* body, uint32_t weapon, uint32_t inventory,
    uint32_t part, uint8_t slot, bool attach) noexcept
{
    std::array<unsigned char, 0x20> request{};
    request[0] = static_cast<uint8_t>(attach ? 0x7e : 0x7f);
    write(request.data() + 4, weapon);
    write(request.data() + 8, inventory);
    write(request.data() + 0xc, inventory);
    write(request.data() + 0x18, part);
    request[0x1d] = slot;
    using Apply = void (*)(unsigned char*, const unsigned char*, void*);
    reinterpret_cast<Apply>(frame.image + applyPartRva)(body, request.data(), frame.context);
}

jboolean JNICALL attachPart(JNIEnv* env, jclass, jlong world, jlong actor, jint weapon, jint part,
    jstring type) noexcept
{
    try {
        const auto frame = frameFor(world, true);
        if (!frame)
            return JNI_FALSE;
        auto* body = actorBody(*frame, actor);
        if (!readable(body, actorInventory + sizeof(uint32_t)))
            return JNI_FALSE;
        const auto inventory = read<uint32_t>(body + actorInventory);
        const auto weaponId = static_cast<uint32_t>(weapon);
        const auto partId = static_cast<uint32_t>(part);
        const auto gun = nativeEquipmentItem(frame->world, weaponId, true);
        const auto item = partId ? nativeEquipmentItem(frame->world, partId, true) : std::nullopt;
        if (!inventory || !gun || gun->owner != inventory || !gunFor(*frame, gun->definition) ||
            (partId && (!item || item->owner != inventory)))
            return JNI_FALSE;
        const auto definition = partId ? std::optional<NativeEquipmentDefinition>{item->definition} :
            definitionFor(*frame, 0, env, type);
        if (!definition || read<uint8_t>(definition->record + itemKind) != weaponPartKind)
            return JNI_FALSE;
        const auto* record = partDefinition(*frame, definition->index);
        const auto slot = record ? read<uint8_t>(record) : partSlotCount;
        using Fits = bool (*)(uint32_t, uint16_t, void*);
        const auto fits = reinterpret_cast<Fits>(frame->image + partFitsRva);
        if (slot >= partSlotCount || !fits(weaponId, definition->index, frame->context))
            return JNI_FALSE;

        uint32_t attached = partId;
        if (!attached) {
            using Create = uint32_t (*)(uint32_t, uint32_t, void*);
            attached = reinterpret_cast<Create>(frame->image + createItemRva)(definition->index, inventory,
                frame->context);
        }
        if (!attached)
            return JNI_FALSE;
        applyPart(*frame, body, weaponId, inventory, attached, 0, true);
        const bool fitted = mountedParts(*frame, weaponId)[slot] == static_cast<uint32_t>(definition->index) + 1u;
        if (!partId && !fitted && nativeInventoryItem(frame->image, attached)) {
            using Delete = void (*)(uint32_t, void*);
            reinterpret_cast<Delete>(frame->image + deleteItemRva)(attached, frame->context);
        }
        return fitted ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& failure) {
        log("Could not mount native weapon part", failure.what());
        return JNI_FALSE;
    }
}

jint JNICALL detachPart(JNIEnv*, jclass, jlong world, jlong actor, jint weapon, jint slot) noexcept
{
    try {
        const auto frame = frameFor(world, true);
        if (!frame || slot < 0 || static_cast<size_t>(slot) >= partSlotCount)
            return 0;
        auto* body = actorBody(*frame, actor);
        if (!readable(body, actorInventory + sizeof(uint32_t)))
            return 0;
        const auto inventory = read<uint32_t>(body + actorInventory);
        const auto weaponId = static_cast<uint32_t>(weapon);
        const auto gun = nativeEquipmentItem(frame->world, weaponId, true);
        if (!inventory || !gun || gun->owner != inventory || !gunFor(*frame, gun->definition))
            return 0;
        const auto index = static_cast<size_t>(slot);
        const auto installed = mountedParts(*frame, weaponId)[index];
        const auto before = installed ? nativeInventoryItems(frame->image, inventory) : std::nullopt;
        if (!before)
            return 0;
        applyPart(*frame, body, weaponId, inventory, 0, static_cast<uint8_t>(index), false);
        if (mountedParts(*frame, weaponId)[index] != 0)
            return 0;
        const auto after = nativeInventoryItems(frame->image, inventory);
        if (!after)
            return 0;
        for (const auto id : *after) {
            if (std::find(before->begin(), before->end(), id) == before->end()) {
                const auto part = nativeEquipmentItem(frame->world, id, false);
                if (part && static_cast<uint32_t>(part->definition.index) + 1u == installed)
                    return static_cast<jint>(id);
            }
        }
        return 0;
    } catch (const std::exception& failure) {
        log("Could not remove native weapon part", failure.what());
        return 0;
    }
}

jintArray JNICALL readDefinition(JNIEnv* env, jclass, jlong world, jint id, jstring type) noexcept
{
    try {
        const auto frame = frameFor(world);
        const auto definition = frame ? definitionFor(*frame, static_cast<uint32_t>(id), env, type) :
            std::nullopt;
        if (!definition)
            return nullptr;
        const bool weapon = read<uint8_t>(definition->record + itemKind) == weaponKind;
        const auto* melee = weapon ? weaponFor(*frame, *definition) : nullptr;
        const auto* gun = weapon ? gunFor(*frame, *definition) : nullptr;
        // Floats travel as their unmodified IEEE-754 bits in the Java definition snapshot.
        const std::array<jint, 24> values{
            ammoCapacity(*frame, *definition, gun),
            (weapon ? isWeapon : 0) | (gun ? isRanged : 0) |
                (gun && read<uint8_t>(gun + gunAimed) ? aimed : 0) |
                (gun && read<uint8_t>(gun + gunChamber) ? hasChamber : 0) |
                (gun && read<uint8_t>(gun + gunRack) ? rackAfterShot : 0) |
                (melee && read<uint8_t>(melee + 0x50) ? twoHands : 0) |
                (melee && read<uint8_t>(melee + 0x51) ? requiresBothHands : 0),
            melee ? read<jint>(melee + 0x20) : 0,
            melee ? read<jint>(melee + 0x24) : 0,
            melee ? read<jint>(melee + 0x28) : 0,
            melee ? read<jint>(melee + 0x2c) : 0,
            melee ? nonnegativeInt(read<int64_t>(melee + 0x48)) : 0,
            melee ? nonnegativeInt(read<int64_t>(melee + 0xc0)) : 0,
            melee ? nonnegativeInt(read<int32_t>(melee + 0xcc)) : 0,
            gun ? nonnegativeInt(read<int64_t>(gun + gunAmmoPerShot)) : 1,
            gun ? nonnegativeInt(read<int64_t>(gun + gunProjectileCount)) : 1,
            gun ? read<uint16_t>(gun + gunAmmo) : magazineFor(*frame, definition->index).ammo,
            gun ? read<uint16_t>(gun + gunMagazine) : 0,
            gun ? read<uint8_t>(gun + gunReloadType) : 0,
            gun ? nonnegativeInt(read<int64_t>(gun + gunSoundRadius)) : 0,
            gun ? nonnegativeInt(read<int64_t>(gun + gunSoundVolume)) : 0,
            melee ? read<uint8_t>(melee + 0x53) : 0,
            melee ? read<jint>(melee + 0x3c) : 0,
            gun ? nonnegativeInt(read<int64_t>(gun + gunRecoil)) : 0,
            gun ? nonnegativeInt(read<int64_t>(gun + gunAimingTime)) : 0,
            gun ? nonnegativeInt(read<int64_t>(gun + gunHitChance)) : 0,
            gun ? read<jint>(gun + gunAimingRange) : 0,
            melee ? read<uint8_t>(melee + 0xd9) : 0,
            nonnegativeInt(read<uint32_t>(definition->record + itemDefaultUses))
        };
        const auto result = env->NewIntArray(static_cast<jsize>(values.size()));
        if (result)
            env->SetIntArrayRegion(result, 0, static_cast<jsize>(values.size()), values.data());
        return result;
    } catch (const std::exception& failure) {
        log("Could not read native Java weapon definition", failure.what());
        return nullptr;
    }
}

jstring JNICALL readWeaponSound(JNIEnv* env, jclass, jlong world, jint id, jstring type, jboolean rack) noexcept
{
    try {
        const auto frame = frameFor(world);
        const auto definition = frame ? definitionFor(*frame, static_cast<uint32_t>(id), env, type) :
            std::nullopt;
        if (!definition || read<uint8_t>(definition->record + itemKind) != weaponKind)
            return nullptr;
        const auto* weapon = rack ? gunFor(*frame, *definition) : weaponFor(*frame, *definition);
        if (!weapon)
            return nullptr;
        const auto sound = read<OdinString>(weapon + (rack ? gunRackSound : 0x70));
        return sound.size > 0 && sound.size < 1024 && readable(sound.data, static_cast<size_t>(sound.size)) ?
            javaString(env, std::string_view(sound.data, static_cast<size_t>(sound.size))) : nullptr;
    } catch (const std::exception& failure) {
        log("Could not read native weapon sound", failure.what());
        return nullptr;
    }
}

jboolean JNICALL actorVoiceActive(JNIEnv*, jclass, jlong handle) noexcept
{
    return actorVoicePlaying(handle) ? JNI_TRUE : JNI_FALSE;
}

jlong JNICALL playActorSound(JNIEnv* env, jclass, jlong world, jlong actor, jstring name) noexcept
{
    try {
        const auto frame = frameFor(world, true);
        if (!name || !frame)
            return 0;
        const auto* body = actorBody(*frame, actor);
        if (!readable(body, actorFloor + sizeof(float)))
            return 0;
        const auto sound = luaString(env, name);
        if (sound.empty())
            return 0;
        const std::array<float, 3> location{read<float>(body + actorPosition) / unitsPerTile,
            read<float>(body + actorPosition + sizeof(float)) / unitsPerTile, read<float>(body + actorFloor)};
        if (!std::all_of(location.begin(), location.end(), [](float value) { return std::isfinite(value); }))
            return 0;
        const OdinString event{sound.data(), static_cast<int64_t>(sound.size())};
        using Play = uint32_t (*)(const OdinString*, const float*, const unsigned char*, void*);
        return static_cast<jlong>(reinterpret_cast<Play>(frame->image + playWorldSoundRva)(&event, location.data(),
            frame->image + standardSoundParamsRva, frame->context));
    } catch (const std::exception& failure) {
        log("Could not play native actor sound", failure.what());
        return 0;
    }
}

jstring JNICALL definitionType(JNIEnv* env, jclass, jlong world, jint indexPlusOne) noexcept
{
    if (indexPlusOne <= 0 || indexPlusOne > std::numeric_limits<uint16_t>::max())
        return nullptr;
    try {
        const auto name = nativeEquipmentType(static_cast<uint64_t>(world), static_cast<uint16_t>(indexPlusOne - 1));
        return name.empty() ? nullptr : javaString(env, name);
    } catch (const std::exception& failure) {
        log("Could not read native weapon item reference", failure.what());
        return nullptr;
    }
}

jint JNICALL readAmmo(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto frame = frameFor(world);
    if (!frame)
        return -1;
    const auto item = nativeEquipmentItem(frame->world, static_cast<uint32_t>(id), false);
    if (!item)
        return -1;
    const auto* gun = gunFor(*frame, item->definition);
    return ammoCapacity(*frame, item->definition, gun) ? nonnegativeInt(read<uint32_t>(item->state + stateUses)) : 0;
}

jboolean JNICALL setAmmo(JNIEnv*, jclass, jlong world, jint id, jint count) noexcept
{
    const auto frame = frameFor(world, true);
    if (!frame)
        return JNI_FALSE;
    const auto item = nativeEquipmentItem(frame->world, static_cast<uint32_t>(id), true);
    if (!item)
        return JNI_FALSE;
    const auto* gun = gunFor(*frame, item->definition);
    const auto capacity = ammoCapacity(*frame, item->definition, gun);
    if (!capacity)
        return count == 0 ? JNI_TRUE : JNI_FALSE;
    const auto value = static_cast<uint32_t>(std::clamp(static_cast<int>(count), 0, capacity));
    auto* address = item->state + stateUses;
    if (read<uint32_t>(address) != value) {
        write(address, value);
        notifyNativeEquipmentChanged(frame->world, static_cast<uint32_t>(id));
    }
    return JNI_TRUE;
}

jint JNICALL readUses(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto frame = frameFor(world);
    const auto item = frame ? nativeEquipmentItem(frame->world, static_cast<uint32_t>(id), false) : std::nullopt;
    if (!item)
        return -1;
    const auto* gun = gunFor(*frame, item->definition);
    // A gun or magazine stores loaded rounds in its native uses field. Its vanilla item uses remain separate.
    const auto* address = ammoCapacity(*frame, item->definition, gun) ? item->definition.record + itemDefaultUses :
        item->state + stateUses;
    return nonnegativeInt(read<uint32_t>(address));
}

jboolean JNICALL setUses(JNIEnv*, jclass, jlong world, jint id, jint count) noexcept
{
    if (count < 0)
        return JNI_FALSE;
    const auto frame = frameFor(world, true);
    const auto item = frame ? nativeEquipmentItem(frame->world, static_cast<uint32_t>(id), true) : std::nullopt;
    if (!item)
        return JNI_FALSE;
    const auto value = static_cast<uint32_t>(count);
    const auto* gun = gunFor(*frame, item->definition);
    if (ammoCapacity(*frame, item->definition, gun))
        return read<uint32_t>(item->definition.record + itemDefaultUses) == value ? JNI_TRUE : JNI_FALSE;
    auto* address = item->state + stateUses;
    if (read<uint32_t>(address) != value) {
        write(address, value);
        notifyNativeEquipmentChanged(frame->world, static_cast<uint32_t>(id));
    }
    return JNI_TRUE;
}

jint JNICALL readGunFlags(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto frame = frameFor(world);
    const auto item = frame ? nativeEquipmentItem(frame->world, static_cast<uint32_t>(id), false) : std::nullopt;
    return item ? (gunFor(*frame, item->definition) ? read<uint8_t>(item->state + stateGunFlags) : 0) : -1;
}

jboolean JNICALL setGunFlags(JNIEnv*, jclass, jlong world, jint id, jint mask, jint value) noexcept
{
    if (!mask || (mask & ~supportedGunFlags) || (value & ~mask))
        return JNI_FALSE;
    const auto frame = frameFor(world, true);
    const auto item = frame ? nativeEquipmentItem(frame->world, static_cast<uint32_t>(id), true) : std::nullopt;
    const auto* gun = item ? gunFor(*frame, item->definition) : nullptr;
    if (!item || !gun)
        return JNI_FALSE;
    if (((value & (chambered | spentChambered)) && !read<uint8_t>(gun + gunChamber)) ||
        ((value & containsClip) && !read<uint16_t>(gun + gunMagazine)))
        return JNI_FALSE;
    auto* flags = item->state + stateGunFlags;
    const auto previous = read<uint8_t>(flags);
    const auto next = static_cast<uint8_t>((previous & ~mask) | value);
    if (previous != next) {
        write(flags, next);
        notifyNativeEquipmentChanged(frame->world, static_cast<uint32_t>(id));
    }
    return JNI_TRUE;
}

struct Point {
    float x;
    float y;
};

struct SwingHit {
    int32_t zombie;
    float damage;
    uint8_t critical;
    float criticalMultiplier;
    uint8_t reaction;
    Point from;
    uint8_t ghost;
    uint8_t floor;
    uint8_t stomp;
    float levelMultiplier;
    uint8_t ranged;
    uint8_t shotReaction;
    uint8_t explosive;
    uint8_t perks;
};

struct ShoveHit {
    int32_t zombie;
    uint8_t critical;
    float force;
    uint8_t side;
    uint8_t behind;
    Point from;
    uint8_t ghost;
};

static_assert(sizeof(SwingHit) == 0x28 && offsetof(SwingHit, from) == 0x14 && offsetof(SwingHit, ranged) == 0x24);
static_assert(sizeof(ShoveHit) == 0x1c && offsetof(ShoveHit, from) == 0x10);

bool onFloor(const Frame& frame, const ZombieCombatTarget& target) noexcept
{
    return ef4ZombieOnFloor(frame.image, frame.context, target);
}

jboolean JNICALL zombieOnFloor(JNIEnv*, jclass, jlong world, jint id, jfloat x, jfloat y) noexcept
{
    const auto frame = frameFor(world);
    const auto target = frame ? findEf4ZombieCombatTarget(frame->image, frame->context,
        static_cast<uint32_t>(id), x, y) : std::nullopt;
    return target && onFloor(*frame, *target) ? JNI_TRUE : JNI_FALSE;
}

// Native Hit_Side uses Front, Behind, Left and Right in that order.
uint8_t sideFor(const ZombieCombatTarget& target, Point from) noexcept
{
    const float x = from.x - target.x;
    const float y = from.y - target.y;
    const float front = target.facingX * x + target.facingY * y;
    const float left = target.facingX * y - target.facingY * x;
    if (std::abs(front) >= std::abs(left))
        return front < 0.f ? 1 : 0;
    return left > 0.f ? 2 : 3;
}

jlong JNICALL hitZombie(JNIEnv*, jclass, jlong world, jint id, jfloat x, jfloat y, jlong attacker,
    jint weaponId, jfloat damage, jfloat rangeFactor, jboolean ignoreDamage, jboolean critical, jint reaction) noexcept
{
    if (!std::isfinite(damage) || !std::isfinite(rangeFactor) || damage < 0.f || rangeFactor < 0.f)
        return 0;
    const auto frame = frameFor(world, true);
    if (!frame)
        return 0;
    const auto* body = attacker == 0 ? frame->image + localPlayerRva :
        nativeSurvivorBody(frame->world, attacker, true);
    if (!body || !readable(body, actorDead + 1) || read<uint8_t>(body + actorDead))
        return 0;

    const auto itemId = static_cast<uint32_t>(weaponId);
    if ((!itemId && !ignoreDamage) || (itemId && itemId != read<uint32_t>(body + actorPrimary) &&
        itemId != read<uint32_t>(body + actorSecondary)))
        return 0;
    const auto item = itemId ? nativeEquipmentItem(frame->world, itemId, false) : std::nullopt;
    const auto* weapon = item ? weaponFor(*frame, item->definition) : nullptr;
    const auto* gun = item ? gunFor(*frame, item->definition) : nullptr;
    if (itemId && (!item || !weapon || read<uint8_t>(item->definition.record + itemKind) != weaponKind))
        return 0;

    const auto target = findEf4ZombieCombatTarget(frame->image, frame->context, static_cast<uint32_t>(id), x, y);
    const auto before = target ? readEf4ZombieCombatHealth(*target) : std::nullopt;
    const auto floor = read<float>(body + actorFloor);
    if (!before || *before <= 0.f || !std::isfinite(floor) || std::floor(target->z) != std::floor(floor))
        return 0;
    auto from = read<Point>(body + actorPosition);
    from.x /= unitsPerTile;
    from.y /= unitsPerTile;
    if (!std::isfinite(from.x) || !std::isfinite(from.y))
        return 0;
    const auto side = sideFor(*target, from);

    if (ignoreDamage) {
        ShoveHit shove{};
        shove.zombie = target->row;
        shove.critical = critical != 0;
        shove.force = rangeFactor;
        shove.side = side;
        shove.behind = side == 1;
        using Shove = void (*)(unsigned char*, int64_t, const ShoveHit*, void*);
        reinterpret_cast<Shove>(frame->image + zombieShoveRva)(target->collection, target->row, &shove, frame->context);
    } else {
        SwingHit swing{};
        const auto amount = damage * rangeFactor;
        if (!std::isfinite(amount))
            return 0;
        swing.zombie = target->row;
        swing.damage = amount;
        swing.critical = critical != 0;
        swing.criticalMultiplier = read<float>(weapon + 0x3c);
        swing.reaction = static_cast<uint8_t>(std::clamp(static_cast<int>(reaction), 0, 3));
        swing.from = from;
        swing.floor = onFloor(*frame, *target);
        swing.ranged = gun != nullptr;
        if (gun) {
            // The fork's firearm producer queues a concrete native shot reaction on an accepted hit.
            swing.levelMultiplier = 0.3f;
            swing.shotReaction = side == 2 ? 6 : 7;
        }
        using Hit = void (*)(unsigned char*, int64_t, const SwingHit*, void*);
        reinterpret_cast<Hit>(frame->image + zombieHitRva)(target->collection, target->row, &swing, frame->context);
    }

    const auto after = readEf4ZombieCombatHealth(*target);
    if (!after)
        return 0;
    const std::array<float, 2> result{std::max(0.f, *before - *after), *after};
    static_assert(sizeof(result) == sizeof(jlong));
    jlong bits = 0;
    std::memcpy(&bits, result.data(), sizeof bits);
    return bits;
}

bool livingHuman(const unsigned char* body) noexcept
{
    if (!body || !readable(body, actorTraits + 1) || read<uint8_t>(body + actorDead)) return false;
    const float health = read<float>(body + actorHealth);
    return std::isfinite(health) && health > 0.f && health <= 100.f;
}

void reactHuman(const Frame& frame, unsigned char* actor) noexcept
{
    using ReadFlag = uint8_t (*)(void*, uint32_t, void*);
    using WriteFlag = void (*)(void*, uint32_t, uint32_t, void*);
    using React = void (*)(unsigned char*, const OdinString*, void*);
    auto* animation = actor + actorAnimation;
    const auto readFlag = reinterpret_cast<ReadFlag>(frame.image + readAnimationFlagRva);
    // The fork's explosion and vehicle reaction paths enter this animation via the same setters.
    if (readFlag(animation, 0x1d, frame.context) || readFlag(animation, 0x53, frame.context)) return;
    reinterpret_cast<WriteFlag>(frame.image + writeAnimationFlagRva)(animation, 0x54, 0, frame.context);
    constexpr OdinString reaction{"HitReaction", 11};
    reinterpret_cast<React>(frame.image + actorHitReactionRva)(actor, &reaction, frame.context);
}

jlong humanDamageResult(const Frame& frame, unsigned char* actor, jlong target, float before) noexcept
{
    const float health = std::clamp(read<float>(actor + actorHealth), 0.f, 100.f);
    if (health <= 0.001f) {
        write<float>(actor + actorHealth, 0.f);
        using Die = void (*)(unsigned char*, void*);
        reinterpret_cast<Die>(frame.image + actorDeathRva)(actor, frame.context);
    }
    if (target == 0) publishJavaBodyDamage(frame.image, frame.world);
    const float after = read<float>(actor + actorHealth);
    const std::array<float, 2> values{std::max(0.f, before - after) / 100.f, after / 100.f};
    uint64_t bits = 0;
    std::memcpy(&bits, values.data(), sizeof bits);
    if (read<uint8_t>(actor + actorDead)) bits |= uint64_t{1} << 63;
    jlong result = 0;
    std::memcpy(&result, &bits, sizeof result);
    return result;
}

void harmHumanPart(const Frame& frame, unsigned char* player, uint8_t index, float rawDamage) noexcept
{
    using Harm = void (*)(unsigned char*, uint8_t, float, void*);
    reinterpret_cast<Harm>(frame.image + bodyPartDamageRva)(player + actorBodyDamage, index, rawDamage, frame.context);
}

jlong JNICALL hitHuman(JNIEnv*, jclass, jlong world, jlong target, jlong attacker, jint weaponId,
    jfloat damage, jfloat range, jboolean shove, jboolean exact) noexcept
{
    if (target < 0 || attacker < 0 || target == attacker || !std::isfinite(damage) || !std::isfinite(range) ||
        damage < 0.f || range < 0.f) return -1;
    const auto frame = frameFor(world, true);
    if (!frame) return -1;
    auto* victim = actorBody(*frame, target);
    const auto* striker = actorBody(*frame, attacker);
    if (!livingHuman(victim) || !livingHuman(striker) || read<uint8_t>(victim + actorIgnoreDamage)) return -1;
    const float victimFloor = read<float>(victim + actorFloor);
    const float attackerFloor = read<float>(striker + actorFloor);
    if (!std::isfinite(victimFloor) || !std::isfinite(attackerFloor) || std::floor(victimFloor) != std::floor(attackerFloor))
        return -1;
    const auto id = static_cast<uint32_t>(weaponId);
    if ((!id && !shove) || (id && id != read<uint32_t>(striker + actorPrimary) &&
        id != read<uint32_t>(striker + actorSecondary))) return -1;
    const auto item = id ? nativeEquipmentItem(frame->world, id, false) : std::nullopt;
    const auto* weapon = item && read<uint8_t>(item->definition.record + itemKind) == weaponKind ?
        weaponFor(*frame, item->definition) : nullptr;
    if (id && !weapon) return -1;

    const float before = read<float>(victim + actorHealth);
    const float amount = exact ? damage : damage * range;
    if (!std::isfinite(amount)) return -1;
    if (!shove && amount > 0.f) {
        auto* body = victim + actorBodyDamage;
        const float maxPart = read<float>(body + bodyPartMax);
        if (!std::isfinite(maxPart) || maxPart <= 0.f) return -1;
        using RandomPart = uint64_t (*)(unsigned char*, int64_t);
        const auto part = reinterpret_cast<RandomPart>(frame->image + bodyRandomPartRva)(body, bodyPartCount);
        const auto index = static_cast<uint8_t>(part);
        const float weight = read<float>(frame->image + bodyPartWeightsRva + index * sizeof(float));
        const float wanted = std::max(0.f, before - std::min(amount, 1.f) * 100.f);
        const float rawDamage = (before - wanted) * std::max(1.f, maxPart) / (100.f * weight);
        if (gunFor(*frame, item->definition)) {
            using Wound = void (*)(unsigned char*, uint32_t, unsigned char*, uint8_t, void*);
            reinterpret_cast<Wound>(frame->image + bodyDeepWoundRva)(body, index, victim + actorTraits, 0, frame->context);
            harmHumanPart(*frame, victim, index, rawDamage);
        } else {
            const auto kind = read<uint8_t>(weapon + 0x53);
            if (kind == 3 || kind == 4 || kind == 8) {
                using Cut = void (*)(unsigned char*, uint32_t, uint8_t, float, unsigned char*, uint8_t, void*);
                // Human weapons never use infection flags from the native zombie bite route.
                reinterpret_cast<Cut>(frame->image + bodyCutRva)(body, index, 1, rawDamage,
                    victim + actorTraits, 0, frame->context);
            } else {
                harmHumanPart(*frame, victim, index, rawDamage);
            }
        }
        if (read<float>(victim + actorHealth) > wanted + 0.001f)
            setNativeActorHealth(frame->world, target, wanted / 100.f);
    }
    if ((shove || amount > 0.f) && read<float>(victim + actorHealth) > 0.001f) reactHuman(*frame, victim);
    return humanDamageResult(*frame, victim, target, before);
}

jlong JNICALL damageHuman(JNIEnv*, jclass, jlong world, jlong target, jfloat amount) noexcept
{
    if (target < 0 || !std::isfinite(amount) || amount <= 0.f) return -1;
    const auto frame = frameFor(world, true);
    auto* actor = frame ? actorBody(*frame, target) : nullptr;
    if (!livingHuman(actor) || read<uint8_t>(actor + actorIgnoreDamage)) return -1;
    const float before = read<float>(actor + actorHealth);
    if (!setNativeActorHealth(frame->world, target, std::max(0.f, before / 100.f - amount))) return -1;
    return humanDamageResult(*frame, actor, target, before);
}

jlong JNICALL changeHumanPart(JNIEnv*, jclass, jlong world, jlong target, jint index, jfloat lost) noexcept
{
    if (target < 0 || index < 0 || static_cast<size_t>(index) >= bodyPartCount || !std::isfinite(lost)) return -1;
    const auto frame = frameFor(world, true);
    auto* actor = frame ? actorBody(*frame, target) : nullptr;
    if (!livingHuman(actor) || (lost > 0.f && read<uint8_t>(actor + actorIgnoreDamage))) return -1;
    const float before = read<float>(actor + actorHealth);
    const float maxPart = read<float>(actor + actorBodyDamage + bodyPartMax);
    if (!std::isfinite(maxPart) || maxPart <= 0.f) return -1;
    harmHumanPart(*frame, actor, static_cast<uint8_t>(index), std::clamp(lost, -100.f, 100.f) * maxPart / 100.f);
    return humanDamageResult(*frame, actor, target, before);
}

jboolean JNICALL humanIgnoresDamage(JNIEnv*, jclass, jlong world, jlong target) noexcept
{
    if (target < 0) return JNI_FALSE;
    const auto frame = frameFor(world);
    const auto* actor = frame ? (target == 0 ? frame->image + localPlayerRva :
        nativeSurvivorBody(frame->world, target)) : nullptr;
    return actor && readable(actor, actorIgnoreDamage + 1) && read<uint8_t>(actor + actorIgnoreDamage) ? JNI_TRUE : JNI_FALSE;
}

bool bindHumanCombat(JNIEnv* env) noexcept
{
    const auto owner = env->FindClass("pzre/bridge/NativeHumanCombat");
    if (!owner) return false;
    const JNINativeMethod methods[]{
        {const_cast<char*>("hit"), const_cast<char*>("(JJJIFFZZ)J"), reinterpret_cast<void*>(hitHuman)},
        {const_cast<char*>("damage"), const_cast<char*>("(JJF)J"), reinterpret_cast<void*>(damageHuman)},
        {const_cast<char*>("changePart"), const_cast<char*>("(JJIF)J"), reinterpret_cast<void*>(changeHumanPart)},
        {const_cast<char*>("ignoresDamage"), const_cast<char*>("(JJ)Z"), reinterpret_cast<void*>(humanIgnoresDamage)}
    };
    const bool result = env->RegisterNatives(owner, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(owner);
    return result;
}
}

bool bindNativeWeapons(JNIEnv* env) noexcept
{
    const auto owner = env->FindClass("pzre/bridge/NativeWeapons");
    if (!owner)
        return false;
    const JNINativeMethod methods[]{
        {const_cast<char*>("hasNativeDefinitions"), const_cast<char*>("()Z"), reinterpret_cast<void*>(hasNativeDefinitions)},
        {const_cast<char*>("readDefinition"), const_cast<char*>("(JILjava/lang/String;)[I"), reinterpret_cast<void*>(readDefinition)},
        {const_cast<char*>("readPart"), const_cast<char*>("(JILjava/lang/String;)[I"), reinterpret_cast<void*>(readPart)},
        {const_cast<char*>("readParts"), const_cast<char*>("(JI)[I"), reinterpret_cast<void*>(readParts)},
        {const_cast<char*>("readPartModifier"), const_cast<char*>("(JII)F"), reinterpret_cast<void*>(readPartModifier)},
        {const_cast<char*>("attachPart"), const_cast<char*>("(JJIILjava/lang/String;)Z"), reinterpret_cast<void*>(attachPart)},
        {const_cast<char*>("detachPart"), const_cast<char*>("(JJII)I"), reinterpret_cast<void*>(detachPart)},
        {const_cast<char*>("readWeaponSound"), const_cast<char*>("(JILjava/lang/String;Z)Ljava/lang/String;"), reinterpret_cast<void*>(readWeaponSound)},
        {const_cast<char*>("playActorSound"), const_cast<char*>("(JJLjava/lang/String;)J"), reinterpret_cast<void*>(playActorSound)},
        {const_cast<char*>("actorVoiceActive"), const_cast<char*>("(J)Z"), reinterpret_cast<void*>(actorVoiceActive)},
        {const_cast<char*>("definitionType"), const_cast<char*>("(JI)Ljava/lang/String;"), reinterpret_cast<void*>(definitionType)},
        {const_cast<char*>("readAmmo"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readAmmo)},
        {const_cast<char*>("setAmmo"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(setAmmo)},
        {const_cast<char*>("readUses"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readUses)},
        {const_cast<char*>("setUses"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(setUses)},
        {const_cast<char*>("readGunFlags"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readGunFlags)},
        {const_cast<char*>("setGunFlags"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(setGunFlags)},
        {const_cast<char*>("zombieOnFloor"), const_cast<char*>("(JIFF)Z"), reinterpret_cast<void*>(zombieOnFloor)},
        {const_cast<char*>("hitZombie"), const_cast<char*>("(JIFFJIFFZZI)J"), reinterpret_cast<void*>(hitZombie)}
    };
    const bool result = env->RegisterNatives(owner, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(owner);
    return result && bindHumanCombat(env);
}

namespace {
// 1b6561cfb / c7d4c2dc2 RVAs for firearm tracer hook and native window smash sequence.
uintptr_t tracerStartRva() noexcept { return c7Layout() ? 0x481180 : 0x47a040; }
uintptr_t windowFlagsRva() noexcept { return c7Layout() ? 0x588fc0 : 0x6c9c30; }
uintptr_t windowSmashSoundRva() noexcept { return c7Layout() ? 0x6ef330 : 0x320a10; }
uintptr_t windowSetVariantRva() noexcept { return c7Layout() ? 0x58a7c0 : 0x6cb4c0; }
uintptr_t houseAlarmWindowRva() noexcept { return c7Layout() ? 0x53aa50 : 0x3b9020; }
uintptr_t emitWorldSoundRva() noexcept { return c7Layout() ? 0x260f20 : 0x71c460; }
uintptr_t spawnBrokenGlassRva() noexcept { return c7Layout() ? 0x619230 : 0x572160; }
constexpr uint8_t b1WindowSmashedBit = 0x40; // variant 7 -> 1 << (7 - 1)
constexpr uint8_t b1WindowSmashedVariant = 7;

struct PackedVec2f {
    float x;
    float y;
};
static_assert(sizeof(PackedVec2f) == 8);

void breakWindowsAlongBulletRay(const unsigned char* image, unsigned char* actor, float range, void* context) noexcept
{
    if (!image || !actor || !context || !(b1Layout() || c7Layout()))
        return;
    float rawX = 0.f, rawY = 0.f, dirX = 0.f, dirY = 0.f;
    int32_t tileZ = 0;
    std::memcpy(&rawX, actor + 0x165c, sizeof(float));
    std::memcpy(&rawY, actor + 0x1660, sizeof(float));
    std::memcpy(&dirX, actor + 0x1674, sizeof(float));
    std::memcpy(&dirY, actor + 0x1678, sizeof(float));
    std::memcpy(&tileZ, actor + 0x167c, sizeof(int32_t));
    if (!std::isfinite(rawX) || !std::isfinite(rawY) || !std::isfinite(dirX) || !std::isfinite(dirY))
        return;
    const float lenSq = dirX * dirX + dirY * dirY;
    if (lenSq < 1e-4f)
        return;
    const float invLen = 1.0f / std::sqrt(lenSq);
    dirX *= invLen;
    dirY *= invLen;

    const float startX = rawX / unitsPerTile;
    const float startY = rawY / unitsPerTile;
    const float maxDist = std::isfinite(range) ? std::clamp(range, 1.0f, 35.0f) : 15.0f;

    using ReadFlagsFn = uint8_t (*)(int64_t, int64_t, int64_t, void*);
    using SmashSoundFn = void (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    using SetVariantFn = void (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    using HouseAlarmFn = void (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    using EmitSoundFn = void (*)(const int32_t*, int32_t, int32_t, int32_t, float, float, void*);
    using SpawnGlassFn = int64_t (*)(int64_t, int64_t, int64_t, uint8_t, PackedVec2f, int64_t*, void*);

    const auto readFlags = reinterpret_cast<ReadFlagsFn>(image + windowFlagsRva());
    const auto smashSound = reinterpret_cast<SmashSoundFn>(image + windowSmashSoundRva());
    const auto setVariant = reinterpret_cast<SetVariantFn>(image + windowSetVariantRva());
    const auto houseAlarm = reinterpret_cast<HouseAlarmFn>(image + houseAlarmWindowRva());
    const auto emitSound = reinterpret_cast<EmitSoundFn>(image + emitWorldSoundRva());
    const auto spawnGlass = reinterpret_cast<SpawnGlassFn>(image + spawnBrokenGlassRva());

    int tx = static_cast<int>(std::floor(startX));
    int ty = static_cast<int>(std::floor(startY));
    const int stepX = dirX >= 0.f ? 1 : -1;
    const int stepY = dirY >= 0.f ? 1 : -1;
    const float deltaX = std::fabs(dirX) > 1e-6f ? std::fabs(1.0f / dirX) : 1e30f;
    const float deltaY = std::fabs(dirY) > 1e-6f ? std::fabs(1.0f / dirY) : 1e30f;
    float tMaxX = std::fabs(dirX) > 1e-6f
        ? ((stepX > 0 ? (std::floor(startX) + 1.0f - startX) : (startX - std::floor(startX))) * deltaX)
        : 1e30f;
    float tMaxY = std::fabs(dirY) > 1e-6f
        ? ((stepY > 0 ? (std::floor(startY) + 1.0f - startY) : (startY - std::floor(startY))) * deltaY)
        : 1e30f;

    std::vector<uint32_t> sprites;
    sprites.reserve(16);
    float dist = 0.0f;
    for (int step = 0; step < 64 && dist <= maxDist; ++step) {
        const bool stepHorizontal = tMaxX < tMaxY;
        int nx = tx, ny = ty;
        int ex = tx, ey = ty;
        bool north = false;
        if (stepHorizontal) {
            dist = tMaxX;
            tMaxX += deltaX;
            nx = tx + stepX;
            ex = std::max(tx, nx);
            ey = ty;
            north = false;
        } else {
            dist = tMaxY;
            tMaxY += deltaY;
            ny = ty + stepY;
            ex = tx;
            ey = std::max(ty, ny);
            north = true;
        }
        if (dist > maxDist)
            break;

        sprites.clear();
        readDe755TileSprites(image, ex, ey, tileZ, context, sprites);
        bool hasWindow = false;
        bool hasDoor = false;
        bool hasSolidWall = false;
        const std::string_view winKey = north ? "windowN" : "windowW";
        const std::string_view doorKey = north ? "doorN" : "doorW";
        const std::string_view wallKey = north ? "WallN" : "WallW";
        for (uint32_t s : sprites) {
            if (spriteHasTileProperty(image, s, winKey))
                hasWindow = true;
            if (spriteHasTileProperty(image, s, doorKey))
                hasDoor = true;
            if (spriteHasTileProperty(image, s, wallKey) || spriteHasTileProperty(image, s, "WallNW"))
                hasSolidWall = true;
        }

        if (hasWindow) {
            const uint8_t flags = readFlags(ex, ey, tileZ, context);
            if ((flags & b1WindowSmashedBit) == 0) {
                smashSound(ex, ey, tileZ, b1WindowSmashedVariant, context);
                setVariant(ex, ey, tileZ, b1WindowSmashedVariant, context);
                houseAlarm(ex, ey, tileZ, 1, context);
                const int32_t soundPos[3] = {ex, ey, tileZ};
                emitSound(soundPos, 20, 20, -1, 4.0f, 15.0f, context);
                int64_t glassCount = 0;
                spawnGlass(ex, ey, tileZ, north ? 1 : 0, PackedVec2f{startX, startY}, &glassCount, context);
                if (devDebugEnabled()) {
                    char msg[128];
                    std::snprintf(msg, sizeof msg, "Smashed window at (%d, %d, %d) north=%d dist=%.1f",
                        ex, ey, tileZ, north ? 1 : 0, dist);
                    devDebugLog("GLASS", "bullet-break", msg);
                }
            }
        } else if (hasSolidWall && !hasDoor) {
            break;
        }

        tx = nx;
        ty = ny;
    }
}
}
}

extern "C" __declspec(dllexport) void PzreFirearmTracer(
    unsigned char* actor, const void* gunDef, float range, uint64_t hitTarget, uint8_t hitFlag, void* context)
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (image && (pzre::b1Layout() || pzre::c7Layout())) {
        using TracerStartFn = void (*)(unsigned char*, const void*, float, uint64_t, uint8_t, void*);
        reinterpret_cast<TracerStartFn>(image + pzre::tracerStartRva())(actor, gunDef, range, hitTarget, hitFlag, context);
        __try {
            pzre::breakWindowsAlongBulletRay(image, actor, range, context);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}
