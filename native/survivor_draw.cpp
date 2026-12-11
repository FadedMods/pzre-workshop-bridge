#include "survivor_draw.hpp"
#include "actor_status.hpp"
#include "native_survivors.hpp"
#include "player_motion.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>

namespace pzre {
namespace {

// ef4deb575 play, player and town body submission layout.
constexpr uintptr_t finishPlayerDrawRva = 0x152710;
constexpr uintptr_t queueLocalBodyRva = 0x77c260;
constexpr uintptr_t allocateBodyPartsRva = 0x5cbc20;
constexpr uintptr_t copyBodyPartsRva = 0x166b60;
constexpr uintptr_t localBodyPartsLocation = 0x868260;
constexpr uintptr_t localOverlayPartsLocation = 0x868290;
constexpr uintptr_t gatherDressedLayersRva = 0x14e5c0;
constexpr uintptr_t gatherEquipmentModelsRva = 0x2f84d0;
constexpr uintptr_t drawOtherBodyRva = 0x2896e0;
constexpr uintptr_t drawEquipmentRva = 0x637d00;
constexpr uintptr_t drawHotbarRva = 0x5a5580;
constexpr uintptr_t drawBagRva = 0x2824f0;
constexpr uintptr_t f95CollectEquipmentRva = 0x244cd0;
constexpr uintptr_t f95AppendEquipmentRva = 0x258930;
constexpr uintptr_t townBodyQueueRva = 0x2fc01e8;
constexpr uintptr_t localPositionRva = 0xba2f6c;
constexpr uintptr_t zoomRva = 0x2c25730;
constexpr uintptr_t actorPosition = 0x165c;
constexpr uintptr_t actorDrawState = 0xef40;
constexpr int64_t bodyQueueRowSize = 0xe8;
constexpr int64_t equipmentModelLimit = 16;
constexpr size_t equipmentModelStride = 0xc;
constexpr float tilesPerNativeUnit = 1.0f / 16.0f;

struct NativeSlice {
    const void* data;
    int64_t count;
};
static_assert(sizeof(NativeSlice) == 16);

struct Position { float x, y; };
struct Viewport { int64_t width, height; };

struct DrawFrame {
    void* context = nullptr;
    float viewportSize = 0;
    float delta = 0;
    bool localPartsProtected = false;
};

struct ActorPass {
    const unsigned char* image;
    void* context;
    Position local;
    float radiusSquared;
    float delta;
};

thread_local DrawFrame staged;
std::atomic<bool> localActionHandsActive{false};
std::atomic<uint64_t> localActionHandItems{0};
std::atomic<uint64_t> submissions{0};

struct EquipmentModel {
    uint16_t definition;
    uint16_t slot;
    uint32_t item;
    uint8_t attachment;
    uint8_t reserved[3];
};
static_assert(sizeof(EquipmentModel) == equipmentModelStride && offsetof(EquipmentModel, attachment) == 8);

template<typename T>
T read(const void* address) noexcept
{
    T value;
    std::memcpy(&value, address, sizeof value);
    return value;
}

bool hasBodyParts(const unsigned char* image, int64_t previousCount) noexcept
{
    const auto queue = read<NativeSlice>(image + townBodyQueueRva);
    if (!queue.data || previousCount < 0 || previousCount >= INT64_MAX / bodyQueueRowSize ||
        queue.count != previousCount + 1)
        return false;
    const auto* row = static_cast<const unsigned char*>(queue.data) + previousCount * bodyQueueRowSize;
    const auto opaque = read<NativeSlice>(row);
    const auto overlay = read<NativeSlice>(row + sizeof(NativeSlice));
    return (opaque.data && opaque.count > 0) || (overlay.data && overlay.count > 0);
}

bool cloneBodyParts(const unsigned char* image, void* context, uintptr_t location,
    const NativeSlice& source, NativeSlice& copy) noexcept
{
    if (source.count == 0)
        return true;
    if (!source.data || source.count < 0)
        return false;
    using Allocate = void (*)(int64_t, const void*, const void*, NativeSlice*, void*);
    using Copy = void (*)(const NativeSlice*, const NativeSlice*);
    const auto allocate = reinterpret_cast<Allocate>(image + allocateBodyPartsRva);
    const auto copyParts = reinterpret_cast<Copy>(image + copyBodyPartsRva);
    allocate(source.count, static_cast<unsigned char*>(context) + 0x10, image + location, &copy, context);
    if (!copy.data || copy.count != source.count)
        return false;
    copyParts(&copy, &source);
    return true;
}

void queueLocalBody(const unsigned char* image, const NativeSlice* opaque, const NativeSlice* overlay,
    const NativeSlice* shadows, const NativeSlice* attachments, uint32_t texture,
    const void* transform, const void* pose, void* context) noexcept
{
    NativeSlice opaqueCopy{}, overlayCopy{};
    if (staged.context == context && context && networkRole() == NetworkRole::Standalone) {
        bool hasSurvivors = false;
        forEachNativeSurvivor([](unsigned char*, void* present) noexcept {
            *static_cast<bool*>(present) = true;
        }, &hasSurvivors);
        // Standalone play borrows these two scratch arrays. Reuse the stock
        // multiplayer frame copies before body_draw_other reuses the arrays.
        if (hasSurvivors && cloneBodyParts(image, context, localBodyPartsLocation, *opaque, opaqueCopy) &&
            cloneBodyParts(image, context, localOverlayPartsLocation, *overlay, overlayCopy)) {
            opaque = &opaqueCopy;
            overlay = &overlayCopy;
            staged.localPartsProtected = true;
        }
    }
    using QueueBody = void (*)(const NativeSlice*, const NativeSlice*, const NativeSlice*, const NativeSlice*,
        uint32_t, const void*, const void*, void*);
    reinterpret_cast<QueueBody>(image + queueLocalBodyRva)(opaque, overlay, shadows, attachments, texture,
        transform, pose, context);
}

void drawSurvivor(unsigned char* actor, void* payload) noexcept
{
    const auto& frame = *static_cast<const ActorPass*>(payload);
    const auto position = read<Position>(actor + actorPosition);
    const float dx = (position.x - frame.local.x) * tilesPerNativeUnit;
    const float dy = (position.y - frame.local.y) * tilesPerNativeUnit;
    if (!(dx * dx + dy * dy <= frame.radiusSquared))
        return;

    using GatherLayers = void (*)(NativeSlice*, const unsigned char*, void*);
    using GatherEquipment = int64_t (*)(const unsigned char*, void*, void*);
    using DrawBody = void (*)(unsigned char*, unsigned char*, float, const NativeSlice*, const NativeSlice*, void*);
    const auto gatherLayers = reinterpret_cast<GatherLayers>(frame.image + gatherDressedLayersRva);
    const auto gatherEquipment = reinterpret_cast<GatherEquipment>(frame.image + gatherEquipmentModelsRva);
    const auto drawBody = reinterpret_cast<DrawBody>(frame.image + drawOtherBodyRva);
    const auto before = read<NativeSlice>(frame.image + townBodyQueueRva).count;
    NativeSlice layers{};
    gatherLayers(&layers, actor, frame.context);
    alignas(8) std::array<unsigned char, equipmentModelLimit * equipmentModelStride> models{};
    const auto count = gatherEquipment(actor, models.data(), frame.context);
    const NativeSlice equipment = count > 0 && count <= equipmentModelLimit ?
        NativeSlice{models.data(), count} : NativeSlice{};
    drawBody(actor, actor + actorDrawState, frame.delta, &layers, &equipment, frame.context);
    if (hasBodyParts(frame.image, before) && submissions.fetch_add(1, std::memory_order_relaxed) == 0)
        log("Queued native survivor body with render parts");
}

void submitSurvivors(const unsigned char* image, void* context) noexcept
{
    const auto frame = std::exchange(staged, DrawFrame{});
    if (frame.context != context || !frame.localPartsProtected || networkRole() != NetworkRole::Standalone)
        return;

    // The native secondary-player pass uses the same zoom and viewport formula.
    const auto zoom = read<float>(image + zoomRva);
    const float radius = frame.viewportSize * zoom * (1.0f / 32.0f) + 4.0f;
    if (!(zoom > 0) || !std::isfinite(radius))
        return;
    ActorPass pass{image, context, read<Position>(image + localPositionRva), radius * radius, frame.delta};
    forEachNativeSurvivor(drawSurvivor, &pass);
}

int64_t collectF95Equipment(const unsigned char* actor, EquipmentModel* output, void* context) noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Collect = int64_t (*)(const unsigned char*, EquipmentModel*, void*);
    const auto count = reinterpret_cast<Collect>(image + f95CollectEquipmentRva)(actor, output, context);
    if (!localActionHandsActive.load(std::memory_order_acquire) || actor != image + f95PlayerRva ||
        count < 0 || count > equipmentModelLimit)
        return count;

