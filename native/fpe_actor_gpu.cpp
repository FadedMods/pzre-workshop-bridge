#include "fpe_actor_gpu.hpp"
#include "fpe_actor_channel.hpp"
#include "fpe_actor_gpu_shaders.hpp"
#include "fork_perspective.hpp"
#include "older_gpu.hpp"
#include "runtime.hpp"

#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

namespace pzre {
namespace {
// ef4deb575 zombie_draw_list and TownFrame data used by the 0x781ce0 recorder.
constexpr uintptr_t bindlessPipelineLayoutRva = 0x2ebf458;
constexpr uintptr_t bindlessSetRva = 0x2ebf490;
constexpr uintptr_t gpuAllocationsRva = 0x2ebf508;
constexpr uintptr_t skinVertexBankRva = 0x2fc1978;
constexpr uintptr_t skinIndexBankRva = 0x2fc1988;
constexpr uintptr_t inverseBonesRva = 0x2fc1998;
constexpr uintptr_t poseBankRva = 0x2fc19a8;
constexpr uintptr_t nativeMeshRangesRva = 0x2fc19d0;
constexpr uintptr_t boneCountRva = 0x2fc19e0;
constexpr uintptr_t skinBasisRva = 0x2fc19e4;
constexpr uintptr_t skinMaterialsRva = 0x2fc1a18;
constexpr uintptr_t dressedLightsRva = 0x2fc1a88;
constexpr uintptr_t skipVisionRva = 0x2fc1aa8;
constexpr uintptr_t layerBankRva = 0x2fc1ae0;
constexpr uintptr_t layerCountRva = 0x2fc1af0;
constexpr uintptr_t coneEnabledRva = 0xbb2e18;
constexpr uintptr_t coneTargetRva = 0x2fbf3b0;
constexpr uintptr_t coneTextureRva = 0x2fbf3c0;
constexpr uintptr_t shadowImageRva = 0x2fc0fc8;
constexpr uintptr_t shadowTextureRva = 0x2fc0fd8;
constexpr uintptr_t bodyLightRva = 0x2fc0100;
constexpr uintptr_t townViewRva = 0x2fc02d8;
constexpr uintptr_t townLightRva = 0x2fc0440;
constexpr uintptr_t townConeRva = 0x2fc04c8;
constexpr uintptr_t samplerRva = 0x2fbf2d8;
constexpr uintptr_t prepareLightRva = 0x781a60;
constexpr uintptr_t renderConeRva = 0x7806e0;
constexpr uintptr_t reapLayerStoreRva = 0x76b0f0;
constexpr uintptr_t townWeatherRva = 0x2fc04e0;
constexpr uintptr_t skyTargetsRva = 0x2fc1528;
constexpr uintptr_t currentSkyTargetRva = 0x2fc1578;
constexpr uintptr_t skyPipelineRva = 0x2fbf530;
constexpr uintptr_t recordSkyRva = 0x7682c0;

constexpr size_t maxActors = 131072;
constexpr size_t maxDrawLayers = 1000000;
constexpr size_t maxRanges = 8192;
constexpr size_t maxLights = 128;
constexpr size_t maxWorldLightCells = 2000000;
constexpr size_t maxFrameBytes = 64ull << 20;
constexpr size_t retainedFrames = 3;
constexpr size_t storageAlignment = 16;
constexpr auto bothStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
using Vec4 = std::array<float, 4>;

struct ListOffsets {
    uintptr_t instances;
    uintptr_t layers;
    uintptr_t ranges;
};

constexpr ListOffsets dressedLists{0x2fc1a58, 0x2fc1a68, 0x2fc1a78};
constexpr ListOffsets zombieLists{0x2fc1a98, 0x2fc1ab0, 0x2fc1ac0};

template<typename T>
struct Slice {
    const T* data = nullptr;
    int64_t count = 0;
};

using DeviceSlice = ForkPerspectiveDeviceSlice;

struct GpuAllocation {
    uintptr_t previous;
    uintptr_t next;
    std::array<uintptr_t, 3> allocation;
    VkBuffer buffer;
    uintptr_t hostBase;
    VkDeviceAddress deviceBase;
    uint64_t capacity;
};
static_assert(offsetof(GpuAllocation, buffer) == 0x28);
static_assert(offsetof(GpuAllocation, deviceBase) == 0x38);

struct SkinInstance {
    Vec4 positionAlpha;
    std::array<float, 2> direction;
    uint32_t poseA;
    uint32_t poseB;
    float poseLerp;
    uint32_t flags;
    uint64_t reserved;
};
static_assert(sizeof(SkinInstance) == 0x30);
static_assert(offsetof(SkinInstance, flags) == 0x24);

struct SkinLayer {
    uint32_t actor;
    uint32_t firstMaterial;
    uint32_t materialCount;
    uint32_t reserved;
};
static_assert(sizeof(SkinLayer) == 0x10);

struct Range {
    uint32_t first;
    uint32_t count;
};
static_assert(sizeof(Range) == 0x8);

using NativeLight = std::array<float, 34>;
using PackedLight = std::array<Vec4, 11>;

struct NativeLightGrid {
    Slice<uint32_t> flags;
    Slice<std::array<uint32_t, 4>> colors;
    uint64_t revision;
    std::array<int32_t, 3> origin;
    int32_t levels;
    int32_t side;
    int32_t outsideColor;
};
static_assert(offsetof(NativeLightGrid, origin) == 0x28);
static_assert(sizeof(NativeLightGrid) == 0x40);

struct NativeLightBanks {
    Slice<uint32_t> flags;
    DeviceSlice flagStorage;
    Slice<std::array<uint32_t, 4>> colors;
    DeviceSlice colorStorage;
};
static_assert(offsetof(NativeLightBanks, colorStorage) == 0x30);

struct NativeView {
    float zoom;
    float xOffset;
    float yOffset;
    std::array<float, 3> focus;
};
static_assert(offsetof(NativeView, focus) == 0xc);

struct SkinParams {
    std::array<Vec4, 3> basis;
    VkDeviceAddress vertices;
    VkDeviceAddress instances;
    VkDeviceAddress poses;
    VkDeviceAddress inverseBones;
    VkDeviceAddress materials;
    std::array<float, 8> isoView;
    uint32_t bones;
    uint32_t sampler;
    VkDeviceAddress lightColors;
    std::array<int32_t, 6> lightBounds;
    uint32_t shadowTexture;
    uint32_t visibilityTexture;
    uint32_t visibility;
    std::array<uint32_t, 16> fixedMaterials;
    uint32_t padding;
    VkDeviceAddress lights;
    uint64_t reserved;
};
static_assert(offsetof(SkinParams, lightColors) == 0x80);
static_assert(offsetof(SkinParams, lights) == 0xf0);
static_assert(sizeof(SkinParams) == 0x100);

struct DrawParams {
    VkDeviceAddress scene;
    VkDeviceAddress layers;
};
static_assert(sizeof(DrawParams) == 0x10);

// Direct and indirect fields in the installed town_body shader's 0x150-byte settings block.
struct HeldParams {
    VkDeviceAddress vertices;
    std::array<float, 8> isoView;
    std::array<uint32_t, 2> unusedBeforeBase;
    uint32_t texture;
    uint32_t sampler;
    std::array<uint32_t, 6> unusedBeforeOverlay;
    uint32_t overlay;
    uint32_t overlaySampler;
    std::array<uint32_t, 29> unusedBeforeMask;
    uint32_t overlayMask;
    std::array<uint64_t, 4> unusedBeforeLights;
    VkDeviceAddress lights;
    std::array<uint64_t, 7> unusedBeforeInstances;
    VkDeviceAddress instances;
    uint32_t indirect;
    std::array<uint32_t, 5> unused;
};
static_assert(offsetof(HeldParams, texture) == 0x30 && offsetof(HeldParams, overlay) == 0x50);
static_assert(offsetof(HeldParams, overlayMask) == 0xcc && offsetof(HeldParams, lights) == 0xf0);
static_assert(offsetof(HeldParams, instances) == 0x130 && offsetof(HeldParams, indirect) == 0x138);
static_assert(sizeof(HeldParams) == 0x150);

struct HeldInstance {
    VkDeviceAddress vertices;
    VkDeviceAddress indices;
    VkDeviceAddress lights;
    uint32_t texture;
    uint32_t padding;
};
static_assert(sizeof(HeldInstance) == 0x20);

struct SkyBlend {
    uint32_t current;
    uint32_t previous;
    float factor;
};
static_assert(sizeof(SkyBlend) == 12);

struct VehicleParams {
    VkDeviceAddress vertices;
    VkDeviceAddress instances;
    std::array<float, 8> isoView;
    uint32_t sampler;
    SkyBlend sky;
    VkDeviceAddress materialMask;
    uint64_t padding;
};
static_assert(offsetof(VehicleParams, sampler) == 0x30);
static_assert(offsetof(VehicleParams, sky) == 0x34);
static_assert(offsetof(VehicleParams, materialMask) == 0x40 && sizeof(VehicleParams) == 0x50);

struct VehiclePacket {
    VkDeviceAddress settings;
    uint32_t instance;
    uint32_t padding;
};
static_assert(sizeof(VehiclePacket) == 0x10);

struct NativeSkyFrame {
    std::array<unsigned char, 0x160> params;
    uint8_t redraw;
    float blend;
};
static_assert(offsetof(NativeSkyFrame, redraw) == 0x160 && offsetof(NativeSkyFrame, blend) == 0x164);

struct NativeSkyTarget {
    uint64_t image;
    uint64_t allocation;
    uint32_t descriptor;
    uint32_t padding;
    uint64_t width;
    uint64_t height;
};
static_assert(offsetof(NativeSkyTarget, descriptor) == 0x10 && sizeof(NativeSkyTarget) == 0x28);

struct PushData {
    VkDeviceAddress reserved;
    VkDeviceAddress draw;
    VkDeviceAddress drawMirror;
    VkDeviceAddress camera;
};
static_assert(offsetof(PushData, camera) == 0x18);
static_assert(sizeof(PushData) == 0x20);

struct NativeLists {
    Slice<SkinInstance> instances;
    Slice<SkinLayer> layers;
    Slice<Range> ranges;
};

struct TownConeVertex { std::array<uint32_t, 12> words; };
static_assert(sizeof(TownConeVertex) == 0x30);

struct alignas(16) TownConeParams {
    uint64_t vertices;
    std::array<float, 8> view;
    std::array<unsigned char, 0x128> unused;
};
static_assert(sizeof(TownConeParams) == 0x150);

struct IndexStorage {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
};

struct StageDraw {
    Range indices;
    Range layers;
    size_t group;
};

struct Draw {
    VkDeviceAddress params = 0;
    Range indices{};
    uint32_t instances = 0;
    size_t group = 0;
};

struct SkinPass {
    VkDeviceAddress camera = 0;
    VkDeviceAddress shadow = 0;
    uint32_t instances = 0;
    std::vector<Draw> main;
    std::vector<Draw> mask;
};

template<typename T>
T read(const void* address) noexcept
{
    T result{};
    std::memcpy(&result, address, sizeof result);
    return result;
}

template<typename T>
bool validSlice(Slice<T> slice, size_t maximum) noexcept
{
    return slice.count >= 0 && static_cast<uint64_t>(slice.count) <= maximum &&
        (!slice.count || readable(slice.data, static_cast<size_t>(slice.count) * sizeof(T)));
}

template<size_t Size>
bool finite(const std::array<float, Size>& values) noexcept
{
    return std::all_of(values.begin(), values.end(), [](float value) { return std::isfinite(value); });
}

constexpr size_t alignStorage(size_t bytes) noexcept
{
    return (bytes + storageAlignment - 1) & ~(storageAlignment - 1);
}

IndexStorage nativeIndices(const unsigned char* image, DeviceSlice indices) noexcept
{
    if (!indices.address || indices.count <= 0 || indices.count > 6000000)
        return {};
    const auto bytes = static_cast<uint64_t>(indices.count) * sizeof(uint32_t);
    auto current = read<uintptr_t>(image + gpuAllocationsRva);
    for (size_t i = 0; current && i < 4096; ++i) {
        const auto* memory = reinterpret_cast<const void*>(current);
        if (!readable(memory, sizeof(GpuAllocation)))
            break;
        const auto node = read<GpuAllocation>(memory);
        if (node.deviceBase && indices.address >= node.deviceBase) {
            const uint64_t offset = indices.address - node.deviceBase;
            if (offset < node.capacity) {
                if (bytes > node.capacity - offset || offset % sizeof(uint32_t))
                    return {};
                return {node.buffer, offset};
            }
        }
        current = node.next;
    }
    return {};
}

PackedLight packLight(const NativeLight& light) noexcept
{
    PackedLight result{};
    result[0] = {light[0], light[1], light[2], light[33]};
    for (size_t index = 0; index < 5; ++index) {
        const size_t direction = 3 + index * 3;
        const size_t color = 18 + index * 3;
        result[index + 1] = {light[direction], light[direction + 1], light[direction + 2], 0.0f};
        result[index + 6] = {light[color], light[color + 1], light[color + 2], 0.0f};
    }
    return result;
}

float terrainHeight(const ForkPerspectiveActorTerrain& terrain, const Vec4& position) noexcept
{
    if (position[2] < 0.0f)
        return 0;
    const float col = position[0] - static_cast<float>(terrain.x);
    const float row = position[1] - static_cast<float>(terrain.y);
    const float edge = static_cast<float>(terrain.side - 1);
    if (col < 0 || row < 0 || col >= edge || row >= edge)
        return 0;
    const int left = static_cast<int>(col);
    const int top = static_cast<int>(row);
    const auto start = static_cast<size_t>(top * terrain.side + left);
    const auto bottom = start + static_cast<size_t>(terrain.side);
    const float dx = col - static_cast<float>(left);
    const float dy = row - static_cast<float>(top);
    const float topHeight = terrain.heights[start] + dx * (terrain.heights[start + 1] - terrain.heights[start]);
    const float bottomHeight = terrain.heights[bottom] + dx * (terrain.heights[bottom + 1] - terrain.heights[bottom]);
    return topHeight + dy * (bottomHeight - topHeight);
}

bool isoView(const unsigned char* image, const ForkPerspectiveTarget& target, std::array<float, 8>& result) noexcept
{
    const auto native = read<NativeView>(image + townViewRva);
    if (!std::isfinite(native.zoom) || !std::isfinite(native.xOffset) || !std::isfinite(native.yOffset) ||
        !finite(native.focus) || target.width == 0 || target.height == 0)
        return false;
    const auto width = static_cast<float>(target.width);
    const auto height = static_cast<float>(target.height);
    const auto zoom = std::max(native.zoom, 0.05f) * 0.5f;
    const auto& focus = native.focus;
    const float pixelX = (focus[0] - focus[1]) * 32.0f;
    const float pixelY = (focus[0] + focus[1]) * 16.0f - focus[2] * 96.0f;
    result = {pixelX, pixelY, width, height, zoom, 1'000'000.0f, focus[0], focus[1]};
    return finite(result);
}

bool readCommonParams(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame,
    SkinParams& params, DeviceSlice& poses, DeviceSlice& indices, std::array<PackedLight, maxLights>& lights,
    size_t& lightCount)
{
    const auto* image = frame.nativeImage;
    params.basis = read<std::array<Vec4, 3>>(image + skinBasisRva);
    params.vertices = read<VkDeviceAddress>(image + skinVertexBankRva);
    poses = read<DeviceSlice>(image + poseBankRva);
    params.poses = poses.address;
    params.inverseBones = read<VkDeviceAddress>(image + inverseBonesRva);
    params.materials = read<VkDeviceAddress>(image + layerBankRva);
    params.bones = read<uint32_t>(image + boneCountRva);
    params.sampler = read<uint32_t>(image + samplerRva);
    params.shadowTexture = read<uint32_t>(image + shadowTextureRva);
    params.visibilityTexture = read<uint32_t>(image + coneTextureRva);
    params.fixedMaterials = read<decltype(params.fixedMaterials)>(image + skinMaterialsRva);
    indices = read<DeviceSlice>(image + skinIndexBankRva);
    if (!params.vertices || !params.poses || !params.inverseBones || !params.materials || !params.bones ||
        params.bones > 512 || poses.count <= 0 || params.sampler >= 1024 ||
        !std::all_of(params.basis.begin(), params.basis.end(), [](const Vec4& vector) { return finite(vector); }) ||
        !isoView(image, target, params.isoView))
        return false;

    const auto grid = read<NativeLightGrid>(image + townLightRva);
    if (!validSlice(grid.flags, maxWorldLightCells) || !validSlice(grid.colors, maxWorldLightCells) ||
        grid.flags.count != grid.colors.count || grid.side < 0 || grid.levels < 0 ||
        grid.side > 4096 || grid.levels > 128 ||
        (grid.colors.count && static_cast<int64_t>(grid.side) * grid.side * grid.levels > grid.colors.count))
        return false;
    using PrepareWorldLight = const NativeLightBanks* (*)(const NativeLightGrid*, uint64_t, void*);
    const auto prepareLight = reinterpret_cast<PrepareWorldLight>(image + prepareLightRva);
    const auto* bank = prepareLight(&grid, target.signalValue & 1u, frame.nativeTown);
    if (!readable(bank, sizeof(NativeLightBanks)) || !bank->colorStorage.address)
        return false;
    params.lightColors = bank->colorStorage.address;
    params.lightBounds = {grid.origin[0], grid.origin[1], grid.origin[2],
        grid.colors.count ? grid.levels : 0, grid.side, grid.outsideColor};

    const auto stagedLights = read<Slice<NativeLight>>(image + dressedLightsRva);
    if (!validSlice(stagedLights, maxLights))
        return false;
    if (stagedLights.count == 0) {
        const auto fallback = read<NativeLight>(image + bodyLightRva);
        if (!finite(fallback))
            return false;
        lights[0] = packLight(fallback);
        lightCount = 1;
    } else {
        lightCount = static_cast<size_t>(stagedLights.count);
        for (size_t i = 0; i < lightCount; ++i) {
            const auto& light = stagedLights.data[i];
            if (!finite(light))
                return false;
            lights[i] = packLight(light);
        }
    }
    return true;
}

struct StagePass {
    NativeLists lists{};
    std::vector<StageDraw> main;
    std::vector<StageDraw> mask;
    bool shadow = false;

