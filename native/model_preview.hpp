#pragma once

#include "animation_variables.hpp"
#include "context_menu.hpp"
#include <utility>
#include <vector>

namespace pzre {
struct ModelPreview {
    uint64_t widget = 0;
    uint64_t world = 0;
    int64_t actor = 0;
    float x = 0, y = 0, width = 0, height = 0;
    float yaw = 0;
    bool animate = true;
    std::optional<ModHit> clip;
    std::string state;
    std::vector<std::pair<std::string, AnimationValue>> variables;
};

void publishModelPreviews(std::vector<ModelPreview> requests) noexcept;
bool modelPreviewsSupported() noexcept;
bool nativeUiHooksAvailable() noexcept;
using NativeUiDraw = void (*)(void*, void*, void*, void*, void*, void*, void*);
bool drawModUi(NativeUiDraw original, void* command, void* draw, void* viewport, void* scale,
    void* target, const void* forkUi, void* context, bool retainWorld) noexcept;
bool bindModelPreviews(JNIEnv* env) noexcept;
}
