#include "lua_grid.hpp"
#include "mod_profiler.hpp"
#include "lua_grid_route.hpp"
#include "actor_status.hpp"
#include "animation_variables.hpp"
#include "lua_actor_states.hpp"
#include "lua_array_list.hpp"
#include "lua_inventory.hpp"
#include "lua_item_visuals.hpp"
#include "lua_mod_data.hpp"
#include "lua_tile_objects.hpp"
#include "lua_wardrobe.hpp"
#include "native_survivors.hpp"
#include "zombie_melee.hpp"
#include "zombie_updates.hpp"
#include "zombie_visuals.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace pzre {
namespace {
constexpr char listClass[] = "pzre.ZombieList";
constexpr char zombieClass[] = "pzre.IsoZombie";
constexpr char pathClass[] = "pzre.ZombiePathFindBehavior2";
char pathRegistry;
constexpr char humanVisualClass[] = "pzre.ZombieHumanVisual";
constexpr char dummyClass[] = "pzre.IsoDummyCameraCharacter";
constexpr char slotClass[] = "pzre.ZombieAttackSlot";
constexpr char deb8VariableSlotClass[] = "pzre.ZombieVariableSlot";
constexpr char attachmentListClass[] = "pzre.ZombieAttachedItems";
constexpr char attachmentClass[] = "pzre.ZombieAttachedItem";
constexpr char jawLocation[] = "JawStab";
constexpr char fakeDeathModData[] = "bridge:zombie-fake-deaths";
constexpr char controlModData[] = "bridge:controlled-zombies";
char listKey;
char variableTablesKey;

enum Query { X, Y, Z, Dead, ActionName, Square, Target, TargetKnown, OnFloor, Crawling, Climbing, Falling, FakeDead,
    FacingTarget, KnockedDown, CurrentState, IsCurrentState, UnderVehicle, Female, OutfitId, Health, Skeleton,
    ReanimatedPlayer, WasFakeDead, UsingWornItems, CanWalk, CrawlerType, Ragdoll, OnlineId,
    Forward, ForwardX, ForwardY, Useless, Exists, IsMoving };
enum PathMethod { Behavior, PathF, PathTile, Cancel, Reset, Started, Cancelled, TargetX, TargetY, TargetZ,
    SetSpeed, Speed, SetRunning, Running, SetSprinting, Sprinting };
struct ZombiePath {
    uint32_t id = 0;
    int64_t generation = 0;
    float x = 0, y = 0, speed = 1;
    int z = 0;
    bool active = false, started = false, running = false, sprinting = false;
    std::vector<GridRoute::Tile> route;
    size_t waypoint = 0;
};
constexpr int pathSlot = 5;
enum Motion { PathToPlayer, Move, Fence, Window };
enum Posture { ToggleCrawl, SetCrawler, SetCanWalk };
enum VariableForm { Slot, Boolean, String, Float };
enum Variable { Attack, Bite, Moving, Path, Unknown };
enum SkinMethod { GetSkin, SetSkin, SetSkinIndex };
enum GroomingMethod { HairModel, HairColor, SetHairModel, SetBeardModel, SetHairColor };
enum AttachmentQuery { AttachmentCount, AttachmentEmpty, AttachmentAt, FindAttachment };
constexpr int humanVisualSlot = 3;
constexpr int attachmentListSlot = 4;
constexpr int visualItemList = 2;
constexpr int visualBodyList = 3;

struct HumanVisual {
    int32_t skin = -1;
    uint64_t wardrobeRevision = 0;
    std::optional<int64_t> hair;
    std::optional<int64_t> beard;
    std::optional<std::array<float, 3>> hairTint;
};

struct ZombieHandle {
    int64_t generation;
    ZombieState last;
    const void* boundCollection = nullptr;
    ZombieSwitchRef attack;
    ZombieSwitchRef bite;
    mutable size_t snapshotIndex = static_cast<size_t>(-1);

    void unbind() noexcept
    {
        if (boundCollection)
            unbindEf4ZombieMelee(boundCollection, last.id, bite);
        boundCollection = nullptr;
        attack.reset();
    }

    ~ZombieHandle() { unbind(); }
};

struct AttackSlot {
    ZombieSwitchRef value;
    bool detached;
};

struct JawAttachment {
    int64_t generation;
    uint32_t item;
};

LuaGrid& grid(lua_State* l)
{
    return *static_cast<LuaGrid*>(lua_touserdata(l, lua_upvalueindex(1)));
}

void checkList(lua_State* l, const unsigned char* image, int64_t generation)
{
    const auto* list = static_cast<const int64_t*>(luaL_checkudata(l, 1, listClass));
    if (!image || *list != generation)
        luaL_error(l, "The zombie list belongs to a world that is no longer active");
}

ZombieHandle& checkedZombie(lua_State* l, int index, const unsigned char* image, int64_t generation)
{
    auto& handle = *static_cast<ZombieHandle*>(luaL_checkudata(l, index, zombieClass));
    if (!image || handle.generation != generation)
        luaL_error(l, "The zombie belongs to a world that is no longer active");
    return handle;
}

Variable variable(lua_State* l, int index)
{
    const char* key = luaL_checkstring(l, index);
    if (_stricmp(key, "bAttack") == 0) return Attack;
    if (_stricmp(key, "ZombieBiteDone") == 0) return Bite;
    if (_stricmp(key, "bMoving") == 0) return Moving;
    if (_stricmp(key, "bPathfind") == 0) return Path;
    return Unknown;
}

ZombieSwitch switchValue(lua_State* l, int index)
{
    if (lua_isboolean(l, index))
        return lua_toboolean(l, index) ? ZombieSwitch::On : ZombieSwitch::Off;
    if (lua_type(l, index) == LUA_TNUMBER && std::isfinite(lua_tonumber(l, index)))
        return lua_tonumber(l, index) != 0 ? ZombieSwitch::On : ZombieSwitch::Off;
    if (lua_type(l, index) == LUA_TSTRING) {
        const char* value = lua_tostring(l, index);
        if (_stricmp(value, "true") == 0) return ZombieSwitch::On;
        if (_stricmp(value, "false") == 0) return ZombieSwitch::Off;
    }
    luaL_argerror(l, index, "expected a boolean animation value");
    return ZombieSwitch::Native;
}

ZombieSwitch current(const ZombieSwitchRef& value) noexcept
{
    return value ? value->load(std::memory_order_relaxed) : ZombieSwitch::Native;
}

int pushValue(lua_State* l, ZombieSwitch value, int form)
{
    if (form == String)
        lua_pushstring(l, value == ZombieSwitch::Native ? "" : value == ZombieSwitch::On ? "true" : "false");
    else if (form == Float)
        lua_pushnumber(l, value == ZombieSwitch::On ? 1.0 : 0.0);
    else
        lua_pushboolean(l, value == ZombieSwitch::On);
    return 1;
}

void retain(lua_State* l, int index, const ZombieHandle& handle, bool retained)
{
    index = lua_absindex(l, index);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &listKey);
    const auto* list = static_cast<const int64_t*>(luaL_testudata(l, -1, listClass));
    if (list && *list == handle.generation) {
        if (lua_getiuservalue(l, -1, 2) == LUA_TTABLE) {
            if (retained)
                lua_pushvalue(l, index);
            else
                lua_pushnil(l);
            lua_rawseti(l, -2, handle.last.id);
        }
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
}

const ZombieState* findZombie(const std::vector<ZombieState>& zombies, uint32_t id)
{
    const auto found = std::lower_bound(zombies.begin(), zombies.end(), id,
        [](const ZombieState& zombie, uint32_t id) { return zombie.id < id; });
    return found != zombies.end() && found->id == id ? &*found : nullptr;
}

bool matchingGarments(const std::vector<ZombieGarment>& a, const std::vector<ZombieGarment>& b) noexcept
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(ZombieGarment)) == 0);
}

const ZombieState* lookupZombie(const std::vector<ZombieState>& zombies, const ZombieHandle& handle)
{
    if (handle.snapshotIndex < zombies.size() && zombies[handle.snapshotIndex].id == handle.last.id)
        return &zombies[handle.snapshotIndex];
    const auto* found = findZombie(zombies, handle.last.id);
    handle.snapshotIndex = found ? static_cast<size_t>(found - zombies.data()) : static_cast<size_t>(-1);
    return found;
}

bool refresh(lua_State* l, int index, ZombieHandle& handle, const std::vector<ZombieState>& zombies,
    const ZombieState** foundOut = nullptr)
{
    const auto* found = lookupZombie(zombies, handle);
    if (foundOut)
        *foundOut = found;
    const bool alive = found && !found->dead;
    if (handle.boundCollection && (!alive || found->collection != handle.boundCollection)) {
        handle.unbind();
        if (handle.bite)
            handle.bite->store(ZombieSwitch::Native, std::memory_order_relaxed);
        retain(l, index, handle, false);
    }
    if (found)
        handle.last = *found;
    return alive;
}

