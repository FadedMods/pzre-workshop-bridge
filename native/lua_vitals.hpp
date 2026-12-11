#pragma once

#include <cstdint>

struct lua_State;

namespace pzre {
class LuaVitals {
public:
    void expose(lua_State* l);
    void beginFrame(const unsigned char* image, void* context, int64_t generation, bool writable) noexcept;
    int pushStats(lua_State* l) const;
    int pushMoodles(lua_State* l) const;
    int pushNutrition(lua_State* l) const;

private:
    static const LuaVitals& checked(lua_State* l, const char* type);
    static int moodleLevel(lua_State* l);
    static int moodleIsMax(lua_State* l);
    static int moodlePolarity(lua_State* l);
    static int moodleText(lua_State* l);
    static int statGet(lua_State* l);
    static int statSet(lua_State* l);
    static int nutritionGet(lua_State* l);
    static int nutritionSet(lua_State* l);
    int level(int index) const noexcept;

    const unsigned char* image = nullptr;
    unsigned char* actor = nullptr;
    void* context = nullptr;
    int64_t generation = 0;
    bool writable = false;
};
}
