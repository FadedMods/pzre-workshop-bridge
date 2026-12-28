#include "weapon_accessories.hpp"
#include "runtime.hpp"
#include "java_values.hpp"
#include "lua_inventory.hpp"
#include "native_survivors.hpp"
#include "survivor_equipment.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <windows.h>

namespace pzre {
namespace {
constexpr uintptr_t localPlayerRva = 0xba1910;
constexpr uintptr_t itemInnerOwnersRva = 0x290b8e0;
constexpr uintptr_t containerNewRva = 0x5a1290;
constexpr uintptr_t containerItemsRva = 0x5a1470;
constexpr uintptr_t firearmDefinitionRva = 0x5eecf0;
constexpr uintptr_t collectTorchRva = 0x694930;
constexpr uintptr_t torchDefinitionRva = 0x68d450;
constexpr uintptr_t firearmReportRva = 0x607a30;
constexpr uintptr_t playSoundRva = 0x101fb0;
constexpr uintptr_t findSoundRva = 0xffc50;
constexpr uintptr_t worldNoiseRva = 0x1ee5b0;
constexpr size_t actorInventoryOffset = 0x58;
constexpr size_t primaryItemOffset = 0x5c;
constexpr size_t itemKind = 0x30;
constexpr size_t usesOffset = 0x10;
constexpr size_t flagsOffset = 0x30;
constexpr uint16_t activatedFlag = 0x40;
constexpr uint32_t itemSlotMask = 0xffffff;
constexpr uint32_t gunLightFullUses = 1000;

enum class Accessory { None, FactorySuppressor, MakeshiftSuppressor, GunLight };
constexpr int suppressorSlot = 0;
constexpr int lightSlot = 1;

struct Names {
    std::string factory;
    std::string makeshift;
    std::string gunLight = "GunLight";
};

Names names;

struct OdinString {
    const char* data;
    int64_t length;
};

struct Slice {
    const uint32_t* data;
    int64_t count;
};

struct Suppression {
    std::string_view sound;
    float radius;
    float volume;
};

thread_local std::optional<Suppression> shotSuppression;

const unsigned char* executableImage() noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return image;
}

template <class T>
T read(const void* data) noexcept
{
    T value{};
    std::memcpy(&value, data, sizeof value);
    return value;
}

template <class T>
void write(void* data, const T& value) noexcept { std::memcpy(data, &value, sizeof value); }

template <class Function>
Function forkCall(uintptr_t rva) noexcept { return reinterpret_cast<Function>(executableImage() + rva); }

Accessory classify(std::string_view type) noexcept
{
    if (type.empty()) return Accessory::None;
    if (type == names.factory) return Accessory::FactorySuppressor;
    if (type == names.makeshift) return Accessory::MakeshiftSuppressor;
    if (type == names.gunLight) return Accessory::GunLight;
    return Accessory::None;
}

int slotFor(Accessory accessory) noexcept
{
    if (accessory == Accessory::GunLight) return lightSlot;
    if (accessory == Accessory::FactorySuppressor || accessory == Accessory::MakeshiftSuppressor)
        return suppressorSlot;
    return -1;
}

std::optional<Suppression> suppressionFor(Accessory accessory) noexcept
{
    if (accessory == Accessory::FactorySuppressor)
        return Suppression{"EchoesOfHumanity_SilencedShot", 0.2f, 0.3f};
    if (accessory == Accessory::MakeshiftSuppressor)
        return Suppression{"EchoesOfHumanity_CraftedSuppressedShot", 0.5f, 0.6f};
    return std::nullopt;
}

struct Mount {
    uint32_t item = 0;
    Accessory accessory = Accessory::None;
};

uint32_t accessoryContainer(uint32_t weapon) noexcept
{
    const auto* image = executableImage();
    const auto gun = nativeInventoryItem(image, weapon);
    if (!gun || !gun->contents)
        return 0;
    const auto holder = nativeInventoryContainer(image, gun->contents);
    return holder && holder->kind == 1 && holder->containingItem == weapon ? gun->contents : 0;
}

Mount mountedAccessory(uint32_t weapon, int slot, void* context) noexcept
{
    const auto container = accessoryContainer(weapon);
    if (!container)
        return {};
    using Contents = Slice* (*)(Slice*, uint32_t, void*);
    Slice contents{};
    forkCall<Contents>(containerItemsRva)(&contents, container, context);
    if (contents.count <= 0 || contents.count > 64 ||
        !readable(contents.data, static_cast<size_t>(contents.count) * sizeof(uint32_t)))
        return {};
    for (int64_t i = 0; i < contents.count; ++i) {
        const auto id = contents.data[i];
        const auto item = nativeInventoryItem(executableImage(), id);
        if (item && item->owner == container) {
            const auto accessory = classify(item->type);
            if (slotFor(accessory) == slot)
                return {id, accessory};
        }
    }
    return {};
}

uint32_t* innerOwner(uint32_t weapon) noexcept
{
    const auto* base = executableImage() + itemInnerOwnersRva;
    const auto rows = read<uint32_t*>(base);
    const auto count = read<int64_t>(base + sizeof rows);
    const auto slot = weapon & itemSlotMask;
    if (!rows || slot == 0 || static_cast<int64_t>(slot) > count)
        return nullptr;
    auto* entry = rows + slot - 1;
    return readable(entry, sizeof(uint32_t), true) ? entry : nullptr;
}

const unsigned char* lightDefinition(uint32_t item, void* context) noexcept
{
    using Resolve = const unsigned char* (*)(uint32_t, void*);
    const auto* light = forkCall<Resolve>(torchDefinitionRva)(item, context);
    return readable(light, 0x10) && read<float>(light) > 0.f ? light : nullptr;
}

bool knownLight(uint32_t item, void* context) noexcept
{
    const auto info = nativeInventoryItem(executableImage(), item);
    return info && classify(info->type) == Accessory::GunLight && lightDefinition(item, context);
}

jint JNICALL mounted(JNIEnv*, jclass, jlong world, jint firearm, jint slot) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world));
    if (!context || (slot != suppressorSlot && slot != lightSlot))
        return 0;
    return static_cast<jint>(mountedAccessory(static_cast<uint32_t>(firearm), slot, context).item);
}