    size_t bytes() const noexcept
    {
        if (!lists.instances.count)
            return 0;
        return sizeof(SkinParams) + sizeof(DrawParams) * (main.size() + mask.size()) +
            alignStorage(static_cast<size_t>(lists.instances.count) * sizeof(SkinInstance)) +
            alignStorage(static_cast<size_t>(lists.layers.count) * sizeof(SkinLayer)) +
            (static_cast<size_t>(lists.instances.count) + 5) * sizeof(Vec4);
    }
};

bool stagePass(const unsigned char* image, ListOffsets offsets, uint32_t expected,
    Slice<Range> modelRanges, DeviceSlice indexBank, DeviceSlice poses, uint32_t bones, StagePass& pass)
{
    pass.lists = {read<Slice<SkinInstance>>(image + offsets.instances),
        read<Slice<SkinLayer>>(image + offsets.layers), read<Slice<Range>>(image + offsets.ranges)};
    const auto& instances = pass.lists.instances;
    const auto& layers = pass.lists.layers;
    const auto& ranges = pass.lists.ranges;
    if (!validSlice(instances, maxActors) || !validSlice(layers, maxDrawLayers) ||
        !validSlice(ranges, maxRanges) || static_cast<uint64_t>(instances.count) != expected ||
        !layers.count || !ranges.count)
        return false;

    const auto materialCount = read<int64_t>(image + layerCountRva);
    const auto frameCount = static_cast<uint64_t>(poses.count) / (static_cast<uint64_t>(bones) * 3);
    if (materialCount < 0 || !frameCount)
        return false;

    for (int64_t i = 0; i < instances.count; ++i) {
        const auto& row = instances.data[i];
        if (!finite(row.positionAlpha) || !finite(row.direction) || !std::isfinite(row.poseLerp) ||
            row.poseA >= frameCount || row.poseB >= frameCount)
            return false;
    }
    for (int64_t i = 0; i < layers.count; ++i) {
        const auto& row = layers.data[i];
        if (row.actor >= static_cast<uint64_t>(instances.count) ||
            (row.materialCount && static_cast<uint64_t>(row.firstMaterial) + row.materialCount >
                static_cast<uint64_t>(materialCount)))
            return false;
    }

    pass.main.reserve(static_cast<size_t>(ranges.count));
    for (int64_t i = 0; i < ranges.count; ++i) {
        const auto layerRange = ranges.data[i];
        if (!layerRange.count)
            continue;
        if (i >= modelRanges.count)
            continue; // The native recorder omits groups without a registered mesh.
        const auto indexRange = modelRanges.data[i];
        if (!indexRange.count)
            continue;
        const auto layerEnd = static_cast<uint64_t>(layerRange.first) + layerRange.count;
        if (layerEnd > static_cast<uint64_t>(layers.count) || indexRange.count % 3 ||
            static_cast<uint64_t>(indexRange.first) + indexRange.count > static_cast<uint64_t>(indexBank.count))
            return false;
        const auto group = static_cast<size_t>(i);
        pass.main.push_back({indexRange, layerRange, group});
        for (uint64_t entry = layerRange.first; entry < layerEnd; ++entry) {
            if (!(instances.data[layers.data[entry].actor].flags & 10u))
                continue;
            if (pass.mask.size() >= maxDrawLayers)
                return false;
            pass.mask.push_back({indexRange, {static_cast<uint32_t>(entry), 1}, group});
        }
    }
    return !pass.main.empty();
}

bool prepareCone(const ForkPerspectiveFrame& frame, SkinParams& params, uint32_t textureCount) noexcept
{
    const auto* image = frame.nativeImage;
    if (!read<uint8_t>(image + coneEnabledRva) || read<uint8_t>(image + skipVisionRva) ||
        !read<uint64_t>(image + coneTargetRva))
        return true;
    const auto vertices = read<Slice<TownConeVertex>>(image + townConeRva);
    if (!validSlice(vertices, maxDrawLayers) || vertices.count % 3)
        return false;
    if (!vertices.count)
        return true;
    if (!frame.nativeResources || !params.visibilityTexture || params.visibilityTexture >= textureCount)
        return false;

    // The original visibility fragment lookup uses unchanged iso-space varyings.
    // Render the original cone mesh in that same coordinate space before the FPE pass.
    TownConeParams native{};
    native.view = params.isoView;
    using RecordCone = uint64_t (*)(uint32_t, const TownConeParams*, const Slice<TownConeVertex>*, const void*, void*);
    const auto recordCone = reinterpret_cast<RecordCone>(image + renderConeRva);
    if (!(recordCone(frame.nativeCommand, &native, &vertices, frame.nativeResources, frame.nativeTown) & 1u))
        return false;
    params.visibility = 1;
    return true;
}

#define SKIN_DEVICE_FUNCTIONS(F) \
    F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(AllocateMemory) F(FreeMemory) \
    F(BindBufferMemory) F(MapMemory) F(UnmapMemory) F(CreateShaderModule) F(DestroyShaderModule) \
    F(CreateGraphicsPipelines) F(DestroyPipeline) F(DeviceWaitIdle) F(CmdBindPipeline) F(CmdBindDescriptorSets) \
    F(CmdPushConstants) F(CmdBindIndexBuffer) F(CmdDrawIndexed) F(CmdDraw)

struct DeviceApi {
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory{};
    PFN_vkGetBufferDeviceAddress bufferAddress = nullptr;

#define SKIN_DECLARE(name) PFN_vk##name name = nullptr;
    SKIN_DEVICE_FUNCTIONS(SKIN_DECLARE)
#undef SKIN_DECLARE

