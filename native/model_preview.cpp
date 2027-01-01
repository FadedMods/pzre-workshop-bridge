#include "model_preview.hpp"
#include "actor_status.hpp"
#include "fork_world.hpp"
#include "java_values.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "ui_vulkan.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>

namespace pzre {
namespace {
constexpr uintptr_t beforeUiEndRva = 0x248e40;
constexpr uintptr_t imageTemplateRva = 0x962370;
constexpr uintptr_t imguiContextRva = 0x28de278;
constexpr size_t animatorSize = 0x7fe0;
constexpr size_t animationRowsSize = 0xc00;
constexpr int previewTargets = 16;
constexpr uintptr_t deb8WindowTargetRva = 0x2cffb18;
constexpr uintptr_t fiveAcWindowTargetRva = 0xbf8608;
constexpr uintptr_t f95WindowTargetRva = 0x1254f68;
constexpr FamilyRva familyWindowTargetRva{0x290b5d8, 0xc02e90, 0xef50f0, 0x2bc9c70, 0x3066030};
constexpr uint32_t worldTexture = 1;
constexpr uint64_t clipCommand = 0;
constexpr uint64_t imageCommand = 3;

struct PreviewLayout {
    uintptr_t player, frame, record, ready, equipment, animator, timer, requestLane, requestReady,
        colorTargets, seconds, gather, initialize, advance, pose;
};
constexpr PreviewLayout ef4Preview{
    ef4PlayerRva, 0x70dd40, 0x762230, 0x28f5020, 0x28f89f0, 0x2fb50c0, 0x2fbe788,
    0x2fbebe8, 0x2fbebf0, 0x2fbec00, 0x290a8c0, 0x14e5c0, 0x103160, 0x115d80, 0x28e230
};
constexpr PreviewLayout deb8Preview{
    deb8PlayerRva, 0x3fa800, 0x2b27d0, 0x290e940, 0x2912310, 0x2f9d298, 0x2fa6960,
    0x2cff188, 0x2cff190, 0x2cff1a0, 0x29241e0, 0x28baa0, 0x5ec640, 0x5ff300, 0x1441d0
};
constexpr PreviewLayout fiveAcPreview{
    fiveAcPlayerRva, 0xf6c50, 0x176a30, 0xbfbcf0, 0xbff6c0, 0xbed770, 0xbf6e38,
    0xbf7c78, 0xbf7c80, 0xbf7c90, 0xc120b8, 0x71fed0, 0x50bc20, 0x51e8e0, 0x3d9930
};
constexpr PreviewLayout f95Preview{
    f95PlayerRva, 0x72ad60, 0x3ba220, 0xe61e40, 0xe65810, 0x2fb7f70, 0x2fc1638,
    0x12545d8, 0x12545e0, 0x12545f0, 0xe776e0, 0x58da70, 0x407060, 0x419d20, 0x46c410
};
constexpr PreviewLayout eightEPreview{
    familyPlayerRva.eightE, 0x35d380, 0x63da0, 0x2c15810, 0x2c191e0, 0x295dd50, 0x2967418,
    0x290ac48, 0x290ac50, 0x290ac60, 0x2c2bbe8, 0x1964d0, 0x142d20, 0x1559e0, 0x3a6a00
};
constexpr PreviewLayout d4Preview{
    familyPlayerRva.d4, 0x1166c0, 0x9f740, 0x29340a0, 0x2937a70, 0xc07b78, 0xc11240,
    0xc024e8, 0xc024f0, 0xc02500, 0x294a480, 0x72e630, 0x6af5b0, 0x6c2270, 0x37b990
};
constexpr PreviewLayout a56Preview{
    familyPlayerRva.a56, 0x4fc0, 0x3d5ee0, 0xefdd40, 0xf01710, 0xc08218, 0xc118e0,
    0xef4748, 0xef4750, 0xef4760, 0xf14120, 0x388000, 0x1082c0, 0x11af80, 0x2727d0
};
constexpr PreviewLayout b1Preview{
    familyPlayerRva.b1, 0x3c3e50, 0x365670, 0x2bde070, 0x2be1a40, 0x2bcf858, 0x2bd8f20,
    0x2bc92c8, 0x2bc92d0, 0x2bc92e0, 0x2bf4510, 0x34bbe0, 0x2ef8d0, 0x302590, 0xe9fd0
};
constexpr PreviewLayout c7Preview{
    familyPlayerRva.c7, 0x628680, 0x66faf0, 0x2c59b20, 0x2c5d510, 0x305b268, 0x3064930,
    0x3064d48, 0x3064d50, 0x3064d60, 0x2c6fff0, 0x4083b0, 0x6bba10, 0x6ce5d0, 0x5fa330
};

const PreviewLayout& previewLayout() noexcept
{
    if (eightELayout())
        return pzre::c7Layout() ? c7Preview : pzre::b1Layout() ? b1Preview : pzre::a56Layout() ? a56Preview : pzre::d4Layout() ? d4Preview : eightEPreview;
    if (f95Layout())
        return f95Preview;
    if (fiveAcLayout())
        return fiveAcPreview;
    return deb8Layout() ? deb8Preview : ef4Preview;
}

struct NativeRect { float x, y, width, height; };
struct NativeExtent { int64_t width, height; };
struct NativeSlice { const void* data; int64_t count; };
struct NativeString { const char* data; int64_t length; };

// The native UI consumes independent slices of commands and their operands.
// Give the bridge its own slices with just the world picture and mod portraits.
struct UiCommand {
    uint64_t kind;
    uint32_t first, count, clip;
};
struct UiImage {
    NativeRect destination;
    std::array<int64_t, 4> source;
    std::array<float, 4> tint;
    uint32_t texture;
};
struct UiBatch {
    NativeSlice clips, commands, filled, outlined, images, glyphs, strokes;
};
static_assert(sizeof(UiCommand) == 0x18 && offsetof(UiCommand, clip) == 0x10);
static_assert(sizeof(UiImage) == 0x48 && offsetof(UiImage, texture) == 0x40);
static_assert(offsetof(UiBatch, images) == 0x40 && sizeof(UiBatch) == 0x70);

struct PresentedPortrait {
    NativeRect rectangle, clip;
    uint32_t texture;
};

struct WorldPicture {
    UiImage image;
    NativeRect clip;
};

struct PreviewAnimator {
    alignas(16) std::array<unsigned char, animatorSize> bytes{};
};

struct Playback {
    std::unique_ptr<PreviewAnimator> animator;
    std::array<char, 32> label{};
    uint64_t widget = 0;
    uint64_t world = 0;
    int64_t actor = 0;
    bool seeded = false;
    bool drew = false;
};

struct Prepared {
    ModelPreview request;
    size_t slot = previewTargets;
};

thread_local std::vector<ModelPreview> requested;
thread_local std::vector<Prepared> visible;
thread_local std::array<Playback, previewTargets> playback;
thread_local Playback* advancing = nullptr;
thread_local const ModelPreview* activeRequest = nullptr;
thread_local std::array<PresentedPortrait, previewTargets> presented;
thread_local size_t presentedCount = 0;
thread_local uint64_t presentedWorld = 0;
std::mutex javaRequestLock;
std::vector<ModelPreview> javaRequests;

template<class T>
T read(const void* address) noexcept
{
    T result{};
    std::memcpy(&result, address, sizeof result);
    return result;
}

unsigned char* imageBase() noexcept
{
    return reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
}

const unsigned char* previewActor(const unsigned char* image, const PreviewLayout& layout,
    const ModelPreview& request) noexcept
{
    if (request.actor == 0)
        return image + layout.player;
    return layout.player == ef4PlayerRva ? nativeSurvivorBody(request.world, request.actor) : nullptr;
}

std::optional<WorldPicture> worldPicture(const UiBatch& forkUi, const NativeRect& window) noexcept
{
    // The playable world and its debug viewport both present the same scene texture.
    // Keep its screen rectangle and clipping so pointer-to-world coordinates stay aligned.
    if (!forkUi.images.data || forkUi.images.count <= 0 || !forkUi.commands.data || forkUi.commands.count <= 0)
        return std::nullopt;
    const auto* commands = static_cast<const UiCommand*>(forkUi.commands.data);
    const auto* images = static_cast<const UiImage*>(forkUi.images.data);
    const auto* clips = static_cast<const NativeRect*>(forkUi.clips.data);
    NativeRect clip = window;
    std::optional<WorldPicture> picture;
    float largest = 0.f;
    for (int64_t index = 0; index < forkUi.commands.count; ++index) {
        const auto& command = commands[index];
        if (command.kind == clipCommand)
            clip = clips && command.clip < forkUi.clips.count ? clips[command.clip] : window;
        if (command.kind != imageCommand || command.first >= forkUi.images.count)
            continue;
        const auto count = std::min<int64_t>(command.count, forkUi.images.count - command.first);
        for (int64_t offset = 0; offset < count; ++offset) {
            const auto& image = images[command.first + offset];
            const auto& rect = image.destination;
            if (image.texture != worldTexture || rect.width <= 0.f || rect.height <= 0.f ||
                image.source[2] <= 0 || image.source[3] <= 0)
                continue;
            const float area = rect.width * rect.height;
            if (area > largest) {
                largest = area;
                picture = WorldPicture{image, clip};
            }
        }
    }
    return picture;
}

void queueImage(const unsigned char* image, const ModelPreview& request, uint64_t lane, void* context)
{
    const auto texture = static_cast<uint32_t>(lane + 0x1f);
    auto& label = playback[static_cast<size_t>(lane - 1)].label;
    if (!label[0])
        std::snprintf(label.data(), label.size(), "###pzre-avatar-%u", texture);
    const NativeString name{label.data(), static_cast<int64_t>(std::strlen(label.data()))};
    const std::array<float, 2> size{request.width, request.height};
    alignas(8) std::array<unsigned char, 32> signal{};
    using Position = void (*)(float, void*);
    using ImageBox = void (*)(void*, const NativeString*, uint32_t, const void*, uint64_t, void*);
    reinterpret_cast<Position>(image + 0x4205a0)(request.x, context);
    reinterpret_cast<Position>(image + 0x420810)(request.y, context);
    reinterpret_cast<ImageBox>(image + 0x41abf0)(signal.data(), &name, texture, image + imageTemplateRva,
        read<uint64_t>(size.data()), context);
}

void prepareImages(const unsigned char* image, void* context, const PreviewLayout& layout)
{
    visible.clear();
    std::vector<ModelPreview> java;
    {
        const std::lock_guard lock(javaRequestLock);
        java.swap(javaRequests);
    }
    const bool nativeUi = &layout == &ef4Preview;
    if ((requested.empty() && java.empty()) || !de755InPlay() ||
        (nativeUi && !read<const void*>(image + imguiContextRva)) || !image[layout.ready] || !de755Player(image, context))
        return;
    if (image[layout.requestReady] && read<uint64_t>(image + layout.requestLane) != 0)
        return;

    const auto world = worldSaveState().revision;
    const NativeSurvivorFrame actors(image, context, true);
    const auto addVisible = [&](const std::vector<ModelPreview>& requests) {
        for (const auto& request : requests) {
            if (visible.size() == previewTargets)
                break;
            if (request.world == world && previewActor(image, layout, request))
                visible.push_back({request});
        }
    };
    addVisible(requested);
    addVisible(java);

    // Keep an existing widget's timeline when another widget opens or closes.
    std::array<bool, previewTargets> used{};
    for (auto& frame : visible) {
        for (size_t slot = 0; slot < playback.size(); ++slot) {
            const auto& playing = playback[slot];
            const auto& request = frame.request;
            if (!used[slot] && playing.widget == request.widget && playing.actor == request.actor && playing.world == world) {
                used[slot] = true;
                frame.slot = slot;
                break;
            }
        }
    }
    for (auto& frame : visible) {
        const bool retained = frame.slot != previewTargets;
        if (frame.slot == previewTargets) {
            const auto free = std::find(used.begin(), used.end(), false);
            frame.slot = static_cast<size_t>(free - used.begin());
            *free = true;
        }
        // The fork's nonzero target lanes use 256 x 512 images and IDs 32 through 47.
        const uint64_t lane = frame.slot + 1;
        if (nativeUi && retained && playback[frame.slot].drew && read<uint64_t>(image + layout.colorTargets + lane * 0x28))
            queueImage(image, frame.request, lane, context);
    }
}

void recordImages(unsigned char* image, uint64_t command, void* resources, void* context,
    const PreviewLayout& layout)
{
    if (visible.empty())
        return;
    const NativeSurvivorFrame actors(image, context, true);
    const unsigned char* lastActor = nullptr;
    NativeSlice layers{};
    using Gather = void (*)(NativeSlice*, const unsigned char*, void*);
    const auto gather = reinterpret_cast<Gather>(image + layout.gather);
    using Avatar = uint64_t (*)(const NativeRect*, const NativeSlice*, const void*, int32_t, float, int64_t,
        float, uint64_t, void*);
    using Record = void (*)(uint64_t, void*, void*);
    const auto draw = reinterpret_cast<Avatar>(image + layout.frame);
    const auto record = reinterpret_cast<Record>(image + layout.record);
    const auto seconds = read<float>(image + layout.seconds);
    for (const auto& frame : visible) {
        const auto& request = frame.request;
        const auto* actor = previewActor(image, layout, request);
        if (!actor)
            continue;
        if (actor != lastActor) {
            gather(&layers, actor, context);
            lastActor = actor;
        }
        auto& playing = playback[frame.slot];
        if (!playing.animator)
            playing.animator = std::make_unique<PreviewAnimator>();
        if (playing.widget != request.widget || playing.world != request.world || playing.actor != request.actor) {
            forgetPreviewAnimationVariables(playing.animator->bytes.data());
            playing.widget = request.widget;
            playing.world = request.world;
            playing.actor = request.actor;
            playing.seeded = false;
        }
        const NativeRect rectangle{request.x, request.y, request.width, request.height};
        const int64_t motion = request.state == "walk" ? 1 :
            (request.state == "run" || request.state == "sprint") ? 2 : 0;

        // Prepare one request and consume it before the native scratch lists are reused.
        const auto priorEquipment = read<NativeSlice>(image + layout.equipment);
        const auto priorTimer = read<float>(image + layout.timer);
        const NativeSlice empty{};
        const float idleTime = (std::numeric_limits<float>::max)();
        std::memcpy(image + layout.equipment, &empty, sizeof empty);
        std::memcpy(image + layout.timer, &idleTime, sizeof idleTime);
        advancing = &playing;
        activeRequest = &request;
        const auto drawn = draw(&rectangle, &layers, actor + 2, -64 - static_cast<int32_t>(frame.slot), request.yaw, motion,
            request.animate && std::isfinite(seconds) ? std::clamp(seconds, 0.f, 0.1f) : 0.f,
            frame.slot + 1, context);
        advancing = nullptr;
        activeRequest = nullptr;
        std::memcpy(image + layout.equipment, &priorEquipment, sizeof priorEquipment);
        std::memcpy(image + layout.timer, &priorTimer, sizeof priorTimer);
        record(command, resources, context);
        playing.drew = (drawn & 0xff) != 0;
        if (&layout != &ef4Preview && playing.drew &&
            read<uint64_t>(image + layout.colorTargets + (frame.slot + 1) * 0x28)) {
            auto clip = rectangle;
            if (request.clip) {
                const auto& bounds = *request.clip;
                clip = {static_cast<float>(bounds.x), static_cast<float>(bounds.y),
                    static_cast<float>(bounds.width), static_cast<float>(bounds.height)};
            }
            presented[presentedCount++] = {rectangle, clip, static_cast<uint32_t>(frame.slot + 32)};
            presentedWorld = request.world;
        }
    }
    visible.clear();
}

void JNICALL submitJavaPreview(JNIEnv* env, jclass, jlong widget, jlong world, jlong actor, jfloat x, jfloat y,
    jfloat width, jfloat height, jfloat yaw, jboolean animate, jstring state, jobjectArray keys, jbyteArray types,
    jfloatArray numbers, jobjectArray strings) noexcept
{
    if (!modelPreviewsSupported() || widget <= 0 || !de755InPlay() || actor < 0 || (!ef4Layout() && actor != 0) ||
        !keys || !types || !numbers || !strings ||
        static_cast<uint64_t>(world) != worldSaveState().revision || !std::isfinite(x) || !std::isfinite(y) ||
        !std::isfinite(width) || !std::isfinite(height) || !std::isfinite(yaw) || width <= 0 || height <= 0)
        return;
    const jsize count = env->GetArrayLength(keys);
    if (env->GetArrayLength(types) != count || env->GetArrayLength(numbers) != count || env->GetArrayLength(strings) != count)
        return;
    try {
        ModelPreview preview;
        // Java and Lua each own their sequence of widget IDs.
        preview.widget = static_cast<uint64_t>(widget) | (uint64_t{1} << 63);
        preview.world = static_cast<uint64_t>(world);
        preview.actor = actor;
        preview.x = x;
        preview.y = y;
        preview.width = width;
        preview.height = height;
        preview.yaw = yaw;
        preview.animate = animate == JNI_TRUE;
        if (state)
            preview.state = animationVariableKey(luaString(env, state));
        std::vector<jbyte> kinds(static_cast<size_t>(count));
        std::vector<jfloat> values(static_cast<size_t>(count));
        if (count) {
            env->GetByteArrayRegion(types, 0, count, kinds.data());
            env->GetFloatArrayRegion(numbers, 0, count, values.data());
        }
        for (jsize i = 0; !env->ExceptionCheck() && i < count; ++i) {
            const auto index = static_cast<size_t>(i);
            AnimationValue value;
            switch (kinds[index]) {
            case 1: value = values[index] != 0.f; break;
            case 2: value = values[index]; break;
            case 3: {
                const auto string = static_cast<jstring>(env->GetObjectArrayElement(strings, i));
                if (string) {
                    value = luaString(env, string);
                    env->DeleteLocalRef(string);
                }
                break;
            }
            default: continue;
            }
            const auto key = static_cast<jstring>(env->GetObjectArrayElement(keys, i));
            if (key) {
                preview.variables.emplace_back(luaString(env, key), std::move(value));
                env->DeleteLocalRef(key);
            }
        }
        if (env->ExceptionCheck())
            return;
        const std::lock_guard lock(javaRequestLock);
        const auto existing = std::find_if(javaRequests.begin(), javaRequests.end(), [&](const auto& request) {
            return request.widget == preview.widget;
        });
        if (existing != javaRequests.end())
            *existing = std::move(preview);
        else if (javaRequests.size() < previewTargets)
            javaRequests.push_back(std::move(preview));
    } catch (const std::exception& error) {
        log("Java preview request failed", error.what());
    }
}
}

void publishModelPreviews(std::vector<ModelPreview> requests) noexcept
{
    requested = std::move(requests);
}

bool bindModelPreviews(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("zombie/ui/UI3DModel");
    if (!type)
        return false;
    const JNINativeMethod method{const_cast<char*>("submitPreview"),
        const_cast<char*>("(JJJFFFFFZLjava/lang/String;[Ljava/lang/String;[B[F[Ljava/lang/String;)V"),
        reinterpret_cast<void*>(submitJavaPreview)};
    const bool bound = env->RegisterNatives(type, &method, 1) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}

bool modelPreviewsSupported() noexcept
{
    return ef4Layout() || nativeUiHooksAvailable();
}

bool nativeUiHooksAvailable() noexcept
{
    return bridgeLayout() || f95Layout() || eightELayout();
}

bool drawModUi(NativeUiDraw original, void* command, void* draw, void* viewport, void* scale,
    void* target, const void* forkUi, void* context, bool retainWorld) noexcept
{
    auto* image = imageBase();
    // The other renderer call targets the offscreen world surface. Draw only once at window size.
    auto targetRva = deb8WindowTargetRva;
    if (eightELayout())
        targetRva = familyWindowTargetRva.current();
    else if (f95Layout())
        targetRva = f95WindowTargetRva;
    else if (fiveAcLayout())
        targetRva = fiveAcWindowTargetRva;
    if (target != image + targetRva)
        return true;
    constexpr size_t capacity = previewTargets + 3;
    std::array<NativeRect, capacity> clips{};
    std::array<UiCommand, capacity * 2> commands{};
    std::array<UiImage, capacity> images{};
    uint32_t count = 0;
    const auto add = [&](const NativeRect& clip, const UiImage& quad) {
        clips[count] = clip;
        commands[count * 2] = {clipCommand, 0, 0, count};
        commands[count * 2 + 1] = {imageCommand, count, 1, 0};
        images[count++] = quad;
    };
    if (retainWorld) {
        if (!viewport || !forkUi)
            return false;
        const auto size = read<NativeExtent>(viewport);
        const NativeRect window{0, 0, static_cast<float>(size.width), static_cast<float>(size.height)};
        const auto world = worldPicture(*static_cast<const UiBatch*>(forkUi), window);
        if (!world)
            return false;
        add(window, {window, world->image.source, {0, 0, 0, 1}, worldTexture});
        add(world->clip, world->image);
    }
    if (presentedCount && presentedWorld == worldSaveState().revision && de755InPlay()) {
        for (size_t i = 0; i < presentedCount; ++i) {
            const auto& portrait = presented[i];
            add(portrait.clip, {portrait.rectangle, {0, 0, 256, 512}, {1, 1, 1, 1}, portrait.texture});
        }
    }
    uint32_t uiTexture = 0;
    int uiWidth = 0;
    int uiHeight = 0;
    if (viewport && prepareVulkanModUiQuad(image, command, context, uiTexture, uiWidth, uiHeight)) {
        const auto size = read<NativeExtent>(viewport);
        const NativeRect window{0, 0, static_cast<float>(size.width), static_cast<float>(size.height)};
        NativeRect uiDest = window;
        if (forkUi) {
            if (const auto wpic = worldPicture(*static_cast<const UiBatch*>(forkUi), window))
                uiDest = wpic->image.destination;
        }
        add(uiDest, {uiDest, {0, 0, uiWidth, uiHeight}, {1, 1, 1, 1}, uiTexture});
    }
    if (count) {
        UiBatch batch{{clips.data(), count}, {commands.data(), 2 * count}, {}, {}, {images.data(), count}, {}, {}};
        original(command, draw, viewport, scale, target, &batch, context);
    }
    return true;
}
}

