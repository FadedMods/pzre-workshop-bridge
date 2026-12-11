#pragma once

#include <windows.h>
#include <jni.h>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pzre {
struct JavaLocals {
    JNIEnv* env;
    bool ok;
    explicit JavaLocals(JNIEnv* e, jint capacity = 32) : env(e), ok(e->PushLocalFrame(capacity) == JNI_OK) {}
    ~JavaLocals() { if (ok) env->PopLocalFrame(nullptr); }
};

inline jclass retainClass(JNIEnv* env, const char* name)
{
    const auto type = env->FindClass(name);
    return type ? static_cast<jclass>(env->NewGlobalRef(type)) : nullptr;
}

inline jstring javaString(JNIEnv* env, std::string_view utf8)
{
    if (utf8.empty())
        return env->NewString(nullptr, 0);
    if (utf8.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("Lua string is too large for Java");
    const auto bytes = static_cast<int>(utf8.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), bytes, nullptr, 0);
    if (!count)
        throw std::invalid_argument("Lua strings sent to Java must use valid UTF-8");
    std::wstring wide(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), bytes, wide.data(), count);
    return env->NewString(reinterpret_cast<const jchar*>(wide.data()), count);
}

inline std::string luaString(JNIEnv* env, jstring value)
{
    const jsize characters = env->GetStringLength(value);
    if (!characters)
        return {};
    std::wstring wide(characters, L'\0');
    env->GetStringRegion(value, 0, characters, reinterpret_cast<jchar*>(wide.data()));
    if (env->ExceptionCheck())
        throw std::runtime_error("Could not read the Java string");
    const int count = WideCharToMultiByte(CP_UTF8, 0, wide.data(), characters, nullptr, 0, nullptr, nullptr);
    std::string result(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), characters, result.data(), count, nullptr, nullptr);
    return result;
}

inline jbyteArray javaBytes(JNIEnv* env, std::string_view bytes)
{
    if (bytes.size() > static_cast<size_t>((std::numeric_limits<jsize>::max)()))
        throw std::length_error("Native data is too large for Java");
    const auto size = static_cast<jsize>(bytes.size());
    auto result = env->NewByteArray(size);
    if (result && size != 0)
        env->SetByteArrayRegion(result, 0, size, reinterpret_cast<const jbyte*>(bytes.data()));
    return result;
}

inline std::string javaByteString(JNIEnv* env, jbyteArray value, size_t limit)
{
    if (!value)
        throw std::invalid_argument("A native data buffer is required");
    const auto size = env->GetArrayLength(value);
    if (static_cast<size_t>(size) > limit)
        throw std::length_error("The native data buffer exceeds the size limit");
    std::string bytes(static_cast<size_t>(size), '\0');
    if (size != 0)
        env->GetByteArrayRegion(value, 0, size, reinterpret_cast<jbyte*>(bytes.data()));
    if (env->ExceptionCheck())
        throw std::runtime_error("Could not read the Java data buffer");
    return bytes;
}
}