std::optional<bool> nativeAnimationFlag(const ZombieState& zombie, std::string_view key) noexcept
{
    const auto mode = zombie.mode;
    if (key == "battack") return mode == ZombieMode::Attack || mode == ZombieMode::AttackVehicle;
    if (key == "bpathfind") return mode == ZombieMode::Path;
    if (key == "bmoving") return mode == ZombieMode::Walk || mode == ZombieMode::Toward || mode == ZombieMode::Path ||
        mode == ZombieMode::Lunge;
    if (key == "iscrawling" || key == "bcrawling") return zombie.crawling;
    return std::nullopt;
}

void pushVariableTable(lua_State* l, uint32_t actor, bool create)
{
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &variableTablesKey) != LUA_TTABLE) {
        if (!create)
            return;
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &variableTablesKey);
    }
    if (lua_rawgeti(l, -1, actor) == LUA_TNIL && create) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, actor);
    }
    lua_remove(l, -2);
}

void pushVariableSlot(lua_State* l, int owner, std::string_view key)
{
    if (lua_getiuservalue(l, owner, 1) != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_setiuservalue(l, owner, 1);
    }
    const auto cache = lua_gettop(l);
    lua_pushlstring(l, key.data(), key.size());
    if (lua_rawget(l, cache) == LUA_TNIL) {
        lua_pop(l, 1);
        lua_newuserdatauv(l, 1, 2);
        luaL_setmetatable(l, deb8VariableSlotClass);
        lua_pushvalue(l, owner);
        lua_setiuservalue(l, -2, 1);
        lua_pushlstring(l, key.data(), key.size());
        lua_setiuservalue(l, -2, 2);
        lua_pushlstring(l, key.data(), key.size());
        lua_pushvalue(l, -2);
        lua_rawset(l, cache);
    }
    lua_remove(l, cache);
}

int variableResult(lua_State* l, int form, int fallback)
{
    const auto type = lua_type(l, -1);
    if (form == Boolean) {
        const bool value = type == LUA_TBOOLEAN ? lua_toboolean(l, -1) != 0 :
            type == LUA_TNUMBER ? lua_tonumber(l, -1) != 0 :
            type == LUA_TSTRING ? _stricmp(lua_tostring(l, -1), "true") == 0 : fallback && lua_toboolean(l, fallback) != 0;
        lua_pushboolean(l, value);
    } else if (form == Float) {
        int valid = 0;
        const auto value = lua_tonumberx(l, -1, &valid);
        lua_pushnumber(l, type == LUA_TBOOLEAN ? static_cast<double>(lua_toboolean(l, -1)) :
            valid && std::isfinite(value) ? value : fallback ? luaL_optnumber(l, fallback, 0) : 0);
    } else if (type == LUA_TBOOLEAN) {
        lua_pushstring(l, lua_toboolean(l, -1) ? "true" : "false");
    } else if (!lua_tolstring(l, -1, nullptr)) {
        lua_pushliteral(l, "");
    }
    return 1;
}

AttackSlot& pushAttackSlot(lua_State* l, int owner, bool detached, bool original = false)
{
    owner = lua_absindex(l, owner);
    if (!detached && !original) {
        if (lua_getiuservalue(l, owner, 2) == LUA_TUSERDATA)
            return *static_cast<AttackSlot*>(lua_touserdata(l, -1));
        lua_pop(l, 1);
    }
    if (lua_getiuservalue(l, owner, 1) == LUA_TUSERDATA)
        return *static_cast<AttackSlot*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    auto* memory = lua_newuserdatauv(l, sizeof(AttackSlot), detached ? 0 : 1);
    const auto value = detached ? ZombieSwitch::Off : ZombieSwitch::Native;
    auto& slot = *new (memory) AttackSlot{std::make_shared<std::atomic<ZombieSwitch>>(value), detached};
    luaL_setmetatable(l, slotClass);
    if (!detached) {
        lua_pushvalue(l, owner);
        lua_setiuservalue(l, -2, 1);
    }
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, owner, 1);
    return slot;
}

ZombieSwitch attackValue(const AttackSlot& slot, const ZombieHandle* owner) noexcept
{
    const auto value = current(slot.value);
    if (value != ZombieSwitch::Native)
        return value;
    return owner && owner->last.mode == ZombieMode::Attack ? ZombieSwitch::On : ZombieSwitch::Off;
}

void requireAuthority(lua_State* l, const void* context)
{
    if (!context || networkRole() != NetworkRole::Standalone)
        luaL_error(l, "Zombie animation writes require the standalone simulation");
}

void applyBinding(lua_State* l, int index, ZombieHandle& handle, const ZombieSwitchRef& attack)
{
    if (!handle.bite)
        handle.bite = std::make_shared<std::atomic<ZombieSwitch>>(ZombieSwitch::Native);
    if (!bindEf4ZombieMelee(handle.last.collection, handle.last.id, attack, handle.bite))
        luaL_error(l, "The zombie melee binding is unavailable");
    handle.attack = attack;
    handle.boundCollection = handle.last.collection;
    retain(l, index, handle, true);
}

void releaseIdleBinding(lua_State* l, int index, ZombieHandle& handle)
{
    if (current(handle.attack) == ZombieSwitch::Native && current(handle.bite) == ZombieSwitch::Native) {
        handle.unbind();
        retain(l, index, handle, false);
    }
}

int makeDummy(lua_State* l)
{
    for (int index = 1; index <= 3; ++index)
        luaL_checknumber(l, index);
    lua_newuserdatauv(l, 1, 1);
    luaL_setmetatable(l, dummyClass);
    return 1;
}

template<typename T>
int destroy(lua_State* l)
{
    static_cast<T*>(lua_touserdata(l, 1))->~T();
    return 0;
}

const char* actionName(const ZombieState& zombie) noexcept
{
    constexpr const char* names[] = {
        "idle", "walktoward", "walktoward", "pathfind", "lunge", "turn", "attack", "thump", "climb",
        "staggerback", "eatbody", "falldown", "onground", "getup", "attackvehicle", "getdown", "falling", "fakedead"
    };
    if (zombie.mode == ZombieMode::Climb) {
        if (zombie.climb == ZombieClimb::Fence) return "climbfence";
        if (zombie.climb == ZombieClimb::Window) return "climbwindow";
    }
    const auto index = static_cast<unsigned>(zombie.mode);
    return index < sizeof names / sizeof *names ? names[index] : "";
}

const char* actionState(const ZombieState& zombie) noexcept
{
    switch (zombie.mode) {
    case ZombieMode::Idle: return "ZombieIdleState";
    case ZombieMode::Walk:
    case ZombieMode::Toward: return "WalkTowardState";
    case ZombieMode::Path: return "PathFindState";
    case ZombieMode::Lunge: return "LungeState";
    case ZombieMode::Attack: return "AttackState";
    case ZombieMode::Climb:
        if (zombie.climb == ZombieClimb::Fence) return "ClimbOverFenceState";
        if (zombie.climb == ZombieClimb::Window) return "ClimbThroughWindowState";
        break;
    default: break;
    }
    return nullptr;
}

bool facingTarget(const ZombieState& zombie, const PlayerState* player) noexcept
{
    if (!player || player->dead || !zombie.targetsLocalPlayer)
        return false;
    const float dx = player->x - zombie.x;
    const float dy = player->y - zombie.y;
    const float length = std::hypot(dx, dy);
    return length == 0.f || (dx * zombie.facingX + dy * zombie.facingY) / length >= 0.8f;
}
}

