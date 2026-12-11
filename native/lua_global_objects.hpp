#pragma once

struct lua_State;

namespace pzre {
class LuaGlobalObjects {
public:
    void expose(lua_State* l);
    void load(lua_State* l);
    void save(lua_State* l) const;
    void clear(lua_State* l);

private:
    int callbacks = -2;
    bool loaded = false;
};
}
