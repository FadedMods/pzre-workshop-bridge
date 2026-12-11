#pragma once

#include <cstddef>
#include <memory>

namespace pzre {
struct ForkPerspectiveActorFrame;
struct ForkPerspectiveFrame;
struct ForkPerspectiveTarget;

struct ForkPerspectiveActorTerrain {
    int x = 0;
    int y = 0;
    int side = 0;
    const float* heights = nullptr;
    size_t count = 0;
};

// The renderer borrows native geometry, pose and material resources for the current
// fork frame. Its own buffers remain resident until the fork timeline completes.
class ForkPerspectiveActorGpuRenderer {
public:
    ForkPerspectiveActorGpuRenderer() noexcept;
    ~ForkPerspectiveActorGpuRenderer();

    bool prepare(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame,
        const ForkPerspectiveActorTerrain& terrain, ForkPerspectiveActorFrame& actors) noexcept;
    bool hasDraws() const noexcept;
    void record(const ForkPerspectiveTarget& target) noexcept;
    void discard() noexcept;
    void release() noexcept;

private:
    struct State;
    std::unique_ptr<State> state;
};
}
