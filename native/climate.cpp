#include "climate.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace pzre {
namespace {
// ef4 Weather state 0x2ffbfa8 and Climate_Values 0x2ffd7f0 in the Odin type table.
constexpr uintptr_t weatherRva = 0xb9f368;
constexpr size_t simulation = 0x68;
constexpr size_t values = simulation + 0x710;
constexpr size_t snow = 0x2c;
constexpr size_t precipitation = 0x28;

struct Field {
    const char* method;
    size_t offset;
};

constexpr Field fields[]{
    {"getTemperature", 0x34}, {"getHumidity", 0x38}, {"getWindIntensity", 0x1c},
    {"getWindAngleDegrees", values + 0x3c}, {"getFogIntensity", 0x24},
    {"getPrecipitationIntensity", precipitation}, {"getCloudIntensity", 0x30},
    {"getDayLightStrength", values + 0x44}, {"getNightStrength", values + 0x40},
    {"getAmbient", values + 0x48},
};

const unsigned char* activeWeather() noexcept
{
    if (!ef4Layout() && !eightELayout())
        return nullptr;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto clock = eightELayout() ? FamilyRva{0xbe3be0,0xbe52a0,0xbf14c0, 0xbf77a0, 0xc61ca8}.current() : weatherRva;
    return image && image[clock + simulation] != 0 ? image + clock : nullptr;
}

float value(const unsigned char* weather, size_t offset) noexcept
{
    if (!weather)
        return std::numeric_limits<float>::quiet_NaN();
    float number = 0;
    std::memcpy(&number, weather + offset, sizeof(number));
    return number;
}

int kind(const unsigned char* weather) noexcept
{
    return weather && value(weather, precipitation) > 0.f ? (weather[snow] ? 2 : 1) : 0;
}

float defaultValue(size_t field) noexcept
{
    return field == 7 || field == 9 ? 1.f : 0.f;
}

int luaWeatherValue(lua_State* state)
{
    const auto field = static_cast<size_t>(lua_tointeger(state, lua_upvalueindex(1)));
    const auto number = value(activeWeather(), fields[field].offset);
    lua_pushnumber(state, std::isfinite(number) ? number : defaultValue(field));
    return 1;
}

int luaPrecipitationKind(lua_State* state)
{
    lua_pushboolean(state, kind(activeWeather()) == lua_tointeger(state, lua_upvalueindex(1)));
    return 1;
}

jfloat JNICALL readField(JNIEnv*, jclass, jlong world, jint field) noexcept
{
    if (world <= 0 || worldSaveState().revision != static_cast<uint64_t>(world) ||
        field < 0 || static_cast<size_t>(field) >= std::size(fields))
        return std::numeric_limits<float>::quiet_NaN();
    return value(activeWeather(), fields[field].offset);
}

jint JNICALL precipitationKind(JNIEnv*, jclass, jlong world) noexcept
{
    return world > 0 && worldSaveState().revision == static_cast<uint64_t>(world) ? kind(activeWeather()) : 0;
}
}

float climateNightStrength() noexcept
{
    const float night = value(activeWeather(), fields[8].offset);
    return std::isfinite(night) ? night : 0.f;
}

void exposeClimate(lua_State* state)
{
    lua_newtable(state);
    for (size_t field = 0; field < std::size(fields); ++field) {
        lua_pushinteger(state, static_cast<lua_Integer>(field));
        lua_pushcclosure(state, luaWeatherValue, 1);
        lua_setfield(state, -2, fields[field].method);
    }
    lua_pushinteger(state, 1);
    lua_pushcclosure(state, luaPrecipitationKind, 1);
    lua_setfield(state, -2, "isRaining");
    lua_pushinteger(state, 2);
    lua_pushcclosure(state, luaPrecipitationKind, 1);
    lua_setfield(state, -2, "isSnowing");
    lua_pushcfunction(state, [](lua_State* current) {
        // Ambient reading. Clothing and indoor heat sources are not included.
        const auto temperature=value(activeWeather(),fields[0].offset);
        lua_pushnumber(current, std::isfinite(temperature) ? temperature : 22);
        return 1;
    });
    lua_setfield(state, -2, "getAirTemperatureForCharacter");
    lua_pushcfunction(state, [](lua_State* current) {
        lua_newtable(current);
        lua_pushcfunction(current, [](lua_State* s) { lua_pushnumber(s, 6.0); return 1; });
        lua_setfield(current, -2, "getDawn");
        lua_pushcfunction(current, [](lua_State* s) { lua_pushnumber(s, 13.0); return 1; });
        lua_setfield(current, -2, "getDayHighNoon");
        lua_pushcfunction(current, [](lua_State* s) { lua_pushnumber(s, 20.0); return 1; });
        lua_setfield(current, -2, "getDusk");
        lua_pushcfunction(current, [](lua_State* s) { lua_pushnumber(s, 18.0); return 1; });
        lua_setfield(current, -2, "getDayMeanTemperature");
        lua_pushcfunction(current, [](lua_State* s) { lua_pushinteger(s, 1); return 1; });
        lua_setfield(current, -2, "getSeason");
        lua_pushcfunction(current, [](lua_State* s) { lua_pushliteral(s, "Summer"); return 1; });
        lua_setfield(current, -2, "getSeasonName");
        lua_pushcfunction(current, [](lua_State* s) { lua_pushliteral(s, "Summer"); return 1; });
        lua_setfield(current, -2, "getName");
        return 1;
    });
    lua_setfield(state, -2, "getSeason");
    lua_pushcfunction(state, [](lua_State* current) {
        lua_newtable(current);
        lua_pushcfunction(current, [](lua_State* ext) {
            lua_newtable(ext);
            lua_pushcfunction(ext, [](lua_State* c) { lua_pushnumber(c, 1.0); return 1; });
            for (const char* m : {"getRedFloat", "getGreenFloat", "getBlueFloat", "getAlphaFloat"}) {
                lua_pushvalue(ext, -1);
                lua_setfield(ext, -3, m);
            }
            lua_pop(ext, 1);
            return 1;
        });
        lua_setfield(current, -2, "getExterior");
        return 1;
    });
    lua_setfield(state, -2, "getGlobalLight");

    lua_pushcclosure(state, [](lua_State* l) -> int {
        lua_pushvalue(l, lua_upvalueindex(1));
        return 1;
    }, 1);
    lua_pushvalue(state, -1);
    lua_setglobal(state, "getClimateManager");
    lua_newtable(state);
    lua_pushvalue(state, -2);
    lua_setfield(state, -2, "getInstance");
    lua_setglobal(state, "ClimateManager");
    lua_pop(state, 1);
    lua_pushcfunction(state, [](lua_State* current) {
        lua_newtable(current);
        lua_pushcfunction(current, [](lua_State* moon) { lua_pushinteger(moon, 0); return 1; });
        lua_setfield(current, -2, "getCurrentMoonPhase");
        return 1;
    });
    lua_setglobal(state, "getClimateMoon");
}

bool bindNativeClimate(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeClimate");
    if (!type)
        return false;
    const JNINativeMethod methods[]{
        {const_cast<char*>("read"), const_cast<char*>("(JI)F"), reinterpret_cast<void*>(readField)},
        {const_cast<char*>("precipitation"), const_cast<char*>("(J)I"), reinterpret_cast<void*>(precipitationKind)}
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}
}
