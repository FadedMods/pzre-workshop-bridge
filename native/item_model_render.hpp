#pragma once

#include <jni.h>

namespace pzre {
struct Config;

bool bindItemModelRendering(JNIEnv* env, const Config& config) noexcept;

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
