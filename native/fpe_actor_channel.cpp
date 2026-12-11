#include "fpe_actor_channel.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

namespace pzre {
namespace {
// The recorder copies the submitted TownFrame at 0x781fd1 before building its Vulkan passes.
constexpr uintptr_t localBodyRva = 0x2fc00e0;
constexpr uintptr_t otherBodiesRva = 0x2fc01e8;
constexpr uintptr_t heldModelsRva = 0x2fc0210;
constexpr uintptr_t vehiclesRva = 0x2fc0238;
constexpr uintptr_t townRecordRva = 0x781ce0;
// Texture registration at 0x55b000 writes sampled-image descriptors into this bank.
constexpr uintptr_t textureSetRva = 0x2ebf490;
constexpr uintptr_t textureBindingRva = 0x2ebf4a0;
constexpr uintptr_t textureCountRva = 0x2ec5588;
constexpr uint32_t maxTextureDescriptors = 0x1000;
constexpr uintptr_t heldGpuHeapsRva = 0x2fc10e0;
constexpr uint32_t heldGpuHeapBytes = 0x400000;
constexpr uintptr_t vehicleVertexBankRva = 0x2fc1138;
constexpr uintptr_t vehicleIndexBankRva = 0x2fc1148;
constexpr uintptr_t vehicleMaterialMaskRva = 0x2fc1158;
constexpr uintptr_t dressedInstancesRva = 0x2fc1a58;
constexpr uintptr_t dressedLayersRva = 0x2fc1a68;
constexpr uintptr_t dressedRangesRva = 0x2fc1a78;
constexpr uintptr_t zombieInstancesRva = 0x2fc1a98;
constexpr uintptr_t zombieLayersRva = 0x2fc1ab0;
constexpr uintptr_t zombieRangesRva = 0x2fc1ac0;
constexpr size_t maxRows = 8192;
constexpr size_t maxGeometryVertices = 2'000'000;
constexpr size_t maxGeometryIndices = 6'000'000;

template<typename T>
struct Slice {
    const T* data;
    int64_t size;
};
static_assert(sizeof(Slice<unsigned char>) == 0x10);

using Vec3 = std::array<float, 3>;
using Uv = std::array<float, 2>;
using Lighting = std::array<float, 34>;

struct Body {
    Slice<Vec3> positions;
    Slice<Vec3> normals;
    Lighting lighting;
    std::array<unsigned char, 0x38> shadow;
};
static_assert(offsetof(Body, lighting) == 0x20);
static_assert(offsetof(Body, shadow) == 0xa8);
static_assert(sizeof(Body) == 0xe0);

struct LocalBody {
    Body body;
    Slice<Uv> uv;
    Slice<uint32_t> indices;
    uint32_t texture;
    uint8_t gpuDressed;
};
static_assert(offsetof(LocalBody, uv) == 0xe0);
static_assert(offsetof(LocalBody, texture) == 0x100);
static_assert(offsetof(LocalBody, gpuDressed) == 0x104);
static_assert(sizeof(LocalBody) == 0x108);

struct OtherBody {
    Body body;
    uint8_t gpuDressed;
};
static_assert(offsetof(OtherBody, gpuDressed) == 0xe0);
static_assert(sizeof(OtherBody) == 0xe8);

// The ef4deb575 writer copies the 0x140-byte GPU instance from each 0x150-byte town row.
static_assert(offsetof(ForkPerspectiveVehicleInstance, textures) == 0x50);
static_assert(sizeof(ForkPerspectiveVehicleInstance) == 0x140);
static_assert(offsetof(ForkPerspectiveVehicleDraw, firstIndex) == 0x140);
static_assert(sizeof(ForkPerspectiveVehicleDraw) == 0x150);

struct GpuHeldHeap {
    const unsigned char* hostBase;
    uint64_t deviceBase;
    std::array<uint64_t, 5> freeList;
};
static_assert(sizeof(GpuHeldHeap) == 0x38);

static_assert(offsetof(ForkPerspectiveHeldVertex, tint) == 0x28);
static_assert(sizeof(ForkPerspectiveHeldVertex) == 0x30);

// Same live WorldModel copied by town_add_held at 0x779e20, including optional GPU-only meshes.
struct WorldModel {
    uint64_t state[2];
    Slice<Vec3> positions;
    Slice<Vec3> normals;
    Slice<Uv> uv;
    Slice<uint32_t> indices;
    uint32_t texture;
    Lighting lighting;
    Vec3 depthAnchor;
    int32_t anchoredDepth;
    float opacity;
    Slice<Vec3> tint;
    float overlayAlpha;
    uint32_t overlayTexture;
    uint32_t overlayMask;
    std::array<int32_t, 5> gpuMesh;
};
static_assert(offsetof(WorldModel, positions) == 0x10);
static_assert(offsetof(WorldModel, indices) == 0x40);
static_assert(offsetof(WorldModel, texture) == 0x50);
static_assert(offsetof(WorldModel, depthAnchor) == 0xdc);
static_assert(offsetof(WorldModel, tint) == 0xf0);
static_assert(offsetof(WorldModel, gpuMesh) == 0x10c);
static_assert(sizeof(WorldModel) == 0x120);

constexpr uint32_t bit(ForkPerspectiveActorGroup group) noexcept
{
    return static_cast<uint32_t>(group);
}

template<typename T>
T read(const void* memory) noexcept
{
    T value{};
    std::memcpy(&value, memory, sizeof value);
    return value;
}

template<typename T>
bool readableSlice(Slice<T> slice, size_t stride, size_t maxSize) noexcept
{
    if (slice.size < 0 || static_cast<uint64_t>(slice.size) > maxSize)
        return false;
    return slice.size == 0 || (slice.data && readable(slice.data, static_cast<size_t>(slice.size) * stride));
}

bool pinnedRecorder(const unsigned char* image) noexcept
{
    if (!ef4Layout() || !image || image != reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)))
        return false;
    static const bool known = [image] {
        constexpr unsigned char code[] = {
            0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0xb8,
            0x98, 0x28, 0x00, 0x00
        };
        return readable(image + townRecordRva, sizeof code) && std::memcmp(image + townRecordRva, code, sizeof code) == 0;
    }();
    return known;
}

