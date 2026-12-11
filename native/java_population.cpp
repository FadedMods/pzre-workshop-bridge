#include "java_population.hpp"
#include "fork_world.hpp"
#include "java_values.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "survivor_state.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>

namespace pzre {
namespace {
// 5ac21e1a8 TWNZ loader 0x683d60 publishes this box and byte slice.
constexpr uintptr_t fiveAcDensityMap = 0xf468b0;
constexpr uintptr_t fiveAcNavInitialized = 0xf2cfb8;
constexpr uintptr_t fiveAcNavBounds = 0xf2cfbc;
constexpr uintptr_t fiveAcNavSamples = 0xf2cfd0;
constexpr uintptr_t fiveAcReadNavSample = 0x567300;
constexpr uintptr_t fiveAcPopulationViewSize = 0x72acf0;
constexpr uintptr_t fiveAcPopulationPlayerFocus = 0xbd2b54;
constexpr uintptr_t fiveAcPopulationPlayerFloor = 0xbd2b74;
constexpr uintptr_t fiveAcFreeCameraActive = 0x2ff9094;
constexpr uintptr_t fiveAcPopulationViewZoom = 0xf2cd60;
constexpr uintptr_t fiveAcPopulationViewOffset = 0xf2cd68;
constexpr uintptr_t fiveAcFoldedGroupCount = 0xf2d930;
constexpr uintptr_t fiveAcFrozenGroupCount = 0xf2d958;
constexpr uintptr_t fiveAcPopulationTick = 0x559700;
constexpr uintptr_t fiveAcSeedPopulation = 0x5531e0;
constexpr int64_t samplesPerCell = 32 * 32;

enum class Handoff { Waiting, Pending, Managed, Native };
std::atomic<bool> requested{false};
std::mutex handoffLock;
struct HandoffState {
    uint64_t revision = std::numeric_limits<uint64_t>::max();
    Handoff state = Handoff::Waiting;
    unsigned deferredTicks = 0;
    bool deferredSeed = false;
    std::string checkpoint;
} handoff;

const unsigned char* gameImage() noexcept
{
    return reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
}

bool requestedHere() noexcept
{
    return requested.load(std::memory_order_acquire) && fiveAcLayout() && networkRole() == NetworkRole::Standalone;
}

void prepareHandoff(WorldSaveState world)
{
    if (handoff.revision != world.revision) {
        const bool deferredSeed = !world.loaded && handoff.state == Handoff::Waiting && handoff.deferredSeed;
        handoff = {};
        handoff.revision = world.revision;
        handoff.deferredSeed = deferredSeed;
    }
    if (handoff.state != Handoff::Waiting)
        return;
    handoff.checkpoint = world.loaded ? readPopulationCheckpoint() : "fresh";
    handoff.state = handoff.checkpoint.empty() ? Handoff::Native : Handoff::Pending;
}

struct PopulationStep {
    bool wait = false;
    bool seedFirst = false;
};

PopulationStep nativePopulationStep(bool tick) noexcept
{
    if (!requestedHere())
        return {};
    try {
        const std::lock_guard<std::mutex> lock(handoffLock);
        if (nativeSaveWorldUnnamedHarness()) {
            handoff.deferredSeed = handoff.deferredSeed || !tick;
            return {true, false};
        }
        prepareHandoff(worldSaveState());
        if (handoff.state == Handoff::Managed)
            return {true, false};
        if (handoff.state == Handoff::Pending) {
            // The harness can simulate several native ticks before the first Java world callback.
            if (!tick || handoff.deferredTicks++ < 8) {
                handoff.deferredSeed = handoff.deferredSeed || !tick;
                return {true, false};
            }
            handoff.state = Handoff::Native;
        }
        const bool seedFirst = tick && handoff.deferredSeed;
        handoff.deferredSeed = false;
        return {false, seedFirst};
    } catch (const std::exception& error) {
        log("Cannot hand off the native zombie population", error.what());
        return {};
    }
}

bool hasFoldedGroups() noexcept
{
    std::array<int64_t, 2> counts{};
    std::memcpy(&counts[0], gameImage() + fiveAcFoldedGroupCount, sizeof counts[0]);
    std::memcpy(&counts[1], gameImage() + fiveAcFrozenGroupCount, sizeof counts[1]);
    return counts[0] != 0 || counts[1] != 0;
}

void JNICALL requestAuthority(JNIEnv*, jclass, jboolean enable) noexcept
{
    requested.store(enable == JNI_TRUE, std::memory_order_release);
}

jstring JNICALL admission(JNIEnv* env, jclass, jlong world)
{
    const auto revision = static_cast<uint64_t>(world);
    if (!requestedHere() || !nativePlayerVitalsContext(revision, true))
        return nullptr;
    try {
        const auto current = worldSaveState();
        if (revision != current.revision || nativeSaveWorldUnnamedHarness())
            return nullptr;
        const std::lock_guard<std::mutex> lock(handoffLock);
        prepareHandoff(current);
        if (handoff.state != Handoff::Pending)
            return nullptr;
        if (hasFoldedGroups()) {
            handoff.state = Handoff::Native;
            log("Deadflow handoff declined", "native folded or frozen zombies remain in this world");
            return nullptr;
        }
        return javaString(env, handoff.checkpoint);
    } catch (const std::exception& error) {
        log("Cannot read the Deadflow checkpoint for this save", error.what());
        return nullptr;
    }
}

jboolean JNICALL finishAuthority(JNIEnv*, jclass, jlong world, jboolean claimed) noexcept
{
    const std::lock_guard<std::mutex> lock(handoffLock);
    if (handoff.revision != static_cast<uint64_t>(world) || handoff.state != Handoff::Pending)
        return JNI_FALSE;
    handoff.state = claimed == JNI_TRUE ? Handoff::Managed : Handoff::Native;
    if (claimed == JNI_TRUE)
        handoff.deferredSeed = false;
    return JNI_TRUE;
}

struct SampleMap {
    std::array<int32_t, 4> bounds;
    const unsigned char* samples;
    int64_t size;
};

jbyteArray copyMap(JNIEnv* env, const SampleMap& map) noexcept
{
    const auto width = int64_t(map.bounds[2]) - map.bounds[0] + 1;
    const auto height = int64_t(map.bounds[3]) - map.bounds[1] + 1;
    constexpr auto headerSize = static_cast<jsize>(sizeof map.bounds);
    constexpr auto maxSamples = std::numeric_limits<jsize>::max() - headerSize;
    if (!map.samples || width <= 0 || height <= 0 || height > maxSamples / samplesPerCell ||
        width > maxSamples / samplesPerCell / height)
        return nullptr;
    const auto count = static_cast<jsize>(width * height * samplesPerCell);
    if (count > map.size || !readable(map.samples, static_cast<size_t>(count)))
        return nullptr;

    const auto bytes = env->NewByteArray(headerSize + count);
    if (bytes) {
        env->SetByteArrayRegion(bytes, 0, headerSize, reinterpret_cast<const jbyte*>(map.bounds.data()));
        if (!env->ExceptionCheck())
            env->SetByteArrayRegion(bytes, headerSize, count, reinterpret_cast<const jbyte*>(map.samples));
    }
    return bytes;
}

jbyteArray JNICALL densityMap(JNIEnv* env, jclass, jlong world) noexcept
{
    if (!fiveAcLayout() || !nativePlayerVitalsContext(static_cast<uint64_t>(world)))
        return nullptr;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto* source = image + fiveAcDensityMap;
    if (!readable(source, sizeof(SampleMap)))
        return nullptr;
    SampleMap map{};
    std::memcpy(&map, source, sizeof map);
    return copyMap(env, map);
}

jbyteArray JNICALL navigationMap(JNIEnv* env, jclass, jlong world) noexcept
{
    const auto context = nativePlayerVitalsContext(static_cast<uint64_t>(world));
    if (!fiveAcLayout() || !context)
        return nullptr;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!image[fiveAcNavInitialized]) {
        // The original accessor initializes TWNN and its backing storage on the simulation thread.
        using ReadSample = uint8_t (*)(int, int, void*);
        reinterpret_cast<ReadSample>(image + fiveAcReadNavSample)(0, 0, context);
    }
    SampleMap map{};
    std::memcpy(map.bounds.data(), image + fiveAcNavBounds, sizeof map.bounds);
    std::memcpy(&map.samples, image + fiveAcNavSamples, sizeof map.samples);
    std::memcpy(&map.size, image + fiveAcNavSamples + sizeof map.samples, sizeof map.size);
    return copyMap(env, map);
}
}

