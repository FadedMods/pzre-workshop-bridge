#include "lua_keyboard.hpp"
#include "lua_core.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace pzre {
namespace {
struct Key {
    const char* name;
    int code;
    const char* scancode;
};
#include "stock_keys.inc"

struct Sdl {
    using State = const unsigned char* (*)(int*);
    using Focus = void* (*)();
    using Scan = int (*)(const char*);
    using EventCallback = int (*)(void*, void*);
    using Watch = void (*)(EventCallback, void*);
    using Text = void (*)();
    using Active = int (*)();
    HMODULE module = GetModuleHandleW(L"SDL2.dll");
    State state = module ? reinterpret_cast<State>(GetProcAddress(module, "SDL_GetKeyboardState")) : nullptr;
    Focus focus = module ? reinterpret_cast<Focus>(GetProcAddress(module, "SDL_GetKeyboardFocus")) : nullptr;
    Scan scan = module ? reinterpret_cast<Scan>(GetProcAddress(module, "SDL_GetScancodeFromName")) : nullptr;
    Watch watchEvents = module ? reinterpret_cast<Watch>(GetProcAddress(module, "SDL_AddEventWatch")) : nullptr;
    Watch stopWatching = module ? reinterpret_cast<Watch>(GetProcAddress(module, "SDL_DelEventWatch")) : nullptr;
    Text startText = module ? reinterpret_cast<Text>(GetProcAddress(module, "SDL_StartTextInput")) : nullptr;
    Text stopText = module ? reinterpret_cast<Text>(GetProcAddress(module, "SDL_StopTextInput")) : nullptr;
    Active textActive = module ? reinterpret_cast<Active>(GetProcAddress(module, "SDL_IsTextInputActive")) : nullptr;
};

const Sdl& sdl()
{
    static const Sdl api;
    return api;
}

int keyCode(lua_State* l)
{
    std::string name(luaL_checkstring(l, 1));
    for (auto& letter : name) {
        if (letter >= 'a' && letter <= 'z')
            letter = static_cast<char>(letter + 'A' - 'a');
    }
    const auto entry = std::find_if(std::begin(keys), std::end(keys),
        [&](const Key& value) { return name == value.name; });
    lua_pushinteger(l, entry == std::end(keys) ? 0 : entry->code);
    return 1;
}

int keyName(lua_State* l)
{
    const auto code = luaL_checkinteger(l, 1);
    const auto entry = std::find_if(std::begin(keys), std::end(keys),
        [&](const Key& value) { return code == value.code; });
    if (entry == std::end(keys))
        lua_pushnil(l);
    else
        lua_pushstring(l, entry->name);
    return 1;
}
}

LuaKeyboard::~LuaKeyboard()
{
    setTextInputActive(false);
}

void LuaKeyboard::setTextInputActive(bool enabled)
{
    const auto& platform = sdl();
    if (enabled == watchingText || !platform.watchEvents || !platform.stopWatching ||
        !platform.startText || !platform.stopText || !platform.textActive)
        return;
    if (enabled) {
        platform.watchEvents(textEvent, this);
        startedText = !platform.textActive();
        if (startedText)
            platform.startText();
    } else {
        platform.stopWatching(textEvent, this);
        if (startedText)
            platform.stopText();
        startedText = false;
        static_cast<void>(takeTextInput());
    }
    watchingText = enabled;
}

int LuaKeyboard::textEvent(void* context, void* event) noexcept
{
    // SDL2 SDL_TEXTINPUT is a 12-byte header followed by 32 bytes of UTF-8.
    constexpr uint32_t textInput = 0x303;
    uint32_t type = 0;
    std::memcpy(&type, event, sizeof(type));
    if (type != textInput)
        return 1;
    const auto* text = static_cast<const char*>(event) + 12;
    const auto* end = std::find(text, text + 32, '\0');
    auto& keyboard = *static_cast<LuaKeyboard*>(context);
    try {
        const std::lock_guard lock(keyboard.textMutex);
        if (keyboard.pendingText.size() < 4096)
            keyboard.pendingText.append(text, end);
    } catch (...) {}
    return 1;
}

