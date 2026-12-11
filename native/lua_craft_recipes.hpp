#pragma once

#include <functional>

struct lua_State;

namespace pzre {
class LuaInventory;
struct DryingCraftTest;
void exposeCraftRecipe(lua_State* l, LuaInventory& inventory);
void addCraftRecipeLookup(lua_State* l);
// The runner receives a prepared function and arguments and preserves lua_pcall's stack and status contract.
using LuaCraftCallbackRunner = std::function<int(lua_State*, int arguments, int results, const char* source)>;
void dispatchDryingRecipeCallbacks(lua_State* l, LuaInventory& inventory, const LuaCraftCallbackRunner& run);
void dispatchHandcraftRecipeCallbacks(lua_State* l, LuaInventory& inventory, int character,
    const LuaCraftCallbackRunner& run);
bool runDryingRecipeTest(lua_State* l, LuaInventory& inventory, const DryingCraftTest& selected, int character,
    const LuaCraftCallbackRunner& run);
}
