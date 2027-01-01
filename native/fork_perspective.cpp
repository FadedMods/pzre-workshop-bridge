#include "fork_perspective.hpp"
#include "fpe_vulkan.hpp"
#include "java_values.hpp"
#include "lua_ui_assets.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <vector>

namespace pzre {
namespace {
// The ef4deb575 gfx frame uses these render target records and command pool.
constexpr uintptr_t townRecordRva = 0x781ce0;
constexpr uintptr_t collectTownResourcesRva = 0x77cd50;
constexpr uintptr_t imageBarrierRva = 0x562330;
constexpr uintptr_t beginRenderingRva = 0x562570;
constexpr uintptr_t endRenderingRva = 0x55c910;
constexpr uintptr_t townInitRva = 0x19bab0;
constexpr uintptr_t a56TownInitRva = 0x638ea0;
constexpr uintptr_t b1TownInitRva = 0x5ce7f0;
constexpr uintptr_t c7TownInitRva = 0x2b46a0;
constexpr uintptr_t instanceRva = 0x2d0ef70;
constexpr uintptr_t physicalDeviceRva = 0x2d0ef78;
constexpr uintptr_t deviceRva = 0x2d0f3c8;
constexpr uintptr_t townSpriteRecordsRva = 0x2c3eb38;
constexpr uintptr_t townPageRecordsRva = 0x2c3eb48;
constexpr uintptr_t a56TownSpriteRecordsRva = 0x1248828;
constexpr uintptr_t a56TownPageRecordsRva = 0x1248838;
constexpr uintptr_t b1TownSpriteRecordsRva = 0x2f28c88;
constexpr uintptr_t b1TownPageRecordsRva = 0x2f28c98;
constexpr uintptr_t c7TownSpriteRecordsRva = 0x2fb2218;
constexpr uintptr_t c7TownPageRecordsRva = 0x2fb2228;
constexpr uintptr_t commandPoolRva = 0x2f5b640;
constexpr uintptr_t commandPoolCountRva = 0x2f8f640;
constexpr uintptr_t beginRenderingProcRva = 0x2fa6f98;
constexpr uintptr_t endRenderingProcRva = 0x2fa73c0;
constexpr uintptr_t barrierProcRva = 0x2fa7460;
constexpr uintptr_t frameSignalValueRva = 0x2fbf188;
constexpr uintptr_t depthTargetRva = 0x2fbf2e8;
constexpr uintptr_t colorTargetRva = 0x2fbf310;
constexpr uintptr_t sceneTargetRva = 0x2fbf338;
constexpr uintptr_t commandStride = 0xd0;
constexpr uintptr_t commandCapacity = (commandPoolCountRva - commandPoolRva) / commandStride;
constexpr size_t spriteRecordStride = 0x26;
constexpr size_t pageRecordStride = 0x38;
constexpr uint8_t allCommands = 6;
constexpr uint32_t colorVkFormat = 37; // VK_FORMAT_R8G8B8A8_UNORM
constexpr uint32_t depthVkFormat = 126; // VK_FORMAT_D32_SFLOAT
constexpr int64_t colorViewFormat = 0x12;
constexpr int64_t depthViewFormat = 0x18;
constexpr size_t pngHeaderSize = 24;
constexpr wchar_t atlasBank[] = L"data\\town\\pages.twpg.cbor";

struct Extent {
    int64_t width;
    int64_t height;
};

struct TownTarget {
    uint64_t image;
    uint64_t allocation;
    uint64_t descriptor;
    Extent extent;
};
static_assert(sizeof(TownTarget) == 0x28);

struct RenderAttachment {
    uint64_t image;
    int64_t view[6];
    int64_t load;
    int64_t store;
    float clear[4];
};
static_assert(sizeof(RenderAttachment) == 0x58);
static_assert(offsetof(RenderAttachment, load) == 0x38);
static_assert(offsetof(RenderAttachment, clear) == 0x48);

struct DynamicRendering {
    int64_t x;
    int64_t y;
    Extent extent;
    int64_t layers;
    RenderAttachment depth;
    RenderAttachment stencil;
    const RenderAttachment* colors;
    int64_t colorCount;
};
static_assert(offsetof(DynamicRendering, depth) == 0x28);
static_assert(offsetof(DynamicRendering, stencil) == 0x80);
static_assert(offsetof(DynamicRendering, colors) == 0xd8);
static_assert(sizeof(DynamicRendering) == 0xe8);

struct CameraTicket {
    ForkPerspectiveFrame frame;
    uint64_t backend;
};

struct RecordReceipt {
    uint64_t world;
    uint64_t scene;
    uint64_t backend;
    uint64_t serial;
};

struct TownFrame {
    uint64_t world = 0;
    std::optional<CameraTicket> ticket;
    RecordReceipt current{};
    RecordReceipt previous{};
};

struct NativeSlice {
    const unsigned char* data;
    int64_t size;
};

struct SpriteRegion {
    uint16_t page;
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
    int16_t offsetX;
    int16_t offsetY;
    uint16_t renderFlags;
    uint16_t originalWidth;
    uint16_t originalHeight;
};
static_assert(offsetof(SpriteRegion, offsetX) == 0x0a);
static_assert(offsetof(SpriteRegion, originalWidth) == 0x10);
static_assert(sizeof(SpriteRegion) == 0x14);

struct PageRegion {
    uint32_t offset;
    uint32_t size;
    uint16_t width;
    uint16_t height;
};
static_assert(sizeof(PageRegion) == 0x0c);

std::mutex backendMutex;
ForkPerspectiveBackend backend{};
std::atomic<uint64_t> backendEpoch{0};
uint64_t nextBackendEpoch = 0;
uint64_t nextReceipt = 0;
thread_local TownFrame townFrame;

using TownRecorder = void (*)(uint64_t, const void*, const void*, const void*, const void*, const void*, void*);
using CommandBarrier = void (*)(uint32_t, uint8_t, uint8_t, uint8_t, void*);
using BeginRendering = void (*)(uint32_t, const DynamicRendering*, void*);
using EndRendering = void (*)(uint32_t, void*);
using CollectTownResources = void (*)(void*);

template<typename T>
T load(const void* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<typename Function>
Function gameFunction(const unsigned char* image, uintptr_t rva) noexcept
{
    return reinterpret_cast<Function>(image + rva);
}

const unsigned char* gameImage() noexcept
{
    return reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
}

bool hasTownAtlas() noexcept
{
    if (c7Layout()) {
        static const bool matchesC7 = [] {
            constexpr unsigned char code[] = {
                0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                0x48, 0x81, 0xec, 0xd8, 0x05, 0x00, 0x00
            };
            const auto* image = gameImage();
            return image && readable(image + c7TownInitRva, sizeof code) &&
                std::memcmp(image + c7TownInitRva, code, sizeof code) == 0;
        }();
        return matchesC7;
    }
    if (b1Layout()) {
        static const bool matchesB1 = [] {
            constexpr unsigned char code[] = {
                0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                0x48, 0x81, 0xec, 0xd8, 0x05, 0x00, 0x00
            };
            const auto* image = gameImage();
            return image && readable(image + b1TownInitRva, sizeof code) &&
                std::memcmp(image + b1TownInitRva, code, sizeof code) == 0;
        }();
        return matchesB1;
    }
    if (a56Layout()) {
        static const bool matchesA56 = [] {
            constexpr unsigned char code[] = {
                0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                0x48, 0x81, 0xec, 0xd8, 0x05, 0x00, 0x00
            };
            const auto* image = gameImage();
            return image && readable(image + a56TownInitRva, sizeof code) &&
                std::memcmp(image + a56TownInitRva, code, sizeof code) == 0;
        }();
        return matchesA56;
    }
    if (!ef4Layout())
        return false;
    static const bool matchesTownInit = [] {
        constexpr unsigned char code[] = {
            0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
            0x48, 0x81, 0xec, 0xd8, 0x05, 0x00, 0x00, 0x44, 0x0f, 0x29, 0x84, 0x24
        };
        const auto* image = gameImage();
        return image && readable(image + townInitRva, sizeof code) &&
            std::memcmp(image + townInitRva, code, sizeof code) == 0;
    }();
    return matchesTownInit;
}

uintptr_t activeTownSpriteRecordsRva() noexcept
{
    return c7Layout() ? c7TownSpriteRecordsRva : b1Layout() ? b1TownSpriteRecordsRva : a56Layout() ? a56TownSpriteRecordsRva : townSpriteRecordsRva;
}

uintptr_t activeTownPageRecordsRva() noexcept
{
    return c7Layout() ? c7TownPageRecordsRva : b1Layout() ? b1TownPageRecordsRva : a56Layout() ? a56TownPageRecordsRva : townPageRecordsRva;
}

template<typename Record>
std::optional<Record> atlasRecord(const unsigned char* image, uintptr_t rva, size_t stride, int64_t index) noexcept
{
    const auto records = load<NativeSlice>(image + rva);
    if (index < 0 || index >= records.size || !records.data)
        return std::nullopt;
    return load<Record>(records.data + static_cast<size_t>(index) * stride);
}

std::optional<PageRegion> atlasPage(const unsigned char* image, jint page) noexcept
{
    const auto record = atlasRecord<PageRegion>(image, activeTownPageRecordsRva(), pageRecordStride, page);
    if (!record || !record->offset || record->size < pngHeaderSize || !record->width || !record->height)
        return std::nullopt;
    return record;
}

jintArray JNICALL atlasRegion(JNIEnv* env, jclass, jint sprite) noexcept
{
    if (!hasTownAtlas())
        return nullptr;
    const auto* image = gameImage();
    const auto region = atlasRecord<SpriteRegion>(image, activeTownSpriteRecordsRva(), spriteRecordStride, sprite);
    if (!region || !region->width || !region->height)
        return nullptr;

    const auto page = atlasPage(image, region->page);
    if (!page || region->x + region->width > page->width || region->y + region->height > page->height)
        return nullptr;
    const jint values[] = {region->page, region->x, region->y, region->width, region->height, page->width, page->height,
        region->offsetX, region->offsetY, region->originalWidth, region->originalHeight};
    const auto length = static_cast<jsize>(std::size(values));
    const jintArray result = env->NewIntArray(length);
    if (result)
        env->SetIntArrayRegion(result, 0, length, values);
    return result;
}

uint32_t readPngUInt(const unsigned char* data) noexcept
{
    return static_cast<uint32_t>(data[0]) << 24 | static_cast<uint32_t>(data[1]) << 16 |
        static_cast<uint32_t>(data[2]) << 8 | data[3];
}

bool readAtlasPagePng(int pageId, std::vector<unsigned char>& result) noexcept
{
    if (!hasTownAtlas())
        return false;
    const auto page = atlasPage(gameImage(), pageId);
    if (!page || page->size > static_cast<uint32_t>(std::numeric_limits<jsize>::max()))
        return false;

    try {
        // town_init adds the position of the PZDF "pages" section to every PNG offset.
        auto atlasPath = configuredAssetPath("data/town/pages.twpg.cbor");
        if (atlasPath.empty())
            atlasPath = atlasBank;
        std::ifstream file{atlasPath, std::ios::binary | std::ios::ate};
        const auto end = static_cast<std::streamoff>(page->offset) + page->size;
        if (!file || file.tellg() < std::streampos(end) ||
            !file.seekg(static_cast<std::streamoff>(page->offset), std::ios::beg)) {
            return false;
        }

        constexpr unsigned char pngPrefix[] = {137, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
        std::array<unsigned char, pngHeaderSize> header;
        if (!file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size())) ||
            std::memcmp(header.data(), pngPrefix, sizeof pngPrefix) != 0 ||
            readPngUInt(header.data() + 16) != page->width || readPngUInt(header.data() + 20) != page->height) {
            return false;
        }

        std::vector<unsigned char> bytes(page->size);
        std::memcpy(bytes.data(), header.data(), header.size());
        if (!file.read(reinterpret_cast<char*>(bytes.data() + header.size()),
                static_cast<std::streamsize>(bytes.size() - header.size()))) {
            return false;
        }

        result.swap(bytes);
        return true;
    } catch (...) {
        return false;
    }
}

jbyteArray JNICALL atlasPng(JNIEnv* env, jclass, jint pageId) noexcept
{
    std::vector<unsigned char> bytes;
    if (!readAtlasPagePng(pageId, bytes))
        return nullptr;
    const auto length = static_cast<jsize>(bytes.size());
    const jbyteArray result = env->NewByteArray(length);
    if (result)
        env->SetByteArrayRegion(result, 0, length, reinterpret_cast<const jbyte*>(bytes.data()));
    return result;
}

bool hasExtent(const TownTarget& target, const Extent& viewport) noexcept
{
    return target.image && target.extent.width == viewport.width && target.extent.height == viewport.height;
}

bool supportedCamera(ForkPerspectiveFrame& frame) noexcept
{
    const auto& camera = frame.camera;
    if (!std::all_of(camera.begin(), camera.end(), [](float value) { return std::isfinite(value); }) ||
        camera[3] != 0.0f || camera[7] != 0.0f || camera[11] != 0.0f || camera[15] != 1.0f) {
        return false;
    }
    // FPE supplies a column-major OpenGL matrix. The fork viewport has positive height.
    for (size_t column = 0; column < frame.viewProjection.size(); column += 4) {
        frame.viewProjection[column] = camera[column];
        frame.viewProjection[column + 1] = -camera[column + 1];
        frame.viewProjection[column + 2] = (camera[column + 2] + camera[column + 3]) * 0.5f;
        frame.viewProjection[column + 3] = camera[column + 3];
    }
    return true;
}

jstring JNICALL mediaPath(JNIEnv* env, jclass, jstring name) noexcept
{
    if (!name)
        return nullptr;
    try {
        const auto path = resolveConfiguredMedia(fs::u8path(luaString(env, name)));
        return path.empty() ? nullptr : javaString(env, path.u8string());
    } catch (const std::exception& failure) {
        log("Could not resolve a Workshop texture", failure.what());
        return nullptr;
    }
}

jboolean JNICALL available(JNIEnv*, jclass) noexcept
{
    return ef4Layout() && backendEpoch.load(std::memory_order_acquire) != 0 ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL submit(JNIEnv* env, jclass, jlong world, jlong revision, jfloatArray camera) noexcept
{
    const uint64_t epoch = backendEpoch.load(std::memory_order_acquire);
    if (!epoch || world <= 0 || static_cast<uint64_t>(world) != townFrame.world || revision <= 0 || !camera)
        return JNI_FALSE;
    if (!hasFpeVulkanScene(static_cast<uint64_t>(world), static_cast<uint64_t>(revision)))
        return JNI_FALSE;

    CameraTicket candidate{{static_cast<uint64_t>(world), static_cast<uint64_t>(revision), {}, {}}, epoch};
    auto& data = candidate.frame.camera;
    const auto length = static_cast<jsize>(data.size());
    if (env->GetArrayLength(camera) != length)
        return JNI_FALSE;
    env->GetFloatArrayRegion(camera, 0, length, data.data());
    if (env->ExceptionCheck() || !supportedCamera(candidate.frame))
        return JNI_FALSE;

    townFrame.ticket = candidate;
    return JNI_TRUE;
}

jlong JNICALL recorded(JNIEnv*, jclass, jlong world, jlong revision) noexcept
{
    const auto& receipt = townFrame.previous;
    if (world <= 0 || revision <= 0 || receipt.world != static_cast<uint64_t>(world) ||
        receipt.scene != static_cast<uint64_t>(revision) ||
        receipt.backend != backendEpoch.load(std::memory_order_acquire)) {
        return 0;
    }
    return static_cast<jlong>(receipt.serial);
}

void JNICALL retire(JNIEnv*, jclass, jlong world) noexcept
{
    if (world <= 0)
        return;
    const auto revision = static_cast<uint64_t>(world);
    if (townFrame.world == revision) {
        townFrame.world = 0;
        townFrame.ticket.reset();
    }
    if (townFrame.current.world == revision)
        townFrame.current = {};
    if (townFrame.previous.world == revision)
        townFrame.previous = {};

    if (backendEpoch.load(std::memory_order_acquire)) {
        const std::lock_guard<std::mutex> lock(backendMutex);
        if (backend.retire)
            backend.retire(backend.data, revision);
    }
}

bool recordPerspective(const unsigned char* image, uint64_t command, const void* scene,
    const void* color, const void* depth, const void* viewport, const void* resources, void* context) noexcept
{
    auto ticket = townFrame.ticket;
    townFrame.ticket.reset();
    townFrame.world = 0;
    if (!ticket || ticket->frame.worldRevision != worldSaveState().revision || !viewport || !context || !resources ||
        scene != image + sceneTargetRva || color != image + colorTargetRva || depth != image + depthTargetRva) {
        return false;
    }

    const auto extent = load<Extent>(viewport);
    const auto colorTarget = load<TownTarget>(color);
    const auto depthTarget = load<TownTarget>(depth);
    const auto maxExtent = static_cast<int64_t>((std::numeric_limits<uint32_t>::max)());
    if (extent.width <= 0 || extent.height <= 0 || extent.width > maxExtent || extent.height > maxExtent ||
        !hasExtent(colorTarget, extent) || !hasExtent(depthTarget, extent)) {
        return false;
    }

    const auto index = static_cast<uint32_t>(command);
    if (index >= commandCapacity || index >= load<uint64_t>(image + commandPoolCountRva))
        return false;
    const auto buffer = load<uintptr_t>(image + commandPoolRva + static_cast<uintptr_t>(index) * commandStride);
    const auto instance = load<uintptr_t>(image + instanceRva);
    const auto physicalDevice = load<uintptr_t>(image + physicalDeviceRva);
    const auto device = load<uintptr_t>(image + deviceRva);
    const auto signal = load<uint64_t>(image + frameSignalValueRva);
    if (!buffer || !instance || !physicalDevice || !device || !signal || !load<uintptr_t>(image + beginRenderingProcRva) ||
        !load<uintptr_t>(image + endRenderingProcRva) || !load<uintptr_t>(image + barrierProcRva)) {
        return false;
    }

    ForkPerspectiveTarget target{instance, physicalDevice, device, 0, static_cast<uint32_t>(extent.width),
        static_cast<uint32_t>(extent.height), colorVkFormat, depthVkFormat, signal, signal > 2 ? signal - 2 : 0};
    const std::lock_guard<std::mutex> lock(backendMutex);
    if (ticket->backend != backendEpoch.load(std::memory_order_acquire))
        return false;

    ticket->frame.nativeImage = image;
    ticket->frame.nativeTown = context;
    ticket->frame.nativeResources = resources;
    ticket->frame.nativeCommand = index;
    const bool ready = backend.prepare(backend.data, target, ticket->frame);
    target.commandBuffer = buffer;
    if (backend.upload)
        backend.upload(backend.data, target, ticket->frame);
    if (!ready)
        return false;

    const RenderAttachment colorAttachment{colorTarget.image, {1, colorViewFormat, 0, 1, 0, 1}, 1, 1, {0, 0, 0, 1}};
    const RenderAttachment depthAttachment{depthTarget.image, {1, depthViewFormat, 0, 1, 0, 1}, 1, 1, {1, 0, 0, 0}};
    const DynamicRendering attachments{0, 0, extent, 1, depthAttachment, {}, &colorAttachment, 1};
    const auto barrier = gameFunction<CommandBarrier>(image, imageBarrierRva);
    gameFunction<CollectTownResources>(image, collectTownResourcesRva)(context);
    barrier(index, allCommands, allCommands, 0, context);
    gameFunction<BeginRendering>(image, beginRenderingRva)(index, &attachments, context);
    backend.record(backend.data, target, ticket->frame);
    gameFunction<EndRendering>(image, endRenderingRva)(index, context);
    barrier(index, allCommands, allCommands, 0, context);
    townFrame.current = {ticket->frame.worldRevision, ticket->frame.sceneRevision, ticket->backend, ++nextReceipt};
    return true;
}
}

bool setForkPerspectiveBackend(const ForkPerspectiveBackend* replacement) noexcept
{
    if (replacement && (!ef4Layout() || !replacement->prepare || !replacement->record))
        return false;
    const std::lock_guard<std::mutex> lock(backendMutex);
    backend = replacement ? *replacement : ForkPerspectiveBackend{};
    backendEpoch.store(replacement ? ++nextBackendEpoch : 0, std::memory_order_release);
    return true;
}

bool bindNativePerspective(JNIEnv* env) noexcept
{
    const jclass type = env->FindClass("pzre/bridge/NativePerspective");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("available"), const_cast<char*>("()Z"), reinterpret_cast<void*>(available)},
        {const_cast<char*>("submit"), const_cast<char*>("(JJ[F)Z"), reinterpret_cast<void*>(submit)},
        {const_cast<char*>("recorded"), const_cast<char*>("(JJ)J"), reinterpret_cast<void*>(recorded)},
        {const_cast<char*>("retire"), const_cast<char*>("(J)V"), reinterpret_cast<void*>(retire)},
        {const_cast<char*>("uploadScene"), const_cast<char*>("(JJIII[F[I)Z"), reinterpret_cast<void*>(uploadFpeVulkanScene)},
        {const_cast<char*>("uploadColoredScene"), const_cast<char*>("(JJIII[F[I)Z"),
            reinterpret_cast<void*>(uploadFpeVulkanColoredScene)},
        {const_cast<char*>("uploadActorTerrain"), const_cast<char*>("(JJIII[F)Z"),
            reinterpret_cast<void*>(uploadFpeVulkanActorTerrain)},
        {const_cast<char*>("uploadTexture"), const_cast<char*>("(JIII[B)Z"), reinterpret_cast<void*>(uploadFpeVulkanTexture)}
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound && (!ef4Layout() || installFpeVulkanBackend());
}

bool bindNativePerspectiveAtlas(JNIEnv* env) noexcept
{
    const jclass type = env->FindClass("pzre/bridge/NativePerspectiveAtlas");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("region"), const_cast<char*>("(I)[I"), reinterpret_cast<void*>(atlasRegion)},
        {const_cast<char*>("png"), const_cast<char*>("(I)[B"), reinterpret_cast<void*>(atlasPng)},
        {const_cast<char*>("mediaPath"), const_cast<char*>("(Ljava/lang/String;)Ljava/lang/String;"),
            reinterpret_cast<void*>(mediaPath)}
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}

void beginForkPerspectiveTownFrame(uint64_t world) noexcept
{
    townFrame.world = world;
    townFrame.ticket.reset();
    townFrame.previous = townFrame.current.world == world ? townFrame.current : RecordReceipt{};
    townFrame.current = {};
}

bool forkPerspectiveFrameWorld(uint64_t world) noexcept
{
    return world != 0 && world == townFrame.world;
}

bool readForkPerspectiveAtlasPng(int page, std::vector<unsigned char>& bytes) noexcept
{
    return readAtlasPagePng(page, bytes);
}
}

extern "C" __declspec(dllexport) void PzrePerspectiveTownRecord(uint64_t command, const void* scene,
    const void* color, const void* depth, const void* viewport, const void* resources, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    if (pzre::backendEpoch.load(std::memory_order_acquire) &&
        pzre::recordPerspective(image, command, scene, color, depth, viewport, resources, context)) {
        return;
    }
    pzre::gameFunction<pzre::TownRecorder>(image, pzre::townRecordRva)(command, scene, color, depth, viewport,
        resources, context);
}
