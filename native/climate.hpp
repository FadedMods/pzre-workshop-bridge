#pragma once

#include <jni.h>

struct lua_State;

namespace pzre {
void exposeClimate(lua_State* state);
bool bindNativeClimate(JNIEnv* env) noexcept;
}
