#include "java_lua.hpp"
#include "fork_world.hpp"
#include "java_actors.hpp"
#include "java_thread.hpp"
#include "java_transactions.hpp"
#include "java_values.hpp"
#include "lua_animals.hpp"
#include "lua_core.hpp"
#include "lua_inventory.hpp"
#include "lua_mod_data.hpp"
#include "lua_tile_objects.hpp"
#include "native_survivors.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "survivor_state.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <array>
#include <atomic>
#include <cmath>
#include <exception>
#include <mutex>
#include <unordered_map>

namespace pzre {
namespace {
constexpr int maximumArguments = 256;
constexpr char javaFunctionClass[] = "pzre.JavaFunction";
constexpr char javaObjectClass[] = "pzre.JavaObject";

struct Methods {
    JavaVM* vm = nullptr;
    jclass api = nullptr;
    jclass object = nullptr;
    jclass string = nullptr;
    jclass boolean = nullptr;
    jclass number = nullptr;
    jclass boxedValues = nullptr;
    jclass javaFunction = nullptr;
    jclass exportedFunction = nullptr;
    jclass transactions = nullptr;
    jclass stockFunction = nullptr;
    jclass closure = nullptr;
    jclass animal = nullptr;
    jclass animalState = nullptr;
    jclass reference = nullptr;
    jclass table = nullptr;
    jmethodID initialize = nullptr;
    jmethodID load = nullptr;
    jmethodID invoke = nullptr;
    jmethodID playerButtons = nullptr;
    jmethodID findObjectMethod = nullptr;
    jmethodID liveSquare = nullptr;
    jmethodID squareCoordinates = nullptr;
    jmethodID liveItem = nullptr;
    jmethodID liveItemId = nullptr;
    jmethodID walkAnimal = nullptr;
    jmethodID stockForSymbol = nullptr;
    jmethodID newReference = nullptr;
    jmethodID newClosure = nullptr;
    jmethodID newAnimal = nullptr;
    jmethodID newAnimalState = nullptr;
    jmethodID newTable = nullptr;
    jmethodID boxBoolean = nullptr;
    jmethodID boxNumber = nullptr;
    jmethodID booleanValue = nullptr;
    jmethodID doubleValue = nullptr;
    jmethodID errorMessage = nullptr;
    jfieldID token = nullptr;
    jfieldID stockSymbol = nullptr;
    jfieldID animalReference = nullptr;
};
Methods java;

struct LuaScope;
thread_local LuaScope* active = nullptr;
std::atomic<jlong> nextToken{1};

struct ActiveWorld {
    lua_State* state = nullptr;
    uint64_t revision = 0;
    int64_t player = 0;
};
thread_local ActiveWorld activeWorld;

struct PendingAnimalWalk;
thread_local PendingAnimalWalk* pendingAnimalWalk = nullptr;

struct PendingAnimalWalk {
    lua_State* state;
    const void* actor;
    AnimalWalkStep step;
    void* context;
    bool invoked = false;
    bool moved = false;

    PendingAnimalWalk(lua_State* l, const void* identity, AnimalWalkStep walk, void* data)
        : state(l), actor(identity), step(walk), context(data) { pendingAnimalWalk = this; }
    ~PendingAnimalWalk() { pendingAnimalWalk = nullptr; }
};

struct ReferenceOwner {
    enum class Kind { World, Player, Survivor, Item, Zombie };
    Kind kind = Kind::World;
    int64_t id = 0;
};

struct SavedReference {
    jlong token;
    ReferenceOwner owner;
    jweak wrapper;
};

// The LuaHost session lock owns this registry and the Lua state. The Java
// Cleaner only adds the tokens it has released to the queue.
char worldReferenceKey;
char stockFunctionsKey;
char tableRewriteKey;
std::atomic<bool> hasTableRewrites{false};
lua_State* worldReferenceState = nullptr;
lua_State* publishedLuaState = nullptr;
struct StartupReference {
    lua_State* state;
    int index;
};
std::unordered_map<jlong, StartupReference> startupReferences;
std::unordered_map<const void*, SavedReference> worldReferences;
std::mutex releasedLock;
std::vector<jlong> releasedReferences;
std::atomic<bool> referencesReleased{false};

struct LuaScope {
    lua_State* state;
    JNIEnv* env;
    LuaScope* previous = active;
    std::unordered_map<jlong, int> values;
    std::unordered_map<const void*, jobject> tables;

    LuaScope(lua_State* l, JNIEnv* e) : state(l), env(e) { active = this; }
    ~LuaScope()
    {
        for (const auto& value : values)
            luaL_unref(state, LUA_REGISTRYINDEX, value.second);
        for (const auto& table : tables)
            env->DeleteGlobalRef(table.second);
        active = previous;
    }

    jlong remember(int index)
    {
        const auto token = nextToken.fetch_add(1, std::memory_order_relaxed);
        auto entry = values.emplace(token, LUA_NOREF).first;
        lua_pushvalue(state, index);
        entry->second = luaL_ref(state, LUA_REGISTRYINDEX);
        return token;
    }

    void rememberTable(int index, jobject wrapper)
    {
        const auto identity = lua_topointer(state, index);
        const auto retained = env->NewGlobalRef(wrapper);
        if (!retained)
            throw std::runtime_error("Could not retain the borrowed Lua table");
        try {
            if (!tables.emplace(identity, retained).second)
                throw std::runtime_error("The borrowed Lua table already has a Java wrapper");
        } catch (...) {
            env->DeleteGlobalRef(retained);
            throw;
        }
    }
};

struct LuaStack {
    lua_State* state;
    int top;
    explicit LuaStack(lua_State* l) : state(l), top(lua_gettop(l)) {}
    ~LuaStack() { lua_settop(state, top); }
};

template<typename Function>
void runLuaOperation(lua_State* l, Function&& function)
{
    if (!lua_checkstack(l, 2))
        throw std::runtime_error("Cannot reserve native Lua stack space");
    const LuaStack stack(l);
    std::exception_ptr failure;
    auto operation = [&] {
        try { function(); }
        catch (const std::exception&) { failure = std::current_exception(); }
    };
    using Operation = decltype(operation);
    lua_pushcfunction(l, +[](lua_State* callState) -> int {
        (*static_cast<Operation*>(lua_touserdata(callState, 1)))();
        return 0;
    });
    lua_pushlightuserdata(l, &operation);
    if (lua_pcall(l, 1, 0, 0) != LUA_OK) {
        const char* message = lua_type(l, -1) == LUA_TSTRING ? lua_tostring(l, -1) : nullptr;
        throw std::runtime_error(message ? message : "Native Lua operation failed");
    }
    if (failure)
        std::rethrow_exception(failure);
}

struct Load {
    JNIEnv* env;
    std::string_view path;
    Load* previous;
    int status = LUA_ERRRUN;
    bool called = false;
    jobject result = nullptr;

    Load(JNIEnv* e, std::string_view file);
    ~Load();
};
thread_local Load* loading = nullptr;

Load::Load(JNIEnv* e, std::string_view file) : env(e), path(file), previous(loading) { loading = this; }
Load::~Load()
{
    if (result)
        env->DeleteGlobalRef(result);
    loading = previous;
}

lua_State* state()
{
    auto* l = active ? active->state : activeWorld.state;
    if (!l)
        l = publishedLuaState;
    if (!l)
        throw std::runtime_error("Java Lua access requires a native Lua call on this thread");
    return l;
}

bool worldAccess(lua_State* l) noexcept
{
    return l && l == activeWorld.state && l == worldReferenceState;
}

void checkJava(JNIEnv* env)
{
    if (env->ExceptionCheck())
        throw std::runtime_error("The Java Lua bridge call failed");
}

void throwJava(JNIEnv* env, const char* message)
{
    if (env->ExceptionCheck())
        return;
    const auto error = env->FindClass("java/lang/IllegalStateException");
    if (error)
        env->ThrowNew(error, message);
}

std::string exceptionMessage(JNIEnv* env)
{
    const auto error = env->ExceptionOccurred();
    env->ExceptionClear();
    if (!error)
        return "The Java Lua bridge call failed";
    const auto message = static_cast<jstring>(env->CallObjectMethod(error, java.errorMessage));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return "The Java Lua bridge call failed";
    }
    return message ? luaString(env, message) : "The Java Lua bridge call failed";
}

void pushWorldReferences(lua_State* l)
{
    if (!worldAccess(l))
        throw std::runtime_error("Java ModData access requires the current native world on this thread");
    lua_rawgetp(l, LUA_REGISTRYINDEX, &worldReferenceKey);
    if (!lua_istable(l, -1))
        throw std::runtime_error("The native Java Lua reference registry is unavailable");
}

void eraseWorldReference(JNIEnv* env, lua_State* l, int references, const void* identity, SavedReference value)
{
    references = lua_absindex(l, references);
    lua_pushnil(l);
    lua_rawseti(l, references, value.token);
    env->DeleteWeakGlobalRef(value.wrapper);
    worldReferences.erase(identity);
}

void releaseWorldReferences(lua_State* l) noexcept
{
    if (!referencesReleased.load(std::memory_order_acquire))
        return;
    auto* env = javaEnvironment(java.vm);
    if (!env)
        return;
    try {
        runLuaOperation(l, [&] {
            std::vector<jlong> tokens;
            {
                const std::lock_guard<std::mutex> lock(releasedLock);
                tokens.swap(releasedReferences);
                referencesReleased.store(false, std::memory_order_release);
            }
            pushWorldReferences(l);
            for (const auto token : tokens) {
                lua_rawgeti(l, -1, token);
                const auto identity = lua_topointer(l, -1);
                lua_pop(l, 1);
                const auto found = worldReferences.find(identity);
                if (found != worldReferences.end() && found->second.token == token)
                    eraseWorldReference(env, l, -1, identity, found->second);
                else {
                    lua_pushnil(l);
                    lua_rawseti(l, -2, token);
                }
            }
        });
    } catch (const std::exception& failure) {
        log("Cannot release collected Java Lua references", failure.what());
    }
}

void JNICALL releaseWorldReference(JNIEnv*, jclass, jlong token) noexcept
{
    if (token >= 0)
        return;
    try {
        const std::lock_guard<std::mutex> lock(releasedLock);
        releasedReferences.push_back(token);
        referencesReleased.store(true, std::memory_order_release);
    } catch (const std::exception&) {
        // Closing the world releases all remaining registry references.
    }
}

std::optional<NativeInventoryItem> nativeItem(uint32_t item) noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return ef4Layout() || (fiveAcLayout() && nativePlayerVitalsContext(activeWorld.revision, false)) ?
        nativeInventoryItem(image, item) : std::nullopt;
}

