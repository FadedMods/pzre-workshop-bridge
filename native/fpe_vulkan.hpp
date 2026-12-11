#pragma once

#include <cstdint>
#include <jni.h>

namespace pzre {
bool installFpeVulkanBackend() noexcept;
bool hasFpeVulkanScene(uint64_t world, uint64_t scene) noexcept;

jboolean JNICALL uploadFpeVulkanScene(JNIEnv* env, jclass, jlong world, jlong scene,
    jint width, jint height, jint coverage, jfloatArray vertices, jintArray draws) noexcept;
jboolean JNICALL uploadFpeVulkanColoredScene(JNIEnv* env, jclass, jlong world, jlong scene,
    jint width, jint height, jint coverage, jfloatArray vertices, jintArray draws) noexcept;
jboolean JNICALL uploadFpeVulkanActorTerrain(JNIEnv* env, jclass, jlong world, jlong scene,
    jint x, jint y, jint side, jfloatArray heights) noexcept;
jboolean JNICALL uploadFpeVulkanTexture(JNIEnv* env, jclass, jlong world, jint key,
    jint width, jint height, jbyteArray rgba) noexcept;
}