extern "C" __declspec(dllexport) void PzreEf4PrepareModelPreviewUi(void* context) noexcept
{
    const auto* image = pzre::imageBase();
    reinterpret_cast<void (*)(void*)>(image + pzre::beforeUiEndRva)(context);
    try {
        pzre::prepareImages(image, context, pzre::ef4Preview);
    } catch (const std::exception& error) {
        pzre::visible.clear();
        pzre::log("Preview layout failed", error.what());
    }
}

extern "C" __declspec(dllexport) void PzreEf4RecordModelPreviews(uint64_t command, void* resources,
    void* context) noexcept
{
    auto* image = pzre::imageBase();
    reinterpret_cast<void (*)(uint64_t, void*, void*)>(image + pzre::ef4Preview.record)(command, resources, context);
    try {
        pzre::recordImages(image, command, resources, context, pzre::ef4Preview);
    } catch (const std::exception& error) {
        pzre::visible.clear();
        pzre::log("Preview recording failed", error.what());
    }
}

extern "C" __declspec(dllexport) void PzreRecordModelPreviews(uint64_t command, void* resources,
    void* context) noexcept
{
    auto* image = pzre::imageBase();
    const auto& layout = pzre::previewLayout();
    pzre::presentedCount = 0;
    try {
        pzre::prepareImages(image, context, layout);
    } catch (const std::exception& error) {
        pzre::visible.clear();
        pzre::log("Preview layout failed", error.what());
    }
    reinterpret_cast<void (*)(uint64_t, void*, void*)>(image + layout.record)(command, resources, context);
    try {
        pzre::recordImages(image, command, resources, context, layout);
    } catch (const std::exception& error) {
        pzre::visible.clear();
        pzre::presentedCount = 0;
        pzre::log("Preview recording failed", error.what());
    }
}