void LuaGrid::exposeZombies(lua_State* l)
{
    const auto method = [&](const char* name, lua_CFunction callback, int kind = 0) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, kind);
        lua_pushcclosure(l, callback, 2);
        lua_setfield(l, -2, name);
    };
    const auto object = [l](const char* key, const char* name, lua_CFunction collect = nullptr) {
        luaL_newmetatable(l, key);
        lua_pushstring(l, name);
        lua_setfield(l, -2, "__metatable");
        if (collect) {
            lua_pushcfunction(l, collect);
            lua_setfield(l, -2, "__gc");
        }
        lua_newtable(l);
    };
    const auto finishObject = [l] {
        lua_setfield(l, -2, "__index");
        lua_pop(l, 1);
    };
    object(listClass, "ArrayList");
    method("size", zombieListSize);
    method("isEmpty", zombieListSize, 1);
    method("get", zombieListGet);
    finishObject();

    if (nativeZombieAppearanceAvailable()) {
        observeDeb8ZombieVisuals();
        object(humanVisualClass, "HumanVisual");
        method("getSkinTexture", zombieSkinTexture, GetSkin);
        method("setSkinTextureName", zombieSkinTexture, SetSkin);
        method("getBodyVisuals", zombieVisualList, visualBodyList);
        method("getHairModel", zombieHair);
        method("getHairColor", zombieHair, 1);
        if (eightELayout()) {
            method("setSkinTextureIndex", zombieSkinTexture, SetSkinIndex);
            method("setHairModel", zombieHair, SetHairModel);
            method("setBeardModel", zombieHair, SetBeardModel);
            method("setHairColor", zombieHair, SetHairColor);
        }
        finishObject();
        object(attachmentListClass, "AttachedItems");
        method("size", zombieAttachmentList, AttachmentCount);
        method("isEmpty", zombieAttachmentList, AttachmentEmpty);
        method("get", zombieAttachmentList, AttachmentAt);
        method("getItem", zombieAttachmentList, FindAttachment);
        finishObject();
        object(attachmentClass, "AttachedItem");
        method("getLocation", zombieAttachmentValue);
        method("getItem", zombieAttachmentValue, 1);
        finishObject();
        object(deb8VariableSlotClass, "IAnimationVariableSlot");
        method("getValueBool", deb8ZombieVariable, Boolean);
        method("getValueFloat", deb8ZombieVariable, Float);
        method("getValueString", deb8ZombieVariable, String);
        method("setValue", deb8ZombieSetVariable);
        method("clear", deb8ZombieSetVariable, 1);
        method("getKey", [](lua_State* state) { lua_getiuservalue(state, 1, 2); return 1; });
        finishObject();
    }

    object(zombieClass, "IsoZombie", destroy<ZombieHandle>);
    method("getX", zombieValue, X);
    method("getY", zombieValue, Y);
    method("getZ", zombieValue, Z);
    method("getHealth", zombieValue, Health);
    method("isDead", zombieValue, Dead);
    if (fiveAcLayout() || eightELayout())
        method("getOnlineID", zombieValue, OnlineId);
    if (eightELayout()) {
        lua_pushlightuserdata(l, this);
        lua_pushcclosure(l, createZombie, 1);
        lua_setglobal(l, "createZombie");
        method("getForwardDirection", zombieValue, Forward);
        method("getForwardDirectionX", zombieValue, ForwardX);
        method("getForwardDirectionY", zombieValue, ForwardY);
        method("isUseless", zombieValue, Useless);
        method("isExistInTheWorld", zombieValue, Exists);
        method("isMoving", zombieValue, IsMoving);
        method("getID", zombieValue, OnlineId);
        method("getCurrentState", zombieValue, CurrentState);
        method("isCurrentState", zombieValue, IsCurrentState);
        method("getPathFindBehavior2", zombiePath, Behavior);
        method("pathToLocationF", zombiePath, PathF);
        method("pathToLocation", zombiePath, PathTile);
        method("setSpeedMod", zombiePath, SetSpeed);
        method("getSpeedMod", zombiePath, Speed);
        method("setRunning", zombiePath, SetRunning);
        method("isRunning", zombiePath, Running);
        method("setSprinting", zombiePath, SetSprinting);
        method("isSprinting", zombiePath, Sprinting);
        method("getTarget", zombieValue, Target);
        method("isTargetLocationKnown", zombieValue, TargetKnown);
        method("GetVariable", deb8ZombieVariable, String);
        method("SetVariable", deb8ZombieSetVariable);
        method("setX", editZombie, static_cast<int>(ZombieEdit::X));
        method("setY", editZombie, static_cast<int>(ZombieEdit::Y));
        method("setZ", editZombie, static_cast<int>(ZombieEdit::Z));
        method("setTargetAndCurrentDirection", editZombie, static_cast<int>(ZombieEdit::Facing));
        method("setHealth", editZombie, static_cast<int>(ZombieEdit::Health));
        method("setFemale", editZombie, static_cast<int>(ZombieEdit::Female));
        method("setFemaleEtc", editZombie, static_cast<int>(ZombieEdit::Female));
        method("setUseless", editZombie, static_cast<int>(ZombieEdit::Useless));
        method("setTarget", editZombie, static_cast<int>(ZombieEdit::ClearTarget));
        method("removeFromWorld", editZombie, static_cast<int>(ZombieEdit::Remove));
        method("removeFromSquare", editZombie, static_cast<int>(ZombieEdit::Remove));
    }
    if (nativeZombieAppearanceAvailable()) {
        method("isFemale", zombieValue, Female);
        method("isCrawling", zombieValue, Crawling);
        method("isCanWalk", zombieValue, CanWalk);
        method("isRagdoll", zombieValue, Ragdoll);
        method("getCrawlerType", zombieValue, CrawlerType);
        method("toggleCrawling", zombiePosture, ToggleCrawl);
        method("setCrawler", zombiePosture, SetCrawler);
        method("setCanWalk", zombiePosture, SetCanWalk);
        method("isFakeDead", zombieValue, FakeDead);
        method("isSkeleton", zombieValue, Skeleton);
        method("isReanimatedPlayer", zombieValue, ReanimatedPlayer);
        method("wasFakeDead", zombieValue, WasFakeDead);
        method("isUsingWornItems", zombieValue, UsingWornItems);
        method("isOnFloor", zombieValue, OnFloor);
        method("isKnockedDown", zombieValue, KnockedDown);
        method("isbFalling", zombieValue, Falling);
        method("getActionStateName", zombieValue, ActionName);
        method("getCurrentSquare", zombieValue, Square);
        method("getSquare", zombieValue, Square);
        method("getPersistentOutfitID", zombieValue, OutfitId);
        method("getHumanVisual", zombieHumanVisual);
        method("getItemVisuals", zombieVisualList, visualItemList);
        method("getAttachedItems", zombieAttachments);
        method("getAttachedItem", zombieAttachments, 1);
        method("resetModelNextFrame", zombieResetModel);
        method("getModData", zombieModData);
        method("hasModData", zombieModData, 1);
        method("getVariable", deb8ZombieVariable, Slot);
        method("getVariableBoolean", deb8ZombieVariable, Boolean);
        method("getVariableString", deb8ZombieVariable, String);
        method("getVariableFloat", deb8ZombieVariable, Float);
        method("setVariable", deb8ZombieSetVariable);
        method("clearVariable", deb8ZombieSetVariable, 1);
    }
    if (!ef4Layout()) {
        finishObject();
        if (eightELayout()) {
            object(pathClass, "PathFindBehavior2", destroy<ZombiePath>);
            method("pathToLocationF", zombiePath, PathF);
            method("pathToLocation", zombiePath, PathTile);
            method("cancel", zombiePath, Cancel);
            method("reset", zombiePath, Reset);
            method("hasStartedMoving", zombiePath, Started);
            method("getIsCancelled", zombiePath, Cancelled);
            method("getTargetX", zombiePath, TargetX);
            method("getTargetY", zombiePath, TargetY);
            method("getTargetZ", zombiePath, TargetZ);
            finishObject();
        }
        return;
    }
    method("getActionStateName", zombieValue, ActionName);
    method("getCurrentSquare", zombieValue, Square);
    method("getSquare", zombieValue, Square);
    method("getCurrentState", zombieValue, CurrentState);
    method("isCurrentState", zombieValue, IsCurrentState);
    method("getTarget", zombieValue, Target);
    method("isTargetLocationKnown", zombieValue, TargetKnown);
    method("isOnFloor", zombieValue, OnFloor);
    method("isCrawling", zombieValue, Crawling);
    method("isClimbing", zombieValue, Climbing);
    method("isbFalling", zombieValue, Falling);
    method("isFakeDead", zombieValue, FakeDead);
    method("isKnockedDown", zombieValue, KnockedDown);
    method("isFacingTarget", zombieValue, FacingTarget);
    method("isUnderVehicle", zombieValue, UnderVehicle);
    method("pathToCharacter", zombieMotion, PathToPlayer);
    method("moveUnmodded", zombieMotion, Move);
    method("climbOverFence", zombieMotion, Fence);
    method("climbThroughWindow", zombieMotion, Window);
    method("climbThroughWindowFrame", zombieMotion, Window);
    method("getVariable", zombieVariable, Slot);
    method("getVariableBoolean", zombieVariable, Boolean);
    method("getVariableString", zombieVariable, String);
    method("getVariableFloat", zombieVariable, Float);
    method("setVariable", zombieSetVariable);
    method("clearVariable", zombieSetVariable, 1);
    finishObject();

    object(slotClass, "IAnimationVariableSlot", destroy<AttackSlot>);
    method("getValueBool", zombieSlotValue, Boolean);
    method("getValueString", zombieSlotValue, String);
    method("getValueFloat", zombieSlotValue, Float);
    method("getKey", [](lua_State* state) { lua_pushliteral(state, "battack"); return 1; });
    method("setValue", zombieSlotSet);
    method("clear", zombieSlotSet, 1);
    finishObject();

    object(dummyClass, "IsoDummyCameraCharacter");
    method("getVariable", zombieVariable, Slot);
    method("getVariableBoolean", zombieVariable, Boolean);
    method("getVariableString", zombieVariable, String);
    method("getVariableFloat", zombieVariable, Float);
    method("setVariable", zombieSetVariable);
    method("clearVariable", zombieSetVariable, 1);
    finishObject();
    lua_newtable(l);
    method("new", makeDummy);
    lua_setglobal(l, "IsoDummyCameraCharacter");

    if (lua_getglobal(l, "IsoCamera") != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
    }
    method("getCameraCharacter", cameraCharacter);
    method("setCameraCharacter", cameraCharacter, 1);
    lua_setglobal(l, "IsoCamera");
}

void LuaGrid::retireZombies(lua_State* l) noexcept
{
    resetWorkshopZombies();
    lua_pushnil(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &pathRegistry);
    clearEf4ZombieMelee();
    clearEf4ZombieMotion();
    lua_rawgetp(l, LUA_REGISTRYINDEX, &listKey);
    if (luaL_testudata(l, -1, listClass)) {
        lua_pushnil(l);
        lua_setiuservalue(l, -2, 2);
    }
    lua_pop(l, 1);
    lua_pushnil(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &listKey);
}

