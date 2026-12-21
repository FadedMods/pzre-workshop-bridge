#include "ui_sound.hpp"
#include "java_values.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <vector>

namespace pzre {
namespace {
struct SoundLayout {
    uintptr_t mixerReady;
    uintptr_t findSound;
    uintptr_t startVoice;
    uintptr_t stopVoice;
    uintptr_t voices;
    uintptr_t listener;
    uintptr_t playAtPosition;
};

constexpr SoundLayout ef4Sound{0x9eb1a8, 0x0ffc50, 0x102080, 0x104d20, 0x9eb300, 0xb73300, 0};
// The f95 UI caller submits a zero position. The positional wrapper converts
// tile elevation to the mixer's units before starting the voice.
constexpr SoundLayout f95Sound{0x9e5668, 0x403b50, 0x405f80, 0x408c20, 0x9e57c0, 0, 0x405eb0};
constexpr size_t voiceStride = 0x188;
constexpr uint32_t voiceSlots = 0x1000;
constexpr float stopFadeSeconds = 0.02f;
constexpr char managerClass[] = "pzre.SoundManager";
constexpr char playerEmitterClass[] = "pzre.CharacterSoundEmitter";

struct OdinString { const char* data; int64_t size; };
struct Point { float x; float y; float z; };
struct SoundParameters { const void* data; int64_t count; };
struct Voice { uint32_t handle; std::string name; };
using VoiceList = std::vector<Voice>;
struct PlayerEmitter { const PlayerState& (*resolve)(lua_State*, int); };

static_assert(sizeof(OdinString) == 16 && sizeof(Point) == 12 && sizeof(SoundParameters) == 16);

thread_local const unsigned char* activeImage = nullptr;
thread_local void* activeContext = nullptr;
thread_local VoiceList uiVoices;
thread_local VoiceList playerVoices;
std::atomic<bool> muted{false};

const SoundLayout& soundLayout() noexcept
{
    return f95Layout() ? f95Sound : ef4Sound;
}

bool ready() noexcept
{
    return activeImage && activeContext && activeImage[soundLayout().mixerReady] != 0;
}

bool nativeVoiceActive(uint32_t handle) noexcept
{
    const uint32_t slot = handle & 0xffff;
    if (!handle || slot >= voiceSlots)
        return false;
    const auto* voice = activeImage + soundLayout().voices + slot * voiceStride;
    uint16_t generation;
    std::memcpy(&generation, voice + 2, sizeof generation);
    return voice[0] != 0 && static_cast<uint32_t>(generation) == handle >> 16;
}

void pruneVoices(VoiceList& voices) noexcept
{
    voices.erase(std::remove_if(voices.begin(), voices.end(), [](const Voice& voice) {
        return !nativeVoiceActive(voice.handle);
    }), voices.end());
}

uint32_t play(VoiceList& voices, std::string_view name, const Point* position = nullptr) noexcept
{
    if (!ready() || (!position && muted.load(std::memory_order_relaxed)) || name.empty() ||
        name.size() > static_cast<size_t>(std::numeric_limits<int64_t>::max()))
        return 0;
    const auto& layout = soundLayout();
    const OdinString sound{name.data(), static_cast<int64_t>(name.size())};
    int32_t event = -1;
    if (position) {
        if (!layout.playAtPosition || !std::isfinite(position->x) || !std::isfinite(position->y) ||
            !std::isfinite(position->z))
            return 0;
    } else {
        using Lookup = int32_t (*)(const OdinString*, void*);
        event = reinterpret_cast<Lookup>(activeImage + layout.findSound)(&sound, activeContext);
        if (event < 0)
            return 0;
    }

    try {
        pruneVoices(voices);
        voices.push_back(Voice{0, std::string(name)});
    } catch (...) {
        return 0;
    }

    const SoundParameters parameters{};
    uint32_t handle;
    if (position) {
        using PlayAt = uint32_t (*)(const OdinString*, const Point*, const SoundParameters*, void*);
        const auto playAt = reinterpret_cast<PlayAt>(activeImage + layout.playAtPosition);
        handle = playAt(&sound, position, &parameters, activeContext);
    } else {
        Point uiPosition{};
        if (layout.listener)
            std::memcpy(&uiPosition, activeImage + layout.listener, sizeof uiPosition);
        if (!std::isfinite(uiPosition.x) || !std::isfinite(uiPosition.y) || !std::isfinite(uiPosition.z))
            uiPosition = {};
        using Start = uint32_t (*)(int32_t, const Point*, int32_t, float, float,
            const SoundParameters*, int32_t, void*);
        const auto start = reinterpret_cast<Start>(activeImage + layout.startVoice);
        handle = start(event, &uiPosition, -1, 0.f, 0.f, &parameters, -1, activeContext);
    }
    if (!nativeVoiceActive(handle)) {
        voices.pop_back();
        return 0;
    }
    voices.back().handle = handle;
    return handle;
}

auto findVoice(VoiceList& voices, uint32_t handle) noexcept
{
    return std::find_if(voices.begin(), voices.end(), [handle](const Voice& voice) {
        return voice.handle == handle;
    });
}

bool playing(VoiceList& voices, uint32_t handle) noexcept
{
    return ready() && findVoice(voices, handle) != voices.end() && nativeVoiceActive(handle);
}

bool playing(VoiceList& voices, std::string_view name) noexcept
{
    if (!ready() || name.empty())
        return false;
    pruneVoices(voices);
    return std::any_of(voices.begin(), voices.end(), [name](const Voice& voice) { return voice.name == name; });
}

void stopNativeVoice(uint32_t handle) noexcept
{
    if (nativeVoiceActive(handle)) {
        using Stop = void (*)(uint32_t, float, uint32_t, void*);
        reinterpret_cast<Stop>(activeImage + soundLayout().stopVoice)(handle, stopFadeSeconds, 0, activeContext);
    }
}

void stop(VoiceList& voices, uint32_t handle) noexcept
{
    if (!ready())
        return;
    const auto voice = findVoice(voices, handle);
    if (voice == voices.end())
        return;
    stopNativeVoice(handle);
    voices.erase(voice);
}

uint32_t checkedHandle(int64_t handle) noexcept
{
    return handle > 0 && handle <= static_cast<int64_t>(UINT32_MAX) ? static_cast<uint32_t>(handle) : 0;
}

std::string_view luaSoundName(lua_State* l, int index)
{
    if (lua_isnoneornil(l, index))
        return {};
    size_t size = 0;
    const char* name = luaL_checklstring(l, index, &size);
    return {name, size};
}

int luaPlay(lua_State* l)
{
    luaL_checkudata(l, 1, managerClass);
    lua_pushinteger(l, play(uiVoices, luaSoundName(l, 2)));
    return 1;
}

int luaIsPlaying(lua_State* l, VoiceList& voices)
{
    const bool active = !lua_isnoneornil(l, 2) && (lua_type(l, 2) == LUA_TSTRING ?
        playing(voices, luaSoundName(l, 2)) : playing(voices, checkedHandle(luaL_checkinteger(l, 2))));
    lua_pushboolean(l, active);
    return 1;
}

int luaIsUiPlaying(lua_State* l)
{
    luaL_checkudata(l, 1, managerClass);
    return luaIsPlaying(l, uiVoices);
}

int luaStop(lua_State* l)
{
    luaL_checkudata(l, 1, managerClass);
    stop(uiVoices, checkedHandle(luaL_checkinteger(l, 2)));
    return 0;
}

int luaMute(lua_State* l)
{
    luaL_checkudata(l, 1, managerClass);
    luaL_checktype(l, 2, LUA_TBOOLEAN);
    muted.store(lua_toboolean(l, 2) != 0, std::memory_order_relaxed);
    return 0;
}

int luaIsMuted(lua_State* l)
{
    luaL_checkudata(l, 1, managerClass);
    lua_pushboolean(l, muted.load(std::memory_order_relaxed));
    return 1;
}

const PlayerState& emitterPlayer(lua_State* l)
{
    const auto* emitter = static_cast<const PlayerEmitter*>(luaL_checkudata(l, 1, playerEmitterClass));
    lua_getiuservalue(l, 1, 1);
    const auto& player = emitter->resolve(l, -1);
    lua_pop(l, 1);
    return player;
}

int emitterPlay(lua_State* l)
{
    return playLuaPlayerSound(l, emitterPlayer(l));
}

int emitterIsPlaying(lua_State* l)
{
    emitterPlayer(l);
    return luaIsPlaying(l, playerVoices);
}

template<bool ReturnStatus>
int emitterStop(lua_State* l)
{
    emitterPlayer(l);
    stop(playerVoices, checkedHandle(luaL_checkinteger(l, 2)));
    if constexpr (ReturnStatus)
        lua_pushinteger(l, 0);
    return ReturnStatus ? 1 : 0;
}

int emitterStopByName(lua_State* l)
{
    emitterPlayer(l);
    const auto name = luaSoundName(l, 2);
    if (ready() && !name.empty()) {
        playerVoices.erase(std::remove_if(playerVoices.begin(), playerVoices.end(), [&](const Voice& voice) {
            if (voice.name != name)
                return false;
            stopNativeVoice(voice.handle);
            return true;
        }), playerVoices.end());
    }
    lua_pushinteger(l, 0);
    return 1;
}

int emitterStopAll(lua_State* l)
{
    emitterPlayer(l);
    stopLuaPlayerSounds();
    return 0;
}

jlong JNICALL javaPlay(JNIEnv* env, jclass, jstring sound) noexcept
{
    try {
        return sound ? static_cast<jlong>(play(uiVoices, luaString(env, sound))) : 0;
    } catch (...) {
        return 0;
    }
}

jboolean JNICALL javaPlayingName(JNIEnv* env, jclass, jstring sound) noexcept
{
    try {
        return sound && playing(uiVoices, luaString(env, sound));
    } catch (...) {
        return JNI_FALSE;
    }
}

jboolean JNICALL javaPlayingHandle(JNIEnv*, jclass, jlong handle) noexcept
{
    return playing(uiVoices, checkedHandle(handle));
}

void JNICALL javaStop(JNIEnv*, jclass, jlong handle) noexcept
{
    stop(uiVoices, checkedHandle(handle));
}

void JNICALL javaMute(JNIEnv*, jclass, jboolean value) noexcept
{
    muted.store(value != JNI_FALSE, std::memory_order_relaxed);
}

jboolean JNICALL javaIsMuted(JNIEnv*, jclass) noexcept
{
    return muted.load(std::memory_order_relaxed);
}
}

bool actorVoicePlaying(jlong handle) noexcept
{
    return ef4Layout() && ready() && nativeVoiceActive(checkedHandle(handle));
}

UiSoundFrame::UiSoundFrame(const unsigned char* image, void* context) noexcept
    : previousImage(activeImage), previousContext(activeContext)
{
    activeImage = ef4Layout() || f95Layout() ? image : nullptr;
    activeContext = context;
    if (!previousImage && activeImage) {
        if (ready()) {
            pruneVoices(uiVoices);
            pruneVoices(playerVoices);
        } else {
            uiVoices.clear();
            playerVoices.clear();
        }
    }
}

UiSoundFrame::~UiSoundFrame() noexcept
{
    activeImage = previousImage;
    activeContext = previousContext;
}

double volumeOptions[3] = {10, 10, 10};
double volumeGains[3] = {1, 1, 1};

int checkedChannel(int channel) noexcept
{
    return channel >= 0 && channel < 3 ? channel : 0;
}

int coreVolumeOption(int channel) noexcept
{
    return static_cast<int>(std::lround(volumeOptions[checkedChannel(channel)]));
}

void setCoreVolumeOption(int channel, double value) noexcept
{
    if (!std::isfinite(value))
        return;
    volumeOptions[checkedChannel(channel)] = std::clamp(value, 0.0, 10.0);
}

double managerVolume(int channel) noexcept
{
    return volumeGains[checkedChannel(channel)];
}

void setManagerVolume(int channel, double value) noexcept
{
    if (!std::isfinite(value))
        return;
    const int index = checkedChannel(channel);
    if (value >= 0 && value <= 1)
        volumeGains[index] = value;
    else
        setCoreVolumeOption(index, value);
}

template<int Channel, bool Write, bool ReportOption>
int volumeMethod(lua_State* l)
{
    luaL_checkudata(l, 1, "pzre.SoundManager");
    if (Write)
        setManagerVolume(Channel, luaL_checknumber(l, 2));
    else if (ReportOption)
        lua_pushinteger(l, coreVolumeOption(Channel));
    else
        lua_pushnumber(l, managerVolume(Channel));
    return Write ? 0 : 1;
}

void exposeUiSound(lua_State* l)
{
    const luaL_Reg methods[] = {{"playUISound", luaPlay}, {"isPlayingUISound", luaIsUiPlaying},
        {"stopUISound", luaStop}, {"setUiSoundMuted", luaMute}, {"isUiSoundMuted", luaIsMuted},
        {"getSoundVolume", volumeMethod<0, false, false>}, {"setSoundVolume", volumeMethod<0, true, false>},
        {"getAmbientVolume", volumeMethod<1, false, false>}, {"setAmbientVolume", volumeMethod<1, true, false>},
        {"getMusicVolume", volumeMethod<2, false, true>}, {"setMusicVolume", volumeMethod<2, true, false>},
        {"setVehicleEngineVolume", volumeMethod<0, true, false>},
        {nullptr, nullptr}};
    luaL_newmetatable(l, managerClass);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "SoundManager");
    lua_setfield(l, -2, "__metatable");
    luaL_setfuncs(l, methods, 0);
    lua_pop(l, 1);