    bool bind(const ForkPerspectiveTarget& target) noexcept
    {
        const auto module = GetModuleHandleW(L"vulkan-1.dll");
        if (!module || !target.instance || !target.physicalDevice || !target.device)
            return false;
        const auto instance = reinterpret_cast<VkInstance>(target.instance);
        const auto physical = reinterpret_cast<VkPhysicalDevice>(target.physicalDevice);
        const auto logical = reinterpret_cast<VkDevice>(target.device);
        const auto getInstance = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(module, "vkGetInstanceProcAddr"));
        if (!getInstance)
            return false;
        const auto getDevice = reinterpret_cast<PFN_vkGetDeviceProcAddr>(getInstance(instance, "vkGetDeviceProcAddr"));
        const auto getMemory = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(
            getInstance(instance, "vkGetPhysicalDeviceMemoryProperties"));
        if (!getDevice || !getMemory)
            return false;

#define SKIN_BIND(name) name = reinterpret_cast<PFN_vk##name>(getDevice(logical, "vk" #name)); if (!name) return false;
        SKIN_DEVICE_FUNCTIONS(SKIN_BIND)
#undef SKIN_BIND
        bufferAddress = reinterpret_cast<PFN_vkGetBufferDeviceAddress>(getDevice(logical, "vkGetBufferDeviceAddress"));
        if (!bufferAddress)
            bufferAddress = reinterpret_cast<PFN_vkGetBufferDeviceAddress>(getDevice(logical, "vkGetBufferDeviceAddressKHR"));
        if (!bufferAddress)
            return false;
        getMemory(physical, &memory);
        device = logical;
        return true;
    }
};
#undef SKIN_DEVICE_FUNCTIONS

struct GeometryBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceAddress address = 0;
    unsigned char* mapped = nullptr;
    size_t capacity = 0;

