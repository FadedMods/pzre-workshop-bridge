#include "java_transactions.hpp"
#include "fish_school.hpp"
#include "fork_world.hpp"
#include "java_lua.hpp"
#include "java_thread.hpp"
#include "java_values.hpp"
#include "lua_game_entities.hpp"
#include "lua_inventory.hpp"
#include "save_hooks.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <limits>

namespace pzre {
namespace {
using ItemMove = void (*)(uint32_t, uint32_t, void*);
constexpr uintptr_t itemMoveRva = 0x5a26f0;
constexpr uintptr_t fiveAcItemMoveRva = 0x5b3480;

std::atomic<JavaVM*> javaVm{nullptr};
jclass transactionsClass = nullptr;
jmethodID dispatch = nullptr;
jmethodID lootPermissionAt = nullptr;
jmethodID leaveWorld = nullptr;
ItemModules itemModules;

thread_local const unsigned char* worldImage = nullptr;

struct PendingMove {
    uint64_t world;
    uint32_t item;
    uint32_t source;
    uint32_t destination;
    void* context;
    ItemMove original;
    bool started = false;
};

thread_local PendingMove* pendingMove = nullptr;

const unsigned char* inventoryWorld(jlong expected) noexcept
{
    if (!worldImage || networkRole() != NetworkRole::Standalone ||
        static_cast<uint64_t>(expected) != worldSaveState().revision)
        return nullptr;
    if (eightELayout() && !NativeFishFrame::gridContextFor(worldImage))
        return nullptr;
    return worldImage;
}

const unsigned char* liveWorld(jlong expected) noexcept
{
    return eightELayout() ? nullptr : inventoryWorld(expected);
}

template<size_t Size>
jintArray intArray(JNIEnv* env, const std::array<jint, Size>& values)
{
    const auto length = static_cast<jsize>(Size);
    const auto result = env->NewIntArray(length);
    if (result)
        env->SetIntArrayRegion(result, 0, length, values.data());
    return result;
}

jintArray JNICALL readContainer(JNIEnv* env, jclass, jlong world, jint container) noexcept
{
    const auto data = nativeInventoryContainer(inventoryWorld(world), static_cast<uint32_t>(container));
    if (!data)
        return nullptr;
    return intArray(env, std::array<jint, 5>{data->kind, static_cast<jint>(data->containingItem), data->x, data->y, data->z});
}

jintArray JNICALL readItem(JNIEnv* env, jclass, jlong world, jint item) noexcept
{
    const auto data = nativeInventoryItem(inventoryWorld(world), static_cast<uint32_t>(item));
    if (!data)
        return nullptr;
    return intArray(env, std::array<jint, 2>{static_cast<jint>(data->owner), static_cast<jint>(data->contents)});
}

jfloat JNICALL readFoodHunger(JNIEnv*, jclass, jlong world, jint item) noexcept
{
    const auto* image = liveWorld(world);
    const auto values = nativeInventoryFoodValues(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item));
    return values ? values->hunger : std::numeric_limits<float>::quiet_NaN();
}

jboolean JNICALL setFoodHunger(JNIEnv*, jclass, jlong world, jint item, jfloat hunger) noexcept
{
    const auto* image = liveWorld(world);
    return nativeInventorySetFoodHunger(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item), hunger);
}

jint JNICALL readFoodQuality(JNIEnv*, jclass, jlong world, jint item) noexcept
{
    const auto* image = liveWorld(world);
    const auto value = nativeInventoryFoodQuality(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item));
    return value ? *value : -1;
}

jint JNICALL readFoodPoison(JNIEnv*, jclass, jlong world, jint item) noexcept
{
    const auto value = nativeInventoryFoodPoison(liveWorld(world), static_cast<uint32_t>(item));
    return value ? *value : -1;
}

jboolean JNICALL setFoodPoison(JNIEnv*, jclass, jlong world, jint item, jint power) noexcept
{
    const auto* image = liveWorld(world);
    return nativeInventorySetFoodPoison(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item), power);
}