void LuaGrid::restoreDeb8ZombieHistory(lua_State* l)
{
    resetWorkshopZombies();
    if (eightELayout()) {
        peekObjectModData(l, controlModData);
        if (lua_istable(l, -1)) {
            loadZombies();
            for (auto& actor : zombies) {
                lua_rawgeti(l, -1, actor.id);
                if (lua_toboolean(l, -1))
                    editWorkshopZombie(zombieImage, context, actor, ZombieEdit::Useless, 1);
                lua_pop(l, 1);
            }
        }
        lua_pop(l, 1);
    }
    lua_pushnil(l);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &variableTablesKey);
    peekObjectModData(l, fakeDeathModData);
    if (lua_istable(l, -1)) {
        lua_pushnil(l);
        while (lua_next(l, -2)) {
            const auto id = lua_tointeger(l, -2);
            if (id > 0 && id <= UINT32_MAX && lua_toboolean(l, -1))
                noteDeb8ZombieFakeDeath(static_cast<uint32_t>(id));
            lua_pop(l, 1);
        }
    }
    lua_pop(l, 1);
}

void LuaGrid::saveDeb8ZombieHistory(lua_State* l)
{
    if (eightELayout()) {
        lua_newtable(l);
        for (const auto& actor : zombieSnapshot()) {
            if (!actor.dead && workshopZombieControlled(actor.id)) {
                lua_pushboolean(l, true);
                lua_rawseti(l, -2, actor.id);
            }
        }
        if (modDataTableHasEntries(l, -1))
            setObjectModData(l, controlModData, -1);
        else
            removeObjectModData(l, controlModData);
        lua_pop(l, 1);
    }
    const auto history = deb8ZombieFakeDeaths();
    if (history.empty()) {
        removeObjectModData(l, fakeDeathModData);
        return;
    }
    lua_newtable(l);
    for (const auto id : history) {
        lua_pushboolean(l, true);
        lua_rawseti(l, -2, id);
    }
    setObjectModData(l, fakeDeathModData, -1);
    lua_pop(l, 1);
}

void LuaGrid::pushZombieList(lua_State* l) const
{
    if (!zombieImage) {
        lua_pushnil(l);
        return;
    }
    lua_rawgetp(l, LUA_REGISTRYINDEX, &listKey);
    const auto* existing = static_cast<const int64_t*>(luaL_testudata(l, -1, listClass));
    if (!existing || *existing != generation) {
        lua_pop(l, 1);
        auto* listGeneration = static_cast<int64_t*>(lua_newuserdatauv(l, sizeof(int64_t), 2));
        *listGeneration = generation;
        luaL_setmetatable(l, listClass);
        lua_newtable(l);
        lua_newtable(l);
        lua_pushliteral(l, "v");
        lua_setfield(l, -2, "__mode");
        lua_setmetatable(l, -2);
        lua_setiuservalue(l, -2, 1);
        lua_newtable(l);
        lua_setiuservalue(l, -2, 2);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &listKey);
    }
}

int LuaGrid::zombieList(lua_State* l)
{
    grid(l).pushZombieList(l);
    return 1;
}

int LuaGrid::zombieListSize(lua_State* l)
{
    auto& world = grid(l);
    checkList(l, world.zombieImage, world.generation);
    const auto& currentZombies = world.zombieSnapshot();
    if (lua_tointeger(l, lua_upvalueindex(2)) == 0)
        lua_pushinteger(l, static_cast<lua_Integer>(currentZombies.size()));
    else
        lua_pushboolean(l, currentZombies.empty());
    return 1;
}

int LuaGrid::zombieListGet(lua_State* l)
{
    auto& world = grid(l);
    checkList(l, world.zombieImage, world.generation);
    const lua_Integer index = luaL_checkinteger(l, 2);
    const auto& currentZombies = world.zombieSnapshot();
    if (index < 0 || static_cast<size_t>(index) >= currentZombies.size()) {
        lua_pushnil(l);
        return 1;
    }
    world.pushZombie(l, currentZombies[static_cast<size_t>(index)]);
    return 1;
}

void LuaGrid::pushZombie(lua_State* l, const ZombieState& zombie) const
{
    pushZombieList(l);
    lua_getiuservalue(l, -1, 1);
    lua_remove(l, -2);
    lua_rawgeti(l, -1, zombie.id);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        auto* memory = lua_newuserdatauv(l, sizeof(ZombieHandle), eightELayout() ? pathSlot :
            nativeZombieAppearanceAvailable() ? attachmentListSlot : 2);
        new (memory) ZombieHandle{generation, zombie, nullptr, {}, {}};
        luaL_setmetatable(l, zombieClass);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, zombie.id);
    }
    lua_remove(l, -2);
}

const ZombieState* LuaGrid::findUpdatedZombie(uint32_t id, const void* collection)
{
    const auto* found = findZombie(zombieSnapshot(), id);
    return found && found->collection == collection ? found : nullptr;
}

const ZombieState* LuaGrid::zombieArgument(lua_State* l, int index)
{
    const auto* handle = static_cast<const ZombieHandle*>(luaL_testudata(l, index, zombieClass));
    if (!handle || !zombieImage || handle->generation != generation)
        return nullptr;
    return lookupZombie(zombieSnapshot(), *handle);
}

int LuaGrid::zombieAttachments(lua_State* l)
{
    auto& world = grid(l);
    checkedZombie(l, 1, world.zombieImage, world.generation);
    if (lua_tointeger(l, lua_upvalueindex(2))) {
        const std::string_view location(luaL_checkstring(l, 2));
        const auto* zombie = world.zombieArgument(l, 1);
        world.inventory->pushItemById(l, zombie && location == jawLocation ? zombie->jawItem : 0);
        return 1;
    }
    if (lua_getiuservalue(l, 1, attachmentListSlot) == LUA_TUSERDATA)
        return 1;
    lua_pop(l, 1);
    lua_newuserdatauv(l, 1, 1);
    luaL_setmetatable(l, attachmentListClass);
    lua_pushvalue(l, 1);
    lua_setiuservalue(l, -2, 1);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, attachmentListSlot);
    return 1;
}

int LuaGrid::zombieAttachmentList(lua_State* l)
{
    auto& world = grid(l);
    luaL_checkudata(l, 1, attachmentListClass);
    lua_getiuservalue(l, 1, 1);
    checkedZombie(l, -1, world.zombieImage, world.generation);
    const auto* zombie = world.zombieArgument(l, -1);
    const uint32_t item = zombie ? zombie->jawItem : 0;
    lua_pop(l, 1);
    bool occupied;
    {
        const ReadableScope memory;
        occupied = nativeInventoryItem(world.zombieImage, item).has_value();
    }
    switch (lua_tointeger(l, lua_upvalueindex(2))) {
    case AttachmentCount: lua_pushinteger(l, occupied ? 1 : 0); break;
    case AttachmentEmpty: lua_pushboolean(l, !occupied); break;
    case FindAttachment:
        world.inventory->pushItemById(l, std::string_view(luaL_checkstring(l, 2)) == jawLocation ? item : 0);
        break;
    case AttachmentAt:
        if (luaL_checkinteger(l, 2) != 0 || !occupied)
            return luaL_argerror(l, 2, "attachment index out of bounds");
        *static_cast<JawAttachment*>(lua_newuserdatauv(l, sizeof(JawAttachment), 0)) = {world.generation, item};
        luaL_setmetatable(l, attachmentClass);
        break;
    }
    return 1;
}

int LuaGrid::zombieAttachmentValue(lua_State* l)
{
    auto& world = grid(l);
    const auto& part = *static_cast<const JawAttachment*>(luaL_checkudata(l, 1, attachmentClass));
    if (!world.zombieImage || part.generation != world.generation)
        return luaL_error(l, "The attachment belongs to a world that is no longer active");
    if (lua_tointeger(l, lua_upvalueindex(2)))
        world.inventory->pushItemById(l, part.item);
    else
        lua_pushstring(l, jawLocation);
    return 1;
}

int LuaGrid::zombieHumanVisual(lua_State* l)
{
    auto& world = grid(l);
    checkedZombie(l, 1, world.zombieImage, world.generation);
    if (lua_getiuservalue(l, 1, humanVisualSlot) == LUA_TUSERDATA)
        return 1;
    lua_pop(l, 1);
    new (lua_newuserdatauv(l, sizeof(HumanVisual), 4)) HumanVisual{};
    luaL_setmetatable(l, humanVisualClass);
    lua_pushvalue(l, 1);
    lua_setiuservalue(l, -2, 1);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, humanVisualSlot);
    return 1;
}