    void release(const DeviceApi& api) noexcept
    {
        if (mapped)
            api.UnmapMemory(api.device, memory);
        if (buffer)
            api.DestroyBuffer(api.device, buffer, nullptr);
        if (memory)
            api.FreeMemory(api.device, memory, nullptr);
        *this = {};
    }

    bool reserve(const DeviceApi& api, size_t bytes) noexcept
    {
        if (capacity >= bytes)
            return true;
        release(api);
        size_t rounded = 0x10000;
        while (rounded < bytes && rounded < maxFrameBytes)
            rounded *= 2;
        if (rounded < bytes)
            return false;

        VkBufferCreateInfo create{};
        create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        create.size = rounded;
        create.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (api.CreateBuffer(api.device, &create, nullptr, &buffer) != VK_SUCCESS)
            return false;

        VkMemoryRequirements requirements{};
        api.GetBufferMemoryRequirements(api.device, buffer, &requirements);
        constexpr VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for (uint32_t i = 0; i < api.memory.memoryTypeCount; ++i) {
            if (!(requirements.memoryTypeBits & (1u << i)) ||
                (api.memory.memoryTypes[i].propertyFlags & wanted) != wanted)
                continue;
            VkMemoryAllocateFlagsInfo addressFlag{};
            addressFlag.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
            addressFlag.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
            VkMemoryAllocateInfo allocation{};
            allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            allocation.pNext = &addressFlag;
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = i;
            if (api.AllocateMemory(api.device, &allocation, nullptr, &memory) == VK_SUCCESS)
                break;
        }
        void* host = nullptr;
        if (!memory || api.BindBufferMemory(api.device, buffer, memory, 0) != VK_SUCCESS ||
            api.MapMemory(api.device, memory, 0, VK_WHOLE_SIZE, 0, &host) != VK_SUCCESS) {
            release(api);
            return false;
        }
        mapped = static_cast<unsigned char*>(host);
        VkBufferDeviceAddressInfo bda{};
        bda.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        bda.buffer = buffer;
        address = api.bufferAddress(api.device, &bda);
        if (!address || address % storageAlignment) {
            release(api);
            return false;
        }
        capacity = rounded;
        return true;
    }
};

struct FrameWriter {
    GeometryBuffer& buffer;
    size_t used = 0;

    VkDeviceAddress copy(const void* source, size_t bytes) noexcept
    {
        const size_t padded = alignStorage(bytes);
        if (!bytes || padded > buffer.capacity - used)
            return 0;
        const auto address = buffer.address + used;
        std::memcpy(buffer.mapped + used, source, bytes);
        used += padded;
        return address;
    }
};

struct GpuFrame {
    GeometryBuffer storage;
    IndexStorage skinIndices;
    IndexStorage vehicleIndices;
    VkDeviceAddress vehicleCamera = 0;
    VkDeviceAddress vehicleSettings = 0;
    struct VehicleDraw {
        VkDeviceAddress packet;
        Range indices;
    };
    std::vector<VehicleDraw> vehicles;
    VkDeviceAddress heldCamera = 0;
    struct HeldDraw {
        VkDeviceAddress settings;
        uint32_t indexCount;
        uint32_t instance;
        float depth;
        float opacity;
    };
    std::vector<HeldDraw> heldOpaque;
    std::vector<HeldDraw> heldBlended;
    VkDescriptorSet textures = VK_NULL_HANDLE;
    uint64_t lastUse = 0;
    uint64_t assigned = 0;
    std::array<SkinPass, 2> passes;
};

void writeCameraHeader(std::vector<Vec4>& view, const ForkPerspectiveFrame& frame) noexcept
{
    for (size_t column = 0; column < 4; ++column)
        std::copy_n(frame.viewProjection.data() + column * 4, 4, view[column].begin());
    view[4] = {frame.camera[16], frame.camera[17], frame.camera[18], 2.85f};
}

