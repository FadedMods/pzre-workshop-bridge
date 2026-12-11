#include "world_feed.hpp"
#include "ui_sound.hpp"
#include "fish_school.hpp"
#include "fork_perspective.hpp"
#include "item_model_render.hpp"
#include "java_thread.hpp"
#include "java_values.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "survivor_draw.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <mutex>
#include <vector>

namespace pzre {
namespace {
struct WorldFeedLayout {
    uintptr_t townFrame;
    uintptr_t readTownChunk;
};

// The launch image checks each original call before it installs these hooks.
constexpr WorldFeedLayout legacyFeed{0x6e0ba0, 0x6ef640};
constexpr WorldFeedLayout ef4Feed{0x19e360, 0x1a8050};
const WorldFeedLayout& feedLayout() noexcept { return ef4Layout() ? ef4Feed : legacyFeed; }
constexpr size_t frameCamera = 0x165c;
constexpr float unitsPerTile = 16.0f;
constexpr int tilesPerChunk = 8;
constexpr int snapshotRadius = 8;
constexpr unsigned cacheSide = 32;
constexpr int64_t maxChunkBytes = 64 * 1024;

struct ByteSlice {
    const unsigned char* data;
    int64_t length;
};

struct Frame {
    int64_t sequence = 0;
    float x = 0;
    float y = 0;
    float zoom = 0;
    int chunkX = 0;
    int chunkY = 0;
    bool ready = false;
};

struct Chunk {
    int x = 0;
    int y = 0;
    std::vector<unsigned char> records;
};

std::atomic<bool> enabled{false};
std::mutex worldMutex;
Frame latest;
std::array<Chunk, cacheSide * cacheSide> cache;

using TownDraw = void (*)(const unsigned char*, float, uint64_t, const void*, float, void*);

struct CellFrame {
    TownDraw draw;
    const unsigned char* player;
    float zoom;
    uint64_t packed;
    const void* parameters;
    float delta;
    void* context;
    uint64_t world;
    bool drawn = false;

