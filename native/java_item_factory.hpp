#pragma once

#include <jni.h>

namespace pzre {
class ItemEdits;

bool bindJavaItemFactory(JNIEnv* env, const ItemEdits& items) noexcept;
}