bool writePass(FrameWriter& writer, const StagePass& stage, SkinParams params,
    const ForkPerspectiveFrame& frame, const ForkPerspectiveActorTerrain& terrain, SkinPass& pass)
{
    if (!stage.lists.instances.count)
        return true;
    const auto count = static_cast<size_t>(stage.lists.instances.count);
    std::vector<Vec4> view(count + 5);
    writeCameraHeader(view, frame);
    for (size_t i = 0; i < count; ++i) {
        const auto height = terrainHeight(terrain, stage.lists.instances.data[i].positionAlpha);
        if (!std::isfinite(height))
            return false;
        view[i + 5][0] = height;
    }

    pass.camera = writer.copy(view.data(), view.size() * sizeof(Vec4));
    params.instances = writer.copy(stage.lists.instances.data, count * sizeof(SkinInstance));
    const auto layers = writer.copy(stage.lists.layers.data, static_cast<size_t>(stage.lists.layers.count) * sizeof(SkinLayer));
    const auto settings = writer.copy(&params, sizeof params);
    if (!pass.camera || !params.instances || !layers || !settings)
        return false;
    pass.shadow = stage.shadow ? settings : 0;
    pass.instances = static_cast<uint32_t>(count);
    auto writeDraws = [&](const std::vector<StageDraw>& source, std::vector<Draw>& destination) {
        destination.reserve(source.size());
        for (const auto& draw : source) {
            const DrawParams arguments{settings, layers + static_cast<uint64_t>(draw.layers.first) * sizeof(SkinLayer)};
            const auto address = writer.copy(&arguments, sizeof arguments);
            if (!address)
                return false;
            destination.push_back({address, draw.indices, draw.layers.count, draw.group});
        }
        return true;
    };
    return writeDraws(stage.main, pass.main) && writeDraws(stage.mask, pass.mask);
}

size_t heldBytes(const std::vector<ForkPerspectiveHeldModel>& models) noexcept
{
    if (models.empty())
        return 0;
    size_t bytes = (models.size() + 5) * sizeof(Vec4) +
        models.size() * (sizeof(HeldParams) + sizeof(HeldInstance) + sizeof(PackedLight));
    for (const auto& model : models) {
        bytes += alignStorage(model.vertices.size() * sizeof(ForkPerspectiveHeldVertex)) +
            alignStorage(model.indices.size() * sizeof(uint32_t));
    }
    return bytes;
}

float heldDepth(const ForkPerspectiveFrame& frame, const std::array<float, 3>& position, float relief) noexcept
{
    const float x = position[0] - frame.camera[16];
    const float y = position[2] * 2.85f + relief - frame.camera[17];
    const float z = position[1] - frame.camera[18];
    const auto& matrix = frame.viewProjection;
    const float clipZ = matrix[2] * x + matrix[6] * y + matrix[10] * z + matrix[14];
    const float clipW = matrix[3] * x + matrix[7] * y + matrix[11] * z + matrix[15];
    return clipW > 0.f ? clipZ / clipW : -1.f;
}

bool heldOverlay(const ForkPerspectiveHeldModel& model) noexcept
{
    return model.overlayAlpha > 0.f && model.overlayTexture && model.overlayMask;
}

bool writeHeld(FrameWriter& writer, const std::vector<ForkPerspectiveHeldModel>& models,
    const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame, const ForkPerspectiveActorTerrain& terrain,
    GpuFrame& slot)
{
    slot.heldOpaque.clear();
    slot.heldBlended.clear();
    if (models.empty())
        return true;

    HeldParams common{};
    common.sampler = read<uint32_t>(frame.nativeImage + samplerRva);
    common.overlaySampler = common.sampler;
    common.indirect = 1;
    if (common.sampler >= 1024 || !isoView(frame.nativeImage, target, common.isoView))
        return false;

    std::vector<Vec4> view(models.size() + 5);
    std::vector<HeldInstance> instances;
    instances.reserve(models.size());
    writeCameraHeader(view, frame);
    for (size_t i = 0; i < models.size(); ++i) {
        const auto& model = models[i];
        const auto& origin = model.anchoredDepth ? model.depthAnchor : model.center;
        const float relief = terrainHeight(terrain, {origin[0], origin[1], origin[2], 0.f});
        if (!std::isfinite(relief))
            return false;

        view[i + 5][0] = relief;
        if (model.anchoredDepth) {
            const float depth = heldDepth(frame, model.depthAnchor, relief);
            if (std::isfinite(depth) && depth >= 0.f && depth <= 1.f) {
                // Keep the fork's one-percent surface slope around the anchor.
                view[i + 5][1] = depth;
                view[i + 5][2] = .99f;
            }
        }

        auto light = packLight(model.lighting);
        light[5][3] = std::max(model.opacity, 0.f);
        light[6][3] = model.tinted ? 1.f : 0.f;
        light[7][3] = heldOverlay(model) ? model.overlayAlpha : 0.f;
        const auto lightAddress = writer.copy(&light, sizeof light);
        const auto vertices = model.nativeVertices ? model.nativeVertices :
            writer.copy(model.vertices.data(), model.vertices.size() * sizeof(ForkPerspectiveHeldVertex));
        const auto indices = model.nativeIndices ? model.nativeIndices :
            writer.copy(model.indices.data(), model.indices.size() * sizeof(uint32_t));
        if (!vertices || !indices || !lightAddress)
            return false;
        instances.push_back({vertices, indices, lightAddress, model.texture, 0});
    }

    common.instances = writer.copy(instances.data(), instances.size() * sizeof(HeldInstance));
    slot.heldCamera = writer.copy(view.data(), view.size() * sizeof(Vec4));
    if (!common.instances || !slot.heldCamera)
        return false;

    for (size_t i = 0; i < models.size(); ++i) {
        const auto& model = models[i];
        auto params = common;
        params.vertices = instances[i].vertices;
        params.texture = model.texture;
        params.lights = instances[i].lights;
        params.overlay = model.overlayTexture;
        params.overlayMask = model.overlayMask;
        const auto settings = writer.copy(&params, sizeof params);
        if (!settings)
            return false;
        GpuFrame::HeldDraw draw{settings, model.indexCount, static_cast<uint32_t>(i), 0.f, model.opacity};
        if (model.opacity > 0.f && model.opacity < 1.f) {
            const auto& camera = view[i + 5];
            draw.depth = camera[2] > 0.f ? camera[1] : heldDepth(frame, model.center, camera[0]);
            if (!std::isfinite(draw.depth))
                return false;
            slot.heldBlended.push_back(draw);
        } else {
            slot.heldOpaque.push_back(draw);
        }
    }
    std::stable_sort(slot.heldBlended.begin(), slot.heldBlended.end(),
        [](const auto& a, const auto& b) { return a.depth > b.depth; });
    return true;
}

size_t vehicleBytes(const ForkPerspectiveVehicleBatch& batch) noexcept
{
    if (batch.draws.empty())
        return 0;
    return sizeof(VehicleParams) + (batch.draws.size() + 5) * sizeof(Vec4) +
        batch.draws.size() * (sizeof(ForkPerspectiveVehicleInstance) + sizeof(VehiclePacket));
}

bool writeVehicles(FrameWriter& writer, const ForkPerspectiveVehicleBatch& batch, const ForkPerspectiveTarget& target,
    const ForkPerspectiveFrame& frame, const ForkPerspectiveActorTerrain& terrain, GpuFrame& slot)
{
    slot.vehicles.clear();
    if (batch.draws.empty())
        return true;

    const auto* image = frame.nativeImage;
    slot.vehicleIndices = nativeIndices(image, batch.indices);
    VehicleParams params{};
    params.vertices = batch.vertices.address;
    params.materialMask = batch.materialMask;
    params.sampler = read<uint32_t>(image + samplerRva);
    if (!slot.vehicleIndices.buffer || params.sampler >= 1024 || !isoView(image, target, params.isoView))
        return false;

    const auto count = batch.draws.size();
    std::vector<Vec4> view(count + 5);
    writeCameraHeader(view, frame);
    // The fork advances this bank by its 0x140-byte instance stride.
    static_assert(sizeof(ForkPerspectiveVehicleInstance) % storageAlignment == 0);
    for (size_t i = 0; i < count; ++i) {
        const auto& instance = batch.draws[i].instance;
        const auto& matrix = instance.transform;
        const float height = terrainHeight(terrain, {matrix[0][3], matrix[1][3], matrix[2][3], 0.f});
        if (!std::isfinite(height))
            return false;
        view[i + 5][0] = height;
        const auto address = writer.copy(&instance, sizeof instance);
        if (!address)
            return false;
        if (i == 0)
            params.instances = address;
    }

    slot.vehicleCamera = writer.copy(view.data(), view.size() * sizeof(Vec4));
    slot.vehicleSettings = writer.copy(&params, sizeof params);
    if (!slot.vehicleCamera || !slot.vehicleSettings)
        return false;

    slot.vehicles.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const auto& row = batch.draws[i];
        const VehiclePacket packet{slot.vehicleSettings, static_cast<uint32_t>(i), 0};
        const auto address = writer.copy(&packet, sizeof packet);
        if (!address)
            return false;
        slot.vehicles.push_back({address, {row.firstIndex, row.indexCount}});
    }
    return true;
}

