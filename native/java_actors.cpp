#include "java_actors.hpp"
#include "actor_status.hpp"
#include "fish_school.hpp"
#include "fork_world.hpp"
#include "java_thread.hpp"
#include "java_values.hpp"
#include "lua_body_damage.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace pzre {
namespace {
// Reflected Player, Body_Damage and Stats fields in the supported town builds.
constexpr size_t forward = 0x1674;
constexpr size_t health = 0x1de8;
constexpr size_t ef4Endurance = 0xa6b4;
constexpr size_t deb8Endurance = 0xa6ac;
constexpr size_t f95Endurance = 0xa6b4;
constexpr size_t nativePlayerId = 0;
constexpr size_t nativePlayerCheats = 0x16a8;
constexpr uint16_t nativeGhost = 1u << 1;
constexpr uintptr_t fiveAcZombieSensesRva = 0x33da40;
constexpr uintptr_t fiveAcWorldNoiseRva = 0x8ece0;
constexpr uintptr_t ef4WorldNoiseRva = 0x1ee5b0;
constexpr uintptr_t fiveAcNetworkName = 0xf22988;
constexpr uintptr_t fiveAcCharacterFirstName = 0xfed740;
constexpr uintptr_t fiveAcCharacterLastName = 0xfed768;
constexpr size_t fiveAcCharacterNameSize = 40;
constexpr size_t skillLevels = 0xaa78;
constexpr uintptr_t joggerPerk = 0x2c3d820;
constexpr uint8_t skillCount = 0x37;

std::atomic<JavaVM*> vm{nullptr};
jclass bindings = nullptr;
jmethodID publish = nullptr;
jmethodID leave = nullptr;
jmethodID canSpot = nullptr;
jmethodID playerInstance = nullptr;
jmethodID zombieUpdate = nullptr;
jmethodID zombieInstance = nullptr;
jmethodID zombieId = nullptr;
std::atomic<DWORD> activeThread{0};
std::atomic<bool> javaZombieUpdates{false};
const unsigned char* activePlayer = nullptr;
bool deadPlayer = false;

template<typename T>
T read(const void* address) noexcept
{
    T value;
    std::memcpy(&value, address, sizeof value);
    return value;
}

jfloat JNICALL changeEndurance(JNIEnv*, jclass, jlong world, jfloat amount) noexcept
{
    const auto unavailable = std::numeric_limits<float>::quiet_NaN();
    if (!ef4Layout() || GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || !activePlayer || deadPlayer ||
        static_cast<uint64_t>(world) != worldSaveState().revision || !std::isfinite(amount) ||
        networkRole() != NetworkRole::Standalone)
        return unavailable;
    auto* address = const_cast<unsigned char*>(activePlayer) + ef4Endurance;
    if (!readable(address, sizeof(float), true))
        return unavailable;
    const float value = read<float>(address);
    if (!std::isfinite(value))
        return unavailable;
    // ef4's perk lookup at 0x539670 compares the configured threshold with the player's skill level.
    const auto* jogger = activePlayer - ef4PlayerRva + joggerPerk;
    const auto skill = read<uint8_t>(jogger);
    const auto threshold = read<uint8_t>(jogger + 1);
    if (threshold != 0 && skill < skillCount && read<uint8_t>(activePlayer + skillLevels + skill) >= threshold)
        amount *= 0.9f;
    const float updated = std::clamp(value - amount, 0.f, 1.f);
    std::memcpy(address, &updated, sizeof updated);
    return updated;
}

jboolean JNICALL emitWorldSound(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jint radius, jint volume) noexcept
{
    if ((!fiveAcLayout() && !ef4Layout()) || GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) ||
        static_cast<uint64_t>(world) != worldSaveState().revision || networkRole() != NetworkRole::Standalone ||
        x < 0 || x >= 65536 || y < 0 || y >= 65536 || z < -32 || z >= 32 || radius <= 0 || volume < 0)
        return JNI_FALSE;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    auto* context = NativeFishFrame::contextFor(image);
    if (!context)
        return JNI_FALSE;
    using Noise = void (*)(const int32_t*, int32_t, uint32_t, uint32_t, uint32_t, uint32_t, void*);
    const std::array<int32_t, 3> position{x, y, z};
    const auto noise = reinterpret_cast<Noise>(image + (fiveAcLayout() ? fiveAcWorldNoiseRva : ef4WorldNoiseRva));
    noise(position.data(), radius, static_cast<uint32_t>(volume), 0, 0, 0, context);
    return JNI_TRUE;
}