jfloat JNICALL readItemAge(JNIEnv*, jclass, jlong world, jint item) noexcept
{
    const auto* image = liveWorld(world);
    const auto age = nativeInventoryAge(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item));
    return age.value_or(std::numeric_limits<float>::quiet_NaN());
}

jboolean JNICALL setItemAge(JNIEnv*, jclass, jlong world, jint item, jfloat age) noexcept
{
    const auto* image = liveWorld(world);
    return nativeInventorySetAge(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item), age);
}

jfloat JNICALL readItemSharpness(JNIEnv*, jclass, jlong world, jint item) noexcept
{
    return nativeInventorySharpness(liveWorld(world), static_cast<uint32_t>(item))
        .value_or(std::numeric_limits<float>::quiet_NaN());
}

jboolean JNICALL setItemSharpness(JNIEnv*, jclass, jlong world, jint item, jfloat sharpness) noexcept
{
    const auto* image = liveWorld(world);
    return nativeInventorySetSharpness(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item), sharpness);
}

jint JNICALL readItemUses(JNIEnv*, jclass, jlong world, jint item, jboolean maximum) noexcept
{
    const auto value = nativeInventoryUses(liveWorld(world), static_cast<uint32_t>(item), maximum != JNI_FALSE);
    return value && *value <= static_cast<uint32_t>(std::numeric_limits<jint>::max()) ? static_cast<jint>(*value) : -1;
}

jboolean JNICALL setItemUses(JNIEnv*, jclass, jlong world, jint item, jint uses) noexcept
{
    const auto* image = liveWorld(world);
    return nativeInventorySetUses(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item), uses);
}

jfloatArray JNICALL readItemFluid(JNIEnv* env, jclass, jlong world, jint item) noexcept
{
    const auto* image = liveWorld(world);
    const auto fluid = nativeInventoryItemFluid(image, static_cast<uint32_t>(item));
    if (!fluid)
        return nullptr;
    std::array<jfloat, 22> data{};
    data[0] = fluid->amount;
    data[1] = fluid->capacity;
    unsigned flags = fluid->sealed ? 1 : 0;
    for (size_t i = 0; i < fluid->types.size(); ++i) {
        if (!fluid->types[i] || !fluid->fractions[i] || fluid->amount <= 0.f)
            continue;
        const auto type = nativeFluidType(image, fluid->types[i]);
        if (!type)
            return nullptr;
        const float fraction = fluid->fractions[i] / 65535.f;
        data[3] += type->color[0] * fraction;
        data[4] += type->color[1] * fraction;
        data[5] += type->color[2] * fraction;
        data[6 + i * 2] = fluid->types[i];
        data[7 + i * 2] = fluid->amount * fraction;
        if (type->name == "TaintedWater")
            flags |= 2;
        if (type->poisonPower != 0)
            flags |= 4;
    }
    data[2] = static_cast<jfloat>(flags);
    const auto result = env->NewFloatArray(static_cast<jsize>(data.size()));
    if (result)
        env->SetFloatArrayRegion(result, 0, static_cast<jsize>(data.size()), data.data());
    return result;
}

jint JNICALL fluidId(JNIEnv* env, jclass, jlong world, jstring name) noexcept
{
    if (!name)
        return 0;
    try {
        return nativeFluidId(liveWorld(world), luaString(env, name));
    } catch (const std::exception& error) {
        log("Could not read the native fluid ID", error.what());
        return 0;
    }
}

jstring JNICALL fluidName(JNIEnv* env, jclass, jlong world, jint id) noexcept
{
    if (id <= 0 || id > std::numeric_limits<uint8_t>::max())
        return nullptr;
    try {
        const auto value = nativeFluidType(liveWorld(world), static_cast<uint8_t>(id));
        return value ? javaString(env, value->name) : nullptr;
    } catch (const std::exception& error) {
        log("Could not read the native fluid name", error.what());
        return nullptr;
    }
}

jboolean JNICALL updateItemFluid(JNIEnv*, jclass, jlong world, jint item, jint change, jint id, jfloat amount) noexcept
{
    if (change < 0 || change > static_cast<jint>(ItemFluidChange::Remove) ||
        id < 0 || id > std::numeric_limits<uint8_t>::max())
        return JNI_FALSE;
    const auto* image = liveWorld(world);
    return updateNativeInventoryFluid(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(item),
        static_cast<ItemFluidChange>(change), static_cast<uint8_t>(id), amount);
}