jint JNICALL socket(JNIEnv* env, jclass, jlong world, jlong actor, jint firearm, jstring partType) noexcept
{
    try {
        const auto generation = static_cast<uint64_t>(world);
        auto* context = nativeSurvivorContext(generation, true);
        if (!context || !partType)
            return 0;
        const auto* image = executableImage();
        const auto id = static_cast<uint32_t>(firearm);
        const auto* body = actor == 0 ? image + localPlayerRva : nativeSurvivorBody(generation, actor, true);
        if (!readable(body, actorInventoryOffset + sizeof(uint32_t)))
            return 0;
        const auto owner = read<uint32_t>(body + actorInventoryOffset);
        const auto gun = nativeEquipmentItem(generation, id, true);
        if (!owner || !gun || gun->owner != owner || !nativeInventoryContains(image, owner, id) ||
            read<uint8_t>(gun->definition.record + itemKind) != 1)
            return 0;
        using Firearm = const unsigned char* (*)(uint16_t, void*);
        if (!forkCall<Firearm>(firearmDefinitionRva)(gun->definition.index, context))
            return 0;
        const auto fullType = luaString(env, partType);
        const auto part = nativeEquipmentDefinition(generation, fullType);
        if (!part || read<uint8_t>(part->record + itemKind) != 11)
            return 0;
        const auto nativeName = read<OdinString>(part->record);
        if (nativeName.length <= 0 || nativeName.length > 512 ||
            !readable(nativeName.data, static_cast<size_t>(nativeName.length)))
            return 0;
        const int slot = slotFor(classify({nativeName.data, static_cast<size_t>(nativeName.length)}));
        if (slot < 0 || mountedAccessory(id, slot, context).item != 0)
            return 0;
        auto* inner = innerOwner(id);
        if (!inner)
            return 0;
        if (read<uint32_t>(inner))
            return static_cast<jint>(accessoryContainer(id));
        using Create = uint32_t (*)(uint8_t, float, uint8_t, uint32_t, void*);
        const auto result = forkCall<Create>(containerNewRva)(1, 2.f, 0, id, context);
        if (!result)
            return 0;
        write(inner, result);
        notifyNativeEquipmentChanged(generation, id);
        return static_cast<jint>(result);
    } catch (const std::exception& failure) {
        log("Could not reserve the native firearm attachment container", failure.what());
        return 0;
    }
}

