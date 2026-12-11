#include "java_sandbox.hpp"
#include "java_lua.hpp"
#include "java_thread.hpp"
#include "runtime.hpp"
#include <array>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <type_traits>

namespace pzre {
namespace {
JavaVM* vm = nullptr;
jclass api = nullptr;
jmethodID publish = nullptr;
std::mutex settingsLock;
std::shared_ptr<const SandboxView> settings;
std::array<unsigned char, ef4SandboxBytes> snapshot{};
SandboxValues publishedOverrides;

void sampleSettings()
{
    if (settings && settings->record)
        std::memcpy(snapshot.data(), settings->record, snapshot.size());
}

std::optional<SandboxValue> optionValue(std::string_view name)
{
    std::shared_ptr<const SandboxView> current;
    std::optional<SandboxValue> published;
    {
        const std::lock_guard<std::mutex> guard(settingsLock);
        current = settings;
        if (current && current->record) {
            if (auto value = readNativeSandboxValue(snapshot.data(), name))
                return value;
        }
        const auto value = publishedOverrides.find(name);
        if (value != publishedOverrides.end())
            published = value->second;
    }
    if (!current)
        return {};
    const auto declared = current->defaults.find(name);
    if (declared == current->defaults.end())
        return {};
    if (auto value = readJavaSandboxVariable(name, declared->second))
        return value;
    return published.value_or(declared->second);
}

template<class T> jobject box(JNIEnv* env, const char* name, const char* signature, T value)
{
    const auto type = env->FindClass(name);
    if (!type)
        return nullptr;
    const auto method = env->GetStaticMethodID(type, "valueOf", signature);
    auto result = method ? env->CallStaticObjectMethod(type, method, value) : nullptr;
    env->DeleteLocalRef(type);
    return result;
}

jobject javaValue(JNIEnv* env, const SandboxValue& value)
{
    return std::visit([env](const auto& item) -> jobject {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) {
            return box(env, "java/lang/Boolean", "(Z)Ljava/lang/Boolean;", static_cast<jboolean>(item));
        } else if constexpr (std::is_same_v<T, int32_t>) {
            return box(env, "java/lang/Integer", "(I)Ljava/lang/Integer;", static_cast<jint>(item));
        } else if constexpr (std::is_same_v<T, double>) {
            return box(env, "java/lang/Double", "(D)Ljava/lang/Double;", static_cast<jdouble>(item));
        } else {
            if (item.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
                throw std::runtime_error("Sandbox option text exceeds the Java array limit");
            const auto size = static_cast<jsize>(item.size());
            const auto bytes = env->NewByteArray(size);
            if (bytes && size)
                env->SetByteArrayRegion(bytes, 0, size, reinterpret_cast<const jbyte*>(item.data()));
            return bytes;
        }
    }, value);
}

void throwJavaFailure(JNIEnv* env, const char* message)
{
    if (!env->ExceptionCheck()) {
        const auto error = env->FindClass("java/lang/IllegalStateException");
        if (error) {
            env->ThrowNew(error, message);
            env->DeleteLocalRef(error);
        }
    }
}

jobject JNICALL readValue(JNIEnv* env, jclass, jbyteArray key)
{
    if (!key)
        return nullptr;
    try {
        const auto size = env->GetArrayLength(key);
        std::string name(static_cast<size_t>(size), '\0');
        if (size)
            env->GetByteArrayRegion(key, 0, size, reinterpret_cast<jbyte*>(name.data()));
        if (env->ExceptionCheck())
            return nullptr;
        const auto value = optionValue(name);
        return value ? javaValue(env, *value) : nullptr;
    } catch (const std::exception& failure) {
        throwJavaFailure(env, failure.what());
        return nullptr;
    }
}

jint JNICALL dayLengthMinutes(JNIEnv*, jclass)
{
    const std::lock_guard<std::mutex> guard(settingsLock);
    return sandboxDayLengthMinutes(settings && settings->record ? snapshot.data() : nullptr);
}

void JNICALL refreshValues(JNIEnv* env, jclass)
{
    try {
        std::shared_ptr<const SandboxView> current;
        {
            const std::lock_guard<std::mutex> guard(settingsLock);
            current = settings;
        }
        if (current) {
            auto overrides = refreshJavaSandboxVariables(current->defaults);
            if (overrides) {
                const std::lock_guard<std::mutex> guard(settingsLock);
                if (settings == current) {
                    sampleSettings();
                    publishedOverrides = std::move(*overrides);
                }
            }
        }
    } catch (const std::exception& failure) {
        throwJavaFailure(env, failure.what());
    }
}
}

bool bindJavaSandbox(JNIEnv* env, const std::shared_ptr<const SandboxView>& sandbox)
{
    if (!sandbox)
        return false;
    JavaVM* attached = nullptr;
    if (env->GetJavaVM(&attached) != JNI_OK)
        return false;
    const auto type = env->FindClass("pzre/bridge/NativeSandbox");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("valueNative"), const_cast<char*>("([B)Ljava/lang/Object;"), reinterpret_cast<void*>(readValue)},
        {const_cast<char*>("dayLengthMinutes"), const_cast<char*>("()I"), reinterpret_cast<void*>(dayLengthMinutes)},
        {const_cast<char*>("refreshLuaValues"), const_cast<char*>("()V"), reinterpret_cast<void*>(refreshValues)},
    };
    const auto method = env->GetStaticMethodID(type, "publish", "()V");
    auto retained = method ? static_cast<jclass>(env->NewGlobalRef(type)) : nullptr;
    const bool registered = retained &&
        env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    if (!registered) {
        if (retained)
            env->DeleteGlobalRef(retained);
        return false;
    }
    const std::lock_guard<std::mutex> guard(settingsLock);
    if (api)
        env->DeleteGlobalRef(api);
    settings = sandbox;
    sampleSettings();
    publishedOverrides.clear();
    vm = attached;
    api = retained;
    publish = method;
    return true;
}

bool publishJavaSandbox(lua_State* l)
{
    auto* env = vm ? javaEnvironment(vm) : nullptr;
    if (!env || env->ExceptionCheck())
        return false;
    callJavaInLuaScope(l, env, api, publish);
    if (!env->ExceptionCheck())
        return true;
    log("Java sandbox publication failed");
    env->ExceptionDescribe();
    env->ExceptionClear();
    return false;
}
}
