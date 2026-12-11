#pragma once

#include "runtime.hpp"
#include <jni.h>
#include <string>
#include <vector>

namespace pzre {
bool bindJavaActors(JavaVM* vm, JNIEnv* env) noexcept;
void publishJavaPlayer(const unsigned char* image, const PlayerState& player) noexcept;
void leaveJavaActorWorld() noexcept;
jobject localJavaPlayer(JNIEnv* env, uint64_t world) noexcept;
jobject liveJavaZombie(JNIEnv* env, uint64_t world, uint32_t id) noexcept;
std::optional<uint32_t> liveJavaZombieId(JNIEnv* env, uint64_t world, jobject value) noexcept;
std::string nativePlayerUsername();
bool javaVetoesLocalZombieTarget(const unsigned char* image) noexcept;
bool wantsJavaZombieUpdates() noexcept;
void dispatchJavaZombieUpdates(uint64_t world, const std::vector<jint>& ids) noexcept;
}
