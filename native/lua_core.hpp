#pragma once

#include <jni.h>
#include <string>
#include <string_view>

struct lua_State;

namespace pzre {
struct WindowSize {
    int width = 0;
    int height = 0;
};

WindowSize gameWindowSize() noexcept;
bool projectWorldPoint(double x, double y, double z, double& sx, double& sy) noexcept;
void exposeCore(lua_State* l, const std::string& stockVersion);
int loadStockLua(lua_State* l, std::string_view source, const char* label);
int stockKeyCode(lua_State* l, int argument, bool alternate = false);
bool bindJavaViewport(JNIEnv* env) noexcept;
}