int LuaGrid::zombieSkinTexture(lua_State* l)
{
    auto& world = grid(l);
    auto& assigned = static_cast<HumanVisual*>(luaL_checkudata(l, 1, humanVisualClass))->skin;
    const int method = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    lua_getiuservalue(l, 1, 1);
    const auto* zombie = world.zombieArgument(l, -1);
    lua_pop(l, 1);
    if (!zombie)
        return luaL_error(l, "The visual belongs to a zombie that is no longer active");
    if (method == SetSkinIndex) {
        const auto index = luaL_checkinteger(l, 2);
        if (index < 0 || index > 4)
            return 0;
        lua_pushfstring(l, "%sBody0%d", zombie->female ? "Female" : "Male", static_cast<int>(index + 1));
        lua_replace(l, 2);
    }
    if (method == SetSkin || method == SetSkinIndex) {
        if (lua_isnoneornil(l, 2)) {
            assigned = -1;
        } else {
            size_t size = 0;
            const char* name = luaL_checklstring(l, 2, &size);
            auto selected = findWardrobeTexture(l, {name, size});
            if (!selected && eightELayout())
                selected = workshopHumanSkin({name, size}, world.context);
            if (!selected)
                return luaL_argerror(l, 2, "skin texture is unavailable in the native wardrobe");
            assigned = *selected;
        }
        lua_pushvalue(l, 2);
        lua_setiuservalue(l, 1, 4);
        return 0;
    }
    if (assigned >= 0 && lua_getiuservalue(l, 1, 4) == LUA_TSTRING)
        return 1;
    const auto texture = assigned >= 0 ? std::optional<uint16_t>(static_cast<uint16_t>(assigned)) : deb8ZombieSkin(*zombie);
    if (!texture)
        lua_pushnil(l);
    else
        pushWardrobeTexture(l, *texture);
    return 1;
}

int LuaGrid::zombieVisualList(lua_State* l)
{
    auto& world = grid(l);
    const int slot = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    if (slot == visualItemList)
        zombieHumanVisual(l);
    else
        lua_pushvalue(l, 1);
    const int visual = lua_gettop(l);
    auto& handle = *static_cast<HumanVisual*>(luaL_checkudata(l, visual, humanVisualClass));
    lua_getiuservalue(l, visual, 1);
    const auto* zombie = world.zombieArgument(l, -1);
    lua_pop(l, 1);
    if (!zombie)
        return luaL_error(l, "The visual belongs to a zombie that is no longer active");

    const auto native = deb8ZombieWardrobe(*zombie);
    if (native && handle.wardrobeRevision != native->revision) {
        pushItemVisuals(l, native->items);
        lua_setiuservalue(l, visual, visualItemList);
        pushItemVisuals(l, native->overlays);
        lua_setiuservalue(l, visual, visualBodyList);
        handle.wardrobeRevision = native->revision;
    }
    if (lua_getiuservalue(l, visual, slot) == LUA_TNIL) {
        lua_pop(l, 1);
        pushItemVisualsList(l);
        lua_pushvalue(l, -1);
        lua_setiuservalue(l, visual, slot);
    }
    return 1;
}

int LuaGrid::zombieHair(lua_State* l)
{
    auto& world = grid(l);
    auto& visual = *static_cast<HumanVisual*>(luaL_checkudata(l, 1, humanVisualClass));
    lua_getiuservalue(l, 1, 1);
    const auto* zombie = world.zombieArgument(l, -1);
    lua_pop(l, 1);
    if (!zombie)
        return luaL_error(l, "The visual belongs to a zombie that is no longer active");
    const auto method = lua_tointeger(l, lua_upvalueindex(2));
    if (method == SetHairModel || method == SetBeardModel) {
        const auto style = workshopGroomingStyle(luaL_optstring(l, 2, ""), zombie->female, method == SetBeardModel);
        if (style)
            (method == SetBeardModel ? visual.beard : visual.hair) = *style;
        return 0;
    }
    if (method == SetHairColor) {
        luaL_checktype(l, 2, LUA_TTABLE);
        std::array<float, 3> tint{};
        constexpr const char* keys[] = {"r", "g", "b"};
        for (size_t i = 0; i < tint.size(); ++i) {
            lua_getfield(l, 2, keys[i]);
            const auto v = luaL_checknumber(l, -1);
            luaL_argcheck(l, std::isfinite(v), 2, "hair color must be finite");
            tint[i] = static_cast<float>(std::clamp(v, 0., 1.));
            lua_pop(l, 1);
        }
        visual.hairTint = tint;
        return 0;
    }
    const auto native = deb8ZombieWardrobe(*zombie);
    if (method == HairColor) {
        if (visual.hairTint)
            pushImmutableColor(l, *visual.hairTint);
        else if (native)
            pushImmutableColor(l, native->hairTint);
        else
            lua_pushnil(l);
    } else {
        const auto name = deb8ZombieHairName(visual.hair.value_or(native ? native->hair : -1));
        lua_pushlstring(l, name.empty() ? "" : name.data(), name.size());
    }
    return 1;
}

int LuaGrid::zombieResetModel(lua_State* l)
{
    auto& world = grid(l);
    checkedZombie(l, 1, world.zombieImage, world.generation);
    const auto* zombie = world.zombieArgument(l, 1);
    if (!zombie || zombie->dead)
        return 0;
    lua_getiuservalue(l, 1, humanVisualSlot);
    const int visual = lua_gettop(l);
    const auto* handle = static_cast<const HumanVisual*>(luaL_testudata(l, visual, humanVisualClass));
    const auto texture = handle && handle->skin >= 0 ? std::optional<uint16_t>(static_cast<uint16_t>(handle->skin)) : std::nullopt;
    std::optional<ZombieWardrobe> update;
    if (handle && handle->wardrobeRevision != 0) {
        const auto native = deb8ZombieWardrobe(*zombie);
        if (!native || native->revision != handle->wardrobeRevision)
            return luaL_error(l, "Read the current zombie wardrobe before changing it");
        lua_getiuservalue(l, visual, visualItemList);
        auto items = readItemVisuals(l, lua_gettop(l));
        lua_pop(l, 1);
        lua_getiuservalue(l, visual, visualBodyList);
        auto overlays = readItemVisuals(l, lua_gettop(l));
        lua_pop(l, 1);
        if (handle->hair || handle->hairTint || handle->beard || !matchingGarments(native->items, items) ||
            !matchingGarments(native->overlays, overlays)) {
            update = ZombieWardrobe{std::move(items), std::move(overlays), handle->hair.value_or(native->hair),
                handle->hairTint.value_or(native->hairTint), native->revision, {}, handle->beard.value_or(native->beard)};
            separateModeledOverlays(l, *update, zombie->female);
        }
    }
    if (!queueDeb8ZombieLook(*zombie, texture, std::move(update)))
        return luaL_error(l, "The native zombie model is still loading");
    return 0;
}

void LuaGrid::indexZombieTiles()
{
    if (zombieTilesIndexed)
        return;
    const auto& currentZombies = zombieSnapshot();
    const float mapEdge = static_cast<float>(worldTileLimit());
    zombiesByTile.clear();
    zombiesByTile.reserve(currentZombies.size());
    for (size_t index = 0; index < currentZombies.size(); ++index) {
        const auto& zombie = currentZombies[index];
        if (zombie.x >= 0.f && zombie.x < mapEdge && zombie.y >= 0.f && zombie.y < mapEdge &&
            zombie.z >= -32.f && zombie.z < 32.f) {
            const auto key = tileKey(static_cast<int>(zombie.x), static_cast<int>(zombie.y),
                static_cast<int>(std::floor(zombie.z)));
            zombiesByTile.emplace_back(key, index);
        }
    }
    std::sort(zombiesByTile.begin(), zombiesByTile.end());
    zombieTilesIndexed = true;
}

bool LuaGrid::hasTileOccupants(int x, int y, int z)
{
    const auto key = tileKey(x, y, z);
    if (playerTile == key)
        return true;
    indexZombieTiles();
    const auto entry = std::lower_bound(zombiesByTile.begin(), zombiesByTile.end(), key,
        [](const auto& indexed, uint64_t target) { return indexed.first < target; });
    return (entry != zombiesByTile.end() && entry->first == key) || hasNativeSurvivorAt(x, y, z);
}

void LuaGrid::pushMovingObjects(lua_State* l, int x, int y, int z)
{
    indexZombieTiles();
    const uint64_t key = tileKey(x, y, z);
    pushArrayList(l);
    const int list = lua_gettop(l);
    if (playerTile == key) {
        localPlayer(l);
        if (!lua_isnil(l, -1))
            appendArrayList(l, list, -1);
        lua_pop(l, 1);
    }
    for (auto entry = std::lower_bound(zombiesByTile.begin(), zombiesByTile.end(), key,
        [](const auto& indexed, uint64_t key) { return indexed.first < key; });
        entry != zombiesByTile.end() && entry->first == key; ++entry) {
        pushZombie(l, zombies[entry->second]);
        appendArrayList(l, list, -1);
        lua_pop(l, 1);
    }
}

