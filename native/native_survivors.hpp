#pragma once

#include <cstdint>
#include <jni.h>

struct lua_State;

namespace pzre {
class NativeSurvivorFrame {
public:
    NativeSurvivorFrame(const unsigned char* image, void* context, bool readOnly = false) noexcept;
    ~NativeSurvivorFrame();
    NativeSurvivorFrame(const NativeSurvivorFrame&) = delete;
    NativeSurvivorFrame& operator=(const NativeSurvivorFrame&) = delete;

private:
    void* previousContext;
    bool previousReadOnly;
};

bool bindNativeSurvivors(JNIEnv* env) noexcept;
bool nativeSurvivorExists(uint64_t world, int64_t id) noexcept;
unsigned char* nativeSurvivorBody(uint64_t world, int64_t id, bool writable = false) noexcept;
void* nativeSurvivorContext(uint64_t world, bool writable = false) noexcept;
bool nativeSurvivorCanChange(uint64_t world) noexcept;
bool setNativeActorHealth(uint64_t world, int64_t id, float fraction) noexcept;
bool setNativeActorFacing(uint64_t world, int64_t id, float x, float y) noexcept;
void forEachNativeSurvivor(void (*visit)(unsigned char*, void*) noexcept, void* payload) noexcept;
bool hasNativeSurvivorAt(int x, int y, int z) noexcept;
void loadNativeSurvivors(lua_State* state);
void saveNativeSurvivors(lua_State* state);
}
