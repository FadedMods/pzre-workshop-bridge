#pragma once

#include <cstdint>
#include <jni.h>
#include <string>
#include <string_view>

struct lua_State;

namespace pzre {
bool bindFjlRuntime(JavaVM* vm, JNIEnv* env);
void runFjlWorldFrame(bool playerReady, bool playing, bool dispatchTick = true);
void runZbGameLoopFrame(bool playerReady, bool playing);
std::string captureFjlPopulationCheckpoint(uint64_t world);
void exposeFjlRuntime(lua_State* l);
void recordFjlPatchResult(const std::string& modId, std::string_view error);
std::string missingFjlPatchTarget(const std::string& modId);
void notifyFjlBridge(lua_State* l);
}
