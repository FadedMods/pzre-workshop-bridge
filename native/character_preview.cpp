#include "lua_api_profile.hpp"
#include "runtime.hpp"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <windows.h>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace pzre {
namespace {
constexpr uintptr_t nativeAvatarFrame = 0x1e8d50;
constexpr uintptr_t nativeAvatarDragging = 0xf9b0f4;
constexpr uintptr_t ef4AvatarFrame = 0x70dd40;
constexpr uintptr_t ef4AvatarDragging = 0x2fbe7c4;
constexpr uintptr_t f95AvatarFrame = 0x72ad60;
constexpr uintptr_t f95AvatarDragging = 0x2fc1674;
constexpr FamilyRva familyAvatarFrame{0x35d380, 0x1166c0, 0x4fc0, 0x3c3e50, 0x628680};
constexpr FamilyRva familyAvatarDragging{0x2967454, 0xc1127c, 0xc1191c, 0x2bd8f5c, 0x306496c};
constexpr double nativeRadiansPerPixel = 0.012;
constexpr double fullTurn = 6.28318530717958647692;

struct PreviewRect {
    float x, y, width, height;
};

using AvatarFrame = void (*)(const void*, const PreviewRect*, void*, int, float, void*, float, uintptr_t, void*);
using Ef4AvatarFrame = uint64_t (*)(const PreviewRect*, const void*, const void*, int32_t, float, int64_t, float,
    uint64_t, void*);

const char previewModule[] = R"lua(
local model = {}
model.__index = model
function model:derive(name)
    local subclass = { Type = name }
    subclass.__index = subclass
    return setmetatable(subclass, self)
end
function model:new(x, y, width, height)
    return setmetatable({x=x, y=y, width=width, height=height, javaObject=self}, self)
end
-- The fork captures the actual pointer and supplies the Lua drag events.
function model:setCapture() end
ISUI3DModel = model

function require(name)
    if name == "ISUI/ISUI3DModel" then return ISUI3DModel end
    if name == "KJCS/KJCS_Core" and KJCS then return KJCS end
    error("native character preview does not provide " .. tostring(name))
end
)lua";

class CharacterPreview {
public:
    explicit CharacterPreview(const std::vector<LuaSource>& sources)
        : state(luaL_newstate(), lua_close)
    {
        if (!characterRotationAvailable())
            throw std::runtime_error("The original KJ Java rotation method is unavailable");
        if (!state)
            throw std::runtime_error("Cannot initialize the preview Lua state");
        lua_State* l = state.get();
        *static_cast<CharacterPreview**>(lua_getextraspace(l)) = this;
        const luaL_Reg libraries[] = {
            {LUA_GNAME, luaopen_base}, {LUA_TABLIBNAME, luaopen_table},
            {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}
        };
        for (const auto& library : libraries) {
            luaL_requiref(l, library.name, library.func, 1);
            lua_pop(l, 1);
        }
        for (const char* name : {"load", "loadfile", "dofile"}) {
            lua_pushnil(l);
            lua_setglobal(l, name);
        }
        lua_newtable(l);
        lua_pushcfunction(l, apiStatus);
        lua_setfield(l, -2, "problem");
        lua_pushcfunction(l, setAngle);
        lua_setfield(l, -2, "setAngle");
        lua_setglobal(l, "KJCSJava");
        execute(previewModule, "PZ: RE character preview");
        load(sources, "KJCS/KJCS_Core");
        load(sources, "KJCS/KJCS_Avatar");
        execute("local avatar = KJCSAvatar:new(0,0,1,1)\n"
                "function nativePreviewDrag(dragging, dx)\n"
                "  if dragging then\n"
                "    if not avatar.mouseDown then avatar:onMouseDown(0, 0) end\n"
                "    if dx ~= 0 then avatar:onMouseMove(dx, 0) end\n"
                "  elseif avatar.mouseDown then avatar:onMouseUpOutside(0, 0) end\n"
                "end",
            "PZ: RE preview attachment");
        lua_getglobal(l, "nativePreviewDrag");
        frame = luaL_ref(l, LUA_REGISTRYINDEX);
    }

    float turn(float nativeYaw, bool dragging)
    {
        if (!std::isfinite(nativeYaw))
            return nativeYaw;
        // The fork updates yaw from captured mouse motion divided by the UI scale.
        const double delta = dragging && previousYaw ? nativeYaw - *previousYaw : 0;
        previousYaw = nativeYaw;
        if (dragging == wasDragging && delta == 0)
            return static_cast<float>(nativeYaw + yawOffset);

        const double previousAngle = angle;
        lua_State* l = state.get();
        lua_rawgeti(l, LUA_REGISTRYINDEX, frame);
        lua_pushboolean(l, dragging);
        lua_pushnumber(l, delta / nativeRadiansPerPixel);
        protect(2);
        wasDragging = dragging;

        // The Java model and the native renderer rotate in opposite directions.
        const double applied = std::remainder(previousAngle - angle, fullTurn);
        yawOffset = std::remainder(yawOffset + applied - delta, fullTurn);
        if (!reported && applied != 0) {
            reported = true;
            const auto turn = std::to_string(applied) + " radians";
            log("Original KJ Lua and Java rotated the native avatar preview", turn.c_str());
        }
        return static_cast<float>(nativeYaw + yawOffset);
    }

private:
    static CharacterPreview& self(lua_State* l)
    {
        return **static_cast<CharacterPreview**>(lua_getextraspace(l));
    }

