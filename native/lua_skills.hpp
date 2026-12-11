#pragma once

#include <cstdint>
#include <string_view>

struct lua_State;

namespace pzre {
uint8_t nativeSkillId(std::string_view id) noexcept;
uint8_t checkNativePerk(lua_State* l, int index);
void pushNativePerk(lua_State* l, uint8_t id);

class LuaSkills {
public:
    void expose(lua_State* l);
    void beginFrame(const unsigned char* image, void* context, int64_t generation) noexcept;
    void endFrame() noexcept;
    int pushXp(lua_State* l);
    int pushLevel(lua_State* l);

private:
    static LuaSkills& checkedXp(lua_State* l);
    static int getXp(lua_State* l);
    static int getPerkBoost(lua_State* l);
    static int getMultiplier(lua_State* l);
    static int addXp(lua_State* l);
    static int addXpNoMultiplier(lua_State* l);
    int award(lua_State* l, bool multiplier);
    const unsigned char* image = nullptr;
    void* context = nullptr;
    int64_t generation = 0;
};
}
