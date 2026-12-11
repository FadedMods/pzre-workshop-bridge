#include "lua_gamepad.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <iterator>

namespace pzre {
namespace {
constexpr char axisClass[] = "pzre.JoypadAxis";
constexpr int controllerSlots = 16;
// Read the devices already opened by the fork through its SDL instance.
struct ControllerApi {
    using Count = int (*)();
    using InstanceId = int (*)(int);
    using Controller = void* (*)(int);
    using Attached = int (*)(void*);
    using Button = unsigned char (*)(void*, int);
    using Axis = short (*)(void*, int);

    ControllerApi()
    {
        const auto sdl = GetModuleHandleW(L"SDL2.dll");
        if (!sdl)
            return;
        count = reinterpret_cast<Count>(GetProcAddress(sdl, "SDL_NumJoysticks"));
        instanceId = reinterpret_cast<InstanceId>(GetProcAddress(sdl, "SDL_JoystickGetDeviceInstanceID"));
        byInstance = reinterpret_cast<Controller>(GetProcAddress(sdl, "SDL_GameControllerFromInstanceID"));
        attached = reinterpret_cast<Attached>(GetProcAddress(sdl, "SDL_GameControllerGetAttached"));
        button = reinterpret_cast<Button>(GetProcAddress(sdl, "SDL_GameControllerGetButton"));
        axis = reinterpret_cast<Axis>(GetProcAddress(sdl, "SDL_GameControllerGetAxis"));
    }

    void* controller(lua_Integer index) const noexcept
    {
        if (!count || !instanceId || !byInstance || !attached || index < 0 || index >= controllerSlots || index >= count())
            return nullptr;
        const int id = instanceId(static_cast<int>(index));
        auto* handle = id >= 0 ? byInstance(id) : nullptr;
        return handle && attached(handle) ? handle : nullptr;
    }

    Count count = nullptr;
    InstanceId instanceId = nullptr;
    Controller byInstance = nullptr;
    Attached attached = nullptr;
    Button button = nullptr;
    Axis axis = nullptr;
};

const ControllerApi& api()
{
    static const ControllerApi value;
    return value;
}

// Build 42 uses the GLFW button order for indexed input reads.
constexpr int sdlButtons[] = {0, 1, 2, 3, 9, 10, 4, 6, 5, 7, 8, 11, 14, 12, 13};

struct Axis {
    int x; // SDL_GameControllerAxis
    int y;
};

int connected(lua_State* l)
{
    lua_pushboolean(l, api().controller(luaL_checkinteger(l, 1)) != nullptr);
    return 1;
}

int buttonCount(lua_State* l)
{
    lua_pushinteger(l, api().controller(luaL_checkinteger(l, 1)) ? std::size(sdlButtons) : 0);
    return 1;
}

int buttonDown(lua_State* l)
{
    auto* handle = api().controller(luaL_checkinteger(l, 1));
    const auto index = luaL_checkinteger(l, 2);
    lua_pushboolean(l, handle && api().button && index >= 0 && index < static_cast<lua_Integer>(std::size(sdlButtons)) &&
        api().button(handle, sdlButtons[index]) != 0);
    return 1;
}

template<bool Vertical>
int axisValue(lua_State* l)
{
    const auto& axis = *static_cast<const Axis*>(luaL_checkudata(l, 1, axisClass));
    const int index = Vertical ? axis.y : axis.x;
    auto* controller = api().controller(luaL_checkinteger(l, 2));
    const int value = controller && api().axis && index >= 0 ? api().axis(controller, index) : 0;
    lua_pushnumber(l, value < 0 ? value / 32768.0 : value / 32767.0);
    return 1;
}

void addAxis(lua_State* l, const char* name, int x, int y = -1)
{
    auto* axis = static_cast<Axis*>(lua_newuserdatauv(l, sizeof(Axis), 0));
    *axis = {x, y};
    luaL_setmetatable(l, axisClass);
    lua_setfield(l, -2, name);
}
}

void exposeGamepad(lua_State* l)
{
    lua_newtable(l);
    // Preserve the numeric button tokens already exposed by the bridge.
    const char* names[] = {
        "A", "B", "X", "Y", "Back", "Start", "Guide", "LeftBump", "RightBump",
        "LeftStick", "RightStick", "DPadLeft", "DPadRight", "DPadUp", "DPadDown"
    };
    for (size_t index = 0; index < std::size(names); ++index) {
        lua_pushinteger(l, static_cast<lua_Integer>(index + 1));
        lua_setfield(l, -2, names[index]);
    }
    lua_pushcfunction(l, buttonDown);
    lua_setfield(l, -2, "isButtonDown");
    lua_newtable(l);
    for (size_t index = 0; index < std::size(names); ++index) {
        lua_pushstring(l, names[index]);
        lua_rawseti(l, -2, static_cast<lua_Integer>(index + 1));
    }
    lua_pushcclosure(l, [](lua_State* state) {
        lua_pushvalue(state, lua_upvalueindex(1));
        return 1;
    }, 1);
    lua_setfield(l, -2, "getButtons");
    lua_setglobal(l, "JoypadButton");

    luaL_newmetatable(l, axisClass);
    const luaL_Reg axisMethods[] = {
        {"getValue", axisValue<false>}, {"getValueX", axisValue<false>},
        {"getValueY", axisValue<true>}, {nullptr, nullptr}
    };
    luaL_setfuncs(l, axisMethods, 0);
    lua_pushvalue(l, -1);
    lua_setfield(l, -2, "__index");
    lua_pop(l, 1);

    lua_newtable(l);
    addAxis(l, "LeftStickX", 0);
    addAxis(l, "LeftStickY", 1);
    addAxis(l, "RightStickX", 2);
    addAxis(l, "RightStickY", 3);
    addAxis(l, "LeftTrigger", 4);
    addAxis(l, "RightTrigger", 5);
    lua_setglobal(l, "JoypadAxis1d");
    lua_newtable(l);
    addAxis(l, "LeftStick", 0, 1);
    addAxis(l, "RightStick", 2, 3);
    lua_setglobal(l, "JoypadAxis2d");

    lua_pushcfunction(l, connected);
    lua_setglobal(l, "isJoypadConnected");
    lua_pushcfunction(l, buttonCount);
    lua_setglobal(l, "getButtonCount");
    lua_pushcfunction(l, [](lua_State* current) { lua_pushinteger(current, 1); return 1; });
    lua_setglobal(l, "getMaxActivePlayers");
}
}