jint JNICALL readCharge(JNIEnv*, jclass, jlong world, jint part) noexcept
{
    const auto generation = static_cast<uint64_t>(world);
    auto* context = nativeSurvivorContext(generation);
    const auto id = static_cast<uint32_t>(part);
    const auto item = context && knownLight(id, context) ? nativeEquipmentItem(generation, id, false) : std::nullopt;
    return item ? static_cast<jint>(std::min(gunLightFullUses, read<uint32_t>(item->state + usesOffset))) : -1;
}

jboolean JNICALL writeCharge(JNIEnv*, jclass, jlong world, jint part, jint charge) noexcept
{
    if (charge < 0 || static_cast<uint32_t>(charge) > gunLightFullUses)
        return JNI_FALSE;
    const auto generation = static_cast<uint64_t>(world);
    auto* context = nativeSurvivorContext(generation, true);
    const auto id = static_cast<uint32_t>(part);
    const auto item = context && knownLight(id, context) ? nativeEquipmentItem(generation, id, true) : std::nullopt;
    if (!item)
        return JNI_FALSE;
    const auto next = static_cast<uint32_t>(charge);
    const auto flags = read<uint16_t>(item->state + flagsOffset);
    const auto newFlags = charge ? flags : static_cast<uint16_t>(flags & ~activatedFlag);
    if (read<uint32_t>(item->state + usesOffset) != next || flags != newFlags) {
        write(item->state + usesOffset, next);
        write(item->state + flagsOffset, newFlags);
        notifyNativeEquipmentChanged(generation, id);
    }
    return JNI_TRUE;
}

jboolean JNICALL lightActive(JNIEnv*, jclass, jlong world, jint part) noexcept
{
    const auto generation = static_cast<uint64_t>(world);
    auto* context = nativeSurvivorContext(generation);
    const auto id = static_cast<uint32_t>(part);
    const auto item = context && knownLight(id, context) ? nativeEquipmentItem(generation, id, false) : std::nullopt;
    return item && read<uint32_t>(item->state + usesOffset) != 0 &&
        (read<uint16_t>(item->state + flagsOffset) & activatedFlag) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL setLightActive(JNIEnv*, jclass, jlong world, jint part, jboolean enabled) noexcept
{
    const auto generation = static_cast<uint64_t>(world);
    auto* context = nativeSurvivorContext(generation, true);
    const auto id = static_cast<uint32_t>(part);
    const auto item = context && knownLight(id, context) ? nativeEquipmentItem(generation, id, true) : std::nullopt;
    if (!item)
        return JNI_FALSE;
    const auto flags = read<uint16_t>(item->state + flagsOffset);
    const auto next = static_cast<uint16_t>(enabled && read<uint32_t>(item->state + usesOffset) != 0 ?
        flags | activatedFlag : flags & ~activatedFlag);
    if (flags != next) {
        write(item->state + flagsOffset, next);
        notifyNativeEquipmentChanged(generation, id);
    }
    return JNI_TRUE;
}

using Noise = void (*)(const int32_t*, int32_t, uint32_t, uint32_t, uint32_t, uint32_t, void*);

jboolean JNICALL emitNoise(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jint radius, jint volume) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world), true);
    if (!context || x < 0 || x >= worldTileLimit() || y < 0 || y >= worldTileLimit() || z < -32 || z >= 32 ||
        radius <= 0 || volume < 0)
        return JNI_FALSE;
    const std::array<int32_t, 3> position{x, y, z};
    forkCall<Noise>(worldNoiseRva)(position.data(), radius, static_cast<uint32_t>(volume), 0, 0, 0, context);
    return JNI_TRUE;
}

int32_t scaleNoise(int32_t prior, float multiplier) noexcept
{
    return prior > 0 ? std::max(1, static_cast<int32_t>(std::lround(static_cast<double>(prior) * multiplier))) : prior;
}
}