jintArray JNICALL vehicleRows(JNIEnv* env, jclass, jlong world) noexcept
{
    if (!bridgeLayout() || static_cast<uint64_t>(world) != worldSaveState().revision ||
        GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || !activePlayer)
        return nullptr;
    try {
        constexpr size_t wordsPerVehicle = 21;
        constexpr jint unresolvedPassenger = -2;
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        std::vector<VehicleState> vehicles;
        readNativeVehicles(image, vehicles);
        if (vehicles.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()) / wordsPerVehicle)
            return nullptr;
        std::vector<jint> words;
        words.reserve(vehicles.size() * wordsPerVehicle);
        for (const auto& vehicle : vehicles) {
            const auto occupancy = nativeVehicleOccupancy(image, vehicle);
            const auto players = nativeVehiclePassengerPlayers(image, vehicle, occupancy);
            words.push_back(read<jint>(&vehicle.id));
            words.push_back(read<jint>(&vehicle.x));
            words.push_back(read<jint>(&vehicle.y));
            words.push_back(read<jint>(&vehicle.z));
            words.push_back(static_cast<jint>(occupancy.seatCount));
            for (const auto occupant : occupancy.actors)
                words.push_back(static_cast<jint>(occupant));
            for (size_t seat = 0; seat < occupancy.actors.size(); ++seat)
                words.push_back(players ? static_cast<jint>((*players)[seat]) : unresolvedPassenger);
        }
        const auto count = static_cast<jsize>(words.size());
        const auto result = env->NewIntArray(count);
        if (result && count)
            env->SetIntArrayRegion(result, 0, count, words.data());
        return result;
    } catch (const std::exception& error) {
        log("Reading the native vehicle list failed", error.what());
        return nullptr;
    }
}

jobject JNICALL readVehicleScript(JNIEnv* env, jclass, jlong world, jint vehicleId) noexcept
{
    if (!fiveAcLayout() || GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || !activePlayer ||
        static_cast<uint64_t>(world) != worldSaveState().revision)
        return nullptr;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto script = nativeVehicleScript(image, static_cast<uint32_t>(vehicleId));
    if (!script)
        return nullptr;
    try {
        // Native Base definitions are unqualified; other modules keep their prefix.
        std::string name(script->name.find('.') == std::string_view::npos ? "Base." : "");
        name.append(script->name);
        const auto fullName = javaString(env, name);
        if (!fullName)
            return nullptr;
        const auto type = env->FindClass("zombie/scripting/objects/VehicleScript");
        const auto construct = type ? env->GetMethodID(type, "<init>", "(Ljava/lang/String;FFF)V") : nullptr;
        const auto value = construct ? env->NewObject(type, construct, fullName, script->wheelFriction,
            script->suspensionDamping, script->suspensionCompression) : nullptr;
        if (type)
            env->DeleteLocalRef(type);
        env->DeleteLocalRef(fullName);
        return value;
    } catch (const std::exception& error) {
        log("Reading the native Java vehicle script failed", error.what());
        return nullptr;
    }
}

bool checkActorCall(JNIEnv* env, const char* label) noexcept
{
    if (!env->ExceptionCheck())
        return true;
    env->ExceptionClear();
    log(label);
    return false;
}

