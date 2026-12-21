#pragma once

#include <cstdint>
#include <jni.h>

struct lua_State;

namespace pzre {
class ItemEdits;

class LuaBodyDamage {
public:
    void expose(lua_State* l, const ItemEdits& itemDefinitions);
    void beginFrame(const unsigned char* image, int64_t generation) noexcept;
    void endFrame() noexcept { body = nullptr; }
    int pushPlayerBodyDamage(lua_State* l) const;
    void pushPlayerHealth(lua_State* l) const;
    float timedActionTimeModifier() const noexcept;

private:
    static const LuaBodyDamage& checked(lua_State* l, int64_t generation);
    static const unsigned char* checkedBody(lua_State* l, int64_t generation);
    static int parts(lua_State* l);
    static int part(lua_State* l);
    static int listGet(lua_State* l);
    static int listSize(lua_State* l);
    static int partType(lua_State* l);
    static int partField(lua_State* l);
    static int bodyField(lua_State* l);
    static int bodyPartHealth(lua_State* l);
    static int infected(lua_State* l);
    static int editPart(lua_State* l);
    static int setBodyBandage(lua_State* l);
    static int setPartBandage(lua_State* l);
    static int setPartSplint(lua_State* l);
    static int getPartCareItem(lua_State* l);
    static int setPartCareItem(lua_State* l);
    static int thermoregulator(lua_State* l);
    static int thermalNode(lua_State* l);
    static int thermalField(lua_State* l);
    int applyBandage(lua_State* l, int index, int args) const;

    const ItemEdits* items = nullptr;
    const unsigned char* body = nullptr;
    int64_t generation = 0;
};

bool bindJavaBodyDamage(JNIEnv* env, const ItemEdits& itemDefinitions) noexcept;
void publishJavaBodyDamage(const unsigned char* image, uint64_t revision) noexcept;
void retireJavaBodyDamage() noexcept;
}
