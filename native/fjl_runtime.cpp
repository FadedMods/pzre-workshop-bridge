#include "fjl_runtime.hpp"
#include "java_thread.hpp"
#include "java_values.hpp"
#include "runtime.hpp"
#include "runtime_performance.hpp"
#include "save_hooks.hpp"
#include "lua.h"
#include <mutex>
#include <unordered_map>
#include <windows.h>
#include <atomic>
#include <stdexcept>

namespace pzre {
namespace {
std::mutex patchLock;
std::unordered_map<std::string, std::string> missingTargets;
struct FjlMethods {
    JavaVM* vm = nullptr;
    jclass api = nullptr;
    jclass zbDriver = nullptr;
    jclass object = nullptr;
    jclass string = nullptr;
    jclass boolean = nullptr;
    jclass number = nullptr;
    jclass boxedDouble = nullptr;
    jmethodID frame = nullptr;
    jmethodID zbFrame = nullptr;
    jmethodID callJava = nullptr;
    jmethodID status = nullptr;
    jmethodID manifest = nullptr;
    jmethodID loaderVersion = nullptr;
    jmethodID populationCheckpoint = nullptr;
    jmethodID boxBoolean = nullptr;
    jmethodID boxNumber = nullptr;
    jmethodID booleanValue = nullptr;
    jmethodID doubleValue = nullptr;
    jmethodID errorMessage = nullptr;
};
FjlMethods fjl;
std::atomic<bool> available{false};

std::string exceptionMessage(JNIEnv* env)
{
    const auto error = env->ExceptionOccurred();
    if (!error)
        return "FJL did not return a value";
    env->ExceptionClear();
    const auto message = static_cast<jstring>(env->CallObjectMethod(error, fjl.errorMessage));
    if (env->ExceptionCheck())
        env->ExceptionClear();
    if (!message)
        return "FJL Java call failed";
    auto text = luaString(env, message);
    return text.empty() ? "FJL Java call failed" : text.substr(0, 512);
}

std::string_view stringArgument(lua_State* l, int index)
{
    size_t length = 0;
    const char* value = lua_tolstring(l, index, &length);
    return {value, length};
}

int callFailure(lua_State* l, const char* reason)
{
    lua_pushboolean(l, 0);
    lua_pushfstring(l, "FJL bridge error in callJava: %s", reason);
    return 2;
}

int callJava(lua_State* l)
{
    const int arguments = lua_gettop(l) - 2;
    if (arguments < 0 || arguments > 14 || lua_type(l, 1) != LUA_TSTRING || lua_type(l, 2) != LUA_TSTRING)
        return callFailure(l, "callJava requires owner, function and typed arguments");
    if (!available.load(std::memory_order_acquire))
        return callFailure(l, "No Java exports registered");
    JNIEnv* env = javaEnvironment(fjl.vm);
    if (!env)
        return callFailure(l, "Cannot attach to the FJL Java runtime");
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return callFailure(l, "Cannot allocate Java call arguments");
    }
    try {
        const auto owner = javaString(env, stringArgument(l, 1));
        const auto name = env->ExceptionCheck() ? nullptr : javaString(env, stringArgument(l, 2));
        const auto values = env->ExceptionCheck() ? nullptr : env->NewObjectArray(arguments, fjl.object, nullptr);
        if (!owner || !name || !values)
            return callFailure(l, exceptionMessage(env).c_str());
        for (int index = 0; index < arguments; ++index) {
            const int argument = index + 3;
            jobject value = nullptr;
            switch (lua_type(l, argument)) {
                case LUA_TSTRING:
                    value = javaString(env, stringArgument(l, argument));
                    break;
                case LUA_TBOOLEAN:
                    value = env->CallStaticObjectMethod(fjl.boolean, fjl.boxBoolean, lua_toboolean(l, argument));
                    break;
                case LUA_TNUMBER:
                    value = env->CallStaticObjectMethod(fjl.boxedDouble, fjl.boxNumber, lua_tonumber(l, argument));
                    break;
                case LUA_TNIL:
                    break;
                default:
                    return callFailure(l, "FJL export arguments must be scalar values");
            }
            if (env->ExceptionCheck())
                return callFailure(l, exceptionMessage(env).c_str());
            env->SetObjectArrayElement(values, index, value);
            if (env->ExceptionCheck())
                return callFailure(l, exceptionMessage(env).c_str());
        }
        const jobject result = env->CallStaticObjectMethod(fjl.api, fjl.callJava, owner, name, values);
        if (env->ExceptionCheck())
            return callFailure(l, exceptionMessage(env).c_str());
        if (!result) {
            lua_pushnil(l);
        } else if (env->IsInstanceOf(result, fjl.string)) {
            const auto text = luaString(env, static_cast<jstring>(result));
            lua_pushlstring(l, text.data(), text.size());
        } else if (env->IsInstanceOf(result, fjl.boolean)) {
            const bool value = env->CallBooleanMethod(result, fjl.booleanValue) == JNI_TRUE;
            if (env->ExceptionCheck())
                return callFailure(l, exceptionMessage(env).c_str());
            lua_pushboolean(l, value);
        } else if (env->IsInstanceOf(result, fjl.number)) {
            const auto value = env->CallDoubleMethod(result, fjl.doubleValue);
            if (env->ExceptionCheck())
                return callFailure(l, exceptionMessage(env).c_str());
            lua_pushnumber(l, value);
        } else {
            return callFailure(l, "FJL exports must return scalar values");
        }
        return 1;
    }
    catch (const std::exception& failure) {
        if (env->ExceptionCheck())
            env->ExceptionClear();
        return callFailure(l, failure.what());
    }
}

int readFjlString(lua_State* l, jmethodID FjlMethods::*method, const char* fallback)
{
    if (available.load(std::memory_order_acquire)) {
        if (auto* env = javaEnvironment(fjl.vm)) {
            const JavaLocals locals(env);
            if (locals.ok) {
                const auto result = static_cast<jstring>(env->CallStaticObjectMethod(fjl.api, fjl.*method));
                if (!env->ExceptionCheck() && result) {
                    try {
                        const auto text = luaString(env, result);
                        lua_pushlstring(l, text.data(), text.size());
                        return 1;
                    }
                    catch (const std::exception&) { }
                }
            }
            if (env->ExceptionCheck())
                env->ExceptionClear();
        }
    }
    lua_pushstring(l, fallback);
    return 1;
}

int runtimeStatus(lua_State* l)
{
    return readFjlString(l, &FjlMethods::status,
        "{\"active\":false,\"owners\":0,\"pendingTasks\":0,\"workerThreads\":0,\"recording\":false}");
}

int pluginManifest(lua_State* l)
{
    return readFjlString(l, &FjlMethods::manifest, "{\"schemaVersion\":1,\"plugins\":[]}");
}

int isAvailable(lua_State* l)
{
    lua_pushboolean(l, available.load(std::memory_order_acquire));
    return 1;
}

int loaderVersion(lua_State* l)
{
    return readFjlString(l, &FjlMethods::loaderVersion, "unknown");
}

int statusText(lua_State* l)
{
    if (!available.load(std::memory_order_acquire)) {
        lua_pushliteral(l, "FJL: Java bridge unavailable");
        return 1;
    }
    loaderVersion(l);
    lua_pushfstring(l, "FJL v%s active", lua_tostring(l, -1));
    return 1;
}
}

