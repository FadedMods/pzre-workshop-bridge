#pragma once

#include <array>
#include <cstdint>
#include <jni.h>
#include <vector>

namespace pzre {
struct ForkPerspectiveFrame {
    uint64_t worldRevision;
    uint64_t sceneRevision;
    std::array<float, 28> camera;
    std::array<float, 16> viewProjection;
    const unsigned char* nativeImage = nullptr;
    void* nativeTown = nullptr;
    const void* nativeResources = nullptr;
    uint32_t nativeCommand = 0;
};

struct ForkPerspectiveTarget {
    uintptr_t instance;
    uintptr_t physicalDevice;
    uintptr_t device;
    uintptr_t commandBuffer;
    uint32_t width;
    uint32_t height;
    uint32_t colorFormat;
    uint32_t depthFormat;
    uint64_t signalValue;
    uint64_t completedValue;
};

struct ForkPerspectiveBackend {
    using Prepare = bool (*)(void*, const ForkPerspectiveTarget&, const ForkPerspectiveFrame&) noexcept;
    using Record = void (*)(void*, const ForkPerspectiveTarget&, const ForkPerspectiveFrame&) noexcept;
    using Retire = void (*)(void*, uint64_t) noexcept;

    void* data;
    // The command buffer is unavailable during preparation. Accept only if a complete scene is ready.
    Prepare prepare;
    // Optional transfers may warm bridge-owned resources before either world renderer runs.
    // They must leave the borrowed render targets and graphics bindings untouched.
    Record upload;
    // Record every visible world draw in the active fork render pass.
    Record record;
    Retire retire;
};

// Prepare, upload and record run inline on the game render thread. Retire is serialized with them.
// The owner releases GPU resources after the fork's timeline completes.
bool setForkPerspectiveBackend(const ForkPerspectiveBackend* backend) noexcept;
bool bindNativePerspective(JNIEnv* env) noexcept;
bool bindNativePerspectiveAtlas(JNIEnv* env) noexcept;
void beginForkPerspectiveTownFrame(uint64_t world) noexcept;
bool forkPerspectiveFrameWorld(uint64_t world) noexcept;
bool readForkPerspectiveAtlasPng(int page, std::vector<unsigned char>& bytes) noexcept;
}