    lua_newuserdatauv(l, 1, 0);
    luaL_setmetatable(l, managerClass);
    lua_pushcclosure(l, [](lua_State* state) {
        lua_pushvalue(state, lua_upvalueindex(1));
        return 1;
    }, 1);
    lua_setglobal(l, "getSoundManager");

    if (f95Layout()) {
        const luaL_Reg emitterMethods[] = {{"playSound", emitterPlay}, {"isPlaying", emitterIsPlaying},
            {"stopSound", emitterStop<true>}, {"stopSoundLocal", emitterStop<false>},
            {"stopSoundByName", emitterStopByName}, {"stopAll", emitterStopAll}, {nullptr, nullptr}};
        luaL_newmetatable(l, playerEmitterClass);
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_pushliteral(l, "CharacterSoundEmitter");
        lua_setfield(l, -2, "__metatable");
        luaL_setfuncs(l, emitterMethods, 0);
        lua_pop(l, 1);
    }
}

void pushLuaPlayerEmitter(lua_State* l, const PlayerState& (*resolve)(lua_State*, int))
{
    auto* emitter = static_cast<PlayerEmitter*>(lua_newuserdatauv(l, sizeof(PlayerEmitter), 1));
    emitter->resolve = resolve;
    luaL_setmetatable(l, playerEmitterClass);
    lua_pushvalue(l, 1);
    lua_setiuservalue(l, -2, 1);
}