std::string localPlayerName(const unsigned char* image)
{
    if (!fiveAcLayout())
        return {};
    struct OdinString { const char* data; int64_t size; };
    const auto configured = read<OdinString>(image + fiveAcNetworkName);
    if (configured.size > 0 && configured.size <= 4096 && readable(configured.data, static_cast<size_t>(configured.size)))
        return {configured.data, static_cast<size_t>(configured.size)};

    const auto first = reinterpret_cast<const char*>(image + fiveAcCharacterFirstName);
    const auto last = reinterpret_cast<const char*>(image + fiveAcCharacterLastName);
    const auto firstEnd = std::find(first, first + fiveAcCharacterNameSize, '\0');
    const auto lastEnd = std::find(last, last + fiveAcCharacterNameSize, '\0');
    if (firstEnd == first && lastEnd == last)
        return "Survivor";
    std::array<char, fiveAcCharacterNameSize * 2 + 1> name{};
    auto* end = std::copy(first, firstEnd, name.data());
    if (firstEnd != first && lastEnd != last)
        *end++ = ' ';
    end = std::copy(last, lastEnd, end);
    return {name.data(), static_cast<size_t>(end - name.data())};
}

bool javaAllowsSpotting(const unsigned char* image, const unsigned char* player) noexcept
{
    if (!fiveAcLayout() || player != image + fiveAcPlayerRva ||
        GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || activePlayer != player ||
        de755NetworkRole(image) != NetworkRole::Standalone)
        return true;
    auto* env = javaEnvironment(vm.load(std::memory_order_acquire));
    if (!env)
        return true;
    const auto allowed = env->CallStaticBooleanMethod(bindings, canSpot, static_cast<jlong>(worldSaveState().revision));
    return !checkActorCall(env, "Native Java zombie observation failed") || allowed == JNI_TRUE;
}
}

std::string nativePlayerUsername()
{
    return localPlayerName(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)));
}

bool javaVetoesLocalZombieTarget(const unsigned char* image) noexcept
{
    if (!fiveAcLayout())
        return false;
    const auto* player = image + fiveAcPlayerRva;
    return (read<uint16_t>(player + nativePlayerCheats) & nativeGhost) == 0 && !javaAllowsSpotting(image, player);
}

bool wantsJavaZombieUpdates() noexcept
{
    return javaZombieUpdates.load(std::memory_order_acquire);
}

void dispatchJavaZombieUpdates(uint64_t world, const std::vector<jint>& ids) noexcept
{
    if (!wantsJavaZombieUpdates() || ids.empty() || ids.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()) ||
        GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || world != worldSaveState().revision)
        return;
    const auto count = static_cast<jsize>(ids.size());
    auto* env = javaEnvironment(vm.load(std::memory_order_acquire));
    if (!env || env->ExceptionCheck())
        return;
    const auto batch = env->NewIntArray(count);
    if (batch) {
        env->SetIntArrayRegion(batch, 0, count, ids.data());
        if (!env->ExceptionCheck())
            env->CallStaticVoidMethod(bindings, zombieUpdate, static_cast<jlong>(world), batch);
        env->DeleteLocalRef(batch);
    }
    checkActorCall(env, "Native Java zombie update failed");
}