bool bindFjlRuntime(JavaVM* vm, JNIEnv* env)
{
    if (available.load(std::memory_order_acquire))
        return true;
    const JavaLocals locals(env);
    if (!locals.ok)
        return false;
    const jclass api = env->FindClass("pzre/bridge/FjlRuntimeHost");
    if (!api)
        return false;
    fjl.api = static_cast<jclass>(env->NewGlobalRef(api));
    if (!fjl.api || !(fjl.object = retainClass(env, "java/lang/Object")) ||
        !(fjl.string = retainClass(env, "java/lang/String")) || !(fjl.boolean = retainClass(env, "java/lang/Boolean")) ||
        !(fjl.number = retainClass(env, "java/lang/Number")) || !(fjl.boxedDouble = retainClass(env, "java/lang/Double")))
        return false;
    const jclass error = env->FindClass("java/lang/Throwable");
    if (!error || !(fjl.errorMessage = env->GetMethodID(error, "getMessage", "()Ljava/lang/String;")) ||
        !(fjl.frame = env->GetStaticMethodID(api, "frame", "(ZZJZ)V")) ||
        !(fjl.populationCheckpoint = env->GetStaticMethodID(api, "capturePopulationCheckpoint", "(J)Ljava/lang/String;")) ||
        !(fjl.status = env->GetStaticMethodID(api, "runtimeStatus", "()Ljava/lang/String;")) ||
        !(fjl.manifest = env->GetStaticMethodID(api, "pluginManifest", "()Ljava/lang/String;")) ||
        !(fjl.loaderVersion = env->GetStaticMethodID(api, "loaderVersion", "()Ljava/lang/String;")) ||
        !(fjl.callJava = env->GetStaticMethodID(api, "callJava", "(Ljava/lang/String;Ljava/lang/String;[Ljava/lang/Object;)Ljava/lang/Object;")) ||
        !(fjl.boxBoolean = env->GetStaticMethodID(fjl.boolean, "valueOf", "(Z)Ljava/lang/Boolean;")) ||
        !(fjl.boxNumber = env->GetStaticMethodID(fjl.boxedDouble, "valueOf", "(D)Ljava/lang/Double;")) ||
        !(fjl.booleanValue = env->GetMethodID(fjl.boolean, "booleanValue", "()Z")) ||
        !(fjl.doubleValue = env->GetMethodID(fjl.number, "doubleValue", "()D")))
        return false;
    fjl.vm = vm;
    if (const jclass zb = env->FindClass("pzre/bridge/StockGameLoopDriver")) {
        fjl.zbDriver = static_cast<jclass>(env->NewGlobalRef(zb));
        if (fjl.zbDriver)
            fjl.zbFrame = env->GetStaticMethodID(fjl.zbDriver, "frame", "(ZZJ)V");
        env->DeleteLocalRef(zb);
    }
    if (env->ExceptionCheck())
        env->ExceptionClear();
    available.store(true, std::memory_order_release);
    log("FJL runtime service bound to the native simulation");
    return true;
}

