#pragma once

#include <jni.h>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pzre {
struct Config;

bool bindItemModelRendering(JNIEnv* env, const Config& config) noexcept;
using AnimationLookup = std::function<std::vector<std::string>(std::string_view)>;
AnimationLookup makeAnimationLookup(const Config& config);

class ItemModelFrameScope {
public:
    explicit ItemModelFrameScope(void* context) noexcept;
    ~ItemModelFrameScope();
    ItemModelFrameScope(const ItemModelFrameScope&) = delete;
    ItemModelFrameScope& operator=(const ItemModelFrameScope&) = delete;

private:
    bool ownsFrame = false;
};

void submitItemModels(void* context) noexcept;
}
