#pragma once

#include <cstdint>

struct lua_State;

namespace pzre {
class LuaTraits {
public:
    void expose(lua_State* l);
    void beginFrame(const unsigned char* base, int64_t playerGeneration) noexcept;
    void endFrame() noexcept { image = nullptr; }
    int pushPlayerTraits(lua_State* l) const;
    int pushPlayerHasTrait(lua_State* l) const;

private:
    const unsigned char* image = nullptr;
    int64_t generation = 0;

    static const LuaTraits& checkActive(lua_State* l);
    static int knownTraits(lua_State* l);
    static int hasTrait(lua_State* l);
    static int addTrait(lua_State* l);
    static int mutuallyExclusiveTraits(lua_State* l);
};
}
