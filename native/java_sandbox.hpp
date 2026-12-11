#pragma once

#include <jni.h>
#include <memory>

struct lua_State;

namespace pzre {
struct SandboxView;
bool bindJavaSandbox(JNIEnv* env, const std::shared_ptr<const SandboxView>& sandbox);
bool publishJavaSandbox(lua_State* l);
}