    void drawOnce() noexcept
    {
        if (drawn)
            return;
        drawn = true;
        draw(player, zoom, packed, parameters, delta, context);
    }
};

struct CellRenderer {
    JavaVM* vm = nullptr;
    jclass cell = nullptr;
    jmethodID dispatch = nullptr;
    jmethodID retire = nullptr;
};

std::mutex cellRendererLock;
CellRenderer cellRenderer;
std::atomic<bool> cellRendererEnabled{false};
std::atomic<bool> cellRendererWorld{false};
thread_local CellFrame* activeCellFrame = nullptr;

template<typename Function>
Function nativeCall(uintptr_t rva) noexcept
{
    return reinterpret_cast<Function>(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) + rva);
}

Chunk& cacheSlot(int x, int y) noexcept
{
    const unsigned column = static_cast<unsigned>(x) % cacheSide;
    const unsigned row = static_cast<unsigned>(y) % cacheSide;
    return cache[row * cacheSide + column];
}

void recordChunk(int x, int y, const ByteSlice& bytes, int64_t decodedSize)
{
    if (!bytes.data || decodedSize <= 0 || decodedSize > bytes.length || decodedSize > maxChunkBytes)
        return;
    const std::lock_guard<std::mutex> guard(worldMutex);
    auto& slot = cacheSlot(x, y);
    slot.records.assign(bytes.data, bytes.data + decodedSize);
    slot.x = x;
    slot.y = y;
}

void recordFrame(const unsigned char* frame, float zoom)
{
    float camera[2];
    std::memcpy(camera, frame + frameCamera, sizeof camera);
    const float x = camera[0] / unitsPerTile;
    const float y = camera[1] / unitsPerTile;
    const double cx = std::floor(static_cast<double>(x) / tilesPerChunk);
    const double cy = std::floor(static_cast<double>(y) / tilesPerChunk);
    constexpr double low = std::numeric_limits<int>::min() + snapshotRadius;
    constexpr double high = std::numeric_limits<int>::max() - snapshotRadius - 1;
    if (!(cx >= low && cx <= high && cy >= low && cy <= high && std::isfinite(zoom) && zoom > 0))
        return;
    const std::lock_guard<std::mutex> guard(worldMutex);
    latest = {latest.sequence + 1, x, y, zoom, static_cast<int>(cx), static_cast<int>(cy), true};
}

template<typename T>
void append(std::vector<unsigned char>& data, T value)
{
    const auto bytes = reinterpret_cast<const unsigned char*>(&value);
    data.insert(data.end(), bytes, bytes + sizeof value);
}

std::vector<unsigned char> packAfter(int64_t sequence)
{
    const std::lock_guard<std::mutex> guard(worldMutex);
    if (!latest.ready || latest.sequence <= sequence)
        return {};
    // The bridge and launch image share a Windows x64 little-endian layout.
    std::vector<unsigned char> data;
    append(data, latest.sequence);
    append(data, latest.x);
    append(data, latest.y);
    append(data, latest.zoom);
    const size_t countOffset = data.size();
    int32_t count = 0;
    append(data, count);
    for (int y = latest.chunkY - snapshotRadius; y <= latest.chunkY + snapshotRadius; ++y) {
        for (int x = latest.chunkX - snapshotRadius; x <= latest.chunkX + snapshotRadius; ++x) {
            const auto& chunk = cacheSlot(x, y);
            if (chunk.x != x || chunk.y != y || chunk.records.empty())
                continue;
            append(data, static_cast<int32_t>(x));
            append(data, static_cast<int32_t>(y));
            append(data, static_cast<int32_t>(chunk.records.size()));
            data.insert(data.end(), chunk.records.begin(), chunk.records.end());
            ++count;
        }
    }
    std::memcpy(data.data() + countOffset, &count, sizeof count);
    return data;
}

jbyteArray JNICALL captureWorld(JNIEnv* env, jclass, jlong sequence)
{
    if (!enabled.load(std::memory_order_acquire))
        return nullptr;
    try {
        const auto data = packAfter(sequence);
        if (data.empty())
            return nullptr;
        const auto size = static_cast<jsize>(data.size());
        const jbyteArray bytes = env->NewByteArray(size);
        if (bytes)
            env->SetByteArrayRegion(bytes, 0, size, reinterpret_cast<const jbyte*>(data.data()));
        return bytes;
    }
    catch (const std::exception& error) {
        const jclass failure = env->FindClass("java/lang/IllegalStateException");
        if (failure)
            env->ThrowNew(failure, error.what());
        return nullptr;
    }
}

jboolean JNICALL enableWorldCapture(JNIEnv*, jclass) noexcept
{
    if (!nativeLayout() && !ef4Layout())
        return JNI_FALSE;
    prepareWorldFeed();
    return JNI_TRUE;
}

jstring JNICALL saveName(JNIEnv* env, jclass)
{
    try {
        return javaString(env, nativeSaveWorldName());
    } catch (const std::exception& error) {
        log("Cannot read the native world name", error.what());
        return nullptr;
    }
}

jstring JNICALL saveDirectory(JNIEnv* env, jclass)
{
    try {
        const auto directory = nativeSaveWorldDirectory();
        return directory.empty() ? nullptr : javaString(env, directory);
    } catch (const std::exception& error) {
        log("Cannot read the native world save directory", error.what());
        return nullptr;
    }
}

void JNICALL drawCell(JNIEnv* env, jclass, jlong world) noexcept
{
    if (activeCellFrame && activeCellFrame->world == static_cast<uint64_t>(world)) {
        activeCellFrame->drawOnce();
        return;
    }
    if (const jclass error = env->FindClass("java/lang/IllegalStateException")) {
        env->ThrowNew(error, "IsoCell.render requires the current native world render frame");
        env->DeleteLocalRef(error);
    }
}

jboolean JNICALL enableCellRendering(JNIEnv* env, jclass) noexcept
{
    if (!ef4Layout())
        return JNI_FALSE;
    const std::lock_guard<std::mutex> guard(cellRendererLock);
    if (!cellRenderer.vm) {
        CellRenderer renderer;
        if (env->GetJavaVM(&renderer.vm) != JNI_OK)
            return JNI_FALSE;
        const jclass cell = env->FindClass("zombie/iso/IsoCell");
        if (!cell)
            return JNI_FALSE;
        const JNINativeMethod draw{const_cast<char*>("drawNative"), const_cast<char*>("(J)V"),
            reinterpret_cast<void*>(drawCell)};
        if (env->RegisterNatives(cell, &draw, 1) == JNI_OK) {
            renderer.dispatch = env->GetStaticMethodID(cell, "dispatch", "(J)V");
            if (renderer.dispatch)
                renderer.retire = env->GetStaticMethodID(cell, "retire", "()V");
            if (renderer.retire)
                renderer.cell = static_cast<jclass>(env->NewGlobalRef(cell));
        }
        env->DeleteLocalRef(cell);
        if (!renderer.cell)
            return JNI_FALSE;
        cellRenderer = renderer;
    }
    cellRendererEnabled.store(true, std::memory_order_release);
    return JNI_TRUE;
}

void dispatchCell(CellFrame& frame) noexcept
{
    if (activeCellFrame || !cellRendererEnabled.load(std::memory_order_acquire))
        return;
    JNIEnv* env = javaEnvironment(cellRenderer.vm);
    if (!env || env->ExceptionCheck())
        return;
    cellRendererWorld.store(true, std::memory_order_release);
    activeCellFrame = &frame;
    env->CallStaticVoidMethod(cellRenderer.cell, cellRenderer.dispatch, static_cast<jlong>(frame.world));
    activeCellFrame = nullptr;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        cellRendererEnabled.store(false, std::memory_order_release);
        log("IsoCell render callback failed. Native rendering resumed.");
    }
}

