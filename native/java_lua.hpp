#pragma once

#include "lua_sandbox.hpp"
#include <jni.h>
#include <cstdint>
#include <optional>
#include <string_view>

struct lua_State;

namespace pzre {
bool bindJavaLua(JavaVM* vm, JNIEnv* env);
void publishJavaButtons(int mask);
bool initializeJavaLua(lua_State* l);
int loadThroughJava(lua_State* l, std::string_view path);
void resetJavaLuaWorld(lua_State* l) noexcept;
void retireJavaLuaWorld(lua_State* l) noexcept;
void detachPublishedLuaState(lua_State* l) noexcept;
void callJavaInLuaScope(lua_State* l, JNIEnv* env, jclass type, jmethodID method, const jvalue* arguments = nullptr);
void runJavaModBoot(JNIEnv* env, jclass type, jmethodID method, const jvalue* arguments);
jbyteArray runLegacyJavaBoot(JNIEnv* env, jclass type, jmethodID method, jstring path);
bool hasJavaLuaWorldScope() noexcept;
using AnimalWalkStep = bool (*)(void* context);
std::optional<bool> dispatchJavaAnimalWalk(lua_State* l, uint32_t id, int64_t revision,
    AnimalWalkStep step, void* context);
void pushLocalLuaPlayer(lua_State* l);
std::optional<uint32_t> liveLuaItemId(lua_State* l, int index) noexcept;
bool pushLiveLuaItem(lua_State* l, uint32_t id);
std::optional<uint32_t> liveLuaZombieId(lua_State* l, int index);
bool pushLiveLuaZombie(lua_State* l, uint32_t id);
bool pushLiveLuaSquare(lua_State* l, int x, int y, int z);
std::optional<SandboxValue> readJavaSandboxVariable(std::string_view name, const SandboxValue& declared);
std::optional<SandboxValues> refreshJavaSandboxVariables(const SandboxValues& defaults);

class JavaLuaWorldScope {
public:
    JavaLuaWorldScope(lua_State* l, uint64_t revision, int64_t playerGeneration) noexcept;
    ~JavaLuaWorldScope();
    JavaLuaWorldScope(const JavaLuaWorldScope&) = delete;
    JavaLuaWorldScope& operator=(const JavaLuaWorldScope&) = delete;

private:
    lua_State* previousState;
    uint64_t previousRevision;
    int64_t previousPlayer;
};
}
