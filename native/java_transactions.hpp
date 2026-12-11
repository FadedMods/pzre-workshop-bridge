#pragma once

#include "runtime.hpp"
#include <jni.h>

struct lua_State;

namespace pzre {
bool bindJavaTransactions(JavaVM* vm, JNIEnv* env, const ItemModules& modules) noexcept;
bool publishJavaSafehouses(lua_State* l, JNIEnv* env);
void publishJavaTransactionWorld(const unsigned char* image) noexcept;
bool allowJavaInventoryTransfer(const unsigned char* image, void* context, uint32_t source, uint32_t destination,
    bool enterLuaScope = false) noexcept;
}