    // Equipment rows use 0 for worn bags, 1 and 2 for the hands, and 3 onwards for the hotbar.
    std::array<EquipmentModel, equipmentModelLimit> models{};
    int64_t size = 0;
    for (int64_t index = 0; index < count; ++index) {
        if (output[index].attachment == 0)
            models[size++] = output[index];
    }
    using Append = void (*)(EquipmentModel*, int64_t*, uint32_t, uint8_t, void*);
    const auto append = reinterpret_cast<Append>(image + f95AppendEquipmentRva);
    const auto hands = localActionHandItems.load(std::memory_order_relaxed);
    const auto primary = static_cast<uint32_t>(hands);
    const auto secondary = static_cast<uint32_t>(hands >> 32);
    if (primary)
        append(models.data(), &size, primary, 1, context);
    if (secondary)
        append(models.data(), &size, secondary, 2, context);
    for (int64_t index = 0; index < count && size < equipmentModelLimit; ++index) {
        if (output[index].attachment >= 3)
            models[size++] = output[index];
    }
    std::copy_n(models.data(), size, output);
    return size;
}

}

void setLocalActionHandItems(uint32_t primary, uint32_t secondary) noexcept
{
    localActionHandItems.store((static_cast<uint64_t>(secondary) << 32) | primary, std::memory_order_relaxed);
    localActionHandsActive.store(true, std::memory_order_release);
}

