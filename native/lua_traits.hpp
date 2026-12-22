#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace pzre {
class LuaTraits {
public:
    void expose(lua_State* l);
    void beginFrame(const unsigned char* base, int64_t playerGeneration) noexcept;
    void endFrame() noexcept { image = nullptr; }
    int pushPlayerTraits(lua_State* l) const;
    int pushPlayerHasTrait(lua_State* l) const;
    void loadProfessions(const std::filesystem::path& file);
    int pushProfessionId(lua_State* l) const;
    int pushSkillRecipes(lua_State* l) const;

private:
    const unsigned char* image = nullptr;
    int64_t generation = 0;
    // Only definition indices are stable during a frame. The active bits
    // can be changed by another Lua call, including CharacterTraits.add.
    mutable std::map<std::string, size_t, std::less<>> traitIndices;
    mutable bool indexed = false;
    size_t traitIndex(std::string_view id) const;
    std::vector<std::string> professions;
    std::map<std::string, std::string, std::less<>> professionRecipes, traitRecipes;

    static const LuaTraits& checkActive(lua_State* l);
    static int knownTraits(lua_State* l);
    static int hasTrait(lua_State* l);
    static int addTrait(lua_State* l);
    static int mutuallyExclusiveTraits(lua_State* l);
};
}