int playLuaPlayerSound(lua_State* l, const PlayerState& player)
{
    if (!lua_isnoneornil(l, 3))
        return luaL_error(l, "Player sound options need an engine binding");
    const Point position{player.x, player.y, player.z};
    lua_pushinteger(l, play(playerVoices, luaSoundName(l, 2), &position));
    return 1;
}

void stopLuaPlayerSounds() noexcept
{
    if (ready()) {
        for (const auto& voice : playerVoices)
            stopNativeVoice(voice.handle);
    }
    playerVoices.clear();
}

bool bindJavaUiSound(JNIEnv* env) noexcept
{
    const jclass type = env->FindClass("zombie/SoundManager");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("playNative"), const_cast<char*>("(Ljava/lang/String;)J"), reinterpret_cast<void*>(javaPlay)},
        {const_cast<char*>("playingNameNative"), const_cast<char*>("(Ljava/lang/String;)Z"), reinterpret_cast<void*>(javaPlayingName)},
        {const_cast<char*>("playingHandleNative"), const_cast<char*>("(J)Z"), reinterpret_cast<void*>(javaPlayingHandle)},
        {const_cast<char*>("stopNative"), const_cast<char*>("(J)V"), reinterpret_cast<void*>(javaStop)},
        {const_cast<char*>("muteNative"), const_cast<char*>("(Z)V"), reinterpret_cast<void*>(javaMute)},
        {const_cast<char*>("mutedNative"), const_cast<char*>("()Z"), reinterpret_cast<void*>(javaIsMuted)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}
}
