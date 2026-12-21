#pragma once
#include <string_view>

struct lua_State;

namespace pzre {
void exposeRegistries(lua_State* l);
std::string_view checkItemTag(lua_State* l, int argument);
std::string_view checkItemType(lua_State* l, int argument);
void pushItemType(lua_State* l, std::string_view id);
void pushAmmoType(lua_State* l, std::string_view id);
void pushItemTag(lua_State* l, std::string_view id);
void pushBodyLocation(lua_State* l, std::string_view id);
std::string_view checkIsoFlag(lua_State* l, int argument);
std::string_view checkCharacterTrait(lua_State* l, int argument);
void pushCharacterTrait(lua_State* l, std::string_view id);
int checkNativeMoodle(lua_State* l, int argument);
bool isFoodMoodle(lua_State* l, int argument);
std::string_view moodleTranslationName(lua_State* l, int argument);
}