int LuaGrid::zombiePath(lua_State* l)
{
    auto& world = grid(l);
    const auto op = lua_tointeger(l, lua_upvalueindex(2));
    auto* path = static_cast<ZombiePath*>(luaL_testudata(l, 1, pathClass));
    if (!path) {
        auto& handle = checkedZombie(l, 1, world.zombieImage, world.generation);
        if (lua_getiuservalue(l, 1, pathSlot) != LUA_TUSERDATA) {
            lua_pop(l, 1);
            path = new (lua_newuserdatauv(l, sizeof(ZombiePath), 1)) ZombiePath{};
            path->generation = world.generation;
            path->id = handle.last.id;
            luaL_setmetatable(l, pathClass);
            lua_pushvalue(l, 1);
            lua_setiuservalue(l, -2, 1);
            lua_pushvalue(l, -1);
            lua_setiuservalue(l, 1, pathSlot);
        } else {
            path = static_cast<ZombiePath*>(lua_touserdata(l, -1));
        }
    } else {
        lua_pushvalue(l, 1);
    }
    if (!world.zombieImage || path->generation != world.generation)
        return luaL_error(l, "The path belongs to an inactive world");
    switch (op) {
    case Behavior: return 1;
    case Started: lua_pushboolean(l, path->started); return 1;
    case Cancelled: lua_pushboolean(l, !path->active); return 1;
    case TargetX: lua_pushnumber(l, path->x); return 1;
    case TargetY: lua_pushnumber(l, path->y); return 1;
    case TargetZ: lua_pushinteger(l, path->z); return 1;
    case Speed: lua_pushnumber(l, path->speed); return 1;
    case SetSpeed: {
        const auto speed = static_cast<float>(luaL_checknumber(l, 2));
        if (std::isfinite(speed))
            path->speed = std::clamp(speed, 0.f, 5.f);
        return 0;
    }
    case SetRunning: path->running = lua_toboolean(l, 2) != 0; return 0;
    case Running: lua_pushboolean(l, path->running); return 1;
    case SetSprinting: path->sprinting = lua_toboolean(l, 2) != 0; return 0;
    case Sprinting: lua_pushboolean(l, path->sprinting); return 1;
    }
    requireAuthority(l, world.context);
    path->active = path->started = false;
    path->route.clear();
    path->waypoint = 0;
    if (op == Cancel || op == Reset)
        return 0;
    const float offset = op == PathTile ? 0.5f : 0.f;
    const float x = static_cast<float>(luaL_checknumber(l, 2)) + offset;
    const float y = static_cast<float>(luaL_checknumber(l, 3)) + offset;
    const float z = static_cast<float>(luaL_checknumber(l, 4));
    if (!(x >= 0 && y >= 0 && x < worldTileLimit() && y < worldTileLimit() && z >= -32 && z < 32))
        return 0;
    const auto* actor = findZombie(world.zombieSnapshot(), path->id);
    if (!actor || actor->dead)
        return 0;
    path->x = x;
    path->y = y;
    path->z = static_cast<int>(std::floor(z));
    const GridRoute::Tile origin{static_cast<int>(actor->x), static_cast<int>(actor->y),
        static_cast<int>(std::floor(actor->z))};
    path->route = GridRoute(world).findRoute(actor->x, actor->y, origin,
        {static_cast<int>(x), static_cast<int>(y), path->z});
    if (path->route.empty())
        return 0;
    path->active = true;
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &pathRegistry) != LUA_TTABLE) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &pathRegistry);
    }
    lua_pushvalue(l, -2);
    lua_rawseti(l, -2, path->id);
    return 0;
}

void LuaGrid::advanceZombiePaths(lua_State* l, float seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0 || !context || networkRole() != NetworkRole::Standalone)
        return;
    if (lua_rawgetp(l, LUA_REGISTRYINDEX, &pathRegistry) != LUA_TTABLE) {
        lua_pop(l, 1);
        return;
    }
    lua_pushnil(l);
    while (lua_next(l, -2)) {
        auto& path = *static_cast<ZombiePath*>(lua_touserdata(l, -1));
        loadZombies();
        const auto actor = std::lower_bound(zombies.begin(), zombies.end(), path.id,
            [](const ZombieState& state, uint32_t id) { return state.id < id; });
        if (actor == zombies.end() || actor->id != path.id || actor->dead || path.generation != generation ||
            static_cast<int>(std::floor(actor->z)) != path.z)
            path.active = false;
        if (path.active && (actor->mode == ZombieMode::Idle || actor->mode == ZombieMode::Walk ||
            actor->mode == ZombieMode::Path || actor->mode == ZombieMode::Toward)) {
            float travel = std::min(seconds, 0.25f) * path.speed *
                (path.sprinting ? 4.5f : path.running ? 3.f : 1.5f);
            while (path.active && travel > 0) {
                const auto tile = path.route[path.waypoint];
                const bool last = path.waypoint + 1 == path.route.size();
                const float dx = (last ? path.x : static_cast<float>(tile.x) + 0.5f) - actor->x;
                const float dy = (last ? path.y : static_cast<float>(tile.y) + 0.5f) - actor->y;
                const float distance = std::hypot(dx, dy);
                const float scale = travel >= distance ? 1.f : travel / distance;
                const float x = actor->x + dx * scale, y = actor->y + dy * scale;
                const GridRoute::Tile from{static_cast<int>(actor->x), static_cast<int>(actor->y), path.z};
                const GridRoute::Tile next{static_cast<int>(x), static_cast<int>(y), path.z};
                if (!(next == from) && !GridRoute(*this).canStep(from, next)) {
                    path.active = false;
                    break;
                }
                if (distance > 0.0001f) {
                    if (!editWorkshopZombie(zombieImage, context, *actor, ZombieEdit::X, x) ||
                        !editWorkshopZombie(zombieImage, context, *actor, ZombieEdit::Y, y)) {
                        path.active = false;
                        break;
                    }
                    editWorkshopZombie(zombieImage, context, *actor, ZombieEdit::Facing, dx, dy);
                    path.started = true;
                    zombieTilesIndexed = false;
                }
                travel -= distance;
                if (travel >= 0 && ++path.waypoint == path.route.size())
                    path.active = false;
            }
        }
        if (!path.active) {
            path.started = false;
            lua_pushnil(l);
            lua_rawseti(l, -4, path.id);
        }
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
}

int LuaGrid::createZombie(lua_State* l)
{
    auto& world = grid(l);
    const auto x = static_cast<float>(luaL_checknumber(l, 1));
    const auto y = static_cast<float>(luaL_checknumber(l, 2));
    const auto z = static_cast<float>(luaL_checknumber(l, 3));
    float dx = 0, dy = 1;
    if (lua_istable(l, 6)) {
        lua_getfield(l, 6, "x");
        lua_getfield(l, 6, "y");
        dx = static_cast<float>(luaL_optnumber(l, -2, 0));
        dy = static_cast<float>(luaL_optnumber(l, -1, 1));
        lua_pop(l, 2);
    }
    if (const auto id = createWorkshopZombie(world.zombieImage, world.context, x, y, z, dx, dy)) {
        world.zombiesLoaded = world.zombieTilesIndexed = false;
        if (const auto* actor = findZombie(world.zombieSnapshot(), *id)) {
            world.pushZombie(l, *actor);
            return 1;
        }
    }
    lua_pushnil(l);
    return 1;
}

int LuaGrid::editZombie(lua_State* l)
{
    auto& world = grid(l);
    auto& handle = checkedZombie(l, 1, world.zombieImage, world.generation);
    requireAuthority(l, world.context);
    const auto edit = static_cast<ZombieEdit>(lua_tointeger(l, lua_upvalueindex(2)));
    float value = 0, second = 0;
    if (edit == ZombieEdit::ClearTarget) {
        if (!lua_isnoneornil(l, 2))
            return 0;
    } else if (edit == ZombieEdit::Useless || edit == ZombieEdit::Female) {
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        value = static_cast<float>(lua_toboolean(l, 2));
    } else if (edit != ZombieEdit::Remove) {
        value = static_cast<float>(luaL_checknumber(l, 2));
        if (edit == ZombieEdit::Facing)
            second = static_cast<float>(luaL_checknumber(l, 3));
    }
    world.loadZombies();
    const auto actor = std::lower_bound(world.zombies.begin(), world.zombies.end(), handle.last.id,
        [](const ZombieState& state, uint32_t id) { return state.id < id; });
    if (actor == world.zombies.end() || actor->id != handle.last.id)
        return 0;
    if (!editWorkshopZombie(world.zombieImage, world.context, *actor, edit, value, second))
        return 0;
    handle.last = *actor;
    if (edit == ZombieEdit::Remove) {
        world.zombiesLoaded = false;
        removeObjectModData(l, "zombie:" + std::to_string(actor->id));
        if (lua_rawgetp(l, LUA_REGISTRYINDEX, &variableTablesKey) == LUA_TTABLE) {
            lua_pushnil(l);
            lua_rawseti(l, -2, actor->id);
        }
        lua_pop(l, 1);
    }
    if (edit == ZombieEdit::X || edit == ZombieEdit::Y || edit == ZombieEdit::Z || edit == ZombieEdit::Remove)
        world.zombieTilesIndexed = false;
    return 0;
}

