#pragma once

#include "runtime.hpp"
#include <jni.h>

namespace pzre {
bool bindNativeWeaponAccessories(JNIEnv* env, const ItemModules& modules) noexcept;
}