std::string LuaKeyboard::takeTextInput()
{
    const std::lock_guard lock(textMutex);
    return std::exchange(pendingText, {});
}

void LuaKeyboard::expose(lua_State* l)
{
    const auto& platform = sdl();
    lua_newtable(l);
    for (const auto& key : keys) {
        const auto name = std::string("KEY_") + key.name;
        lua_pushinteger(l, key.code);
        lua_setfield(l, -2, name.c_str());
        if (platform.scan && key.code >= 0 && key.code < limit && *key.scancode)
            scans[key.code] = platform.scan(key.scancode);
    }
    lua_pushcfunction(l, keyCode);
    lua_setfield(l, -2, "getKeyIndex");
    lua_pushcfunction(l, keyName);
    lua_setfield(l, -2, "getKeyName");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, keyDown, 1);
    lua_setfield(l, -2, "isKeyDown");
    lua_setglobal(l, "Keyboard");
    lua_newtable(l);
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, keyDown, 1);
    lua_setfield(l, -2, "isKeyDown");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, keyDown, 1);
    lua_setfield(l, -2, "isKeyPressed");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, keyDown, 1);
    lua_setfield(l, -2, "wasKeyDown");
    lua_setglobal(l, "GameKeyboard");
    lua_pushcfunction(l, keyCode);
    lua_setglobal(l, "getKeyCode");
    lua_pushcfunction(l, keyName);
    lua_setglobal(l, "getKeyName");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, keyDown, 1);
    lua_setglobal(l, "isKeyDown");
    const luaL_Reg modifiers[] = {
        {"isCtrlKeyDown", modifierDown<29, 157>}, {"isShiftKeyDown", modifierDown<42, 54>},
        {"isAltKeyDown", modifierDown<56, 184>}, {"isMetaKeyDown", modifierDown<219, 220>}
    };
    for (const auto& modifier : modifiers) {
        lua_pushlightuserdata(l, this);
        lua_pushcclosure(l, modifier.func, 1);
        lua_setglobal(l, modifier.name);
    }
}

bool LuaKeyboard::poll()
{
    const auto& platform = sdl();
    int length = 0;
    const auto* state = platform.state && platform.focus && platform.focus() ? platform.state(&length) : nullptr;
    if (!state) {
        current.fill(false);
        focused = false;
        return false;
    }
    previous = current;
    for (size_t i = 1; i < scans.size(); ++i) {
        const int index = scans[i];
        current[i] = index > 0 && index < length && state[index] != 0;
    }
    if (!focused) {
        previous = current;
        focused = true;
        return false;
    }
    return true;
}

bool LuaKeyboard::changed(int key, Event event) const noexcept
{
    if (event == Event::Pressed)
        return current[key] && !previous[key];
    if (event == Event::Released)
        return !current[key] && previous[key];
    return current[key] && previous[key];
}

int LuaKeyboard::keyDown(lua_State* l)
{
    const auto& keyboard = *static_cast<const LuaKeyboard*>(lua_touserdata(l, lua_upvalueindex(1)));
    const auto pressed = [&keyboard](lua_Integer code) {
        return code > 0 && code < limit && keyboard.current[code];
    };
    const bool binding = lua_istable(l, 1);
    lua_Integer code = 0;
    if (binding)
        code = stockKeyCode(l, 1);
    else if (lua_type(l, 1) == LUA_TSTRING) {
        lua_getglobal(l, "getKeyCode");
        lua_pushvalue(l, 1);
        lua_call(l, 1, 1);
        code = lua_tointeger(l, -1);
        lua_pop(l, 1);
    } else
        code = luaL_checkinteger(l, 1);
    const bool down = binding ? pressed(code) || pressed(stockKeyCode(l, 1, true)) : pressed(code);
    lua_pushboolean(l, down);
    return 1;
}

template <int Left, int Right>
int LuaKeyboard::modifierDown(lua_State* l)
{
    const auto& keyboard = *static_cast<const LuaKeyboard*>(lua_touserdata(l, lua_upvalueindex(1)));
    lua_pushboolean(l, keyboard.current[Left] || keyboard.current[Right]);
    return 1;
}
}