int LuaGrid::zombieValue(lua_State* l)
{
    auto& world = grid(l);
    if (modApiCounts) ++modApiCounts->zombies;
    auto& handle = checkedZombie(l, 1, world.zombieImage, world.generation);
    const auto& zombiesNow = world.zombieSnapshot();
    const ZombieState* found = nullptr;
    const bool alive = refresh(l, 1, handle, zombiesNow, &found);
    const auto& at = handle.last;
    switch (lua_tointeger(l, lua_upvalueindex(2))) {
    case X: lua_pushnumber(l, at.x); break;
    case Y: lua_pushnumber(l, at.y); break;
    case Z: lua_pushnumber(l, at.z); break;
    case Health: lua_pushnumber(l, at.health); break;
    case Dead: lua_pushboolean(l, at.dead); break;
    case OnlineId: lua_pushinteger(l, at.id); break;
    case Useless: lua_pushboolean(l, alive && workshopZombieControlled(at.id)); break;
    case Exists: lua_pushboolean(l, found != nullptr); break;
    case IsMoving: lua_pushboolean(l, alive && nativeAnimationFlag(at, "bmoving").value_or(false)); break;
    case ForwardX: lua_pushnumber(l, at.facingX); break;
    case ForwardY: lua_pushnumber(l, at.facingY); break;
    case Forward:
        lua_getglobal(l, "Vector2");
        lua_getfield(l, -1, "new");
        lua_pushnumber(l, at.facingX);
        lua_pushnumber(l, at.facingY);
        lua_call(l, 2, 1);
        break;
    case Female: lua_pushboolean(l, at.female); break;
    case OutfitId: lua_pushinteger(l, at.outfitId); break;
    case ActionName: lua_pushstring(l, actionName(at)); break;
    case Square:
        // A controlled row can outlive the terrain around it. Its position
        // and occupants remain authoritative. Ordinary getGridSquare calls
        // and pathfinding still require the actual chunk to be loaded.
        if (alive && eightELayout() && workshopZombieControlled(at.id))
            world.pushKnownSquare(l, at.x, at.y, at.z);
        else if (eightELayout() && !found)
            lua_pushnil(l);
        else
            world.pushSquare(l, at.x, at.y, at.z);
        break;
    case Target:
        if (alive && at.targetsLocalPlayer)
            return world.localPlayer(l);
        lua_pushnil(l);
        break;
    case TargetKnown: lua_pushboolean(l, alive && at.targetLocationKnown); break;
    case OnFloor: {
        bool onFloor = false;
        if (nativeZombieAppearanceAvailable()) {
            const ReadableScope memory;
            onFloor = deb8ZombieOnFloor(world.zombieImage, world.context, at);
        } else {
            const ReadableScope memory;
            const auto target = findEf4ZombieCombatTarget(world.image, world.context, at.id, at.x, at.y);
            onFloor = target && ef4ZombieOnFloor(world.image, world.context, *target);
        }
        lua_pushboolean(l, onFloor);
        break;
    }
    case Crawling: lua_pushboolean(l, at.crawling); break;
    case CanWalk: lua_pushboolean(l, !at.willCrawl); break;
    case CrawlerType: lua_pushinteger(l, at.crawling ? 1 : 0); break;
    // The fork uses animation clips for zombie poses, including falls and deaths.
    case Ragdoll: lua_pushboolean(l, false); break;
    case Climbing: lua_pushboolean(l, at.mode == ZombieMode::Climb); break;
    case Falling: lua_pushboolean(l, at.mode == ZombieMode::Falling); break;
    case FakeDead: lua_pushboolean(l, at.fakeDead || at.mode == ZombieMode::FakeDead); break;
    case Skeleton: lua_pushboolean(l, deb8ZombieIsSkeleton(at)); break;
    case ReanimatedPlayer: {
        bool result;
        {
            const ReadableScope memory;
            result = deb8ZombieHasPlayerOrigin(world.zombieImage, at.id);
        }
        lua_pushboolean(l, result);
        break;
    }
    case WasFakeDead: lua_pushboolean(l, deb8ZombieWasFakeDead(at)); break;
    case UsingWornItems: {
        bool result;
        {
            const ReadableScope memory;
            result = at.dead || deb8ZombieWasFakeDead(at) || deb8ZombieHasPlayerOrigin(world.zombieImage, at.id) ||
                deb8ZombieHasWornItems(world.zombieImage, at.id);
        }
        lua_pushboolean(l, result);
        break;
    }
    case KnockedDown:
        lua_pushboolean(l, at.mode == ZombieMode::Fall || at.mode == ZombieMode::Ground || at.mode == ZombieMode::GetUp);
        break;
    case FacingTarget: lua_pushboolean(l, alive && facingTarget(at, world.playerPosition)); break;
    case UnderVehicle:
        if (alive)
            world.loadVehicles();
        lua_pushboolean(l, alive && ef4PointUnderVehicle(world.image, world.context, world.vehicles, at.x, at.y, at.z));
        break;
    case CurrentState: pushLuaActorState(l, actionState(at)); break;
    case IsCurrentState:
        luaL_checkany(l, 2);
        pushLuaActorState(l, actionState(at));
        lua_pushboolean(l, !lua_isnil(l, -1) && lua_rawequal(l, 2, -1));
        break;
    }
    return 1;
}

int LuaGrid::zombieModData(lua_State* l)
{
    auto& world = grid(l);
    auto& zombie = checkedZombie(l, 1, world.zombieImage, world.generation);
    const auto key = "zombie:" + std::to_string(zombie.last.id);
    if (lua_tointeger(l, lua_upvalueindex(2))) {
        peekObjectModData(l, key);
        const bool hasValues = modDataTableHasEntries(l, -1);
        lua_pop(l, 1);
        lua_pushboolean(l, hasValues);
    } else {
        pushObjectModData(l, key);
    }
    return 1;
}

int LuaGrid::zombieMotion(lua_State* l)
{
    auto& world = grid(l);
    auto& handle = checkedZombie(l, 1, world.image, world.generation);
    if (!world.context || networkRole() != NetworkRole::Standalone)
        return luaL_error(l, "Zombie movement requires the standalone simulation");
    if (!refresh(l, 1, handle, world.zombieSnapshot()))
        return 0;

    const auto operation = lua_tointeger(l, lua_upvalueindex(2));
    switch (operation) {
    case PathToPlayer: {
        luaL_checkany(l, 2);
        world.localPlayer(l);
        const bool local = world.playerPosition && !lua_isnil(l, -1) && lua_rawequal(l, 2, -1);
        lua_pop(l, 1);
        if (!local)
            return luaL_argerror(l, 2, "expected the active local player");
        queueEf4ZombiePath(handle.last, world.image + ef4PlayerRva, *world.playerPosition);
        break;
    }
    case Move: {
        const auto dx = static_cast<float>(luaL_checknumber(l, 2));
        const auto dy = static_cast<float>(luaL_checknumber(l, 3));
        if (!std::isfinite(dx) || !std::isfinite(dy))
            return luaL_error(l, "Zombie movement requires finite offsets");
        queueEf4ZombieMove(handle.last, dx, dy);
        break;
    }
    case Fence: {
        const auto [dx, dy] = checkLuaCardinal(l, 2);
        queueEf4ZombieFence(handle.last, dx, dy);
        break;
    }
    case Window: {
        const auto portal = world.windowObject(l, 2);
        if (!portal)
            return luaL_argerror(l, 2, "expected a window or window frame in the current world");
        queueEf4ZombieWindow(handle.last, portal->edge);
        break;
    }
    }
    return 0;
}

int LuaGrid::zombiePosture(lua_State* l)
{
    auto& world = grid(l);
    auto& handle = checkedZombie(l, 1, world.zombieImage, world.generation);
    requireAuthority(l, world.context);
    world.loadZombies();
    const auto actor = std::lower_bound(world.zombies.begin(), world.zombies.end(), handle.last.id,
        [](const ZombieState& state, uint32_t id) { return state.id < id; });
    if (actor == world.zombies.end() || actor->id != handle.last.id || actor->dead)
        return 0;

    const auto operation = lua_tointeger(l, lua_upvalueindex(2));
    if (operation != ToggleCrawl)
        luaL_checktype(l, 2, LUA_TBOOLEAN);
    const bool value = operation == ToggleCrawl ? !actor->crawling : lua_toboolean(l, 2) != 0;
    if (operation == SetCanWalk)
        setDeb8ZombiePosture(world.zombieImage, world.context, *actor, std::nullopt, value);
    else
        setDeb8ZombiePosture(world.zombieImage, world.context, *actor, value, std::nullopt);
    handle.last = *actor;
    return 0;
}

int LuaGrid::deb8ZombieVariable(lua_State* l)
{
    auto& world = grid(l);
    const bool slot = luaL_testudata(l, 1, deb8VariableSlotClass) != nullptr;
    const int arguments = lua_gettop(l);
    const int form = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    int owner = 1, keyIndex = 2;
    if (slot) {
        lua_getiuservalue(l, 1, 1);
        owner = lua_gettop(l);
        lua_getiuservalue(l, 1, 2);
        keyIndex = lua_gettop(l);
    }
    auto& handle = checkedZombie(l, owner, world.zombieImage, world.generation);
    refresh(l, owner, handle, world.zombieSnapshot());
    const auto key = animationVariableKey(luaL_checkstring(l, keyIndex));
    if (key == "bpathfind" && eightELayout() && lua_getiuservalue(l, owner, pathSlot) == LUA_TUSERDATA) {
        const auto* path = static_cast<const ZombiePath*>(lua_touserdata(l, -1));
        lua_pushboolean(l, path->active || handle.last.mode == ZombieMode::Path);
    } else if (const auto flag = nativeAnimationFlag(handle.last, key)) {
        lua_pushboolean(l, *flag);
    } else {
        pushVariableTable(l, handle.last.id, false);
        if (lua_istable(l, -1)) {
            lua_pushlstring(l, key.data(), key.size());
            lua_rawget(l, -2);
        }
    }
    if (form == Slot) {
        if (!lua_isnil(l, -1))
            pushVariableSlot(l, owner, key);
        return 1;
    }
    return variableResult(l, form, !slot && arguments >= 3 ? 3 : 0);
}