bool bindNativePopulation(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativePopulation");
    if (!type)
        return false;
    const JNINativeMethod methods[]{
        {const_cast<char*>("densityMap"), const_cast<char*>("(J)[B"), reinterpret_cast<void*>(densityMap)},
        {const_cast<char*>("navigationMap"), const_cast<char*>("(J)[B"), reinterpret_cast<void*>(navigationMap)},
        {const_cast<char*>("requestAuthority"), const_cast<char*>("(Z)V"), reinterpret_cast<void*>(requestAuthority)},
        {const_cast<char*>("admission"), const_cast<char*>("(J)Ljava/lang/String;"), reinterpret_cast<void*>(admission)},
        {const_cast<char*>("finishAuthority"), const_cast<char*>("(JZ)Z"), reinterpret_cast<void*>(finishAuthority)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}

bool waitingForNativePopulationWorldName() noexcept
{
    return requestedHere() && nativeSaveWorldUnnamedHarness();
}

bool fiveAcPopulationTileMayBeVisible(const unsigned char* image, void* context, int x, int y, int z) noexcept
{
    if (!image || !context || image[fiveAcFreeCameraActive])
        return true;
    std::array<int64_t, 2> view{};
    using ReadView = void (*)(int64_t*, void*);
    reinterpret_cast<ReadView>(image + fiveAcPopulationViewSize)(view.data(), context);
    if (view[0] <= 0 || view[1] <= 0)
        return true;

    std::array<float, 2> focus{}, offset{};
    float zoom = 0.f;
    float floor = 0.f;
    std::memcpy(focus.data(), image + fiveAcPopulationPlayerFocus, sizeof focus);
    std::memcpy(offset.data(), image + fiveAcPopulationViewOffset, sizeof offset);
    std::memcpy(&zoom, image + fiveAcPopulationViewZoom, sizeof zoom);
    std::memcpy(&floor, image + fiveAcPopulationPlayerFloor, sizeof floor);
    if (!std::isfinite(zoom) || !std::isfinite(floor) || !std::isfinite(focus[0]) || !std::isfinite(focus[1]) ||
        !std::isfinite(offset[0]) || !std::isfinite(offset[1]))
        return true;

    // 5ac's native fold/unfold code guards the presented rectangle with these margins.
    zoom = std::max(zoom, 0.25f);
    const float tx = static_cast<float>(x) + 0.5f - focus[0] / 16.f;
    const float ty = static_cast<float>(y) + 0.5f - focus[1] / 16.f;
    const float horizontal = (tx - ty) * 64.f / zoom - offset[0];
    const float vertical = (tx + ty) * 32.f / zoom - offset[1];
    const float elevated = vertical - (static_cast<float>(z) - floor) * 192.f / zoom;
    const float height = static_cast<float>(view[1]) * 0.5f + 256.f;
    return std::abs(horizontal) < static_cast<float>(view[0]) * 0.5f + 128.f &&
        std::min(vertical, elevated) < height && std::max(vertical, elevated) > -height;
}
}

extern "C" __declspec(dllexport) void PzreFiveAcPopulationTick(float delta, void* context) noexcept
{
    const auto step = pzre::nativePopulationStep(true);
    if (step.wait)
        return;
    using Seed = void (*)(void*);
    if (step.seedFirst && !pzre::hasFoldedGroups())
        reinterpret_cast<Seed>(pzre::gameImage() + pzre::fiveAcSeedPopulation)(context);
    using Tick = void (*)(float, void*);
    reinterpret_cast<Tick>(pzre::gameImage() + pzre::fiveAcPopulationTick)(delta, context);
}

extern "C" __declspec(dllexport) void PzreFiveAcSeedPopulation(void* context) noexcept
{
    if (pzre::nativePopulationStep(false).wait)
        return;
    using Seed = void (*)(void*);
    reinterpret_cast<Seed>(pzre::gameImage() + pzre::fiveAcSeedPopulation)(context);
}