bool referenceOwnerIsLive(ReferenceOwner owner) noexcept
{
    switch (owner.kind) {
        case ReferenceOwner::Kind::World: return true;
        case ReferenceOwner::Kind::Player: return owner.id == activeWorld.player;
        case ReferenceOwner::Kind::Survivor: return nativeSurvivorExists(activeWorld.revision, owner.id);
        case ReferenceOwner::Kind::Item: return nativeItem(static_cast<uint32_t>(owner.id)).has_value();
        case ReferenceOwner::Kind::Zombie:
            return hasFiveAcZombie(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)),
                static_cast<uint32_t>(owner.id));
    }
    return false;
}

void requireWritableOwner(ReferenceOwner owner)
{
    if (owner.kind == ReferenceOwner::Kind::Zombie && !nativePlayerVitalsContext(activeWorld.revision, true))
        throw std::runtime_error("Zombie ModData changes require the simulation frame");
    if (owner.kind == ReferenceOwner::Kind::Item && fiveAcLayout()) {
        if (!nativePlayerVitalsContext(activeWorld.revision, true))
            throw std::runtime_error("Item ModData changes require the simulation frame");
        return;
    }
    if ((owner.kind == ReferenceOwner::Kind::Survivor || owner.kind == ReferenceOwner::Kind::Item) &&
        !nativeSurvivorCanChange(activeWorld.revision))
        throw std::runtime_error("Survivor and item ModData changes require the simulation frame");
}

ReferenceOwner pushReference(JNIEnv* env, jobject ref)
{
    auto* l = state();
    const auto token = env->GetLongField(ref, java.token);
    if (!token) {
        lua_pushglobaltable(l);
        return {};
    }
    if (token < 0) {
        pushWorldReferences(l);
        lua_rawgeti(l, -1, token);
        lua_remove(l, -2);
        const auto found = worldReferences.find(lua_topointer(l, -1));
        if (found == worldReferences.end() || found->second.token != token)
            throw std::runtime_error("The Lua reference belongs to a closed native world");
        const auto owner = found->second.owner;
        if (!referenceOwnerIsLive(owner))
            throw std::runtime_error("The Lua ModData reference belongs to a retired actor");
        return owner;
    }
    for (auto* scope = active; scope && scope->state == l; scope = scope->previous) {
        const auto entry = scope->values.find(token);
        if (entry != scope->values.end()) {
            lua_rawgeti(l, LUA_REGISTRYINDEX, entry->second);
            return {};
        }
    }
    const auto saved = startupReferences.find(token);
    if (saved != startupReferences.end() && saved->second.state == l) {
        lua_rawgeti(l, LUA_REGISTRYINDEX, saved->second.index);
        return {};
    }
    throw std::runtime_error("The borrowed Lua reference has expired");
}

void retainWorldReference(JNIEnv* env, lua_State* l, int references, int index,
    jobject wrapper, jlong token, ReferenceOwner owner)
{
    const auto identity = lua_topointer(l, index);
    const auto [entry, added] = worldReferences.emplace(identity, SavedReference{token, owner, nullptr});
    if (!added)
        throw std::runtime_error("The native Lua value already has a Java wrapper");
    try {
        entry->second.wrapper = env->NewWeakGlobalRef(wrapper);
        checkJava(env);
        if (!entry->second.wrapper)
            throw std::runtime_error("Could not retain the native Lua reference");
        lua_pushvalue(l, index);
        lua_rawseti(l, references, token);
    } catch (...) {
        env->DeleteWeakGlobalRef(entry->second.wrapper);
        worldReferences.erase(entry);
        throw;
    }
}

jobject worldReference(JNIEnv* env, int index, bool table, ReferenceOwner owner, bool animal = false)
{
    auto* l = state();
    const LuaStack stack(l);
    index = lua_absindex(l, index);
    const void* identity = lua_topointer(l, index);
    if (!identity)
        throw std::runtime_error("Cannot retain a Lua value without an identity");
    pushWorldReferences(l);
    const int references = lua_gettop(l);
    const auto previous = worldReferences.find(identity);
    if (previous != worldReferences.end()) {
        auto& value = previous->second;
        if (referenceOwnerIsLive(value.owner)) {
            const auto live = env->NewLocalRef(value.wrapper);
            checkJava(env);
            if (live)
                return live;
        }
        eraseWorldReference(env, l, references, identity, value);
    }

    const auto token = -nextToken.fetch_add(1, std::memory_order_relaxed);
    const bool closure = lua_isfunction(l, index) && !lua_iscfunction(l, index);
    const auto type = animal ? java.animal : table ? java.table : closure ? java.closure : java.reference;
    const auto constructor = animal ? java.newAnimal : table ? java.newTable : closure ? java.newClosure : java.newReference;
    const auto wrapper = env->NewObject(type, constructor, token);
    checkJava(env);
    retainWorldReference(env, l, references, index, wrapper, token, owner);
    return wrapper;
}

jobject borrowedTable(JNIEnv* env, lua_State* l, int index)
{
    const auto identity = lua_topointer(l, index);
    for (auto* scope = active; scope && scope->state == l; scope = scope->previous) {
        const auto found = scope->tables.find(identity);
        if (found != scope->tables.end()) {
            const auto table = env->NewLocalRef(found->second);
            checkJava(env);
            return table;
        }
    }
    const auto table = env->NewObject(java.table, java.newTable, active->remember(index));
    checkJava(env);
    active->rememberTable(index, table);
    return table;
}

jlong retainStartupReference(lua_State* l, int index)
{
    const auto token = nextToken.fetch_add(1, std::memory_order_relaxed);
    auto entry = startupReferences.emplace(token, StartupReference{l, LUA_NOREF}).first;
    lua_pushvalue(l, index);
    entry->second.index = luaL_ref(l, LUA_REGISTRYINDEX);
    return token;
}

jobject wrapStartupReference(JNIEnv* env, lua_State* l, int index)
{
    const bool table = lua_istable(l, index);
    const bool closure = lua_isfunction(l, index) && !lua_iscfunction(l, index);
    const auto type = table ? java.table : closure ? java.closure : java.reference;
    const auto constructor = table ? java.newTable : closure ? java.newClosure : java.newReference;
    const auto token = retainStartupReference(l, index);
    const auto result = env->NewObject(type, constructor, token);
    if (!result) {
        const auto entry = startupReferences.find(token);
        luaL_unref(l, LUA_REGISTRYINDEX, entry->second.index);
        startupReferences.erase(entry);
    }
    checkJava(env);
    return result;
}

int invokeJava(lua_State* l);

jobject toJava(JNIEnv* env, int index, bool persistent = false, ReferenceOwner owner = {}, bool typedItems = false)
{
    auto* l = state();
    jobject result = nullptr;
    switch (lua_type(l, index)) {
        case LUA_TNIL:
            return nullptr;
        case LUA_TBOOLEAN:
            result = env->CallStaticObjectMethod(java.boolean, java.boxBoolean, lua_toboolean(l, index));
            break;
        case LUA_TNUMBER:
            result = env->CallStaticObjectMethod(java.boxedValues, java.boxNumber, lua_tonumber(l, index));
            break;
        case LUA_TSTRING: {
            size_t length = 0;
            const char* value = lua_tolstring(l, index, &length);
            result = javaString(env, {value, length});
            break;
        }
        case LUA_TTABLE:
            if (persistent || worldAccess(l))
                return worldReference(env, index, true, owner);
            return active ? borrowedTable(env, l, index) : wrapStartupReference(env, l, index);
        case LUA_TFUNCTION: {
            if (lua_iscfunction(l, index)) {
                index = lua_absindex(l, index);
                const LuaStack stack(l);
                if (lua_tocfunction(l, index) == invokeJava && lua_getupvalue(l, index, 1)) {
                    const auto* function = static_cast<const jobject*>(luaL_testudata(l, -1, javaFunctionClass));
                    if (function && *function)
                        return env->NewLocalRef(*function);
                    lua_pop(l, 1);
                }
                lua_rawgetp(l, LUA_REGISTRYINDEX, &stockFunctionsKey);
                lua_pushvalue(l, index);
                lua_rawget(l, -2);
                if (const char* key = lua_tostring(l, -1)) {
                    const auto symbol = env->NewStringUTF(key);
                    checkJava(env);
                    const auto function = env->CallStaticObjectMethod(java.api, java.stockForSymbol, symbol);
                    env->DeleteLocalRef(symbol);
                    checkJava(env);
                    return function;
                }
            } else if (active && !persistent) {
                result = env->NewObject(java.closure, java.newClosure, active->remember(index));
                break;
            }
            [[fallthrough]];
        }
        case LUA_TUSERDATA: {
            if (const auto* object = static_cast<const jobject*>(luaL_testudata(l, index, javaObjectClass))) {
                result = env->NewLocalRef(*object);
                checkJava(env);
                return result;
            }
            const auto* generation = static_cast<const lua_Integer*>(luaL_testudata(l, index, "pzre.Player"));
            if (generation && worldAccess(l) && *generation == activeWorld.player) {
                result = localJavaPlayer(env, activeWorld.revision);
                checkJava(env);
                if (result)
                    return result;
            }
            if (worldAccess(l)) {
                if (eightELayout()) {
                    const auto* square = static_cast<const LuaTileSquare*>(luaL_testudata(l, index, luaTileSquareClass));
                    if (square && square->generation == activeWorld.player) {
                        result = env->CallStaticObjectMethod(java.api, java.liveSquare,
                            static_cast<jlong>(activeWorld.revision), square->x, square->y, square->z);
                        checkJava(env);
                        if (result) return result;
                    }
                }
                if (const auto id = liveLuaZombieId(l, index)) {
                    result = liveJavaZombie(env, activeWorld.revision, *id);
                    checkJava(env);
                    if (result) return result;
                }
            }
            if (worldAccess(l) && LuaAnimals::isAnimalHandle(l, index)) {
                if (!LuaAnimals::actorState(l, index))
                    throw std::runtime_error("The native animal belongs to an inactive world");
                return worldReference(env, index, false, owner, true);
            }
            if (typedItems && worldAccess(l)) {
                if (const auto item = liveLuaItemId(l, index)) {
                    result = env->CallStaticObjectMethod(java.transactions, java.liveItem,
                        static_cast<jlong>(activeWorld.revision), static_cast<jint>(*item));
                    checkJava(env);
                    return result;
                }
            }
            [[fallthrough]];
        }
        default:
            if (persistent)
                return worldReference(env, index, false, owner);
            if (!active)
                return worldAccess(l) ? worldReference(env, index, false, owner) : wrapStartupReference(env, l, index);
            result = env->NewObject(java.reference, java.newReference, active->remember(index));
            break;
    }
    checkJava(env);
    return result;
}