bool bindJavaActors(JavaVM* java, JNIEnv* env) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return true;
    const jclass type = env->FindClass("pzre/bridge/NativeActors");
    if (!type)
        return false;
    const JNINativeMethod natives[] = {
        {const_cast<char*>("changeEndurance"), const_cast<char*>("(JF)F"), reinterpret_cast<void*>(changeEndurance)},
        {const_cast<char*>("emitWorldSound"), const_cast<char*>("(JIIIII)Z"), reinterpret_cast<void*>(emitWorldSound)},
        {const_cast<char*>("vehicleRows"), const_cast<char*>("(J)[I"), reinterpret_cast<void*>(vehicleRows)},
        {const_cast<char*>("readVehicleScript"), const_cast<char*>("(JI)Lzombie/scripting/objects/VehicleScript;"),
            reinterpret_cast<void*>(readVehicleScript)}
    };
    const bool registered = env->RegisterNatives(type, natives, static_cast<jint>(std::size(natives))) == JNI_OK;
    if (registered) {
        publish = env->GetStaticMethodID(type, "publish", "(JIFFFFFFFZIIFZFDISLjava/lang/String;ZZ)V");
        if (publish)
            leave = env->GetStaticMethodID(type, "leaveWorld", "()V");
        if (leave)
            canSpot = env->GetStaticMethodID(type, "canSpotLocalPlayer", "(J)Z");
        if (canSpot)
            playerInstance = env->GetStaticMethodID(type, "playerInstance", "()Lzombie/characters/IsoPlayer;");
        if (playerInstance)
            zombieUpdate = env->GetStaticMethodID(type, "updateCompletedZombies", "(J[I)V");
        if (zombieUpdate)
            zombieInstance = env->GetStaticMethodID(type, "zombieInstance", "(JI)Ljava/lang/Object;");
        if (zombieInstance)
            zombieId = env->GetStaticMethodID(type, "zombieId", "(JLjava/lang/Object;)J");
        if (zombieId) {
            const auto wantsUpdates = env->GetStaticMethodID(type, "wantsZombieUpdates", "()Z");
            if (wantsUpdates) {
                const auto enabled = env->CallStaticBooleanMethod(type, wantsUpdates);
                if (!env->ExceptionCheck()) {
                    javaZombieUpdates.store(enabled == JNI_TRUE, std::memory_order_release);
                    bindings = static_cast<jclass>(env->NewGlobalRef(type));
                }
            }
        }
    }
    env->DeleteLocalRef(type);
    if (!bindings)
        return false;
    vm.store(java, std::memory_order_release);
    return true;
}

jobject localJavaPlayer(JNIEnv* env, uint64_t world) noexcept
{
    if (GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || !activePlayer ||
        world != worldSaveState().revision)
        return nullptr;
    return env->CallStaticObjectMethod(bindings, playerInstance);
}

jobject liveJavaZombie(JNIEnv* env, uint64_t world, uint32_t id) noexcept
{
    if (GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || !activePlayer ||
        world != worldSaveState().revision)
        return nullptr;
    return env->CallStaticObjectMethod(bindings, zombieInstance, static_cast<jlong>(world), static_cast<jint>(id));
}

std::optional<uint32_t> liveJavaZombieId(JNIEnv* env, uint64_t world, jobject value) noexcept
{
    if (GetCurrentThreadId() != activeThread.load(std::memory_order_acquire) || !activePlayer ||
        world != worldSaveState().revision)
        return std::nullopt;
    const auto result = env->CallStaticLongMethod(bindings, zombieId, static_cast<jlong>(world), value);
    return result < 0 || env->ExceptionCheck() ? std::nullopt : std::optional<uint32_t>(static_cast<uint32_t>(result));
}

