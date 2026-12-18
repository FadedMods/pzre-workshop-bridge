#pragma once

#include <jni.h>

struct lua_State;

namespace pzre {
void exposeClimate(lua_State* state);
// The native climate's night strength (0 by day, 1 at full night); 0 where no climate is bound.
float climateNightStrength() noexcept;
bool bindNativeClimate(JNIEnv* env) noexcept;
}