int releaseJavaValue(lua_State* l)
{
    auto target = static_cast<jobject*>(lua_touserdata(l, 1));
    if (*target) {
        if (auto* env = javaEnvironment(java.vm))
            env->DeleteGlobalRef(*target);
        *target = nullptr;
    }
    return 0;
}

void pushJavaValue(lua_State* l, JNIEnv* env, jobject value, const char* metatable)
{
    auto* target = static_cast<jobject*>(lua_newuserdatauv(l, sizeof(jobject), 0));
    *target = nullptr;
    luaL_setmetatable(l, metatable);
    *target = env->NewGlobalRef(value);
    if (!*target)
        throw std::runtime_error("Could not retain a Java Lua value");
}

void toLua(JNIEnv* env, jobject value, bool allowOpaqueObject = false)
{
    auto* l = state();
    if (!value) {
        lua_pushnil(l);
    } else if (env->IsInstanceOf(value, java.string)) {
        const auto text = luaString(env, static_cast<jstring>(value));
        lua_pushlstring(l, text.data(), text.size());
    } else if (env->IsInstanceOf(value, java.boolean)) {
        const auto flag = env->CallBooleanMethod(value, java.booleanValue);
        checkJava(env);
        lua_pushboolean(l, flag == JNI_TRUE);
    } else if (env->IsInstanceOf(value, java.number)) {
        const auto number = env->CallDoubleMethod(value, java.doubleValue);
        checkJava(env);
        lua_pushnumber(l, number);
    } else if (env->IsInstanceOf(value, java.reference)) {
        pushReference(env, value);
    } else if (env->IsInstanceOf(value, java.animal)) {
        const auto reference = env->GetObjectField(value, java.animalReference);
        checkJava(env);
        pushReference(env, reference);
        env->DeleteLocalRef(reference);
        if (!LuaAnimals::actorState(l, -1))
            throw std::runtime_error("The native animal belongs to an inactive world");
    } else if (env->IsInstanceOf(value, java.stockFunction)) {
        const auto key = static_cast<jstring>(env->GetObjectField(value, java.stockSymbol));
        checkJava(env);
        const auto symbol = luaString(env, key);
        env->DeleteLocalRef(key);
        lua_rawgetp(l, LUA_REGISTRYINDEX, &stockFunctionsKey);
        lua_pushlstring(l, symbol.data(), symbol.size());
        lua_rawget(l, -2);
        lua_remove(l, -2);
        if (!lua_isfunction(l, -1))
            throw std::invalid_argument("Unknown native Lua library function");
    } else if (env->IsInstanceOf(value, java.javaFunction)) {
        pushJavaValue(l, env, value, javaFunctionClass);
        lua_pushcclosure(l, invokeJava, 1);
    } else {
        if (worldAccess(l) && activeWorld.player) {
            if (eightELayout()) {
                const auto coordinates = static_cast<jintArray>(env->CallStaticObjectMethod(java.api, java.squareCoordinates,
                    static_cast<jlong>(activeWorld.revision), value));
                checkJava(env);
                if (coordinates) {
                    std::array<jint, 3> tile;
                    env->GetIntArrayRegion(coordinates, 0, static_cast<jsize>(tile.size()), tile.data());
                    env->DeleteLocalRef(coordinates);
                    checkJava(env);
                    if (pushLiveLuaSquare(l, tile[0], tile[1], tile[2])) return;
                }
            }
            const auto player = localJavaPlayer(env, activeWorld.revision);
            checkJava(env);
            const bool localPlayer = player && env->IsSameObject(player, value);
            env->DeleteLocalRef(player);
            if (localPlayer) {
                pushLocalLuaPlayer(l);
                return;
            }
            const auto id = liveJavaZombieId(env, activeWorld.revision, value);
            checkJava(env);
            if (id && pushLiveLuaZombie(l, *id)) return;
            const auto item = env->CallStaticLongMethod(java.transactions, java.liveItemId,
                static_cast<jlong>(activeWorld.revision), value);
            checkJava(env);
            if (item >= 0 && pushLiveLuaItem(l, static_cast<uint32_t>(item))) return;
        }
        if (!allowOpaqueObject)
            throw std::invalid_argument("Unsupported Java value for the native Lua state");
        // Methods on this handle are visible only when explicitly registered with the exposer.
        pushJavaValue(l, env, value, javaObjectClass);
    }
}

jobjectArray javaValues(JNIEnv* env, int first, int count, bool typedItems = false)
{
    const auto values = env->NewObjectArray(count, java.object, nullptr);
    checkJava(env);
    for (int i = 0; i < count; ++i) {
        const auto value = toJava(env, first + i, false, {}, typedItems);
        env->SetObjectArrayElement(values, i, value);
        env->DeleteLocalRef(value);
        checkJava(env);
    }
    return values;
}

int luaValues(JNIEnv* env, jobjectArray values, bool allowOpaqueObjects = false)
{
    const int count = values ? env->GetArrayLength(values) : 0;
    auto* l = state();
    if (count > maximumArguments || !lua_checkstack(l, count + 2))
        throw std::invalid_argument("Too many Java Lua values");
    for (int i = 0; i < count; ++i) {
        const auto value = env->GetObjectArrayElement(values, i);
        checkJava(env);
        toLua(env, value, allowOpaqueObjects);
        env->DeleteLocalRef(value);
    }
    return count;
}

int invokeJava(lua_State* l)
{
    const int arguments = lua_gettop(l);
    if (arguments > maximumArguments)
        return luaL_error(l, "Too many Lua arguments for Java");
    const auto* reference = static_cast<const jobject*>(luaL_testudata(l, lua_upvalueindex(1), javaFunctionClass));
    if (!reference || !*reference)
        return luaL_error(l, "Java callback is missing its function reference");
    const auto target = *reference;
    auto* env = javaEnvironment(java.vm);
    if (!env)
        return luaL_error(l, "Cannot attach to the Java Lua runtime");
    {
        const JavaLocals locals(env);
        LuaScope scope(l, env);
        try {
            if (!locals.ok)
                throw std::runtime_error("Cannot allocate Java Lua arguments");
            const auto values = javaValues(env, 1, arguments, env->IsInstanceOf(target, java.exportedFunction));
            const auto returned = static_cast<jobjectArray>(env->CallStaticObjectMethod(java.api, java.invoke, target, values));
            checkJava(env);
            return luaValues(env, returned, true);
        }
        catch (const std::exception& failure) {
            const auto message = env->ExceptionCheck() ? exceptionMessage(env) : failure.what();
            lua_pushlstring(l, message.data(), message.size());
        }
    }
    return lua_error(l);
}

int javaObjectMethod(lua_State* l)
{
    const auto object = *static_cast<const jobject*>(luaL_checkudata(l, 1, javaObjectClass));
    if (!object || lua_type(l, 2) != LUA_TSTRING) {
        lua_pushnil(l);
        return 1;
    }
    auto* env = javaEnvironment(java.vm);
    if (!env)
        return luaL_error(l, "Cannot attach to the Java Lua runtime");
    {
        const JavaLocals locals(env);
        LuaScope scope(l, env);
        try {
            if (!locals.ok)
                throw std::runtime_error("Cannot look up a Java Lua method");
            size_t length = 0;
            const char* name = lua_tolstring(l, 2, &length);
            const auto symbol = javaString(env, {name, length});
            checkJava(env);
            const auto method = env->CallStaticObjectMethod(java.api, java.findObjectMethod, object, symbol);
            checkJava(env);
            toLua(env, method);
            return 1;
        }
        catch (const std::exception& failure) {
            const auto message = env->ExceptionCheck() ? exceptionMessage(env) : failure.what();
            lua_pushlstring(l, message.data(), message.size());
        }
    }
    return lua_error(l);
}

jobject JNICALL evaluate(JNIEnv* env, jclass, jstring path)
{
    try {
        auto* l = state();
        if (!loading || loading->called || !path || luaString(env, path) != loading->path)
            throw std::runtime_error("Java RunLua requires the current selected Lua script");
        loading->called = true;
        loading->status = lua_pcall(l, 0, 1, 0);
        if (loading->status != LUA_OK)
            return nullptr;
        const auto value = toJava(env, -1);
        if (value)
            loading->result = env->NewGlobalRef(value);
        return value;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua allocation failed"); }
    return nullptr;
}

// The weak-key registry ties rewriting to Lua table identity, not to the current Java wrapper.
std::optional<ReferenceOwner> pushTableRewrite(lua_State* l, int index)
{
    if (!hasTableRewrites.load(std::memory_order_relaxed))
        return std::nullopt;
    if (!lua_checkstack(l, 3))
        throw std::runtime_error("Cannot reserve Lua table rewrite stack space");
    index = lua_absindex(l, index);
    lua_rawgetp(l, LUA_REGISTRYINDEX, &tableRewriteKey);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        return std::nullopt;
    }
    lua_pushvalue(l, index);
    lua_rawget(l, -2);
    lua_remove(l, -2);
    if (lua_isnil(l, -1)) {
        lua_pop(l, 1);
        return std::nullopt;
    }
    const auto record = lua_gettop(l);
    lua_rawgeti(l, record, 2);
    lua_rawgeti(l, record, 3);
    const ReferenceOwner owner{static_cast<ReferenceOwner::Kind>(lua_tointeger(l, -2)), lua_tointeger(l, -1)};
    lua_pop(l, 2);
    if (!referenceOwnerIsLive(owner))
        throw std::runtime_error("The Lua table rewrite belongs to a retired actor");
    lua_rawgeti(l, record, 1);
    lua_remove(l, record);
    return owner;
}