void runZbGameLoopFrame(bool playerReady, bool playing)
{
    if (!available.load(std::memory_order_acquire) || !fjl.zbDriver || !fjl.zbFrame)
        return;
    JNIEnv* env = javaEnvironment(fjl.vm);
    if (!env)
        return;
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return;
    }
    const auto world = ef4Layout() || bridgeLayout() || f95Layout() || eightELayout() ?
        worldSaveState().revision : 0;
    env->CallStaticVoidMethod(fjl.zbDriver, fjl.zbFrame, playerReady ? JNI_TRUE : JNI_FALSE,
        playing ? JNI_TRUE : JNI_FALSE, static_cast<jlong>(world));
    if (env->ExceptionCheck())
        log("ZombieBuddy game-loop frame failed", exceptionMessage(env).c_str());
}

void runFjlWorldFrame(bool playerReady, bool playing, bool dispatchTick)
{
    const GameplayTimingScope timing(GameplayPhase::JavaFrame);
    if (!available.load(std::memory_order_acquire))
        return;
    JNIEnv* env = javaEnvironment(fjl.vm);
    if (!env)
        return;
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return;
    }
    const auto world = ef4Layout() || bridgeLayout() || f95Layout() || eightELayout() ?
        worldSaveState().revision : 0;
    env->CallStaticVoidMethod(fjl.api, fjl.frame, playerReady ? JNI_TRUE : JNI_FALSE, playing ? JNI_TRUE : JNI_FALSE,
        static_cast<jlong>(world), dispatchTick ? JNI_TRUE : JNI_FALSE);
    if (env->ExceptionCheck())
        log("FJL simulation dispatch failed", exceptionMessage(env).c_str());
}

