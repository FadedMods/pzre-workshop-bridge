#pragma once

#include <jni.h>

namespace pzre {
inline JNIEnv* javaEnvironment(JavaVM* vm)
{
    JNIEnv* result = nullptr;
    const jint status = vm->GetEnv(reinterpret_cast<void**>(&result), JNI_VERSION_1_8);
    if (status == JNI_EDETACHED)
        return vm->AttachCurrentThreadAsDaemon(reinterpret_cast<void**>(&result), nullptr) == JNI_OK ? result : nullptr;
    return status == JNI_OK ? result : nullptr;
}
}