ReferenceOwner readKahluaTable(lua_State* l, int table, int key, ReferenceOwner owner)
{
    if (lua_isnil(l, key)) {
        lua_pushnil(l);
        return owner;
    }
    for (int depth = 0; depth < 2000; ++depth) {
        while (const auto rewrite = pushTableRewrite(l, table)) {
            owner = *rewrite;
            lua_replace(l, table);
        }
        lua_pushvalue(l, key);
        if (lua_rawget(l, table) != LUA_TNIL || !lua_getmetatable(l, table))
            return owner;
        lua_replace(l, table);
        lua_pop(l, 1);
    }
    throw std::runtime_error("Lua table metatable chain is too long or cyclic");
}

jobject JNICALL readTable(JNIEnv* env, jclass, jobject table, jobject key)
{
    try {
        auto* l = state();
        jobject result = nullptr;
        auto read = [&] {
            const LuaStack stack(l);
            const auto owner = pushReference(env, table);
            const bool persistent = env->GetLongField(table, java.token) < 0;
            if (!lua_istable(l, -1))
                throw std::runtime_error("Expected a live Lua table");
            const auto target = lua_gettop(l);
            toLua(env, key);
            const auto valueOwner = readKahluaTable(l, target, target + 1, owner);
            result = toJava(env, -1, persistent, valueOwner);
        };
        if (worldAccess(l))
            runLuaOperation(l, read);
        else
            read();
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table read failed"); }
    return nullptr;
}

void JNICALL writeTable(JNIEnv* env, jclass, jobject table, jobject key, jobject value)
{
    try {
        auto* l = state();
        auto write = [&] {
            const LuaStack stack(l);
            const auto owner = pushReference(env, table);
            requireWritableOwner(owner);
            const auto source = lua_gettop(l);
            toLua(env, key);
            if (lua_type(l, -2) != LUA_TTABLE || lua_isnil(l, -1) ||
                (lua_type(l, -1) == LUA_TNUMBER && std::isnan(lua_tonumber(l, -1))))
                throw std::invalid_argument("Expected a live Lua table and valid key");
            toLua(env, value);
            const auto data = lua_gettop(l);
            int target = source;
            while (const auto rewrite = pushTableRewrite(l, target)) {
                requireWritableOwner(*rewrite);
                target = lua_gettop(l);
            }
            while (target > data) {
                lua_pushvalue(l, data - 1);
                lua_pushvalue(l, data);
                lua_rawset(l, target--);
            }
            lua_settop(l, data);
            lua_rawset(l, source);
        };
        if (worldAccess(l))
            runLuaOperation(l, write);
        else
            write();
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table write failed"); }
}

ReferenceOwner pushTable(JNIEnv* env, jobject table);

jobject JNICALL getTableRewrite(JNIEnv* env, jclass, jobject table)
{
    try {
        auto* l = state();
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushTable(env, table);
            if (const auto owner = pushTableRewrite(l, -1))
                result = toJava(env, -1, env->GetLongField(table, java.token) < 0, *owner);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}

void JNICALL setTableRewrite(JNIEnv* env, jclass, jobject table, jobject replacement)
{
    try {
        auto* l = state();
        runLuaOperation(l, [&] {
            requireWritableOwner(pushTable(env, table));
            const auto source = lua_gettop(l);
            ReferenceOwner owner;
            int target = 0;
            if (replacement) {
                owner = pushTable(env, replacement);
                requireWritableOwner(owner);
                target = lua_gettop(l);
                lua_pushvalue(l, target);
                const auto candidate = lua_gettop(l);
                do {
                    if (lua_rawequal(l, source, candidate))
                        throw std::invalid_argument("A Lua table rewrite cannot create a cycle");
                    if (!pushTableRewrite(l, candidate))
                        break;
                    lua_replace(l, candidate);
                } while (true);
                lua_pop(l, 1);
            }
            lua_rawgetp(l, LUA_REGISTRYINDEX, &tableRewriteKey);
            if (lua_isnil(l, -1)) {
                if (!replacement)
                    return;
                lua_pop(l, 1);
                lua_newtable(l);
                lua_newtable(l);
                lua_pushliteral(l, "k");
                lua_setfield(l, -2, "__mode");
                lua_setmetatable(l, -2);
                lua_pushvalue(l, -1);
                lua_rawsetp(l, LUA_REGISTRYINDEX, &tableRewriteKey);
            }
            lua_pushvalue(l, source);
            if (replacement) {
                lua_createtable(l, 3, 0);
                lua_pushvalue(l, target);
                lua_rawseti(l, -2, 1);
                lua_pushinteger(l, static_cast<lua_Integer>(owner.kind));
                lua_rawseti(l, -2, 2);
                lua_pushinteger(l, owner.id);
                lua_rawseti(l, -2, 3);
            } else {
                lua_pushnil(l);
            }
            lua_rawset(l, -3);
            if (replacement)
                hasTableRewrites.store(true, std::memory_order_relaxed);
        });
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

jobject JNICALL getMetatable(JNIEnv* env, jclass, jobject table)
{
    try {
        auto* l = state();
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushReference(env, table);
            if (lua_getmetatable(l, -1))
                result = toJava(env, -1);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}

void JNICALL setMetatable(JNIEnv* env, jclass, jobject table, jobject metatable)
{
    try {
        auto* l = state();
        runLuaOperation(l, [&] {
            pushReference(env, table);
            toLua(env, metatable);
            if (!lua_isnil(l, -1) && !lua_istable(l, -1))
                throw std::invalid_argument("Expected a Lua metatable");
            lua_setmetatable(l, -2);
        });
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

jint JNICALL tableLength(JNIEnv* env, jclass, jobject table)
{
    try {
        auto* l = state();
        jint result = 0;
        auto length = [&] {
            const LuaStack stack(l);
            pushReference(env, table);
            if (!lua_istable(l, -1))
                throw std::runtime_error("Expected a live Lua table");
            const int source = lua_gettop(l);
            if (!pushTableRewrite(l, source)) {
                if (!lua_getmetatable(l, source)) {
                    result = static_cast<jint>(lua_rawlen(l, source));
                    return;
                }
                lua_pop(l, 1);
                lua_pushvalue(l, source);
            }
            const int target = lua_gettop(l);
            while (pushTableRewrite(l, target))
                lua_replace(l, target);

            // Kahlua bounds the search with the original table's size and reads the replacement.
            lua_Integer upper = 0;
            lua_pushnil(l);
            while (lua_next(l, source)) {
                upper += 2;
                lua_pop(l, 1);
            }
            auto present = [&](lua_Integer index) {
                lua_pushvalue(l, target);
                lua_pushinteger(l, index);
                readKahluaTable(l, target + 1, target + 2, {});
                const bool found = !lua_isnil(l, -1);
                lua_pop(l, 3);
                return found;
            };
            const auto limit = std::numeric_limits<jint>::max();
            upper = (std::min)(upper, static_cast<lua_Integer>(limit));
            lua_Integer lower = 0;
            while (lower < upper) {
                const auto midpoint = (lower + upper + 1) / 2;
                if (present(midpoint))
                    lower = midpoint;
                else
                    upper = midpoint - 1;
            }
            while (lower < limit && present(lower + 1))
                ++lower;
            result = static_cast<jint>(lower);
        };
        if (worldAccess(l))
            runLuaOperation(l, length);
        else
            length();
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table length failed"); }
    return 0;
}

ReferenceOwner pushTable(JNIEnv* env, jobject table)
{
    if (!table)
        throw std::invalid_argument("Expected a live Lua table");
    const auto owner = pushReference(env, table);
    if (!lua_istable(state(), -1))
        throw std::invalid_argument("Expected a live Lua table");
    return owner;
}

jobject JNICALL globalTable(JNIEnv* env, jclass)
{
    return env->NewObject(java.table, java.newTable, static_cast<jlong>(0));
}

jlong JNICALL createTableReference(JNIEnv* env, jclass, jobject wrapper)
{
    try {
        auto* l = state();
        jlong token = 0;
        runLuaOperation(l, [&] {
            lua_newtable(l);
            const int index = lua_gettop(l);
            if (!worldAccess(l)) {
                if (active) {
                    token = active->remember(index);
                    active->rememberTable(index, wrapper);
                } else {
                    token = retainStartupReference(l, index);
                }
                return;
            }
            pushWorldReferences(l);
            const int references = lua_gettop(l);
            token = -nextToken.fetch_add(1, std::memory_order_relaxed);
            retainWorldReference(env, l, references, index, wrapper, token, {});
        });
        return token;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table construction failed"); }
    return 0;
}

jobject JNICALL newTable(JNIEnv* env, jclass)
{
    try {
        auto* l = state();
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            lua_newtable(l);
            result = toJava(env, -1);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table creation failed"); }
    return nullptr;
}

jint JNICALL tableSize(JNIEnv* env, jclass, jobject table, jboolean checkEmpty)
{
    try {
        auto* l = state();
        jint size = 0;
        runLuaOperation(l, [&] {
            pushTable(env, table);
            lua_pushnil(l);
            while (lua_next(l, -2)) {
                if (size == std::numeric_limits<jint>::max())
                    throw std::runtime_error("Native Lua table exceeds the Java size limit");
                ++size;
                if (checkEmpty == JNI_TRUE)
                    break;
                lua_pop(l, 1);
            }
        });
        return size;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table size failed"); }
    return 0;
}

void JNICALL wipeTable(JNIEnv* env, jclass, jobject table)
{
    try {
        auto* l = state();
        runLuaOperation(l, [&] {
            const auto owner = pushTable(env, table);
            requireWritableOwner(owner);
            const int index = lua_gettop(l);
            lua_pushnil(l);
            while (lua_next(l, index)) {
                lua_pop(l, 1);
                lua_pushvalue(l, -1);
                lua_pushnil(l);
                lua_rawset(l, index);
            }
        });
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table wipe failed"); }
}

jobject JNICALL snapshotTableKeys(JNIEnv* env, jclass, jobject table)
{
    try {
        auto* l = state();
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            const auto owner = pushTable(env, table);
            const int source = lua_gettop(l);
            lua_newtable(l);
            const int keys = lua_gettop(l);
            lua_Integer count = 0;
            lua_pushnil(l);
            while (lua_next(l, source)) {
                if (count == std::numeric_limits<jint>::max())
                    throw std::runtime_error("Native Lua table exceeds the Java iterator limit");
                lua_pushvalue(l, -2);
                lua_rawseti(l, keys, ++count);
                lua_pop(l, 1);
            }
            result = toJava(env, keys, false, owner);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table key collection failed"); }
    return nullptr;
}

jint JNICALL advanceTableIterator(JNIEnv* env, jclass, jobject table, jobject keys, jint previous,
    jobjectArray pair)
{
    try {
        auto* l = state();
        if (!pair || env->GetArrayLength(pair) != 2 || previous < 0)
            throw std::invalid_argument("Invalid Java Lua table iterator");
        jint found = -1;
        runLuaOperation(l, [&] {
            const auto owner = pushTable(env, table);
            const int source = lua_gettop(l);
            pushTable(env, keys);
            if (static_cast<size_t>(previous) >= lua_rawlen(l, -1))
                return;
            lua_rawgeti(l, -1, static_cast<lua_Integer>(previous) + 1);
            lua_pushvalue(l, -1);
            lua_rawget(l, source);
            const bool persistent = env->GetLongField(table, java.token) < 0;
            const auto key = toJava(env, -2, persistent, owner);
            const auto value = toJava(env, -1, persistent, owner);
            env->SetObjectArrayElement(pair, 0, key);
            checkJava(env);
            env->SetObjectArrayElement(pair, 1, value);
            checkJava(env);
            found = previous + 1;
        });
        return found;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua table iteration failed"); }
    return -1;
}

template<typename Function>
void withAnimalReference(JNIEnv* env, jobject reference, Function&& action)
{
    auto* l = state();
    if (!worldAccess(l) || !reference)
        throw std::runtime_error("Animal access requires the current native world");
    runLuaOperation(l, [&] {
        const LuaStack stack(l);
        const auto owner = pushReference(env, reference);
        action(l, owner);
    });
}

jobject JNICALL animalState(JNIEnv* env, jclass, jobject reference)
{
    try {
        jobject result = nullptr;
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner) {
            const auto animal = LuaAnimals::actorState(l, -1);
            if (!animal)
                throw std::runtime_error("The native animal is no longer active");
            const auto type = javaString(env, animal->type);
            const auto name = animal->name.empty() ? nullptr : javaString(env, animal->name);
            checkJava(env);
            result = env->NewObject(java.animalState, java.newAnimalState,
                static_cast<jint>(animal->id), type, name, static_cast<jint>(animal->age), static_cast<jint>(animal->stageAge),
                animal->x, animal->y, animal->z, animal->health, animal->size, animal->forwardX, animal->forwardY,
                animal->weight, animal->stress, animal->trailerBaseSize,
                static_cast<jboolean>(animal->active), static_cast<jboolean>(animal->moving),
                static_cast<jboolean>(animal->running), static_cast<jboolean>(animal->wild),
                static_cast<jboolean>(animal->female), static_cast<jboolean>(animal->baby),
                static_cast<jboolean>(animal->movementBlocked), static_cast<jboolean>(animal->pathQueued),
                static_cast<jboolean>(animal->pathFailed), static_cast<jboolean>(animal->fleeZombies));
            env->DeleteLocalRef(type);
            env->DeleteLocalRef(name);
            checkJava(env);
        });
        return result;
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}

jobject JNICALL animalModData(JNIEnv* env, jclass, jobject reference)
{
    try {
        jobject result = nullptr;
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner owner) {
            if (!LuaAnimals::pushActorModData(l, -1))
                throw std::runtime_error("The native animal is no longer active");
            result = toJava(env, -1, true, owner);
        });
        return result;
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}

void JNICALL setAnimalDirection(JNIEnv* env, jclass, jobject reference, jfloat x, jfloat y)
{
    try {
        if (!std::isfinite(x) || !std::isfinite(y))
            throw std::invalid_argument("Animal direction must be finite");
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner) {
            if (!LuaAnimals::setActorDirection(l, -1, x, y))
                throw std::runtime_error("The native animal is no longer active");
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

void JNICALL setAnimalPath(JNIEnv* env, jclass, jobject reference, jint x, jint y, jint z)
{
    try {
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner) {
            if (!LuaAnimals::setActorPath(l, -1, x, y, z))
                throw std::invalid_argument("Animal destination requires a live animal and a valid map position");
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

void JNICALL setAnimalMovementBlocked(JNIEnv* env, jclass, jobject reference, jboolean blocked)
{
    try {
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner) {
            if (!LuaAnimals::setActorMovementBlocked(l, -1, blocked == JNI_TRUE))
                throw std::runtime_error("The native animal is no longer active");
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

void JNICALL setAnimalRunning(JNIEnv* env, jclass, jobject reference, jboolean running)
{
    try {
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner) {
            if (!LuaAnimals::setActorRunning(l, -1, running == JNI_TRUE))
                throw std::runtime_error("The native animal is no longer active");
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

bool advancePendingAnimalWalk(lua_State* l)
{
    auto* walk = pendingAnimalWalk;
    if (!walk || walk->state != l || walk->actor != lua_topointer(l, -1) || walk->invoked)
        return false;
    walk->invoked = true;
    walk->moved = walk->step(walk->context);
    return true;
}

void JNICALL advanceAnimalWalk(JNIEnv* env, jclass, jobject reference)
{
    try {
        withAnimalReference(env, reference, [&](lua_State* l, ReferenceOwner) {
            if (!advancePendingAnimalWalk(l))
                throw std::runtime_error("Animal walking requires its current native movement step");
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

void JNICALL stepAnimalPath(JNIEnv* env, jclass, jobject reference)
{
    try {
        withAnimalReference(env, reference, [](lua_State* l, ReferenceOwner) { advancePendingAnimalWalk(l); });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

jobject JNICALL compileSource(JNIEnv* env, jclass, jstring source, jstring name, jobject environment)
{
    try {
        if (!source)
            throw std::invalid_argument("Expected Lua source text");
        const auto code = luaString(env, source);
        const auto chunkName = name ? luaString(env, name) : std::string("=(loadstring)");
        auto* l = state();
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            const LuaStack stack(l);
            const auto owner = pushTable(env, environment);
            const int table = lua_gettop(l);
            const int status = loadStockLua(l, code, chunkName.c_str());
            if (status != LUA_OK) {
                const char* message = lua_tostring(l, -1);
                if (const auto error = env->FindClass("java/io/IOException")) {
                    env->ThrowNew(error, message ? message : "Could not compile Lua source");
                    env->DeleteLocalRef(error);
                }
                return;
            }
            lua_pushvalue(l, table);
            if (!lua_setupvalue(l, -2, 1))
                throw std::runtime_error("The Lua source chunk has no environment upvalue");
            result = toJava(env, -1, worldAccess(l), owner);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua source compilation failed"); }
    return nullptr;
}

jobjectArray JNICALL protectedCall(JNIEnv* env, jclass, jobject environment, jobject function, jobjectArray arguments)
{
    try {
        auto* l = state();
        jobjectArray result = nullptr;
        auto call = [&] {
            const LuaStack stack(l);
            if (!environment || !env->IsInstanceOf(environment, java.table))
                throw std::invalid_argument("Expected the native Lua environment");
            lua_pushnil(l);  // Space for the success flag.
            toLua(env, function);
            const int count = luaValues(env, arguments);
            const bool ok = lua_pcall(l, count, LUA_MULTRET, 0) == LUA_OK;
            lua_pushboolean(l, ok);
            lua_replace(l, stack.top + 1);
            if (lua_gettop(l) - stack.top > maximumArguments)
                throw std::runtime_error("Too many Lua call results");
            result = javaValues(env, stack.top + 1, lua_gettop(l) - stack.top);
        };
        if (worldAccess(l))
            runLuaOperation(l, call);
        else
            call();
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native Lua callback failed"); }
    return nullptr;
}

lua_State* modDataState()
{
    auto* l = state();
    if (!worldAccess(l))
        throw std::runtime_error("Java ModData access requires the current native world on this thread");
    return l;
}

void JNICALL saveGlobalModData(JNIEnv* env, jclass)
{
    try {
        auto* l = modDataState();
        saveNamedWorldModData(l, activeWorld.revision);
    } catch (const std::exception& failure) {
        if (const jclass error = env->FindClass("java/io/IOException")) {
            env->ThrowNew(error, failure.what());
            env->DeleteLocalRef(error);
        }
    }
}

enum class ModDataOperation : jint { Get, GetOrCreate, Create, Remove };

jobject JNICALL accessModData(JNIEnv* env, jclass, jstring name, jint operation)
{
    try {
        auto* l = modDataState();
        const auto mode = static_cast<ModDataOperation>(operation);
        if (!name || operation < static_cast<jint>(ModDataOperation::Get) ||
            operation > static_cast<jint>(ModDataOperation::Remove))
            throw std::invalid_argument("Invalid Java GlobalModData request");
        const auto tag = luaString(env, name);
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushModData(l);
            const int registry = lua_gettop(l);
            lua_pushlstring(l, tag.data(), tag.size());
            lua_rawget(l, registry);
            if (lua_isnil(l, -1)) {
                if (mode == ModDataOperation::Get || mode == ModDataOperation::Remove)
                    return;
                lua_pop(l, 1);
                lua_newtable(l);
                result = toJava(env, -1, true);
                lua_pushlstring(l, tag.data(), tag.size());
                lua_pushvalue(l, -2);
                lua_rawset(l, registry);
            } else if (mode != ModDataOperation::Create) {
                result = toJava(env, -1, true);
                if (mode == ModDataOperation::Remove) {
                    lua_pushlstring(l, tag.data(), tag.size());
                    lua_pushnil(l);
                    lua_rawset(l, registry);
                }
            }
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native GlobalModData lookup failed"); }
    return nullptr;
}

void JNICALL putModData(JNIEnv* env, jclass, jstring name, jobject table)
{
    try {
        auto* l = modDataState();
        if (!name || !table)
            throw std::invalid_argument("GlobalModData requires a name and a live Lua table");
        const auto tag = luaString(env, name);
        runLuaOperation(l, [&] {
            pushModData(l);
            lua_pushlstring(l, tag.data(), tag.size());
            pushReference(env, table);
            if (!lua_istable(l, -1))
                throw std::invalid_argument("GlobalModData requires a live Lua table");
            lua_rawset(l, -3);
        });
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native GlobalModData update failed"); }
}

jobjectArray JNICALL modDataNames(JNIEnv* env, jclass)
{
    try {
        auto* l = modDataState();
        std::vector<std::string> names;
        runLuaOperation(l, [&] {
            pushModData(l);
            lua_pushnil(l);
            while (lua_next(l, -2)) {
                if (lua_type(l, -2) == LUA_TSTRING) {
                    size_t length = 0;
                    const char* name = lua_tolstring(l, -2, &length);
                    names.emplace_back(name, length);
                }
                lua_pop(l, 1);
            }
        });
        if (names.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
            throw std::runtime_error("Too many native GlobalModData tables");
        const auto result = env->NewObjectArray(static_cast<jsize>(names.size()), java.string, nullptr);
        checkJava(env);
        for (size_t index = 0; index < names.size(); ++index) {
            const auto name = javaString(env, names[index]);
            checkJava(env);
            env->SetObjectArrayElement(result, static_cast<jsize>(index), name);
            env->DeleteLocalRef(name);
            checkJava(env);
        }
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native GlobalModData name collection failed"); }
    return nullptr;
}

jobjectArray JNICALL playerActionHands(JNIEnv* env, jclass, jlong revision)
{
    // Snapshot the currently scheduled Lua action. Never publish a reference to
    // its table or resolve an inventory handle from a previous world.
    auto* l = activeWorld.state;
    if (!worldAccess(l) || !activeWorld.player || static_cast<uint64_t>(revision) != activeWorld.revision)
        return nullptr;
    try {
        jobjectArray result = nullptr;
        runLuaOperation(l, [&] {
            if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.currentTimedAction") != LUA_TTABLE)
                return;
            const int action = lua_gettop(l);
            for (auto field : {"overridesHands", "primaryHandItem", "secondaryHandItem",
                               "primaryHandMdl", "secondaryHandMdl"}) {
                lua_pushstring(l, field);
                lua_rawget(l, action);
            }
            result = javaValues(env, action + 1, 5, true);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Cannot read timed action hand models"); }
    return nullptr;
}

jobject JNICALL playerModData(JNIEnv* env, jclass, jlong revision)
{
    try {
        auto* l = modDataState();
        if (static_cast<uint64_t>(revision) != activeWorld.revision || !activeWorld.player)
            throw std::runtime_error("Player ModData belongs to a different native world");
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushObjectModData(l, localPlayerModData);
            result = toJava(env, -1, true, {ReferenceOwner::Kind::Player, activeWorld.player});
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native player ModData lookup failed"); }
    return nullptr;
}

std::string survivorDataKey(jlong revision, jlong id)
{
    if (static_cast<uint64_t>(revision) != activeWorld.revision ||
        !nativeSurvivorExists(activeWorld.revision, id))
        throw std::runtime_error("Survivor ModData requires a live actor in the current native world");
    return "survivor:" + std::to_string(id);
}

jobject JNICALL survivorModData(JNIEnv* env, jclass, jlong revision, jlong id)
{
    try {
        auto* l = modDataState();
        const auto key = survivorDataKey(revision, id);
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushObjectModData(l, key);
            result = toJava(env, -1, true, {ReferenceOwner::Kind::Survivor, id});
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native survivor ModData lookup failed"); }
    return nullptr;
}

void JNICALL adoptSurvivorModData(JNIEnv* env, jclass, jlong revision, jlong id, jobject table)
{
    try {
        auto* l = modDataState();
        const auto key = survivorDataKey(revision, id);
        if (!nativeSurvivorCanChange(activeWorld.revision))
            throw std::runtime_error("Survivor ModData adoption requires the simulation frame");
        if (!table || !env->IsInstanceOf(table, java.table) || env->GetLongField(table, java.token) >= 0)
            throw std::invalid_argument("Survivor ModData requires a current-world Lua table");
        runLuaOperation(l, [&] {
            const auto owner = pushTable(env, table);
            if (owner.kind != ReferenceOwner::Kind::World &&
                (owner.kind != ReferenceOwner::Kind::Survivor || owner.id != id))
                throw std::invalid_argument("Survivor ModData belongs to a different actor");
            const auto reference = worldReferences.find(lua_topointer(l, -1));
            if (reference == worldReferences.end())
                throw std::runtime_error("The survivor ModData reference has expired");
            setObjectModData(l, key, -1);
            reference->second.owner = {ReferenceOwner::Kind::Survivor, id};
        });
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native survivor ModData update failed"); }
}

std::string itemDataKey(jlong revision, uint32_t id)
{
    if (static_cast<uint64_t>(revision) != activeWorld.revision)
        throw std::runtime_error("Item ModData belongs to a different native world");
    const auto item = nativeItem(id);
    if (!item)
        throw std::runtime_error("Item ModData requires a live native item");
    std::string key = "item:" + std::to_string(id) + ':';
    key += item->type;
    return key;
}

jobject JNICALL itemModData(JNIEnv* env, jclass, jlong revision, jint handle)
{
    try {
        auto* l = modDataState();
        const auto id = static_cast<uint32_t>(handle);
        const auto key = itemDataKey(revision, id);
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushObjectModData(l, key);
            result = toJava(env, -1, true, {ReferenceOwner::Kind::Item, id});
        });
        return result;
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native item ModData lookup failed"); }
    return nullptr;
}

jboolean JNICALL hasItemModData(JNIEnv* env, jclass, jlong revision, jint handle)
{
    try {
        auto* l = modDataState();
        const auto key = itemDataKey(revision, static_cast<uint32_t>(handle));
        bool result = false;
        runLuaOperation(l, [&] {
            peekObjectModData(l, key);
            if (lua_istable(l, -1)) {
                lua_pushnil(l);
                result = lua_next(l, -2) != 0;
            }
        });
        return result ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native item ModData check failed"); }
    return JNI_FALSE;
}

void JNICALL adoptItemModData(JNIEnv* env, jclass, jlong revision, jint handle, jobject table)
{
    try {
        auto* l = modDataState();
        const auto id = static_cast<uint32_t>(handle);
        const auto key = itemDataKey(revision, id);
        const ReferenceOwner item{ReferenceOwner::Kind::Item, id};
        requireWritableOwner(item);
        if (!table || !env->IsInstanceOf(table, java.table) || env->GetLongField(table, java.token) >= 0)
            throw std::invalid_argument("Item ModData requires a current-world Lua table");
        runLuaOperation(l, [&] {
            const auto owner = pushTable(env, table);
            if (owner.kind != ReferenceOwner::Kind::World &&
                (owner.kind != item.kind || owner.id != item.id))
                throw std::invalid_argument("Item ModData belongs to another native owner");
            const auto reference = worldReferences.find(lua_topointer(l, -1));
            if (reference == worldReferences.end())
                throw std::runtime_error("The item ModData reference has expired");
            setObjectModData(l, key, -1);
            reference->second.owner = item;
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native item ModData adoption failed"); }
}

std::string zombieDataKey(uint64_t revision, uint32_t id, bool requireActor)
{
    if (revision != activeWorld.revision || (requireActor && !referenceOwnerIsLive({ReferenceOwner::Kind::Zombie, id})))
        throw std::runtime_error("Zombie ModData requires the active native actor");
    return "zombie:" + std::to_string(id);
}

jobject JNICALL zombieModData(JNIEnv* env, jclass, jlong revision, jint handle)
{
    try {
        auto* l = modDataState();
        const auto id = static_cast<uint32_t>(handle);
        const auto key = zombieDataKey(static_cast<uint64_t>(revision), id, true);
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushObjectModData(l, key);
            result = toJava(env, -1, true, {ReferenceOwner::Kind::Zombie, id});
        });
        return result;
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}

void JNICALL restoreZombieModData(JNIEnv* env, jclass, jlong revision, jint handle, jbyteArray saved)
{
    try {
        auto* l = modDataState();
        const auto id = static_cast<uint32_t>(handle);
        const auto key = zombieDataKey(static_cast<uint64_t>(revision), id, true);
        requireWritableOwner({ReferenceOwner::Kind::Zombie, id});
        const auto bytes = javaByteString(env, saved, modDataLimit);
        runLuaOperation(l, [&] {
            pushSavedModDataTable(l, bytes);
            setObjectModData(l, key, -1);
        });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

void JNICALL forgetZombieModData(JNIEnv* env, jclass, jlong revision, jint handle)
{
    try {
        auto* l = modDataState();
        const auto id = static_cast<uint32_t>(handle);
        const auto key = zombieDataKey(static_cast<uint64_t>(revision), id, false);
        requireWritableOwner({ReferenceOwner::Kind::Zombie, id});
        runLuaOperation(l, [&] { removeObjectModData(l, key); });
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
}

jbyteArray JNICALL saveObjectModData(JNIEnv* env, jclass, jobject table)
{
    try {
        auto* l = modDataState();
        std::string saved;
        runLuaOperation(l, [&] {
            pushTable(env, table);
            saved = snapshotModDataTable(l, -1);
        });
        return javaBytes(env, saved);
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}

jobject JNICALL tileObjectModData(JNIEnv* env, jclass, jlong revision, jint x, jint y, jint z,
    jint sprite, jint occurrence, jstring name, jboolean create)
{
    auto* l = activeWorld.state;
    if (!worldAccess(l) || static_cast<uint64_t>(revision) != activeWorld.revision ||
        x < 0 || x > 65535 || y < 0 || y > 65535 || z < -32 || z > 31 || sprite < 0 || occurrence < 0)
        return nullptr;
    try {
        const auto key = tileObjectDataKey(x, y, z, static_cast<uint32_t>(sprite),
            name ? luaString(env, name) : std::string{}, static_cast<uint32_t>(occurrence), false);
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            if (create) pushObjectModData(l, key);
            else peekObjectModData(l, key);
            if (lua_istable(l, -1)) result = toJava(env, -1, true);
        });
        return result;
    } catch (const std::exception& failure) { throwJava(env, failure.what()); }
    catch (...) { throwJava(env, "Native tile ModData lookup failed"); }
    return nullptr;
}

jobject JNICALL loadObjectModData(JNIEnv* env, jclass, jbyteArray saved)
{
    try {
        auto* l = modDataState();
        const auto bytes = javaByteString(env, saved, modDataLimit);
        jobject result = nullptr;
        runLuaOperation(l, [&] {
            pushSavedModDataTable(l, bytes);
            result = toJava(env, -1, true);
        });
        return result;
    }
    catch (const std::exception& failure) { throwJava(env, failure.what()); }
    return nullptr;
}
}

void publishJavaButtons(int mask)
{
    if (!java.vm || !java.playerButtons) return;
    if (auto* env = javaEnvironment(java.vm)) {
        env->CallStaticVoidMethod(java.api, java.playerButtons, static_cast<jint>(mask));
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
            log("Java player input callback failed");
        }
    }
}

bool bindJavaLua(JavaVM* vm, JNIEnv* env)
{
    const JavaLocals locals(env);
    if (!locals.ok)
        return false;
    java.api = retainClass(env, "pzre/bridge/NativeLua");
    if (java.api) java.playerButtons = env->GetStaticMethodID(java.api, "playerButtons", "(I)V");
    java.reference = retainClass(env, "pzre/bridge/NativeLua$Reference");
    java.table = retainClass(env, "se/krka/kahlua/j2se/KahluaTableImpl");
    java.javaFunction = retainClass(env, "se/krka/kahlua/vm/JavaFunction");
    java.exportedFunction = retainClass(env, "pzre/bridge/NativeLua$ExportedFunction");
    java.transactions = retainClass(env, "pzre/bridge/NativeTransactions");
    java.stockFunction = retainClass(env, "pzre/bridge/NativeLua$StockFunction");
    java.closure = retainClass(env, "se/krka/kahlua/vm/LuaClosure");
    java.animal = retainClass(env, "zombie/characters/animals/IsoAnimal");
    java.animalState = retainClass(env, "pzre/bridge/NativeLua$AnimalState");
    java.object = retainClass(env, "java/lang/Object");
    java.string = retainClass(env, "java/lang/String");
    java.boolean = retainClass(env, "java/lang/Boolean");
    java.number = retainClass(env, "java/lang/Number");
    java.boxedValues = retainClass(env, "zombie/core/BoxedStaticValues");
    const auto throwable = env->FindClass("java/lang/Throwable");
    if (!java.api || !java.reference || !java.table || !java.javaFunction || !java.exportedFunction || !java.transactions ||
        !java.stockFunction || !java.closure || !java.animal ||
        !java.animalState || !java.object || !java.string || !java.boolean || !java.number || !java.boxedValues || !throwable)
        return false;
    java.initialize = env->GetStaticMethodID(java.api, "initialize", "()V");
    java.load = env->GetStaticMethodID(java.api, "load", "(Ljava/lang/String;)Ljava/lang/Object;");
    java.invoke = env->GetStaticMethodID(java.api, "invoke", "(Lse/krka/kahlua/vm/JavaFunction;[Ljava/lang/Object;)[Ljava/lang/Object;");
    java.findObjectMethod = env->GetStaticMethodID(java.api, "findObjectMethod",
        "(Ljava/lang/Object;Ljava/lang/String;)Lse/krka/kahlua/vm/JavaFunction;");
    java.liveSquare = env->GetStaticMethodID(java.api, "liveSquare", "(JIII)Ljava/lang/Object;");
    java.squareCoordinates = env->GetStaticMethodID(java.api, "squareCoordinates", "(JLjava/lang/Object;)[I");
    java.liveItem = env->GetStaticMethodID(java.transactions, "item", "(JI)Lzombie/inventory/InventoryItem;");
    java.liveItemId = env->GetStaticMethodID(java.transactions, "liveItemId", "(JLjava/lang/Object;)J");
    java.walkAnimal = env->GetStaticMethodID(java.api, "walkAnimal", "(Lzombie/characters/animals/IsoAnimal;)V");
    java.stockForSymbol = env->GetStaticMethodID(java.api, "stockFunction", "(Ljava/lang/String;)Lse/krka/kahlua/vm/JavaFunction;");
    java.newReference = env->GetMethodID(java.reference, "<init>", "(J)V");
    java.newClosure = env->GetMethodID(java.closure, "<init>", "(J)V");
    java.newAnimal = env->GetMethodID(java.animal, "<init>", "(J)V");
    java.newAnimalState = env->GetMethodID(java.animalState, "<init>", "(ILjava/lang/String;Ljava/lang/String;IIFFFFFFFFFFZZZZZZZZZZ)V");
    java.animalReference = env->GetFieldID(java.animal, "reference", "Lpzre/bridge/NativeLua$Reference;");
    java.newTable = env->GetMethodID(java.table, "<init>", "(J)V");
    java.token = env->GetFieldID(java.reference, "token", "J");
    java.stockSymbol = env->GetFieldID(java.stockFunction, "symbol", "Ljava/lang/String;");
    java.boxBoolean = env->GetStaticMethodID(java.boolean, "valueOf", "(Z)Ljava/lang/Boolean;");
    java.boxNumber = env->GetStaticMethodID(java.boxedValues, "toDouble", "(D)Ljava/lang/Double;");
    java.booleanValue = env->GetMethodID(java.boolean, "booleanValue", "()Z");
    java.doubleValue = env->GetMethodID(java.number, "doubleValue", "()D");
    java.errorMessage = env->GetMethodID(throwable, "getMessage", "()Ljava/lang/String;");
    if (env->ExceptionCheck())
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("evaluate"), const_cast<char*>("(Ljava/lang/String;)Ljava/lang/Object;"), reinterpret_cast<void*>(evaluate)},
        {const_cast<char*>("compile"), const_cast<char*>("(Ljava/lang/String;Ljava/lang/String;Lse/krka/kahlua/vm/KahluaTable;)Lse/krka/kahlua/vm/LuaClosure;"), reinterpret_cast<void*>(compileSource)},
        {const_cast<char*>("animalState"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)Lpzre/bridge/NativeLua$AnimalState;"), reinterpret_cast<void*>(animalState)},
        {const_cast<char*>("animalModData"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(animalModData)},
        {const_cast<char*>("setAnimalDirection"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;FF)V"), reinterpret_cast<void*>(setAnimalDirection)},
        {const_cast<char*>("setAnimalPath"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;III)V"), reinterpret_cast<void*>(setAnimalPath)},
        {const_cast<char*>("setAnimalMovementBlocked"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Z)V"), reinterpret_cast<void*>(setAnimalMovementBlocked)},
        {const_cast<char*>("setAnimalRunning"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Z)V"), reinterpret_cast<void*>(setAnimalRunning)},
        {const_cast<char*>("advanceAnimalWalk"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)V"), reinterpret_cast<void*>(advanceAnimalWalk)},
        {const_cast<char*>("stepAnimalPath"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)V"), reinterpret_cast<void*>(stepAnimalPath)},
        {const_cast<char*>("protectedCall"), const_cast<char*>("(Lse/krka/kahlua/vm/KahluaTable;Ljava/lang/Object;[Ljava/lang/Object;)[Ljava/lang/Object;"), reinterpret_cast<void*>(protectedCall)},
        {const_cast<char*>("read"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Ljava/lang/Object;)Ljava/lang/Object;"), reinterpret_cast<void*>(readTable)},
        {const_cast<char*>("write"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Ljava/lang/Object;Ljava/lang/Object;)V"), reinterpret_cast<void*>(writeTable)},
        {const_cast<char*>("getRewrite"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)Lse/krka/kahlua/j2se/KahluaTableImpl;"), reinterpret_cast<void*>(getTableRewrite)},
        {const_cast<char*>("setRewrite"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Lse/krka/kahlua/j2se/KahluaTableImpl;)V"), reinterpret_cast<void*>(setTableRewrite)},
        {const_cast<char*>("getMetatable"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(getMetatable)},
        {const_cast<char*>("setMetatable"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Lse/krka/kahlua/vm/KahluaTable;)V"), reinterpret_cast<void*>(setMetatable)},
        {const_cast<char*>("length"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)I"), reinterpret_cast<void*>(tableLength)},
        {const_cast<char*>("globals"), const_cast<char*>("()Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(globalTable)},
        {const_cast<char*>("newTable"), const_cast<char*>("()Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(newTable)},
        {const_cast<char*>("createTableReference"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)J"), reinterpret_cast<void*>(createTableReference)},
        {const_cast<char*>("size"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Z)I"), reinterpret_cast<void*>(tableSize)},
        {const_cast<char*>("wipe"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)V"), reinterpret_cast<void*>(wipeTable)},
        {const_cast<char*>("snapshotKeys"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;)Lpzre/bridge/NativeLua$Table;"), reinterpret_cast<void*>(snapshotTableKeys)},
        {const_cast<char*>("advance"), const_cast<char*>("(Lpzre/bridge/NativeLua$Reference;Lpzre/bridge/NativeLua$Reference;I[Ljava/lang/Object;)I"), reinterpret_cast<void*>(advanceTableIterator)},
        {const_cast<char*>("accessGlobalModData"), const_cast<char*>("(Ljava/lang/String;I)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(accessModData)},
        {const_cast<char*>("putGlobalModData"), const_cast<char*>("(Ljava/lang/String;Lpzre/bridge/NativeLua$Table;)V"), reinterpret_cast<void*>(putModData)},
        {const_cast<char*>("globalModDataNames"), const_cast<char*>("()[Ljava/lang/String;"), reinterpret_cast<void*>(modDataNames)},
        {const_cast<char*>("saveGlobalModData"), const_cast<char*>("()V"), reinterpret_cast<void*>(saveGlobalModData)},
        {const_cast<char*>("playerActionHands"), const_cast<char*>("(J)[Ljava/lang/Object;"), reinterpret_cast<void*>(playerActionHands)},
        {const_cast<char*>("playerModData"), const_cast<char*>("(J)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(playerModData)},
        {const_cast<char*>("survivorModData"), const_cast<char*>("(JJ)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(survivorModData)},
        {const_cast<char*>("adoptSurvivorModData"), const_cast<char*>("(JJLse/krka/kahlua/vm/KahluaTable;)V"), reinterpret_cast<void*>(adoptSurvivorModData)},
        {const_cast<char*>("itemModData"), const_cast<char*>("(JI)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(itemModData)},
        {const_cast<char*>("hasItemModData"), const_cast<char*>("(JI)Z"), reinterpret_cast<void*>(hasItemModData)},
        {const_cast<char*>("adoptItemModData"), const_cast<char*>("(JILse/krka/kahlua/vm/KahluaTable;)V"), reinterpret_cast<void*>(adoptItemModData)},
        {const_cast<char*>("tileObjectModData"), const_cast<char*>("(JIIIIILjava/lang/String;Z)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(tileObjectModData)},
        {const_cast<char*>("zombieModData"), const_cast<char*>("(JI)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(zombieModData)},
        {const_cast<char*>("restoreZombieModData"), const_cast<char*>("(JI[B)V"), reinterpret_cast<void*>(restoreZombieModData)},
        {const_cast<char*>("forgetZombieModData"), const_cast<char*>("(JI)V"), reinterpret_cast<void*>(forgetZombieModData)},
        {const_cast<char*>("saveObjectModData"), const_cast<char*>("(Lse/krka/kahlua/vm/KahluaTable;)[B"), reinterpret_cast<void*>(saveObjectModData)},
        {const_cast<char*>("loadObjectModData"), const_cast<char*>("([B)Lse/krka/kahlua/vm/KahluaTable;"), reinterpret_cast<void*>(loadObjectModData)},
        {const_cast<char*>("releaseWorldReference"), const_cast<char*>("(J)V"), reinterpret_cast<void*>(releaseWorldReference)}
    };
    if (env->RegisterNatives(java.api, methods, static_cast<jint>(std::size(methods))) != JNI_OK)
        return false;
    java.vm = vm;
    return true;
}

void callJavaInLuaScope(lua_State* l, JNIEnv* env, jclass type, jmethodID method, const jvalue* arguments)
{
    const LuaScope scope(l, env);
    env->CallStaticVoidMethodA(type, method, arguments);
}

std::optional<SandboxValue> readJavaSandboxVariable(std::string_view name, const SandboxValue& declared)
{
    auto* l = active ? active->state : activeWorld.state;
    std::optional<SandboxValue> result;
    if (l)
        runLuaOperation(l, [&] { result = readLuaSandboxValue(l, name, declared); });
    return result;
}

std::optional<SandboxValues> refreshJavaSandboxVariables(const SandboxValues& defaults)
{
    auto* l = active ? active->state : activeWorld.state;
    if (!l)
        return {};
    SandboxValues overrides;
    runLuaOperation(l, [&] {
        refreshSandboxVars(l);
        for (const auto& [name, declared] : defaults) {
            auto actual = readLuaSandboxValue(l, name, declared);
            if (actual && *actual != declared)
                overrides.emplace(name, std::move(*actual));
        }
    });
    return overrides;
}

bool initializeJavaLua(lua_State* l)
{
    if (l)
        publishedLuaState = l;
    auto* env = java.vm ? javaEnvironment(java.vm) : nullptr;
    if (!env)
        return false;
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return false;
    }
    luaL_newmetatable(l, javaFunctionClass);
    lua_pushcfunction(l, releaseJavaValue);
    lua_setfield(l, -2, "__gc");
    lua_pop(l, 1);
    luaL_newmetatable(l, javaObjectClass);
    lua_pushcfunction(l, releaseJavaValue);
    lua_setfield(l, -2, "__gc");
    lua_pushcfunction(l, javaObjectMethod);
    lua_setfield(l, -2, "__index");
    lua_pushliteral(l, "Java object");
    lua_setfield(l, -2, "__metatable");
    lua_pop(l, 1);
    lua_newtable(l);
    const int functions = lua_gettop(l);
    for (const char* name : {"pairs", "tonumber", "tostring", "string.find", "string.match"}) {
        const std::string_view symbol(name);
        if (symbol.rfind("string.", 0) == 0) {
            lua_getglobal(l, "string");
            lua_getfield(l, -1, name + 7);
            lua_remove(l, -2);
        } else {
            lua_getglobal(l, name);
        }
        lua_pushvalue(l, -1);
        lua_setfield(l, functions, name);
        lua_pushstring(l, name);
        lua_rawset(l, functions);
    }
    lua_rawsetp(l, LUA_REGISTRYINDEX, &stockFunctionsKey);
    LuaScope scope(l, env);
    env->CallStaticVoidMethod(java.api, java.initialize);
    if (env->ExceptionCheck()) {
        log("FJL Lua initialization failed", exceptionMessage(env).c_str());
        return false;
    }
    if (fiveAcLayout())
        publishJavaSafehouses(l, env);
    log("FJL Lua lifecycle attached to the native Lua state");
    return true;
}

void detachPublishedLuaState(lua_State* l) noexcept
{
    if (publishedLuaState == l)
        publishedLuaState = nullptr;
    for (auto entry = startupReferences.begin(); entry != startupReferences.end();) {
        if (entry->second.state == l)
            entry = startupReferences.erase(entry);
        else
            ++entry;
    }
}

void retireJavaLuaWorld(lua_State* l) noexcept
{
    if (!l || worldReferenceState != l)
        return;
    worldReferenceState = nullptr;
    if (auto* env = javaEnvironment(java.vm)) {
        for (const auto& entry : worldReferences)
            env->DeleteWeakGlobalRef(entry.second.wrapper);
    }
    worldReferences.clear();
    if (lua_checkstack(l, 1)) {
        lua_pushnil(l);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &worldReferenceKey);
    }
}

void resetJavaLuaWorld(lua_State* l) noexcept
{
    retireJavaLuaWorld(worldReferenceState);
    try {
        runLuaOperation(l, [l] {
            lua_newtable(l);
            lua_rawsetp(l, LUA_REGISTRYINDEX, &worldReferenceKey);
        });
        worldReferenceState = l;
    } catch (const std::exception& failure) {
        log("Cannot open the Java Lua reference registry", failure.what());
    }
}

JavaLuaWorldScope::JavaLuaWorldScope(lua_State* l, uint64_t revision, int64_t playerGeneration) noexcept
    : previousState(activeWorld.state), previousRevision(activeWorld.revision), previousPlayer(activeWorld.player)
{
    activeWorld = {l == worldReferenceState ? l : nullptr, revision, playerGeneration};
    if (activeWorld.state && activeWorld.state != previousState)
        releaseWorldReferences(l);
}

JavaLuaWorldScope::~JavaLuaWorldScope()
{
    activeWorld = {previousState, previousRevision, previousPlayer};
}

bool hasJavaLuaWorldScope() noexcept
{
    return activeWorld.state != nullptr;
}

std::optional<bool> dispatchJavaAnimalWalk(lua_State* l, uint32_t id, int64_t revision,
    AnimalWalkStep step, void* context)
{
    if (!worldAccess(l) || !java.walkAnimal || (active && active->state != l))
        return std::nullopt;
    if (pendingAnimalWalk)
        return false;
    auto* env = javaEnvironment(java.vm);
    if (!env)
        return std::nullopt;
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return std::nullopt;
    }

    std::optional<bool> moved;
    try {
        runLuaOperation(l, [&] {
            const LuaStack stack(l);
            if (!LuaAnimals::pushWalkActor(l, id, revision))
                return;
            const auto animal = toJava(env, -1, true);
            PendingAnimalWalk walk(l, lua_topointer(l, -1), step, context);
            // The Java method may cancel or modify the actor. Once it runs, its
            // continuation alone may advance this native step.
            moved = false;
            env->CallStaticVoidMethod(java.api, java.walkAnimal, animal);
            moved = walk.moved;
            checkJava(env);
        });
    } catch (const std::exception& failure) {
        const auto error = env->ExceptionCheck() ? exceptionMessage(env) : failure.what();
        thread_local std::string lastError;
        if (error != lastError) {
            log("FJL animal walking failed", error.c_str());
            lastError = error;
        }
    }
    return moved;
}

int loadThroughJava(lua_State* l, std::string_view path)
{
    auto* env = javaEnvironment(java.vm);
    if (!env)
        return lua_pcall(l, 0, 1, 0);
    const JavaLocals locals(env);
    if (!locals.ok) {
        env->ExceptionClear();
        return lua_pcall(l, 0, 1, 0);
    }
    LuaScope scope(l, env);
    Load call(env, path);
    try {
        const auto file = javaString(env, path);
        checkJava(env);
        const auto value = env->CallStaticObjectMethod(java.api, java.load, file);
        checkJava(env);
        if (call.called && call.status != LUA_OK)
            return call.status;
        if (!call.called || env->IsSameObject(call.result, value) != JNI_TRUE) {
            toLua(env, value);
            lua_replace(l, -2);
        }
        return LUA_OK;
    }
    catch (const std::exception& failure) {
        const auto error = env->ExceptionCheck() ? exceptionMessage(env) : failure.what();
        log("FJL Lua lifecycle error", error.c_str());
        return call.called ? call.status : lua_pcall(l, 0, 1, 0);
    }
}
}
