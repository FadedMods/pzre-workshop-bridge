#pragma once

#include <jni.h>

namespace pzre {
void prepareWorldFeed() noexcept;
void retireWorldFeed() noexcept;
bool bindWorldFeed(JNIEnv* env) noexcept;
}