void writeVehicleSky(const ForkPerspectiveFrame& frame, uint32_t textureCount, GpuFrame& slot) noexcept
{
    auto* image = frame.nativeImage;
    const auto targets = read<std::array<NativeSkyTarget, 2>>(image + skyTargetsRva);
    const auto weather = read<NativeSkyFrame>(image + townWeatherRva);
    if (!std::isfinite(weather.blend) || !read<uint32_t>(image + skyPipelineRva) ||
        !std::all_of(targets.begin(), targets.end(), [&](const auto& target) {
            return target.image && target.descriptor && target.descriptor < textureCount;
        }) || read<uint64_t>(image + currentSkyTargetRva) >= targets.size())
        return;

    // The native sky pass refreshes the reflection texture before the town pass.
    if (weather.redraw) {
        using RecordSky = void (*)(uint32_t, const NativeSkyFrame*, const void*, void*);
        reinterpret_cast<RecordSky>(image + recordSkyRva)(frame.nativeCommand, &weather,
            frame.nativeResources, frame.nativeTown);
    }
    const auto active = read<uint64_t>(image + currentSkyTargetRva);
    if (active >= targets.size())
        return;

    const SkyBlend sky{targets[active].descriptor, targets[1u - active].descriptor,
        std::clamp(weather.blend, 0.0f, 1.0f)};
    const auto offset = static_cast<size_t>(slot.vehicleSettings - slot.storage.address) + offsetof(VehicleParams, sky);
    std::memcpy(slot.storage.mapped + offset, &sky, sizeof sky);
}

enum class PipelineKind : size_t {
    Color, PrepassedColor, Cutout, FlaggedColor, Shadow, Vehicle,
    HeldOpaque, HeldOpaqueNoDepth, HeldBlend, HeldBlendDepth, Count
};

VkShaderModule createShader(const DeviceApi& api, const std::vector<uint32_t>& words) noexcept
{
    if (words.empty())
        return VK_NULL_HANDLE;
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    // These start from the game's own shader files, and this path bypasses the game's Vulkan entry points.
    std::vector<uint32_t> adapted;
    try {
        adapted = olderGpuShader(words.data(), words.size());
    }
    catch (const std::bad_alloc&) {
        return VK_NULL_HANDLE;
    }
    const auto& code = adapted.empty() ? words : adapted;
    info.codeSize = code.size() * sizeof(uint32_t);
    info.pCode = code.data();
    VkShaderModule shader = VK_NULL_HANDLE;
    return api.CreateShaderModule(api.device, &info, nullptr, &shader) == VK_SUCCESS ? shader : VK_NULL_HANDLE;
}

