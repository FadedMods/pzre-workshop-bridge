#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct lua_State;

namespace pzre {
class LuaGrid;

class LuaMapObjects {
public:
    // The protected caller consumes a function and its IsoObject argument from the stack.
    using Invoke = void (*)(lua_State*, const char* label);

    void expose(lua_State* l, LuaGrid& grid, Invoke invoke);
    void dispatch(lua_State* l, LuaGrid& grid);
    void tileAdded(lua_State* l, LuaGrid& grid, int x, int y, int z);

private:
    enum Phase { New, Load };
    struct Callback {
        int priority;
        int reference;
        std::string label;
    };
    using SpriteCallbacks = std::map<std::string, std::vector<Callback>, std::less<>>;

    static int registerCallback(lua_State* l);
    static int reset(lua_State* l);
    void add(lua_State* l, Phase phase, std::string sprite, int priority);
    void dispatchSquare(lua_State* l, LuaGrid& grid, int x, int y, int z, Phase phase);

    std::array<SpriteCallbacks, 2> callbacks;
    Invoke invoke = nullptr;
};
}