std::string captureFjlPopulationCheckpoint(uint64_t world)
{
    if (!available.load(std::memory_order_acquire))
        return {};
    auto* env = javaEnvironment(fjl.vm);
    if (!env)
        return {};
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return {};
    }
    const auto result = static_cast<jstring>(env->CallStaticObjectMethod(fjl.api, fjl.populationCheckpoint,
        static_cast<jlong>(world)));
    if (env->ExceptionCheck()) {
        log("Deadflow checkpoint did not complete", exceptionMessage(env).c_str());
        return {};
    }
    return result ? luaString(env, result) : std::string{};
}

// Only expose a validated game symbol. Loader exceptions may contain local
// paths or unrelated mod text and remain in the normal startup report.
void recordFjlPatchResult(const std::string& modId, std::string_view error)
{
    std::string_view target;
    const auto arrow = error.rfind(" -> zombie.");
    if (error.rfind("Patch validation failed for zombie.", 0) == 0 &&
            error.find("No matching method for ") != std::string_view::npos && arrow != std::string_view::npos) {
        target = error.substr(arrow + 4);
        const auto separator = target.find('#');
        if (target.size() > 180 || separator == std::string_view::npos || separator + 1 >= target.size() ||
                target.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$.#") !=
                    std::string_view::npos)
            target = {};
    }
    constexpr std::string_view prefix = "Patch validation failed for ";
    constexpr std::string_view marker = ": Patch target not found: ";
    if (error.rfind(prefix, 0) == 0) {
        const auto split = error.find(marker, prefix.size());
        if (split != error.npos) {
            const auto owner = error.substr(prefix.size(), split - prefix.size());
            if (owner == error.substr(split + marker.size()) && owner.rfind("zombie.", 0) == 0 &&
                owner.size() > 7 && owner.size() <= 180 &&
                owner.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$.") == owner.npos)
                target = owner;
        }
    }
    const std::lock_guard guard(patchLock);
    if (target.empty()) missingTargets.erase(modId);
    else missingTargets.insert_or_assign(modId, std::string(target));
}

std::string missingFjlPatchTarget(const std::string& modId)
{
    const std::lock_guard guard(patchLock);
    const auto it = missingTargets.find(modId);
    return it == missingTargets.end() ? std::string{} : it->second;
}

void exposeFjlRuntime(lua_State* l)
{
    lua_newtable(l);
    lua_pushcfunction(l, callJava);
    lua_setfield(l, -2, "callJava");
    lua_pushcfunction(l, runtimeStatus);
    lua_setfield(l, -2, "runtimeStatus");
    lua_pushcfunction(l, pluginManifest);
    lua_setfield(l, -2, "getPluginManifestJson");
    lua_pushcfunction(l, isAvailable);
    lua_setfield(l, -2, "isAvailable");
    lua_pushcfunction(l, loaderVersion);
    lua_setfield(l, -2, "getLoaderVersion");
    lua_pushcfunction(l, statusText);
    lua_setfield(l, -2, "getStatusText");
    lua_pushcfunction(l, [](lua_State* state) {
        const char* id = lua_type(state, 1) == LUA_TSTRING ? lua_tostring(state, 1) : nullptr;
        if (!id) return 0;
        const auto target = missingFjlPatchTarget(id);
        if (target.empty()) return 0;
        lua_pushlstring(state, target.data(), target.size());
        return 1;
    });
    lua_setfield(l, -2, "getMissingPatchTarget");
    lua_setglobal(l, "FadedJavaLoaderBridge");
}

void notifyFjlBridge(lua_State* l)
{
    if (!available.load(std::memory_order_acquire))
        return;
    const int top = lua_gettop(l);
    if (lua_getglobal(l, "FadedJavaLoaderBridge") == LUA_TTABLE) {
        lua_getfield(l, -1, "_javaBind");
        if (lua_isfunction(l, -1)) {
            loaderVersion(l);
            pluginManifest(l);
            if (lua_pcall(l, 2, 0, 0) != LUA_OK)
                noteLoad("runtime", "Faded Java Loader Lua bridge", false, lua_tostring(l, -1));
        }
    }
    lua_settop(l, top);
}
}