VkPipeline createPipeline(const DeviceApi& api, VkPipelineLayout layout, VkFormat color, VkFormat depth,
    VkShaderModule vertex, VkShaderModule fragment, PipelineKind kind, const char* vertexEntry,
    const char* fragmentEntry) noexcept
{
    const bool shadow = kind == PipelineKind::Shadow;
    const bool cutout = kind == PipelineKind::Cutout;
    const bool vehicle = kind == PipelineKind::Vehicle;
    const bool held = kind >= PipelineKind::HeldOpaque;
    const bool heldBlend = kind == PipelineKind::HeldBlend || kind == PipelineKind::HeldBlendDepth;

    VkPipelineShaderStageCreateInfo shaders[2]{};
    shaders[0].sType = shaders[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaders[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shaders[0].module = vertex;
    shaders[0].pName = vertexEntry;
    shaders[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    shaders[1].module = fragment;
    shaders[1].pName = fragmentEntry;
    const VkBool32 enabled = VK_TRUE;
    const VkSpecializationMapEntry entry{cutout ? 5u : 2u, 0, sizeof(enabled)};
    const VkSpecializationInfo specialization{1, &entry, sizeof(enabled), &enabled};
    if (cutout || kind == PipelineKind::FlaggedColor)
        shaders[0].pSpecializationInfo = &specialization;
    if (kind == PipelineKind::FlaggedColor)
        shaders[1].pSpecializationInfo = &specialization;

    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = heldBlend ? VK_CULL_MODE_BACK_BIT :
        shadow || vehicle || held ? VK_CULL_MODE_NONE : VK_CULL_MODE_FRONT_BIT;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo samples{};
    samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthState{};
    depthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthState.depthTestEnable = VK_TRUE;
    depthState.depthWriteEnable = cutout || vehicle || kind == PipelineKind::Color ||
        kind == PipelineKind::HeldOpaque || kind == PipelineKind::HeldBlendDepth;
    depthState.depthCompareOp = shadow || kind == PipelineKind::PrepassedColor ?
        VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_LESS;

    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = held ? heldBlend : !cutout;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    if (!cutout)
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo colors{};
    colors.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colors.attachmentCount = 1;
    colors.pAttachments = &blend;

    constexpr VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &color;
    rendering.depthAttachmentFormat = depth;

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = shaders;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depthState;
    info.pColorBlendState = &colors;
    info.pDynamicState = &dynamic;
    info.layout = layout;
    info.basePipelineIndex = -1;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (api.CreateGraphicsPipelines(api.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) == VK_SUCCESS)
        return pipeline;
    if (pipeline)
        api.DestroyPipeline(api.device, pipeline, nullptr);
    return VK_NULL_HANDLE;
}

std::filesystem::path shaderDirectory()
{
    std::wstring filename(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, filename.data(), static_cast<DWORD>(filename.size()));
    if (!size || size >= filename.size())
        return {};
    filename.resize(size);
    return std::filesystem::path(filename).parent_path() / L"spv";
}
}

struct ForkPerspectiveActorGpuRenderer::State {
    DeviceApi api;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    uint32_t color = 0;
    uint32_t depth = 0;
    std::array<VkPipeline, static_cast<size_t>(PipelineKind::Vehicle)> skinPipelines{};
    VkPipeline vehiclePipeline = VK_NULL_HANDLE;
    std::array<VkPipeline, static_cast<size_t>(PipelineKind::Count) -
        static_cast<size_t>(PipelineKind::HeldOpaque)> heldPipelines{};
    std::array<GpuFrame, retainedFrames> frames{};
    GpuFrame* staged = nullptr;
    uint64_t completed = 0;
    bool triedSkins = false;
    bool triedVehicles = false;
    bool triedHeld = false;

    VkPipeline pipeline(PipelineKind kind) const noexcept
    {
        if (kind >= PipelineKind::HeldOpaque)
            return heldPipelines[static_cast<size_t>(kind) - static_cast<size_t>(PipelineKind::HeldOpaque)];
        return kind == PipelineKind::Vehicle ? vehiclePipeline : skinPipelines[static_cast<size_t>(kind)];
    }

    bool bind(const ForkPerspectiveTarget& target, VkPipelineLayout nativeLayout) noexcept
    {
        if (api.device)
            return layout == nativeLayout && color == target.colorFormat && depth == target.depthFormat &&
                api.device == reinterpret_cast<VkDevice>(target.device);
        if (!api.bind(target))
            return false;
        layout = nativeLayout;
        color = target.colorFormat;
        depth = target.depthFormat;
        return true;
    }

    bool initializeSkins()
    {
        if (triedSkins)
            return skinPipelines.front() != VK_NULL_HANDLE;
        triedSkins = true;
        const auto dir = shaderDirectory();
        if (dir.empty())
            return false;
        const std::array words{
            actorShaders::withPerspective(actorShaders::readModule(dir, actorShaders::vertexFile), actorShaders::bodyProjection),
            actorShaders::readModule(dir, actorShaders::fragmentFile), actorShaders::readModule(dir, actorShaders::depthFile),
            actorShaders::withPerspective(actorShaders::readModule(dir, actorShaders::shadowVertexFile), actorShaders::shadowProjection),
            actorShaders::readModule(dir, actorShaders::shadowFragmentFile)
        };
        if (std::any_of(words.begin(), words.end(), [](const auto& module) { return module.empty(); }))
            return false;

        std::array<VkShaderModule, words.size()> shaders{};
        for (size_t i = 0; i < shaders.size(); ++i)
            shaders[i] = createShader(api, words[i]);
        bool initialized = false;
        if (std::all_of(shaders.begin(), shaders.end(), [](auto shader) { return shader != VK_NULL_HANDLE; })) {
            auto make = [&](PipelineKind kind, VkShaderModule vertex, VkShaderModule fragment,
                const char* vs, const char* fs) {
                skinPipelines[static_cast<size_t>(kind)] = createPipeline(api, layout,
                    static_cast<VkFormat>(color), static_cast<VkFormat>(depth), vertex, fragment, kind, vs, fs);
            };
            make(PipelineKind::Color, shaders[0], shaders[1], "zombie_vs", "zombie_fs");
            make(PipelineKind::PrepassedColor, shaders[0], shaders[1], "zombie_vs", "zombie_fs");
            make(PipelineKind::Cutout, shaders[0], shaders[2], "zombie_vs", "zombie_depth_fs");
            make(PipelineKind::FlaggedColor, shaders[0], shaders[1], "zombie_vs", "zombie_fs");
            make(PipelineKind::Shadow, shaders[3], shaders[4], "zombie_shadow_vs", "zombie_shadow_fs");
            initialized = std::all_of(skinPipelines.begin(), skinPipelines.end(),
                [](auto pipeline) { return pipeline != VK_NULL_HANDLE; });
        }
        for (auto shader : shaders) {
            if (shader)
                api.DestroyShaderModule(api.device, shader, nullptr);
        }
        if (!initialized)
            releaseSkinPipelines();
        return initialized;
    }

    bool initializeVehicles()
    {
        if (triedVehicles)
            return vehiclePipeline != VK_NULL_HANDLE;
        triedVehicles = true;
        const auto dir = shaderDirectory();
        if (dir.empty())
            return false;
        const auto vertexWords = actorShaders::withPerspective(
            actorShaders::readModule(dir, actorShaders::vehicleVertexFile), actorShaders::vehicleProjection);
        const auto fragmentWords = actorShaders::readModule(dir, actorShaders::vehicleFragmentFile);
        const auto vertex = createShader(api, vertexWords);
        const auto fragment = createShader(api, fragmentWords);
        if (vertex && fragment)
            vehiclePipeline = createPipeline(api, layout, static_cast<VkFormat>(color), static_cast<VkFormat>(depth),
                vertex, fragment, PipelineKind::Vehicle, "vehicle_vs", "vehicle_fs");
        if (fragment)
            api.DestroyShaderModule(api.device, fragment, nullptr);
        if (vertex)
            api.DestroyShaderModule(api.device, vertex, nullptr);
        return vehiclePipeline != VK_NULL_HANDLE;
    }

    bool initializeHeld()
    {
        if (triedHeld)
            return heldPipelines.front() != VK_NULL_HANDLE;
        triedHeld = true;
        const auto dir = shaderDirectory();
        if (dir.empty())
            return false;

        const auto vertexWords = actorShaders::withPerspective(
            actorShaders::readModule(dir, actorShaders::heldVertexFile), actorShaders::heldProjection);
        const auto fragmentWords = actorShaders::readModule(dir, actorShaders::heldFragmentFile);
        const auto vertex = createShader(api, vertexWords);
        const auto fragment = createShader(api, fragmentWords);
        if (vertex && fragment) {
            for (size_t i = 0; i < heldPipelines.size(); ++i) {
                const auto kind = static_cast<PipelineKind>(static_cast<size_t>(PipelineKind::HeldOpaque) + i);
                heldPipelines[i] = createPipeline(api, layout, static_cast<VkFormat>(color), static_cast<VkFormat>(depth),
                    vertex, fragment, kind, "town_body_vs", "town_body_fs");
            }
        }
        if (fragment)
            api.DestroyShaderModule(api.device, fragment, nullptr);
        if (vertex)
            api.DestroyShaderModule(api.device, vertex, nullptr);
        const bool ready = std::all_of(heldPipelines.begin(), heldPipelines.end(),
            [](auto item) { return item != VK_NULL_HANDLE; });
        if (!ready)
            releaseHeldPipelines();
        return ready;
    }

    void releaseHeldPipelines() noexcept
    {
        for (auto& pipeline : heldPipelines) {
            if (pipeline)
                api.DestroyPipeline(api.device, std::exchange(pipeline, VK_NULL_HANDLE), nullptr);
        }
    }

    void releaseSkinPipelines() noexcept
    {
        for (auto& pipeline : skinPipelines) {
            if (pipeline)
                api.DestroyPipeline(api.device, std::exchange(pipeline, VK_NULL_HANDLE), nullptr);
        }
    }
};

ForkPerspectiveActorGpuRenderer::ForkPerspectiveActorGpuRenderer() noexcept = default;
ForkPerspectiveActorGpuRenderer::~ForkPerspectiveActorGpuRenderer() = default;

bool ForkPerspectiveActorGpuRenderer::prepare(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame,
    const ForkPerspectiveActorTerrain& terrain, ForkPerspectiveActorFrame& actors) noexcept
{
    discard();
    const bool hasSkins = actors.dressedBodyDraws || actors.zombieDraws;
    const bool hasVehicles = !actors.vehicles.draws.empty();
    const bool hasHeld = !actors.heldAndWorldModels.empty();
    if (!actors.nativeGpuGroups)
        return !hasSkins && !hasVehicles && !hasHeld;
    if (!hasSkins && !hasVehicles && !hasHeld)
        return false;

    const auto* image = frame.nativeImage;
    if (!ef4Layout() || !image || image != reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) ||
        !frame.nativeTown || !frame.nativeResources || !target.signalValue || target.completedValue >= target.signalValue ||
        !terrain.heights || terrain.side < 2 || terrain.side > 4096 ||
        static_cast<size_t>(terrain.side) * terrain.side > terrain.count || !finite(frame.viewProjection))
        return false;

    const auto layout = read<VkPipelineLayout>(image + bindlessPipelineLayoutRva);
    const auto textures = read<VkDescriptorSet>(image + bindlessSetRva);
    if (!layout || !textures || actors.textures.binding != 0 || !actors.textures.count ||
        actors.textures.descriptorSet != reinterpret_cast<uintptr_t>(textures))
        return false;

    try {
        if (!state)
            state = std::make_unique<State>();
        if (!state->bind(target, layout) || (hasSkins && !state->initializeSkins()) ||
            (hasVehicles && !state->initializeVehicles()) || (hasHeld && !state->initializeHeld()))
            return false;
        state->completed = std::max(state->completed, target.completedValue);
        auto available = std::find_if(state->frames.begin(), state->frames.end(),
            [&](const auto& slot) { return slot.lastUse <= state->completed; });
        if (available == state->frames.end())
            return false;

        IndexStorage skinIndices;
        SkinParams params{};
        std::array<PackedLight, maxLights> lights{};
        size_t lightCount = 0;
        std::array<StagePass, 2> stages{};
        if (hasSkins) {
            using ReapLayers = void (*)(void*);
            reinterpret_cast<ReapLayers>(image + reapLayerStoreRva)(frame.nativeTown);

            DeviceSlice poses{}, indexBank{};
            if (!readCommonParams(target, frame, params, poses, indexBank, lights, lightCount))
                return false;
            skinIndices = nativeIndices(image, indexBank);
            const auto modelRanges = read<Slice<Range>>(image + nativeMeshRangesRva);
            if (!skinIndices.buffer || !validSlice(modelRanges, maxRanges))
                return false;

            stages[0].shadow = actors.zombieDraws && read<uint64_t>(image + shadowImageRva);
            if ((stages[0].shadow && params.shadowTexture >= actors.textures.count) ||
                (actors.zombieDraws && !stagePass(image, zombieLists, actors.zombieDraws, modelRanges, indexBank,
                    poses, params.bones, stages[0])) ||
                (actors.dressedBodyDraws && !stagePass(image, dressedLists, actors.dressedBodyDraws, modelRanges,
                    indexBank, poses, params.bones, stages[1])))
                return false;
        }

        const auto lightsBytes = lightCount * sizeof(PackedLight);
        const auto bytes = alignStorage(lightsBytes) + stages[0].bytes() + stages[1].bytes() +
            vehicleBytes(actors.vehicles) + heldBytes(actors.heldAndWorldModels);
        auto& slot = *available;
        if (bytes > maxFrameBytes || !slot.storage.reserve(state->api, bytes))
            return false;
        FrameWriter writer{slot.storage};
        if (!writeVehicles(writer, actors.vehicles, target, frame, terrain, slot) ||
            !writeHeld(writer, actors.heldAndWorldModels, target, frame, terrain, slot))
            return false;
        if (hasSkins) {
            if (!prepareCone(frame, params, actors.textures.count))
                return false;
            params.lights = writer.copy(lights.data(), lightsBytes);
            if (!params.lights)
                return false;
        }

        for (size_t i = 0; i < stages.size(); ++i) {
            auto& pass = slot.passes[i];
            pass.camera = 0;
            pass.shadow = 0;
            pass.instances = 0;
            pass.main.clear();
            pass.mask.clear();
            if (!writePass(writer, stages[i], params, frame, terrain, pass))
                return false;
        }
        if (hasVehicles)
            writeVehicleSky(frame, actors.textures.count, slot);
        slot.skinIndices = skinIndices;
        slot.textures = textures;
        slot.assigned = target.signalValue;
        state->staged = &slot;
        actors.geometryGroups |= actors.nativeGpuGroups;
        return true;
    } catch (...) {
        return false;
    }
}

bool ForkPerspectiveActorGpuRenderer::hasDraws() const noexcept
{
    return state && state->staged;
}

void ForkPerspectiveActorGpuRenderer::record(const ForkPerspectiveTarget& target) noexcept
{
    if (!hasDraws() || !target.commandBuffer || target.signalValue != state->staged->assigned ||
        state->api.device != reinterpret_cast<VkDevice>(target.device))
        return;
    auto& slot = *std::exchange(state->staged, nullptr);
    const auto& api = state->api;
    const auto command = reinterpret_cast<VkCommandBuffer>(target.commandBuffer);
    const auto layout = state->layout;
    api.CmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &slot.textures, 0, nullptr);
    VkPipeline bound = VK_NULL_HANDLE;
    auto bind = [&](PipelineKind kind) {
        const auto wanted = state->pipeline(kind);
        if (wanted != bound) {
            api.CmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, wanted);
            bound = wanted;
        }
    };
    auto push = [&](VkDeviceAddress data, VkDeviceAddress camera) {
        const PushData constants{0, data, data, camera};
        api.CmdPushConstants(command, layout, bothStages, 0, sizeof(constants), &constants);
    };
    const auto drawHeld = [&](const GpuFrame::HeldDraw& draw, PipelineKind kind) {
        bind(kind);
        push(draw.settings, slot.heldCamera);
        api.CmdDraw(command, draw.indexCount, 1, 0, draw.instance);
    };
    for (const auto& draw : slot.heldOpaque) {
        const auto kind = draw.opacity >= 1.f ? PipelineKind::HeldBlendDepth :
            draw.opacity < 0.f ? PipelineKind::HeldOpaqueNoDepth : PipelineKind::HeldOpaque;
        drawHeld(draw, kind);
    }
    if (!slot.vehicles.empty()) {
        bind(PipelineKind::Vehicle);
        api.CmdBindIndexBuffer(command, slot.vehicleIndices.buffer, slot.vehicleIndices.offset, VK_INDEX_TYPE_UINT32);
        for (const auto& vehicle : slot.vehicles) {
            push(vehicle.packet, slot.vehicleCamera);
            api.CmdDrawIndexed(command, vehicle.indices.count, 1, vehicle.indices.first, 0, 0);
        }
    }
    if (slot.skinIndices.buffer)
        api.CmdBindIndexBuffer(command, slot.skinIndices.buffer, slot.skinIndices.offset, VK_INDEX_TYPE_UINT32);
    for (const auto& pass : slot.passes) {
        if (pass.shadow) {
            bind(PipelineKind::Shadow);
            push(pass.shadow, pass.camera);
            api.CmdDraw(command, 6, pass.instances, 0, 0);
        }
        auto draw = [&](const Draw& item, PipelineKind kind) {
            bind(kind);
            push(item.params, pass.camera);
            api.CmdDrawIndexed(command, item.indices.count, item.instances, item.indices.first, 0, 0);
        };
        for (const auto& item : pass.mask)
            draw(item, PipelineKind::FlaggedColor);
        // The first two mesh groups use the native alpha cutout prepass.
        for (const auto& item : pass.main) {
            if (item.group < 2)
                draw(item, PipelineKind::Cutout);
        }
        for (const auto& item : pass.main)
            draw(item, item.group < 2 ? PipelineKind::PrepassedColor : PipelineKind::Color);
    }
    for (const auto& draw : slot.heldBlended)
        drawHeld(draw, PipelineKind::HeldBlend);
    slot.lastUse = target.signalValue;
}

void ForkPerspectiveActorGpuRenderer::discard() noexcept
{
    if (state)
        state->staged = nullptr;
}

void ForkPerspectiveActorGpuRenderer::release() noexcept
{
    if (!state)
        return;
    if (state->api.device) {
        if (std::any_of(state->frames.begin(), state->frames.end(),
                [&](const auto& slot) { return slot.lastUse > state->completed; }))
            state->api.DeviceWaitIdle(state->api.device);
        for (auto& slot : state->frames)
            slot.storage.release(state->api);
        state->releaseSkinPipelines();
        state->releaseHeldPipelines();
        if (state->vehiclePipeline)
            state->api.DestroyPipeline(state->api.device, state->vehiclePipeline, nullptr);
    }
    state.reset();
}
}
