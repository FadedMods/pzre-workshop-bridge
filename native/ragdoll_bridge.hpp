#pragma once

#include <jni.h>

namespace pzre {
bool bindActorRagdolls(JavaVM* vm, JNIEnv* env) noexcept;

class ActorRagdollFrame {
public:
    ActorRagdollFrame(const unsigned char* image, float seconds) noexcept;
    ~ActorRagdollFrame();
    ActorRagdollFrame(const ActorRagdollFrame&) = delete;
    ActorRagdollFrame& operator=(const ActorRagdollFrame&) = delete;

private:
    const unsigned char* previousImage;
    float previousSeconds;
    bool previousStepped;
};
}
