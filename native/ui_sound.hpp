#pragma once

#include <jni.h>

struct lua_State;

namespace pzre {
struct PlayerState;

class UiSoundFrame {
public:
    UiSoundFrame(const unsigned char* image, void* context) noexcept;
    ~UiSoundFrame() noexcept;
    UiSoundFrame(const UiSoundFrame&) = delete;
    UiSoundFrame& operator=(const UiSoundFrame&) = delete;

private:
    const unsigned char* previousImage;
    void* previousContext;
};

void exposeUiSound(lua_State* l);
void pushLuaPlayerEmitter(lua_State* l, const PlayerState& (*resolve)(lua_State*, int));
int playLuaPlayerSound(lua_State* l, const PlayerState& player);
void stopLuaPlayerSounds() noexcept;
bool bindJavaUiSound(JNIEnv* env) noexcept;
bool actorVoicePlaying(jlong handle) noexcept;
int coreVolumeOption(int channel) noexcept;
void setCoreVolumeOption(int channel, double value) noexcept;
double managerVolume(int channel) noexcept;
void setManagerVolume(int channel, double value) noexcept;
}
