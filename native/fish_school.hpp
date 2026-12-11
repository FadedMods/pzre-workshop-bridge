#pragma once

#include <cstdint>
#include <jni.h>

struct lua_State;

namespace pzre {
class NativeFishFrame {
public:
    NativeFishFrame(const unsigned char* image, void* context) noexcept;
    ~NativeFishFrame();
    NativeFishFrame(const NativeFishFrame&) = delete;
    NativeFishFrame& operator=(const NativeFishFrame&) = delete;
    static void* contextFor(const unsigned char* image) noexcept;
    static void* gridContextFor(const unsigned char* image) noexcept;

private:
    const unsigned char* previousImage;
    const unsigned char* previousGridImage;
    void* previousContext;
    uint64_t previousZombieTick;
    uint64_t previousZombieStamp;
};

bool bindNativeFishSchool(JNIEnv* env) noexcept;
bool bindNativeZombies(JNIEnv* env) noexcept;
uint64_t nativeZombieMutation() noexcept;
bool bindNativeTileSprites(JNIEnv* env) noexcept;
void bindLuaFishSchool(lua_State* l);
}