jboolean JNICALL transferItemFluid(JNIEnv*, jclass, jlong world, jint from, jint to, jfloat amount, jboolean copy) noexcept
{
    const auto* image = liveWorld(world);
    return transferNativeInventoryFluid(image, NativeFishFrame::contextFor(image), static_cast<uint32_t>(from),
        static_cast<uint32_t>(to), amount, copy != JNI_FALSE);
}

jstring JNICALL readItemFullType(JNIEnv* env, jclass, jlong world, jint item) noexcept
{
    const auto data = nativeInventoryItem(inventoryWorld(world), static_cast<uint32_t>(item));
    if (!data)
        return nullptr;
    try {
        const auto identity = itemModules.find(data->type);
        const auto name = identity == itemModules.end() ? "Base." + std::string(data->type) :
            identity->second.module + '.' + identity->second.type;
        return javaString(env, name);
    } catch (const std::exception& error) {
        log("Could not read the native item's Java type", error.what());
        return nullptr;
    }
}

jintArray JNICALL readContents(JNIEnv* env, jclass, jlong world, jint container) noexcept
{
    try {
        const auto items = nativeInventoryItems(inventoryWorld(world), static_cast<uint32_t>(container));
        if (!items || items->size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
            return nullptr;
        const auto count = static_cast<jsize>(items->size());
        const auto result = env->NewIntArray(count);
        if (result && count > 0) {
            // JNI and the native registry use identical 32-bit item handles.
            std::vector<jint> signedItems(items->begin(), items->end());
            env->SetIntArrayRegion(result, 0, count, signedItems.data());
        }
        return result;
    } catch (const std::exception& error) {
        log("Could not read the native Java inventory", error.what());
        return nullptr;
    }
}

jint JNICALL readFloorContainer(JNIEnv*, jclass, jlong world, jint x, jint y, jint z) noexcept
{
    return static_cast<jint>(nativeFloorContainer(inventoryWorld(world), x, y, z));
}

jint JNICALL readTownContainer(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jint sprite, jint occurrence) noexcept
{
    const auto* image = inventoryWorld(world);
    auto* context = NativeFishFrame::gridContextFor(image);
    const int mapEdge = worldTileLimit();
    if (!context || x < 0 || x >= mapEdge || y < 0 || y >= mapEdge || z < -32 || z >= 32 || sprite < 0 || occurrence < 0)
        return 0;
    const auto slot = de755TownContainerSlot(image, x, y, z, static_cast<uint32_t>(sprite),
        static_cast<uint32_t>(occurrence), context);
    return slot ? static_cast<jint>(nativeTownContainer(image, x, y, z, *slot)) : 0;
}

jintArray JNICALL readFloorItem(JNIEnv* env, jclass, jlong world, jint item) noexcept
{
    const auto floor = nativeFloorItem(inventoryWorld(world), static_cast<uint32_t>(item));
    if (!floor)
        return nullptr;
    jint offsetX, offsetY;
    static_assert(sizeof(jint) == sizeof(float));
    std::memcpy(&offsetX, &floor->offsetX, sizeof offsetX);
    std::memcpy(&offsetY, &floor->offsetY, sizeof offsetY);
    return intArray(env, std::array<jint, 7>{static_cast<jint>(floor->owner), floor->x, floor->y, floor->z,
        floor->index, offsetX, offsetY});
}

jint JNICALL readPlayerInventory(JNIEnv*, jclass, jlong world) noexcept
{
    return static_cast<jint>(nativePlayerInventory(inventoryWorld(world)));
}

jboolean JNICALL checkContents(JNIEnv*, jclass, jlong world, jint container, jint id) noexcept
{
    const auto* image = inventoryWorld(world);
    const auto item = static_cast<uint32_t>(id);
    const auto owner = static_cast<uint32_t>(container);
    const auto data = nativeInventoryItem(image, item);
    return data && data->owner == owner && nativeInventoryContains(image, owner, item) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL commitMove(JNIEnv*, jclass, jlong world, jint id, jint owner, jint destination) noexcept
{
    const auto* image = liveWorld(world);
    auto* move = pendingMove;
    if (!image || !move || move->started || move->world != static_cast<uint64_t>(world) ||
        move->item != static_cast<uint32_t>(id) || move->source != static_cast<uint32_t>(owner) ||
        move->destination != static_cast<uint32_t>(destination))
        return JNI_FALSE;

    const auto before = nativeInventoryItem(image, move->item);
    if (!before || before->owner != move->source || !nativeInventoryContains(image, move->source, move->item))
        return JNI_FALSE;

    move->started = true;
    move->original(move->item, move->destination, move->context);

    const auto after = nativeInventoryItem(image, move->item);
    return after && after->owner == move->destination && nativeInventoryContains(image, move->destination, move->item) &&
        !nativeInventoryContains(image, move->source, move->item) ? JNI_TRUE : JNI_FALSE;
}

void clearJavaException(JNIEnv* env, const char* operation) noexcept
{
    if (env->ExceptionCheck()) {
        log(operation);
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
}

std::optional<NativeInventoryContainer> worldContainer(const unsigned char* image, uint32_t id) noexcept
{
    constexpr uint8_t bag = 1, town = 2, floor = 3, corpse = 4;
    for (unsigned depth = 0; id && depth <= 7; ++depth) {
        const auto container = nativeInventoryContainer(image, id);
        if (!container)
            return {};
        if (container->kind == town || container->kind == floor || container->kind == corpse)
            return container;
        if (container->kind != bag)
            return {};
        const auto item = nativeInventoryItem(image, container->containingItem);
        id = item ? item->owner : 0;
    }
    return {};
}

struct LootAuthorization {
    JNIEnv* env;
    jlong world;
    std::array<std::optional<NativeInventoryContainer>, 2> endpoints;
    const char* unavailable = "live Lua world unavailable";
    std::optional<NativeInventoryContainer> unavailableAt;
    bool denied = false;
};

void authorizeLoot(void* argument)
{
    auto& decision = *static_cast<LootAuthorization*>(argument);
    if (!hasJavaLuaWorldScope())
        return;
    decision.unavailable = nullptr;
    for (const auto& container : decision.endpoints) {
        if (!container)
            continue;
        const auto result = decision.env->CallStaticIntMethod(transactionsClass, lootPermissionAt,
            decision.world, container->x, container->y, container->z);
        if (decision.env->ExceptionCheck()) {
            clearJavaException(decision.env, "Java inventory authorization failed");
            decision.unavailable = "Java loot policy failed";
            decision.unavailableAt = container;
            continue;
        }
        if (result == 0) {
            decision.denied = true;
            return;
        }
        if (result < 0) {
            decision.unavailable = result == -1 ? "live Java actor unavailable" : "live Java square unavailable";
            decision.unavailableAt = container;
        }
    }
}
}

bool bindJavaTransactions(JavaVM* vm, JNIEnv* env, const ItemModules& modules) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return true;
    const auto type = env->FindClass("pzre/bridge/NativeTransactions");
    if (!type)
        return false;
    const JNINativeMethod natives[] = {
        {const_cast<char*>("readContainer"), const_cast<char*>("(JI)[I"), reinterpret_cast<void*>(readContainer)},
        {const_cast<char*>("readItem"), const_cast<char*>("(JI)[I"), reinterpret_cast<void*>(readItem)},
        {const_cast<char*>("readFoodHunger"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readFoodHunger)},
        {const_cast<char*>("setFoodHunger"), const_cast<char*>("(JIF)Z"), reinterpret_cast<void*>(setFoodHunger)},
        {const_cast<char*>("readFoodQuality"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readFoodQuality)},
        {const_cast<char*>("readFoodPoison"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(readFoodPoison)},
        {const_cast<char*>("setFoodPoison"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(setFoodPoison)},
        {const_cast<char*>("readItemAge"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readItemAge)},
        {const_cast<char*>("setItemAge"), const_cast<char*>("(JIF)Z"), reinterpret_cast<void*>(setItemAge)},
        {const_cast<char*>("readItemSharpness"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readItemSharpness)},
        {const_cast<char*>("setItemSharpness"), const_cast<char*>("(JIF)Z"), reinterpret_cast<void*>(setItemSharpness)},
        {const_cast<char*>("readItemUses"), const_cast<char*>("(JIZ)I"), reinterpret_cast<void*>(readItemUses)},
        {const_cast<char*>("setItemUses"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(setItemUses)},
        {const_cast<char*>("readItemFluid"), const_cast<char*>("(JI)[F"), reinterpret_cast<void*>(readItemFluid)},
        {const_cast<char*>("fluidId"), const_cast<char*>("(JLjava/lang/String;)I"), reinterpret_cast<void*>(fluidId)},
        {const_cast<char*>("fluidName"), const_cast<char*>("(JI)Ljava/lang/String;"), reinterpret_cast<void*>(fluidName)},
        {const_cast<char*>("updateItemFluid"), const_cast<char*>("(JIIIF)Z"), reinterpret_cast<void*>(updateItemFluid)},
        {const_cast<char*>("transferItemFluid"), const_cast<char*>("(JIIFZ)Z"), reinterpret_cast<void*>(transferItemFluid)},
        {const_cast<char*>("readItemFullType"), const_cast<char*>("(JI)Ljava/lang/String;"), reinterpret_cast<void*>(readItemFullType)},
        {const_cast<char*>("readContents"), const_cast<char*>("(JI)[I"), reinterpret_cast<void*>(readContents)},
        {const_cast<char*>("readFloorContainer"), const_cast<char*>("(JIII)I"), reinterpret_cast<void*>(readFloorContainer)},
        {const_cast<char*>("readTownContainer"), const_cast<char*>("(JIIIII)I"), reinterpret_cast<void*>(readTownContainer)},
        {const_cast<char*>("readFloorItem"), const_cast<char*>("(JI)[I"), reinterpret_cast<void*>(readFloorItem)},
        {const_cast<char*>("readPlayerInventory"), const_cast<char*>("(J)I"), reinterpret_cast<void*>(readPlayerInventory)},
        {const_cast<char*>("checkContents"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(checkContents)},
        {const_cast<char*>("commitMove"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(commitMove)}
    };
    if (env->RegisterNatives(type, natives, static_cast<jint>(std::size(natives))) == JNI_OK) {
        dispatch = env->GetStaticMethodID(type, "dispatch", "(JIII)V");
        if (dispatch)
            leaveWorld = env->GetStaticMethodID(type, "leaveWorld", "()V");
        if (leaveWorld)
            lootPermissionAt = env->GetStaticMethodID(type, "lootPermissionAt", "(JIII)I");
        if (lootPermissionAt)
            transactionsClass = static_cast<jclass>(env->NewGlobalRef(type));
    }
    env->DeleteLocalRef(type);
    if (!transactionsClass)
        return false;
    try {
        itemModules = modules;
    } catch (const std::exception& error) {
        log("Could not bind Java item identities", error.what());
        return false;
    }
    const auto available = env->GetStaticFieldID(transactionsClass, "nativeBacked", "Z");
    if (!available)
        return false;
    env->SetStaticBooleanField(transactionsClass, available, JNI_TRUE);
    javaVm.store(vm, std::memory_order_release);
    return true;
}

bool publishJavaSafehouses(lua_State* l, JNIEnv* env)
{
    const auto type = env->FindClass("pzre/bridge/SafeHouseLua");
    if (type) {
        const auto publish = env->GetStaticMethodID(type, "publish", "()V");
        if (publish)
            callJavaInLuaScope(l, env, type, publish);
        env->DeleteLocalRef(type);
    }
    if (env->ExceptionCheck()) {
        clearJavaException(env, "Could not publish the stock SafeHouse Lua API");
        return false;
    }
    constexpr char code[] = R"lua(
local allowAt = SafeHouse.allowLootAt
SafeHouse.allowLootAt = nil
function SafeHouse.isSafehouseAllowLoot(square, player)
    if not square or not player then return true end
    if player:getPlayerNum() ~= 0 then return false end
    return allowAt(square:getX(), square:getY(), square:getZ())
end
function SafeHouse.removeSafeHouse(house)
    if house then house:remove() end
end
)lua";
    if (luaL_loadbufferx(l, code, sizeof(code) - 1, "@bridge-safehouses", "t") != LUA_OK ||
        lua_pcall(l, 0, 0, 0) != LUA_OK) {
        log("Could not publish the stock SafeHouse Lua API", lua_tostring(l, -1));
        lua_pop(l, 1);
        return false;
    }
    return true;
}

bool allowJavaInventoryTransfer(const unsigned char* image, void* context, uint32_t source, uint32_t destination,
    bool enterLuaScope) noexcept
{
    auto* vm = javaVm.load(std::memory_order_acquire);
    if (!fiveAcLayout() || !vm || !image || worldImage != image || !context ||
        networkRole() != NetworkRole::Standalone)
        return true;
    const auto from = worldContainer(image, source);
    const auto to = worldContainer(image, destination);
    if (!from && !to)
        return true;
    auto* env = javaEnvironment(vm);
    if (!env)
        return true;
    LootAuthorization decision{env, static_cast<jlong>(worldSaveState().revision), {from, to}};
    const NativeFishFrame fish(image, context);
    if (hasJavaLuaWorldScope())
        authorizeLoot(&decision);
    else if (enterLuaScope)
        runLuaJavaWorldCallback(image, context, nullptr, authorizeLoot, &decision);
    if (decision.denied) {
        noteLoad("transaction", "safehouse-loot", true, "denied by the stock loot policy");
        return false;
    }
    if (decision.unavailable) {
        char detail[192]{};
        if (decision.unavailableAt) {
            const auto& at = *decision.unavailableAt;
            std::snprintf(detail, sizeof detail, "%s in world %lld at %d,%d,%d",
                decision.unavailable, static_cast<long long>(decision.world), at.x, at.y, at.z);
        }
        else {
            std::snprintf(detail, sizeof detail, "%s in world %lld",
                decision.unavailable, static_cast<long long>(decision.world));
        }
        noteLoad("transaction", "safehouse-loot", false, detail);
    }
    return true;
}

void publishJavaTransactionWorld(const unsigned char* image) noexcept
{
    auto* vm = javaVm.load(std::memory_order_acquire);
    if (!vm)
        return;
    const bool left = worldImage && !image;
    worldImage = image;
    if (left) {
        if (auto* env = javaEnvironment(vm)) {
            env->CallStaticVoidMethod(transactionsClass, leaveWorld);
            clearJavaException(env, "Could not retire the Java transaction world");
        }
    }
}

extern "C" __declspec(dllexport) void PzreNativeItemMove(uint32_t item, uint32_t destination, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto original = reinterpret_cast<ItemMove>(image + (fiveAcLayout() ? fiveAcItemMoveRva : itemMoveRva));
    auto* vm = javaVm.load(std::memory_order_acquire);
    if (!vm || worldImage != image || pendingMove || !context || networkRole() != NetworkRole::Standalone) {
        original(item, destination, context);
        return;
    }

    const auto data = nativeInventoryItem(image, item);
    if (!data || !data->owner || data->owner == destination || (destination && !nativeInventoryContainer(image, destination)) ||
        !nativeInventoryContains(image, data->owner, item)) {
        original(item, destination, context);
        return;
    }

    if (!allowJavaInventoryTransfer(image, context, data->owner, destination, true))
        return;
    if (!destination) {
        original(item, destination, context);
        return;
    }

    PendingMove move{worldSaveState().revision, item, data->owner, destination, context, original};
    if (auto* env = javaEnvironment(vm)) {
        pendingMove = &move;
        env->CallStaticVoidMethod(transactionsClass, dispatch, static_cast<jlong>(move.world),
            static_cast<jint>(item), static_cast<jint>(move.source), static_cast<jint>(destination));
        pendingMove = nullptr;
        clearJavaException(env, "Native Java transaction dispatch failed");
    }
    // A missing or faulty observer must never cancel or repeat the game's accepted move.
    if (!move.started)
        original(item, destination, context);
}
}