void stopCapture(const std::exception& error) noexcept
{
    if (enabled.exchange(false, std::memory_order_acq_rel))
        log("Native world capture failed", error.what());
}
}

void prepareWorldFeed() noexcept
{
    enabled.store(true, std::memory_order_release);
}

void retireWorldFeed() noexcept
{
    if (enabled.load(std::memory_order_acquire)) {
        const std::lock_guard<std::mutex> guard(worldMutex);
        latest.ready = false;
    }
    if (cellRendererWorld.exchange(false, std::memory_order_acq_rel)) {
        auto* env = javaEnvironment(cellRenderer.vm);
        if (env && !env->ExceptionCheck()) {
            env->CallStaticVoidMethod(cellRenderer.cell, cellRenderer.retire);
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                cellRendererEnabled.store(false, std::memory_order_release);
                log("IsoCell render world teardown failed");
            }
        }
    }
}

bool bindWorldFeed(JNIEnv* env) noexcept
{
    const jclass type = env->FindClass("pzre/bridge/NativeWorld");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("captureBytes"), const_cast<char*>("(J)[B"), reinterpret_cast<void*>(captureWorld)},
        {const_cast<char*>("enableCapture"), const_cast<char*>("()Z"), reinterpret_cast<void*>(enableWorldCapture)},
        {const_cast<char*>("enableCellRendering"), const_cast<char*>("()Z"), reinterpret_cast<void*>(enableCellRendering)},
        {const_cast<char*>("saveName"), const_cast<char*>("()Ljava/lang/String;"), reinterpret_cast<void*>(saveName)},
        {const_cast<char*>("saveDirectory"), const_cast<char*>("()Ljava/lang/String;"), reinterpret_cast<void*>(saveDirectory)}
    };
    const jint result = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods)));
    env->DeleteLocalRef(type);
    return result == JNI_OK;
}
}

extern "C" __declspec(dllexport) bool PzreReadTownChunk(int x, int y, pzre::ByteSlice* bytes,
    int64_t* decodedSize, unsigned char* status, void* context) noexcept
{
    using Read = bool (*)(int, int, pzre::ByteSlice*, int64_t*, unsigned char*, void*);
    static const auto read = pzre::nativeCall<Read>(pzre::feedLayout().readTownChunk);
    const bool loaded = read(x, y, bytes, decodedSize, status, context);
    if (loaded && pzre::enabled.load(std::memory_order_acquire)) {
        try {
            pzre::recordChunk(x, y, *bytes, *decodedSize);
        }
        catch (const std::exception& error) {
            pzre::stopCapture(error);
        }
    }
    return loaded;
}

extern "C" __declspec(dllexport) void PzreTownFrame(const unsigned char* frame, float zoom, uint64_t packed,
    const void* parameters, float delta, void* context) noexcept
{
    static const auto draw = pzre::nativeCall<pzre::TownDraw>(pzre::feedLayout().townFrame);
    if (pzre::ef4Layout())
        pzre::beginForkPerspectiveTownFrame(pzre::worldSaveState().revision);
    if (pzre::enabled.load(std::memory_order_acquire)) {
        try {
            pzre::recordFrame(frame, zoom);
        }
        catch (const std::exception& error) {
            pzre::stopCapture(error);
        }
    }
    if (pzre::cellRendererEnabled.load(std::memory_order_acquire)) {
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        const pzre::NativeFishFrame fish(image, context);
        const pzre::UiSoundFrame sound(image, context);
        const pzre::NativeSurvivorFrame survivors(image, context, true);
        const pzre::ItemModelFrameScope itemModels(context);
        pzre::CellFrame cell{draw, frame, zoom, packed, parameters, delta, context, pzre::worldSaveState().revision};
        pzre::dispatchCell(cell);
        cell.drawOnce();
        pzre::submitItemModels(context);
    }
    else {
        draw(frame, zoom, packed, parameters, delta, context);
    }
    pzre::stageSurvivorDraw(parameters, delta, context);
}