int LuaGrid::deb8ZombieSetVariable(lua_State* l)
{
    auto& world = grid(l);
    const bool slot = luaL_testudata(l, 1, deb8VariableSlotClass) != nullptr;
    const bool clear = lua_tointeger(l, lua_upvalueindex(2)) != 0;
    int owner = 1, keyIndex = 2, value = 3;
    if (slot) {
        lua_getiuservalue(l, 1, 1);
        owner = lua_gettop(l);
        lua_getiuservalue(l, 1, 2);
        keyIndex = lua_gettop(l);
        value = 2;
    }
    auto& handle = checkedZombie(l, owner, world.zombieImage, world.generation);
    refresh(l, owner, handle, world.zombieSnapshot());
    const auto key = animationVariableKey(luaL_checkstring(l, keyIndex));
    if (eightELayout() && (key == "bpathfind" || key == "bmoving") && workshopZombieControlled(handle.last.id))
        return 0; // Derived from the running navigation request.
    if (key.empty() || nativeAnimationFlag(handle.last, key).has_value())
        return luaL_error(l, "The animation key requires a writable script variable");

    pushVariableTable(l, handle.last.id, !clear);
    if (lua_istable(l, -1)) {
        lua_pushlstring(l, key.data(), key.size());
        if (clear) {
            lua_pushnil(l);
        } else {
            const auto type = lua_type(l, value);
            if (type == LUA_TBOOLEAN || type == LUA_TSTRING) {
                lua_pushvalue(l, value);
            } else if (type == LUA_TNUMBER && std::isfinite(static_cast<float>(lua_tonumber(l, value)))) {
                lua_pushnumber(l, static_cast<float>(lua_tonumber(l, value)));
            } else {
                return luaL_argerror(l, value, "expected a boolean, finite number, or string");
            }
        }
        lua_rawset(l, -3);
    }
    if (slot || clear)
        return 0;
    pushVariableSlot(l, owner, key);
    return 1;
}

int LuaGrid::zombieVariable(lua_State* l)
{
    auto& world = grid(l);
    const bool detached = luaL_testudata(l, 1, dummyClass) != nullptr;
    auto* owner = detached ? nullptr : &checkedZombie(l, 1, world.image, world.generation);
    if (owner)
        refresh(l, 1, *owner, world.zombieSnapshot());
    const auto key = variable(l, 2);
    const auto form = static_cast<int>(lua_tointeger(l, lua_upvalueindex(2)));
    if (key == Attack) {
        const auto& slot = pushAttackSlot(l, 1, detached);
        return form == Slot ? 1 : pushValue(l, attackValue(slot, owner), form);
    }
    if (form == Slot || !owner) {
        lua_pushnil(l);
        return 1;
    }
    const auto mode = owner->last.mode;
    switch (key) {
    case Bite:
        if (mode != ZombieMode::Attack)
            return pushValue(l, ZombieSwitch::Native, form);
        if (const auto stored = current(owner->bite); stored != ZombieSwitch::Native)
            return pushValue(l, stored, form);
        return pushValue(l, owner->last.nativeBiteDone ? ZombieSwitch::On : ZombieSwitch::Native, form);
    case Moving:
        return pushValue(l, mode == ZombieMode::Walk || mode == ZombieMode::Toward || mode == ZombieMode::Path ||
            mode == ZombieMode::Lunge ? ZombieSwitch::On : ZombieSwitch::Off, form);
    case Path:
        return pushValue(l, mode == ZombieMode::Path ? ZombieSwitch::On : ZombieSwitch::Off, form);
    default:
        return pushValue(l, ZombieSwitch::Native, form);
    }
}

int LuaGrid::zombieSetVariable(lua_State* l)
{
    auto& world = grid(l);
    const bool detached = luaL_testudata(l, 1, dummyClass) != nullptr;
    const bool clear = lua_tointeger(l, lua_upvalueindex(2)) != 0;
    auto* owner = detached ? nullptr : &checkedZombie(l, 1, world.image, world.generation);
    if (owner) {
        const bool alive = refresh(l, 1, *owner, world.zombieSnapshot());
        if (!clear) {
            if (const auto* slot = static_cast<const AttackSlot*>(luaL_testudata(l, 2, slotClass))) {
                pushAttackSlot(l, 1, false, true);
                const bool restoring = lua_rawequal(l, 2, -1) != 0;
                lua_pop(l, 1);
                if (!restoring && !slot->detached)
                    return luaL_argerror(l, 2, "the native slot belongs to another zombie");
                if (!restoring) {
                    requireAuthority(l, world.context);
                    if (!alive)
                        return luaL_error(l, "This zombie is outside the live grid");
                    applyBinding(l, 1, *owner, slot->value);
                } else if (alive && world.context && networkRole() == NetworkRole::Standalone &&
                    (current(slot->value) != ZombieSwitch::Native || current(owner->bite) != ZombieSwitch::Native)) {
                    applyBinding(l, 1, *owner, slot->value);
                } else {
                    // Detaching Lua ownership remains possible after a native actor leaves the local simulation.
                    owner->unbind();
                    retain(l, 1, *owner, false);
                }
                if (restoring)
                    lua_pushnil(l);
                else
                    lua_pushvalue(l, 2);
                lua_setiuservalue(l, 1, 2);
                lua_pushvalue(l, 2);
                return 1;
            }
        }
        requireAuthority(l, world.context);
        if (!alive)
            return clear ? 0 : luaL_error(l, "This zombie is outside the live grid");
    }

    const auto key = variable(l, 2);
    if (key == Attack) {
        auto& slot = pushAttackSlot(l, 1, detached);
        const auto value = clear ? (slot.detached ? ZombieSwitch::Off : ZombieSwitch::Native) : switchValue(l, 3);
        if (owner && value != ZombieSwitch::Native)
            applyBinding(l, 1, *owner, slot.value);
        slot.value->store(value, std::memory_order_relaxed);
        if (owner)
            releaseIdleBinding(l, 1, *owner);
        return clear ? 0 : 1;
    }
    if (key == Bite && owner) {
        if (!clear && owner->last.mode == ZombieMode::Attack) {
            const auto value = switchValue(l, 3);
            applyBinding(l, 1, *owner, owner->attack);
            owner->bite->store(value, std::memory_order_relaxed);
        } else if (owner->bite) {
            owner->bite->store(ZombieSwitch::Native, std::memory_order_relaxed);
            releaseIdleBinding(l, 1, *owner);
        }
        return 0;
    }
    return luaL_argerror(l, 2, "this animation variable is outside the zombie melee binding");
}

int LuaGrid::zombieSlotValue(lua_State* l)
{
    auto& world = grid(l);
    const auto& slot = *static_cast<const AttackSlot*>(luaL_checkudata(l, 1, slotClass));
    ZombieHandle* owner = nullptr;
    if (!slot.detached) {
        lua_getiuservalue(l, 1, 1);
        owner = &checkedZombie(l, -1, world.image, world.generation);
        refresh(l, -1, *owner, world.zombieSnapshot());
    }
    return pushValue(l, attackValue(slot, owner), static_cast<int>(lua_tointeger(l, lua_upvalueindex(2))));
}

int LuaGrid::zombieSlotSet(lua_State* l)
{
    auto& world = grid(l);
    auto& slot = *static_cast<AttackSlot*>(luaL_checkudata(l, 1, slotClass));
    const bool clear = lua_tointeger(l, lua_upvalueindex(2)) != 0;
    const auto value = clear ? (slot.detached ? ZombieSwitch::Off : ZombieSwitch::Native) : switchValue(l, 2);
    if (slot.detached) {
        slot.value->store(value, std::memory_order_relaxed);
        return 0;
    }
    requireAuthority(l, world.context);
    lua_getiuservalue(l, 1, 1);
    const int index = lua_gettop(l);
    auto& owner = checkedZombie(l, index, world.image, world.generation);
    if (!refresh(l, index, owner, world.zombieSnapshot()))
        return luaL_error(l, "This zombie is outside the live grid");
    const auto& active = pushAttackSlot(l, index, false);
    if (&active == &slot && value != ZombieSwitch::Native)
        applyBinding(l, index, owner, slot.value);
    slot.value->store(value, std::memory_order_relaxed);
    releaseIdleBinding(l, index, owner);
    return 0;
}

int LuaGrid::cameraCharacter(lua_State* l)
{
    const bool set = lua_tointeger(l, lua_upvalueindex(2)) != 0;
    if (set)
        luaL_checkany(l, 1);
    grid(l).localPlayer(l);
    if (!set)
        return 1;
    if (!lua_rawequal(l, 1, -1))
        return luaL_argerror(l, 1, "only the current local camera character can be restored");
    return 0;
}
}