    static int apiStatus(lua_State* l)
    {
        lua_pushliteral(l, "ok");
        return 1;
    }

    static int setAngle(lua_State* l)
    {
        const double angle = luaL_checknumber(l, 2);
        if (!std::isfinite(angle))
            return luaL_error(l, "invalid preview angle");
        const auto nativeYaw = characterRotation(angle);
        if (!nativeYaw || !std::isfinite(*nativeYaw))
            return luaL_error(l, "KJ Java could not update the preview angle");
        self(l).angle = *nativeYaw;
        lua_pushboolean(l, 1);
        return 1;
    }

    void protect(int arguments)
    {
        lua_State* l = state.get();
        setInstructionHook(l, [](lua_State* active, lua_Debug*) { luaL_error(active, "preview instruction limit exceeded"); }, 2000000);
        const int code = lua_pcall(l, arguments, 0, 0);
        setInstructionHook(l, nullptr, 0);
        if (code != LUA_OK) {
            const char* error = lua_tostring(l, -1);
            throw std::runtime_error(error ? error : "Could not execute the selected preview Lua");
        }
    }

    void execute(std::string_view code, const char* name)
    {
        lua_State* l = state.get();
        if (luaL_loadbufferx(l, code.data(), code.size(), name, "t") != LUA_OK)
            throw std::runtime_error(lua_tostring(l, -1));
        protect(0);
    }

    void load(const std::vector<LuaSource>& sources, const char* module)
    {
        for (const auto& source : sources) {
            if (source.module != module)
                continue;
            std::ifstream file(source.path, std::ios::binary);
            if (!file)
                throw std::runtime_error("The original preview Lua module is unavailable");
            std::string code((std::istreambuf_iterator<char>(file)), {});
            std::string_view body(code);
            if (body.substr(0, 3) == "\xef\xbb\xbf")
                body.remove_prefix(3);
            const std::string label = "@" + source.path.u8string();
            execute(body, label.c_str());
            return;
        }
        throw std::runtime_error("The original preview package is incomplete");
    }

    std::unique_ptr<lua_State, decltype(&lua_close)> state;
    int frame = LUA_NOREF;
    std::optional<float> previousYaw;
    double angle = 0;
    double yawOffset = 0;
    bool wasDragging = false;
    bool reported = false;
};

std::mutex previewMutex;
std::unique_ptr<CharacterPreview> preview;

float adjustPreview(float yaw, bool dragging)
{
    std::lock_guard lock(previewMutex);
    if (!preview)
        return yaw;
    try {
        return preview->turn(yaw, dragging);
    }
    catch (const std::exception& error) {
        log("Character preview stopped", error.what());
        preview.reset();
        return yaw;
    }
}
}

void prepareCharacterPreview(const std::vector<LuaSource>& sources)
{
    std::lock_guard lock(previewMutex);
    preview = std::make_unique<CharacterPreview>(sources);
    log("Original KJ Lua and Java rotation attached to the native avatar preview");
}
}

extern "C" __declspec(dllexport) void PzreCharacterPreview(const void* view, const pzre::PreviewRect* rect,
    void* actor, int lane, float yaw, void* animation, float time, uintptr_t flags, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto draw = reinterpret_cast<pzre::AvatarFrame>(image + pzre::nativeAvatarFrame);
    const bool dragging = image[pzre::nativeAvatarDragging] != 0;
    draw(view, rect, actor, lane, pzre::adjustPreview(yaw, dragging), animation, time, flags, context);
}

extern "C" __declspec(dllexport) uint64_t PzreEf4CharacterPreview(const pzre::PreviewRect* rect,
    const void* layers, const void* appearance, int32_t lane, float yaw, int64_t motion, float seconds,
    uint64_t target, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const bool current = pzre::f95Layout();
    const bool eightE = pzre::eightELayout();
    const auto draw = reinterpret_cast<pzre::Ef4AvatarFrame>(
        image + (eightE ? pzre::familyAvatarFrame.current() : current ? pzre::f95AvatarFrame : pzre::ef4AvatarFrame));
    const auto draggingRva = eightE ? pzre::familyAvatarDragging.current() :
        current ? pzre::f95AvatarDragging : pzre::ef4AvatarDragging;
    const bool dragging = image[draggingRva] != 0;
    return draw(rect, layers, appearance, lane, pzre::adjustPreview(yaw, dragging), motion, seconds, target, context);
}
