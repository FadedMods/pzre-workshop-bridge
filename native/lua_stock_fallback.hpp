#pragma once

struct lua_State;

namespace pzre {

// The safety net for stock API the bridge does not implement. Build 42 exposes about 1,000 Java classes and 760
// global functions to Lua; a mod that calls one the bridge lacks used to stop at "attempt to call a nil value",
// losing the rest of that function. With workshop-bridge/runtime/stock-lua-api.tsv (the game's API with return
// types, from tools/api-audit/StockApi.java), every class metatable the bridge registers under a stock class name,
// every stock class table in _G, and _G itself answer a missing stock name with a stand-in that returns its type's
// default: false, 0, "", nil, an empty ArrayList, one table per object for KahluaTable, and a placeholder object
// for Class.new. Each name is logged and recorded in loaded.tsv ("api-fallback") the first time it is used.
// Lookups the bridge answers cost nothing extra; the fallback runs only where Lua would have found nil.
// Safe to call again: tables already covered are skipped.
void installStockFallback(lua_State* l) noexcept;

// Whether the value at index is one of the fallback's stand-ins (the API dump lists them apart).
bool isStockFallbackStub(lua_State* l, int index) noexcept;

}