void clearLocalActionHandItems() noexcept
{
    localActionHandsActive.store(false, std::memory_order_release);
}

void stageSurvivorDraw(const void* parameters, float delta, void* context) noexcept
{
    staged = {};
    if (!ef4Layout() || !parameters || !context || !std::isfinite(delta) || delta < 0)
        return;
    const auto viewport = read<Viewport>(parameters);
    if (viewport.width <= 0 || viewport.height <= 0 || viewport.width > INT64_MAX - viewport.height)
        return;
    staged = {context, static_cast<float>(viewport.width + viewport.height), delta, false};
}

uint64_t survivorDrawSubmissions() noexcept
{
    return submissions.load(std::memory_order_relaxed);
}

}

extern "C" __declspec(dllexport) int64_t PzreF95CollectActionEquipment(const unsigned char* actor,
    pzre::EquipmentModel* output, void* context) noexcept
{
    return pzre::collectF95Equipment(actor, output, context);
}

extern "C" __declspec(dllexport) void PzreProtectLocalSurvivorDraw(const pzre::NativeSlice* opaque,
    const pzre::NativeSlice* overlay, const pzre::NativeSlice* shadows, const pzre::NativeSlice* attachments,
    uint32_t texture, const void* transform, const void* pose, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    pzre::queueLocalBody(image, opaque, overlay, shadows, attachments, texture, transform, pose, context);
}

extern "C" __declspec(dllexport) void PzreSurvivorDrawPass(void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    pzre::submitSurvivors(image, context);
    using FinishDraw = void (*)(void*);
    reinterpret_cast<FinishDraw>(image + pzre::finishPlayerDrawRva)(context);
}

extern "C" __declspec(dllexport) void PzreEf4DrawPlayerEquipment(const unsigned char* actor, float layer,
    const void* placement, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Draw = void (*)(const unsigned char*, float, const void*, void*);
    const auto rva = pzre::ef4HidePlayerHandModels(actor) ? pzre::drawHotbarRva : pzre::drawEquipmentRva;
    reinterpret_cast<Draw>(image + rva)(actor, layer, placement, context);
}

extern "C" __declspec(dllexport) void PzreEf4DrawPlayerHandBag(const unsigned char* actor, uint16_t definition,
    uint32_t item, uint32_t hand, float layer, const void* placement, void* context) noexcept
{
    if (pzre::ef4HidePlayerHandModels(actor))
        return;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Draw = void (*)(const unsigned char*, uint16_t, uint32_t, uint32_t, float, const void*, void*);
    reinterpret_cast<Draw>(image + pzre::drawBagRva)(actor, definition, item, hand, layer, placement, context);
}
