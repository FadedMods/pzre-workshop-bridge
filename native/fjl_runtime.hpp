#pragma once

#include <cstdint>
#include <jni.h>
#include <string>

struct lua_State;

namespace pzre {
bool bindFjlRuntime(JavaVM* vm, JNIEnv* env);
void runFjlWorldFrame(bool playerReady, bool playing, bool dispatchTick = true);
std::string captureFjlPopulationCheckpoint(uint64_t world);
void exposeFjlRuntime(lua_State* l);
void notifyFjlBridge(lua_State* l);
}
