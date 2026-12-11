#pragma once

#include <jni.h>

namespace pzre {
bool bindJavaWorldLifecycle(JNIEnv* env) noexcept;
void finishJavaWorld(const unsigned char* image, void* context) noexcept;
}