template<size_t Count>
bool finite(const std::array<float, Count>& values) noexcept
{
    return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v); });
}

ForkPerspectiveActorTextureBank textureBank(const unsigned char* image) noexcept
{
    const auto set = read<uintptr_t>(image + textureSetRva);
    const auto binding = read<uint32_t>(image + textureBindingRva);
    const auto count = read<uint32_t>(image + textureCountRva);
    return set && count && count <= maxTextureDescriptors ? ForkPerspectiveActorTextureBank{set, binding, count} :
        ForkPerspectiveActorTextureBank{};
}

bool validTexture(const ForkPerspectiveActorTextureBank& textures, uint32_t texture) noexcept
{
    return textures.descriptorSet && texture > 0 && texture < textures.count;
}

bool copyBody(const Body& body, const LocalBody& shared, size_t vertexBudget, size_t indexBudget,
    ForkPerspectiveActorMesh& mesh)
{
    if (body.positions.size <= 0 || body.positions.size != shared.uv.size ||
        shared.indices.size <= 0 || shared.indices.size % 3 != 0 ||
        !readableSlice(body.positions, sizeof(Vec3), vertexBudget) ||
        !readableSlice(body.normals, sizeof(Vec3), maxGeometryVertices) ||
        !readableSlice(shared.uv, sizeof(Uv), maxGeometryVertices) ||
        !readableSlice(shared.indices, sizeof(uint32_t), indexBudget) ||
        !finite(body.lighting)) {
        return false;
    }

    for (int64_t i = 0; i < shared.indices.size; ++i) {
        if (shared.indices.data[i] >= static_cast<uint64_t>(body.positions.size))
            return false;
    }

    mesh.vertices.reserve(static_cast<size_t>(body.positions.size));
    for (int64_t i = 0; i < body.positions.size; ++i) {
        ForkPerspectiveActorVertex vertex{body.positions.data[i], {0.0f, 0.0f, 1.0f}, shared.uv.data[i]};
        if (i < body.normals.size)
            vertex.normal = body.normals.data[i];
        if (!finite(vertex.position) || !finite(vertex.normal) || !finite(vertex.uv))
            return false;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.assign(shared.indices.data, shared.indices.data + shared.indices.size);
    mesh.texture = shared.texture;
    mesh.lighting = body.lighting;
    return true;
}

void captureBodies(const unsigned char* image, ForkPerspectiveActorFrame& frame)
{
    const auto local = read<LocalBody>(image + localBodyRva);
    const auto others = read<Slice<OtherBody>>(image + otherBodiesRva);
    const auto localGroup = bit(ForkPerspectiveActorGroup::LocalPlayer);
    const auto otherGroup = bit(ForkPerspectiveActorGroup::OtherBodies);
    size_t remainingVertices = maxGeometryVertices;
    size_t remainingIndices = maxGeometryIndices;
    const auto capture = [&](const Body& body, ForkPerspectiveActorGroup group) {
        ForkPerspectiveActorMesh mesh;
        if (!copyBody(body, local, remainingVertices, remainingIndices, mesh)) {
            frame.unresolvedGroups |= bit(group);
            return;
        }
        if (!validTexture(frame.textures, mesh.texture))
            frame.unresolvedGroups |= bit(group);
        remainingVertices -= mesh.vertices.size();
        remainingIndices -= mesh.indices.size();
        frame.bodyMeshes.emplace_back(std::move(mesh));
    };

    if (local.body.positions.size < 0 ||
        static_cast<uint64_t>(local.body.positions.size) > maxGeometryVertices) {
        frame.unresolvedGroups |= localGroup;
    } else {
        frame.localBodyParts = static_cast<uint32_t>(local.body.positions.size);
        if (frame.localBodyParts > 0 || local.gpuDressed)
            frame.visibleGroups |= localGroup;
        // Successful GPU dressing suppresses the common-body texture draw.
        if (local.gpuDressed)
            frame.nativeGpuGroups |= localGroup;
        else if (frame.localBodyParts > 0)
            capture(local.body, ForkPerspectiveActorGroup::LocalPlayer);
    }

    if (!readableSlice(others, sizeof(OtherBody), maxRows)) {
        frame.unresolvedGroups |= otherGroup;
    } else {
        frame.otherBodyDraws = static_cast<uint32_t>(others.size);
        for (int64_t i = 0; i < others.size; ++i) {
            const auto row = read<OtherBody>(others.data + i);
            if (row.body.positions.size == 0 && !row.gpuDressed)
                continue;
            frame.visibleGroups |= otherGroup;
            // The recorder borrows the local body's vertex count, UV and index buffer.
            if (row.gpuDressed) {
                frame.nativeGpuGroups |= otherGroup;
                continue;
            }
            if (row.body.positions.size != local.body.positions.size) {
                frame.unresolvedGroups |= otherGroup;
                continue;
            }
            capture(row.body, ForkPerspectiveActorGroup::OtherBodies);
        }
    }
    frame.geometryGroups |= frame.visibleGroups & ~(frame.unresolvedGroups | frame.nativeGpuGroups) & (localGroup | otherGroup);
}

struct MeshBounds {
    Vec3 low{(std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)(),
        (std::numeric_limits<float>::max)()};
    Vec3 high{(std::numeric_limits<float>::lowest)(), (std::numeric_limits<float>::lowest)(),
        (std::numeric_limits<float>::lowest)()};

    void include(const Vec3& point) noexcept
    {
        for (size_t axis = 0; axis < point.size(); ++axis) {
            low[axis] = std::min(low[axis], point[axis]);
            high[axis] = std::max(high[axis], point[axis]);
        }
    }

    Vec3 center() const noexcept
    {
        return {low[0] * .5f + high[0] * .5f, low[1] * .5f + high[1] * .5f, low[2] * .5f + high[2] * .5f};
    }
};

bool copyCpuWorldGeometry(const WorldModel& row, size_t vertexBudget, size_t indexBudget, ForkPerspectiveHeldModel& mesh)
{
    if (row.positions.size <= 0 || row.indices.size <= 0 || row.indices.size % 3 != 0 ||
        row.uv.size < row.positions.size || !readableSlice(row.positions, sizeof(Vec3), vertexBudget) ||
        !readableSlice(row.uv, sizeof(Uv), maxGeometryVertices) || !readableSlice(row.normals, sizeof(Vec3), maxGeometryVertices) ||
        !readableSlice(row.indices, sizeof(uint32_t), indexBudget) ||
        !readableSlice(row.tint, sizeof(Vec3), maxGeometryVertices)) {
        return false;
    }

    for (int64_t i = 0; i < row.indices.size; ++i) {
        if (row.indices.data[i] >= static_cast<uint64_t>(row.positions.size))
            return false;
    }

    MeshBounds bounds;
    mesh.vertices.reserve(static_cast<size_t>(row.positions.size));
    for (int64_t i = 0; i < row.positions.size; ++i) {
        const auto& position = row.positions.data[i];
        const auto& uv = row.uv.data[i];
        const Vec3 normal = i < row.normals.size ? row.normals.data[i] : Vec3{0.0f, 0.0f, 1.0f};
        const Vec3 tint = i < row.tint.size ? row.tint.data[i] : Vec3{};
        if (!finite(position) || !finite(normal) || !finite(uv) || !finite(tint))
            return false;

        ForkPerspectiveHeldVertex vertex{position, normal[2], uv, {normal[0], normal[1]}, {}, {}, 0};
        for (size_t component = 0; component < tint.size(); ++component)
            vertex.tint[component] = static_cast<int16_t>(std::clamp(tint[component] * 4096.0f, 0.0f, 32767.0f));
        mesh.vertices.push_back(vertex);
        bounds.include(position);
    }
    mesh.indices.assign(row.indices.data, row.indices.data + row.indices.size);
    mesh.vertexCount = static_cast<uint32_t>(mesh.vertices.size());
    mesh.indexCount = static_cast<uint32_t>(mesh.indices.size());
    mesh.center = bounds.center();
    return true;
}

bool borrowGpuWorldGeometry(Slice<GpuHeldHeap> heaps, const std::array<int32_t, 5>& selection, size_t vertexBudget,
    size_t indexBudget, ForkPerspectiveHeldModel& mesh)
{
    const auto [heapNumber, vertexOffset, indexOffset, indexCount, reservedBytes] = selection;
    if (heapNumber <= 0 || heapNumber > heaps.size || vertexOffset < 0 || indexOffset <= vertexOffset ||
        indexCount <= 0 || indexCount % 3 != 0 || static_cast<uint32_t>(indexCount) > indexBudget || reservedBytes <= 0)
        return false;

    const auto vertexBytes = static_cast<size_t>(indexOffset - vertexOffset);
    const auto indexBytes = static_cast<size_t>(indexCount) * sizeof(uint32_t);
    const auto usedBytes = vertexBytes + indexBytes;
    const auto vertexCount = vertexBytes / sizeof(ForkPerspectiveHeldVertex);
    if (vertexBytes % sizeof(ForkPerspectiveHeldVertex) != 0 || vertexCount > vertexBudget ||
        usedBytes > static_cast<uint32_t>(reservedBytes) ||
        static_cast<uint64_t>(vertexOffset) + static_cast<uint32_t>(reservedBytes) > heldGpuHeapBytes)
        return false;

    const auto heap = read<GpuHeldHeap>(heaps.data + (heapNumber - 1));
    if (!heap.hostBase || !heap.deviceBase || heap.deviceBase > UINT64_MAX - static_cast<uint32_t>(indexOffset) ||
        !readable(heap.hostBase + vertexOffset, usedBytes))
        return false;
    const auto nativeVertices = heap.deviceBase + static_cast<uint32_t>(vertexOffset);
    const auto nativeIndices = heap.deviceBase + static_cast<uint32_t>(indexOffset);
    if (nativeVertices % 16 || nativeIndices % sizeof(uint32_t))
        return false;
    const auto* vertices = heap.hostBase + vertexOffset;
    const auto* indices = heap.hostBase + indexOffset;
    for (int32_t i = 0; i < indexCount; ++i) {
        const auto index = read<uint32_t>(indices + static_cast<size_t>(i) * sizeof(uint32_t));
        if (index >= vertexCount)
            return false;
    }
    MeshBounds bounds;
    for (size_t i = 0; i < vertexCount; ++i) {
        const auto position = read<Vec3>(vertices + i * sizeof(ForkPerspectiveHeldVertex));
        if (!finite(position))
            return false;
        bounds.include(position);
    }
    mesh.vertexCount = static_cast<uint32_t>(vertexCount);
    mesh.indexCount = static_cast<uint32_t>(indexCount);
    mesh.center = bounds.center();
    mesh.nativeVertices = nativeVertices;
    mesh.nativeIndices = nativeIndices;
    return true;
}

bool copyWorldModel(const WorldModel& row, Slice<GpuHeldHeap> heaps, size_t vertexBudget,
    size_t indexBudget, ForkPerspectiveHeldModel& mesh)
{
    if (!finite(row.lighting) || (row.anchoredDepth == 1 && !finite(row.depthAnchor)) || !std::isfinite(row.opacity) ||
        !std::isfinite(row.overlayAlpha))
        return false;
    const bool copied = row.gpuMesh[0] == 0 ? copyCpuWorldGeometry(row, vertexBudget, indexBudget, mesh) :
        borrowGpuWorldGeometry(heaps, row.gpuMesh, vertexBudget, indexBudget, mesh);
    if (!copied)
        return false;
    mesh.texture = row.texture;
    mesh.overlayTexture = row.overlayTexture;
    mesh.overlayMask = row.overlayMask;
    mesh.overlayAlpha = row.overlayAlpha;
    mesh.opacity = row.opacity;
    mesh.lighting = row.lighting;
    mesh.depthAnchor = row.depthAnchor;
    mesh.anchoredDepth = row.anchoredDepth == 1;
    mesh.tinted = row.tint.data != nullptr;
    return true;
}

void captureHeld(const unsigned char* image, ForkPerspectiveActorFrame& frame)
{
    const auto models = read<Slice<WorldModel>>(image + heldModelsRva);
    const uint32_t group = bit(ForkPerspectiveActorGroup::HeldAndWorldModels);
    if (!readableSlice(models, sizeof(WorldModel), maxRows)) {
        frame.unresolvedGroups |= group;
        return;
    }
    if (models.size == 0) return;
    auto heaps = read<Slice<GpuHeldHeap>>(image + heldGpuHeapsRva);
    if (!readableSlice(heaps, sizeof(GpuHeldHeap), maxRows))
        heaps = {};
    size_t remainingVertices = maxGeometryVertices;
    size_t remainingIndices = maxGeometryIndices;
    frame.heldAndWorldModels.reserve(static_cast<size_t>(models.size));
    for (int64_t i = 0; i < models.size; ++i) {
        const auto row = read<WorldModel>(models.data + i);
        if (row.gpuMesh[0] == 0 && (!row.positions.size || !row.indices.size))
            continue;
        frame.visibleGroups |= group;
        ForkPerspectiveHeldModel mesh;
        const bool useOverlay = row.overlayAlpha > 0.f && row.overlayTexture && row.overlayMask;
        if (!validTexture(frame.textures, row.texture) || (useOverlay &&
                (!validTexture(frame.textures, row.overlayTexture) || !validTexture(frame.textures, row.overlayMask))) ||
            !copyWorldModel(row, heaps, remainingVertices, remainingIndices, mesh)) {
            frame.unresolvedGroups |= group;
            return;
        }
        remainingVertices -= mesh.vertexCount;
        remainingIndices -= mesh.indexCount;
        frame.heldAndWorldModels.emplace_back(std::move(mesh));
    }
    if (!frame.heldAndWorldModels.empty())
        frame.nativeGpuGroups |= group;
}

void captureVehicles(const unsigned char* image, ForkPerspectiveActorFrame& frame)
{
    const auto vehicles = read<Slice<ForkPerspectiveVehicleDraw>>(image + vehiclesRva);
    const uint32_t group = bit(ForkPerspectiveActorGroup::Vehicles);
    if (!readableSlice(vehicles, sizeof(ForkPerspectiveVehicleDraw), maxRows)) {
        frame.unresolvedGroups |= group;
        return;
    }
    if (!vehicles.size)
        return;

    auto& batch = frame.vehicles;
    batch.vertices = read<ForkPerspectiveDeviceSlice>(image + vehicleVertexBankRva);
    batch.indices = read<ForkPerspectiveDeviceSlice>(image + vehicleIndexBankRva);
    batch.materialMask = read<uint64_t>(image + vehicleMaterialMaskRva);
    batch.draws.reserve(static_cast<size_t>(vehicles.size));
    for (int64_t i = 0; i < vehicles.size; ++i) {
        const auto& row = vehicles.data[i];
        if (row.indexCount == 0)
            continue;
        frame.visibleGroups |= group;
        const auto indexEnd = static_cast<uint64_t>(row.firstIndex) + row.indexCount;
        if (!batch.vertices.address || batch.vertices.count <= 0 ||
            static_cast<uint64_t>(batch.vertices.count) > maxGeometryVertices ||
            !batch.indices.address || batch.indices.count <= 0 ||
            static_cast<uint64_t>(batch.indices.count) > maxGeometryIndices || !batch.materialMask ||
            row.indexCount % 3u != 0 || indexEnd > static_cast<uint64_t>(batch.indices.count) ||
            !std::all_of(row.instance.transform.begin(), row.instance.transform.end(), [](const auto& axis) { return finite(axis); }) ||
            !std::all_of(row.instance.textures.begin(), row.instance.textures.end(),
                [&](uint32_t texture) { return texture < frame.textures.count; })) {
            frame.unresolvedGroups |= group;
            return;
        }
        batch.draws.push_back(row);
    }
    if (!batch.draws.empty())
        frame.nativeGpuGroups |= group;
}

// Both calls to zombie_draw_list consume the same packed instance, layer and mesh range shapes.
bool readSkinDrawCount(const unsigned char* image, uintptr_t instancesRva, uintptr_t layersRva,
    uintptr_t rangesRva, uint32_t& count) noexcept
{
    const auto instances = read<Slice<unsigned char>>(image + instancesRva);
    const auto layers = read<Slice<unsigned char>>(image + layersRva);
    const auto ranges = read<Slice<unsigned char>>(image + rangesRva);
    if (!readableSlice(instances, 0x30, maxGeometryVertices) ||
        !readableSlice(layers, 0x10, maxGeometryIndices) ||
        !readableSlice(ranges, 0x8, maxGeometryVertices))
        return false;
    if (instances.size > 0 && layers.size > 0 && ranges.size > 0)
        count = static_cast<uint32_t>(instances.size);
    return true;
}

void captureSkinDraws(const unsigned char* image, ForkPerspectiveActorFrame& frame) noexcept
{
    const auto zombies = bit(ForkPerspectiveActorGroup::Zombies);
    const auto bodies = bit(ForkPerspectiveActorGroup::LocalPlayer) | bit(ForkPerspectiveActorGroup::OtherBodies);
    if (!readSkinDrawCount(image, zombieInstancesRva, zombieLayersRva, zombieRangesRva, frame.zombieDraws))
        frame.unresolvedGroups |= zombies;
    if (frame.zombieDraws) {
        frame.visibleGroups |= zombies;
        frame.nativeGpuGroups |= zombies;
    }
    if (!readSkinDrawCount(image, dressedInstancesRva, dressedLayersRva, dressedRangesRva, frame.dressedBodyDraws))
        frame.unresolvedGroups |= bodies;
    if (frame.dressedBodyDraws && !(frame.nativeGpuGroups & bodies)) {
        frame.visibleGroups |= bodies;
        frame.nativeGpuGroups |= bodies;
    }
    if (!frame.dressedBodyDraws)
        frame.unresolvedGroups |= frame.nativeGpuGroups & bodies;
}
}

bool captureForkPerspectiveActors(const unsigned char* image, void* context, ForkPerspectiveActorFrame& output) noexcept
{
    output = {};
    if (!context || !pinnedRecorder(image))
        return false;

    try {
        ForkPerspectiveActorFrame frame;
        frame.world = worldSaveState().revision;
        if (!frame.world)
            return false;
        frame.textures = textureBank(image);
        captureBodies(image, frame);
        captureHeld(image, frame);
        captureVehicles(image, frame);
        captureSkinDraws(image, frame);
        output = std::move(frame);
        return true;
    } catch (...) {
        return false;
    }
}
}
