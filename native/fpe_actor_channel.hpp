#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace pzre {
enum class ForkPerspectiveActorGroup : uint32_t {
    LocalPlayer = 1u << 0,
    OtherBodies = 1u << 1,
    Zombies = 1u << 2,
    Vehicles = 1u << 3,
    HeldAndWorldModels = 1u << 4
};

struct ForkPerspectiveActorTextureBank {
    uintptr_t descriptorSet = 0;
    uint32_t binding = 0;
    uint32_t count = 0;
};

struct ForkPerspectiveActorVertex {
    // Fork tile X, tile Y, then height in fork-floor units.
    std::array<float, 3> position;
    std::array<float, 3> normal;
    std::array<float, 2> uv;
};

// The texture IDs are fork bindless descriptors. Their VkImageViews remain fork-owned.
struct ForkPerspectiveActorMesh {
    uint32_t texture = 0;
    // Ambient RGB, five direction vectors, five RGB strengths, then hue.
    std::array<float, 34> lighting{};
    std::vector<ForkPerspectiveActorVertex> vertices;
    std::vector<uint32_t> indices;
};

struct ForkPerspectiveHeldVertex {
    std::array<float, 3> position;
    float normalZ;
    std::array<float, 2> uv;
    std::array<float, 2> normalXY;
    std::array<uint32_t, 2> layerData;
    std::array<int16_t, 3> tint;
    uint16_t padding;
};

struct ForkPerspectiveHeldModel {
    uint32_t texture = 0;
    uint32_t overlayTexture = 0;
    uint32_t overlayMask = 0;
    float overlayAlpha = 0;
    float opacity = 0;
    std::array<float, 34> lighting{};
    std::array<float, 3> center{};
    std::array<float, 3> depthAnchor{};
    bool anchoredDepth = false;
    bool tinted = false;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    uint64_t nativeVertices = 0;
    uint64_t nativeIndices = 0;
    std::vector<ForkPerspectiveHeldVertex> vertices;
    std::vector<uint32_t> indices;
};

struct ForkPerspectiveVehicleInstance {
    std::array<std::array<float, 4>, 3> transform;
    std::array<uint32_t, 8> paint;
    std::array<uint32_t, 8> textures;
    std::array<uint32_t, 52> shaderState;
};

struct ForkPerspectiveVehicleDraw {
    ForkPerspectiveVehicleInstance instance;
    uint32_t firstIndex;
    uint32_t indexCount;
    uint64_t padding;
};

struct ForkPerspectiveDeviceSlice {
    uint64_t address = 0;
    int64_t count = 0;
};

struct ForkPerspectiveVehicleBatch {
    ForkPerspectiveDeviceSlice vertices;
    ForkPerspectiveDeviceSlice indices;
    uint64_t materialMask = 0;
    std::vector<ForkPerspectiveVehicleDraw> draws;
};

struct ForkPerspectiveActorFrame {
    uint64_t world = 0;
    uint32_t visibleGroups = 0;
    uint32_t geometryGroups = 0;
    uint32_t unresolvedGroups = 0;
    uint32_t nativeGpuGroups = 0;
    uint32_t localBodyParts = 0;
    uint32_t otherBodyDraws = 0;
    uint32_t dressedBodyDraws = 0;
    uint32_t zombieDraws = 0;
    ForkPerspectiveActorTextureBank textures;
    std::vector<ForkPerspectiveActorMesh> bodyMeshes;
    std::vector<ForkPerspectiveHeldModel> heldAndWorldModels;
    ForkPerspectiveVehicleBatch vehicles;
};

// Capture from the pinned ef4deb575 town recorder after the game queues have been populated.
bool captureForkPerspectiveActors(const unsigned char* image, void* context, ForkPerspectiveActorFrame& output) noexcept;
}