void publishJavaPlayer(const unsigned char* image, const PlayerState& player) noexcept
{
    auto* java = vm.load(std::memory_order_acquire);
    if (!java)
        return;
    const auto localPlayer = eightELayout() ? familyPlayerRva.current() : f95Layout() ? f95PlayerRva :
        fiveAcLayout() ? fiveAcPlayerRva : deb8Layout() ? deb8PlayerRva : ef4PlayerRva;
    const auto* local = image + localPlayer;
    const float directionX = read<float>(local + forward);
    const float directionY = read<float>(local + forward + sizeof(float));
    const float rawHealth = read<float>(local + health);
    const size_t endurance = f95Layout() ? f95Endurance :
        (bridgeLayout() || eightELayout()) ? deb8Endurance : ef4Endurance;
    const float energy = read<float>(local + endurance);
    if (!std::isfinite(directionX) || !std::isfinite(directionY) || !std::isfinite(rawHealth) || !std::isfinite(energy)) {
        leaveJavaActorWorld();
        return;
    }
    const auto mounted = nativePlayerVehicle(image);
    const float vehicleSpeed = mounted ? nativeVehicleSpeedKmHour(image, mounted->id).value_or(0.f) : 0.f;
    if (auto* env = javaEnvironment(java)) {
        const JavaLocals locals(env);
        if (!locals.ok) {
            checkActorCall(env, "Could not allocate native player Java references");
            return;
        }
        activePlayer = local;
        deadPlayer = player.dead;
        activeThread.store(GetCurrentThreadId(), std::memory_order_release);
        const auto revision = worldSaveState().revision;
        publishJavaBodyDamage(image, revision);
        const auto timeOfDay = player.clock ? player.clock->timeOfDay : std::numeric_limits<float>::quiet_NaN();
        const auto worldAgeHours = player.clock ? player.clock->hours : std::numeric_limits<double>::quiet_NaN();
        const bool isGhost = (fiveAcLayout() || eightELayout()) ? (read<uint16_t>(local + nativePlayerCheats) & nativeGhost) != 0 :
            ef4Layout() && read<uint8_t>(local + nativePlayerCheats) != 0;
        jstring name = nullptr;
        try {
            if (fiveAcLayout()) name = javaString(env, localPlayerName(image));
        } catch (const std::exception& error) {
            log("Native character name is unavailable", error.what());
        }
        if (!checkActorCall(env, "Native Java player name dispatch failed"))
            name = nullptr;
        env->CallStaticVoidMethod(bindings, publish, static_cast<jlong>(revision),
            static_cast<jint>(networkRole()), player.x, player.y, player.z, directionX, directionY,
            std::clamp(rawHealth, 0.f, 100.f) / 100.f, energy, static_cast<jboolean>(player.dead),
            mounted ? static_cast<jint>(mounted->id) : 0, mounted ? static_cast<jint>(mounted->seat) : -1,
            vehicleSpeed,
            static_cast<jboolean>(player.asleep), timeOfDay, worldAgeHours,
            bridgeLayout() ? static_cast<jint>(player.actorStatus) : -1,
            static_cast<jshort>(read<uint16_t>(local + nativePlayerId)), name,
            static_cast<jboolean>(isGhost), static_cast<jboolean>(fiveAcLayout()));
        if (!checkActorCall(env, "Native Java player dispatch failed"))
            leaveJavaActorWorld();
    }
}

void leaveJavaActorWorld() noexcept
{
    if (activeThread.exchange(0, std::memory_order_acq_rel) == 0)
        return;
    activePlayer = nullptr;
    retireJavaBodyDamage();
    if (auto* env = javaEnvironment(vm.load(std::memory_order_acquire))) {
        env->CallStaticVoidMethod(bindings, leave);
        checkActorCall(env, "Native Java player teardown failed");
    }
}
}

extern "C" __declspec(dllexport) void* PzreFilterZombieSenses(void* destination,
    const unsigned char* player, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Senses = void* (*)(void*, const unsigned char*, void*);
    const auto original = reinterpret_cast<Senses>(image + pzre::fiveAcZombieSensesRva);
    if (pzre::javaAllowsSpotting(image, player))
        return original(destination, player, context);

    // Use the engine's Ghost bit only while it builds the local player's sensing record.
    auto* flags = const_cast<unsigned char*>(player) + pzre::nativePlayerCheats;
    const auto previous = pzre::read<uint16_t>(flags);
    const auto ghost = static_cast<uint16_t>(previous | pzre::nativeGhost);
    std::memcpy(flags, &ghost, sizeof ghost);
    auto* result = original(destination, player, context);
    std::memcpy(flags, &previous, sizeof previous);
    return result;
}
