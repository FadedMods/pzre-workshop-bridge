#pragma once

#include <jni.h>
#include <cstdint>

namespace pzre {
bool nativeGamePaused() noexcept;
uint8_t nativeGameSpeed() noexcept;
float nativeGameSpeedMultiplier() noexcept;
void setNativeGameSpeed(void* context, uint8_t speed) noexcept;
bool bindJavaGameTime(JNIEnv* env) noexcept;
}