extern "C" __declspec(dllexport) void PzreDeb8RecordModelPreviews(uint64_t command, void* resources,
    void* context) noexcept
{
    PzreRecordModelPreviews(command, resources, context);
}

extern "C" __declspec(dllexport) void PzreEf4AdvanceModelPreview(unsigned char* animator, const void* parameters,
    float seconds, void* context) noexcept
{
    const auto* image = pzre::imageBase();
    const auto& layout = pzre::previewLayout();
    if (pzre::advancing && pzre::activeRequest && animator == image + layout.animator) {
        auto& playing = *pzre::advancing;
        const auto& request = *pzre::activeRequest;
        auto* preview = playing.animator->bytes.data();
        if (!playing.seeded) {
            using Initialize = void (*)(unsigned char*, uint64_t, void*);
            reinterpret_cast<Initialize>(image + layout.initialize)(preview, pzre::read<uint64_t>(parameters), context);
            playing.seeded = true;
        }
        std::memcpy(preview, animator, pzre::animationRowsSize);
        pzre::forgetPreviewAnimationVariables(preview);
        try {
            for (const auto& [name, value] : request.variables)
                pzre::setPreviewAnimationVariable(request.world, preview, name, value, context);
            pzre::setPreviewAnimationState(preview, request.state, context);
        } catch (const std::exception& error) {
            pzre::log("Preview animation inputs failed", error.what());
        }
        animator = preview;
    }
    using Advance = void (*)(unsigned char*, const void*, float, void*);
    reinterpret_cast<Advance>(image + layout.advance)(animator, parameters, seconds, context);
}

extern "C" __declspec(dllexport) void PzreEf4PoseModelPreview(unsigned char* animator, void* context) noexcept
{
    const auto* image = pzre::imageBase();
    const auto& layout = pzre::previewLayout();
    if (pzre::advancing && pzre::advancing->seeded && animator == image + layout.animator)
        animator = pzre::advancing->animator->bytes.data();
    reinterpret_cast<void (*)(unsigned char*, void*)>(image + layout.pose)(animator, context);
}
