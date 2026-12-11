#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace pzre {
struct alignas(16) ActorPoseMatrix {
    std::array<float, 16> columns;
};

struct ActorPoseBone {
    std::string_view name;
    int parent;
    std::array<float, 16> inverseBind;
};

struct ActorPoseFrame {
    uint64_t worldRevision;
    uint16_t actorId;
    std::array<float, 3> origin; // Tile X, tile Y, floor Z.
    float facingRadians;
    bool dead;
    size_t jointCount;
    const ActorPoseBone* bones;
    const ActorPoseMatrix* joints;
};

// Receives the live renderer's model-space transforms after animation evaluation.
// Inputs and the prefilled output are valid for this synchronous call only.
// Return true to submit the output to the renderer for this evaluation.
using ActorPoseBackend = bool (*)(const ActorPoseFrame& frame, ActorPoseMatrix* output) noexcept;
using ActorPoseCommit = void (*)(const ActorPoseFrame& committed) noexcept;
void setActorPoseBackend(ActorPoseBackend backend, ActorPoseCommit commit = nullptr) noexcept;
}