bool bindNativeWeaponAccessories(JNIEnv* env, const ItemModules& modules) noexcept
{
    if (!ef4Layout()) return true;
    try {
        for (const auto& [native, stock] : modules) {
            if (stock.module == "EchoesOfHumanity" && stock.type == "Silencer") names.factory = native;
            if (stock.module == "EchoesOfHumanity" && stock.type == "MetalPipeSilencer") names.makeshift = native;
            if (stock.module == "Base" && stock.type == "GunLight") names.gunLight = native;
        }
        const auto owner = env->FindClass("pzre/bridge/NativeWeaponAccessories");
        if (!owner) return false;
        const JNINativeMethod methods[]{
            {const_cast<char*>("mounted"), const_cast<char*>("(JII)I"), reinterpret_cast<void*>(mounted)},
            {const_cast<char*>("socket"), const_cast<char*>("(JJILjava/lang/String;)I"), reinterpret_cast<void*>(socket)},
            {const_cast<char*>("readCharge"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readCharge)},
            {const_cast<char*>("writeCharge"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(writeCharge)},
            {const_cast<char*>("lightActive"), const_cast<char*>("(JI)Z"), reinterpret_cast<void*>(lightActive)},
            {const_cast<char*>("setLightActive"), const_cast<char*>("(JIZ)Z"), reinterpret_cast<void*>(setLightActive)},
            {const_cast<char*>("emitNoise"), const_cast<char*>("(JIIIII)Z"), reinterpret_cast<void*>(emitNoise)}
        };
        const bool bound = env->RegisterNatives(owner, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
        env->DeleteLocalRef(owner);
        return bound;
    } catch (const std::exception& failure) {
        log("Could not bind native firearm accessories", failure.what());
        return false;
    }
}
}

extern "C" __declspec(dllexport) void PzreAccessoryCollectTorch(void* result, uint32_t item, void* context) noexcept
{
    using Collect = void (*)(void*, uint32_t, void*);
    const auto collect = pzre::forkCall<Collect>(pzre::collectTorchRva);
    const auto light = pzre::mountedAccessory(item, pzre::lightSlot, context);
    if (light.item) {
        // Pass the real part identity to the stock collector. Its native activation bit controls the beam.
        collect(result, light.item, context);
    }
    collect(result, item, context);
}

extern "C" __declspec(dllexport) void PzreAccessoryFireReport(const unsigned char* body,
    const unsigned char* weapon, void* context) noexcept
{
    const auto previous = pzre::shotSuppression;
    const auto id = pzre::read<uint32_t>(body + pzre::primaryItemOffset);
    pzre::shotSuppression = pzre::suppressionFor(
        pzre::mountedAccessory(id, pzre::suppressorSlot, context).accessory);
    using Report = void (*)(const unsigned char*, const unsigned char*, void*);
    pzre::forkCall<Report>(pzre::firearmReportRva)(body, weapon, context);
    pzre::shotSuppression = previous;
}

extern "C" __declspec(dllexport) uint32_t PzreAccessoryShotSound(const pzre::OdinString* sound,
    const float* position, const void* parameters, void* context) noexcept
{
    using Play = uint32_t (*)(const pzre::OdinString*, const float*, const void*, void*);
    const auto play = pzre::forkCall<Play>(pzre::playSoundRva);
    if (const auto selected = pzre::shotSuppression) {
        const pzre::OdinString event{selected->sound.data(), static_cast<int64_t>(selected->sound.size())};
        using Find = int32_t (*)(const pzre::OdinString*, void*);
        if (pzre::forkCall<Find>(pzre::findSoundRva)(&event, context) >= 0)
            return play(&event, position, parameters, context);
    }
    return play(sound, position, parameters, context);
}

extern "C" __declspec(dllexport) void PzreAccessoryShotNoise(const int32_t* position, int32_t radius,
    uint32_t volume, uint32_t source, uint32_t other, uint32_t sequence, void* context) noexcept
{
    if (const auto selected = pzre::shotSuppression) {
        radius = pzre::scaleNoise(radius, selected->radius);
        volume = static_cast<uint32_t>(pzre::scaleNoise(static_cast<int32_t>(volume), selected->volume));
    }
    pzre::forkCall<pzre::Noise>(pzre::worldNoiseRva)(position, radius, volume, source, other, sequence, context);
}
