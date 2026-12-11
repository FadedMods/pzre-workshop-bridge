#include "native_survivors.hpp"
#include "actor_status.hpp"
#include "animation_variables.hpp"
#include "fork_world.hpp"
#include "java_values.hpp"
#include "lua.h"
#include "lua_inventory.hpp"
#include "lua_mod_data.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include "survivor_draw.hpp"
#include "survivor_equipment.hpp"
#include "survivor_state.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

namespace pzre {
namespace {
// ef4deb575 pz_islands.odin. Rows contain the shared Player core at offset zero.
constexpr uintptr_t islandRegistry = 0x290b738;
constexpr uintptr_t islandAdd = 0x587d60;
constexpr uintptr_t islandAcquire = 0x588c00;
constexpr uintptr_t islandRetire = 0x589d20;
constexpr uintptr_t islandClear = 0x58ad90;
constexpr uintptr_t playerFace = 0x539a80;
constexpr uintptr_t recomputeBodyHealth = 0x2a58b0;
constexpr uintptr_t bodyPartWeights = 0x8e10f0;
constexpr uintptr_t hairStyles = 0x2ce45e0;
constexpr uintptr_t beardStyles = 0x2ce4658;
constexpr size_t playerLook = 0x02;
constexpr size_t playerInventory = 0x58;
constexpr size_t position = 0x165c;
constexpr size_t floor = 0x167c;
constexpr size_t forward = 0x1674;
constexpr size_t health = 0x1de8;
constexpr size_t bodyDamage = 0x16b0;
constexpr size_t partStride = 0x6c;
constexpr size_t bodyPartCount = 17;
constexpr size_t maximumPartHealth = 0x730;
constexpr size_t illnessStage = 0x784;
constexpr size_t dead = 0x2170;
constexpr size_t endurance = 0xa6b4;
constexpr size_t ready = 0xe9cc;
constexpr size_t retired = 0xe9cd;
constexpr size_t inputMode = 0xe9dc;
constexpr size_t target = 0xe9e0;
constexpr size_t peer = 0xea28;
constexpr float unitsPerTile = 16.f;
constexpr float coordinateLimit = static_cast<float>(std::numeric_limits<int>::max() / 16);
constexpr int64_t islandLimit = std::numeric_limits<uint16_t>::max() - 1;
constexpr std::string_view dataKey = "pzre:survivors";
constexpr char appearanceKey[] = "PZREBridge.SurvivorAppearance";
constexpr size_t savedStateLimit = 0x2000;

struct Point { float x, y; };
struct IslandList { unsigned char** data; int64_t count; };
using Rgb = std::array<float, 3>;

struct NativeLook {
    uint8_t female;
    uint8_t skin;
    uint8_t maleVariant;
    uint8_t padding;
    int16_t hair;
    int16_t color;
    int16_t beard;
    uint16_t detail;
    uint8_t hairStubble;
    uint8_t beardStubble;
    uint8_t dyed;
    std::array<uint8_t, 3> rgb;
};
static_assert(sizeof(NativeLook) == 0x12);
static_assert(offsetof(NativeLook, hair) == 4 && offsetof(NativeLook, beard) == 8 &&
    offsetof(NativeLook, dyed) == 0x0e);

struct AppearanceSelection {
    bool female;
    std::optional<std::string_view> hair;
    std::optional<std::string_view> beard;
    int skinIndex;
    std::optional<std::string_view> skin;
    std::optional<Rgb> hairColor;
    std::optional<Rgb> beardColor;
};

struct StyleCatalog { const unsigned char* rows; int64_t count; };
struct StyleName { const char* text; int64_t size; };
struct Actor {
    int64_t id;
    int64_t slot;
    unsigned char* body;
    bool culled = false;
};

const unsigned char* image = nullptr;
DWORD ownerThread = 0;
uint64_t revision = 0;
int64_t nextId = 1;
std::vector<Actor> actors;
thread_local void* frameContext = nullptr;
thread_local bool frameReadOnly = false;

template<typename T>
T read(const unsigned char* at) noexcept
{
    T value;
    std::memcpy(&value, at, sizeof value);
    return value;
}

template<typename T>
void write(unsigned char* at, T value) noexcept
{
    std::memcpy(at, &value, sizeof value);
}

template<typename Function>
Function native(uintptr_t rva) noexcept { return reinterpret_cast<Function>(image + rva); }

uint64_t packed(Point point) noexcept
{
    static_assert(sizeof(Point) == sizeof(uint64_t));
    return read<uint64_t>(reinterpret_cast<const unsigned char*>(&point));
}

bool inFrame() noexcept
{
    return frameContext && GetCurrentThreadId() == ownerThread && revision == worldSaveState().revision;
}

bool valid(Point point) noexcept
{
    return std::abs(point.x) < coordinateLimit && std::abs(point.y) < coordinateLimit;
}

bool validFloor(float z) noexcept { return z >= -32.f && z < 32.f; }

bool onNativeFloor(Point at, float z) noexcept
{
    return valid(at) && validFloor(z) && de755TileFloor(image, static_cast<int>(std::floor(at.x)),
        static_cast<int>(std::floor(at.y)), static_cast<int>(std::floor(z)), frameContext).value_or(false);
}

Point tilePosition(const unsigned char* body) noexcept
{
    const auto point = read<Point>(body + position);
    return {point.x / unitsPerTile, point.y / unitsPerTile};
}

bool exists(const Actor& actor) noexcept
{
    const auto rows = read<IslandList>(image + islandRegistry);
    return rows.data && actor.slot >= 0 && actor.slot < rows.count && rows.data[actor.slot] == actor.body &&
        read<uint16_t>(actor.body) == actor.slot + 1 && read<int64_t>(actor.body + peer) < 0;
}

bool live(const Actor& actor) noexcept
{
    return actor.id != 0 && exists(actor) && read<uint8_t>(actor.body + retired) == 0;
}

Actor* lookup(jlong world, jlong id, bool writable = false) noexcept
{
    if (!inFrame() || (writable && frameReadOnly) || static_cast<uint64_t>(world) != revision || id <= 0)
        return nullptr;
    const auto found = std::find_if(actors.begin(), actors.end(), [id](const Actor& actor) {
        return actor.id == id;
    });
    return found != actors.end() && live(*found) ? &*found : nullptr;
}

void setGoal(unsigned char* body, Point point) noexcept
{
    write(body + target, point);
    write<uint8_t>(body + inputMode, 1); // Native destination mode. Mode zero runs the harness's square route.
}

void place(unsigned char* body, Point at, float z) noexcept
{
    // ef4's warp action assigns these two Player coordinates and the native simulation resolves the new floor.
    write(body + position, Point{at.x * unitsPerTile, at.y * unitsPerTile});
    write(body + floor, z);
    setGoal(body, at);
}

void face(unsigned char* body, Point direction) noexcept
{
    using Face = void (*)(unsigned char*, uint64_t);
    native<Face>(playerFace)(body, packed(direction));
}

std::optional<int16_t> findStyle(std::string_view style, bool hair, bool female) noexcept
{
    if (style.empty() || (hair && style == "Bald"))
        return int16_t{-1};
    const size_t stride = hair ? 0x30 : 0x18;
    const auto catalog = read<StyleCatalog>(image + (hair ? hairStyles : beardStyles));
    if (catalog.count <= 0 || catalog.count > std::numeric_limits<int16_t>::max() ||
        !readable(catalog.rows, static_cast<size_t>(catalog.count) * stride))
        return std::nullopt;

    for (int64_t index = 0; index < catalog.count; ++index) {
        const auto* row = catalog.rows + static_cast<size_t>(index) * stride;
        if (hair && (read<uint8_t>(row + 0x10) != 0) != female)
            continue;
        const auto name = read<StyleName>(row);
        if (name.size > 0 && static_cast<size_t>(name.size) == style.size() &&
            readable(name.text, style.size()) && std::string_view(name.text, style.size()) == style)
            return static_cast<int16_t>(index);
    }
    return std::nullopt;
}

void applySkin(NativeLook& look, const AppearanceSelection& choice) noexcept
{
    if (!choice.skin) {
        if (choice.skinIndex >= 0 && choice.skinIndex < 5) {
            look.skin = static_cast<uint8_t>(choice.skinIndex + 1);
            look.maleVariant = 0;
        }
        return;
    }

    // Stock HumanVisual and Echoes use the leaf texture name, without Body_ or .png.
    const std::string_view prefix = choice.female ? "FemaleBody0" : "MaleBody0";
    auto name = *choice.skin;
    if (name.substr(0, prefix.size()) != prefix)
        return;
    name.remove_prefix(prefix.size());
    if (name.empty() || name.front() < '1' || name.front() > '5')
        return;
    const bool maleVariant = !choice.female && name.size() == 2 && name[1] == 'a';
    if (name.size() != 1 && !maleVariant)
        return;
    look.skin = static_cast<uint8_t>(name.front() - '0');
    look.maleVariant = maleVariant;
}

bool validRgb(const Rgb& value) noexcept
{
    return std::all_of(value.begin(), value.end(), [](float channel) {
        return std::isfinite(channel) && channel >= 0.f && channel <= 1.f;
    });
}

void applyLook(unsigned char* body, const AppearanceSelection& choice) noexcept
{
    auto look = read<NativeLook>(body + playerLook);
    if ((look.female != 0) != choice.female) {
        look.female = choice.female;
        look.maleVariant = 0;
        look.hair = -1;
        look.hairStubble = 0;
        look.beard = -1;
        look.beardStubble = 0;
    }
    applySkin(look, choice);
    if (choice.hair) {
        if (const auto style = findStyle(*choice.hair, true, choice.female)) {
            look.hair = *style;
            if (*style < 0)
                look.hairStubble = 0;
        }
    }
    if (choice.female) {
        look.beard = -1;
        look.beardStubble = 0;
    } else if (choice.beard) {
        if (const auto style = findStyle(*choice.beard, false, false)) {
            look.beard = *style;
            if (*style < 0)
                look.beardStubble = 0;
        }
    }

    const bool hasHair = look.hair >= 0;
    // The native dressed body uses a shared dye tint. Prefer visible hair when both are supplied.
    const auto& tint = hasHair && choice.hairColor ? choice.hairColor : choice.beardColor;
    if (tint && (hasHair || look.beard >= 0)) {
        look.dyed = 1;
        for (size_t index = 0; index < look.rgb.size(); ++index)
            look.rgb[index] = static_cast<uint8_t>(std::lround((*tint)[index] * 255.f));
    }
    write(body + playerLook, look);
}

std::optional<Rgb> javaRgb(JNIEnv* env, jfloatArray value) noexcept
{
    Rgb rgb{};
    if (!value || env->GetArrayLength(value) != static_cast<jsize>(rgb.size()))
        return std::nullopt;
    env->GetFloatArrayRegion(value, 0, static_cast<jsize>(rgb.size()), rgb.data());
    return !env->ExceptionCheck() && validRgb(rgb) ? std::optional<Rgb>{rgb} : std::nullopt;
}

jboolean JNICALL applyAppearance(JNIEnv* env, jclass, jlong world, jlong id, jboolean female, jstring hair,
    jstring beard, jint skinIndex, jstring skin, jfloatArray hairColor, jfloatArray beardColor) noexcept
{
    auto* actor = lookup(world, id, true);
    if (!actor)
        return JNI_FALSE;
    try {
        const auto text = [env](jstring value) -> std::optional<std::string> {
            return value ? std::optional<std::string>{luaString(env, value)} : std::nullopt;
        };
        const auto hairName = text(hair);
        const auto beardName = text(beard);
        const auto skinName = text(skin);
        const AppearanceSelection choice{female == JNI_TRUE, hairName, beardName, skinIndex, skinName,
            javaRgb(env, hairColor), javaRgb(env, beardColor)};
        if (env->ExceptionCheck())
            return JNI_FALSE;
        applyLook(actor->body, choice);
        return JNI_TRUE;
    } catch (const std::exception& failure) {
        log("Could not apply the native survivor appearance", failure.what());
        return JNI_FALSE;
    }
}

Actor* spawnActor(int64_t id, Point point, float z)
{
    const auto rows = read<IslandList>(image + islandRegistry);
    if (rows.count < 0 || rows.count >= islandLimit ||
        (rows.count > 0 && !readable(rows.data, static_cast<size_t>(rows.count) * sizeof(*rows.data))))
        return nullptr;
    auto reusable = actors.end();
    for (int64_t i = 0; i < rows.count; ++i) {
        if (read<uint8_t>(rows.data[i] + retired) == 0)
            continue;
        // Native acquire picks the first retired row. Reuse it only if it belongs to the bridge.
        reusable = std::find_if(actors.begin(), actors.end(), [i](const Actor& actor) {
            return actor.id == 0 && actor.slot == i && exists(actor);
        });
        break;
    }
    if (reusable != actors.end()) {
        using Acquire = int64_t (*)(uint64_t, unsigned char**, void*);
        unsigned char* body = nullptr;
        const auto slot = native<Acquire>(islandAcquire)(packed(point), &body, frameContext);
        if (slot != reusable->slot || body != reusable->body)
            return nullptr;
        reusable->id = id;
        reusable->culled = false;
        place(body, point, z);
        return &*reusable;
    }
    // Reserve the bridge entry before modifying the native registry.
    actors.push_back({0, rows.count, nullptr});
    using Add = unsigned char* (*)(uint64_t, int64_t, float, void*);
    auto& entry = actors.back();
    entry.body = native<Add>(islandAdd)(packed(point), 0, 0.f, frameContext);
    if (!entry.body || !exists(entry)) {
        actors.pop_back();
        return nullptr;
    }
    entry.id = id;
    place(entry.body, point, z);
    return &entry;
}

bool retire(Actor& actor, bool suspendEquipment) noexcept
{
    const bool active = live(actor);
    if (active && suspendEquipment && !suspendSurvivorEquipment(image, actor.body, frameContext))
        return false;
    forgetAnimationVariables(revision, actor.id, actor.body);
    if (active) {
        using Retire = void (*)(int64_t, void*);
        native<Retire>(islandRetire)(actor.slot, frameContext);
    }
    actor.id = 0;
    return true;
}

jlong JNICALL currentWorld(JNIEnv*, jclass) noexcept
{
    return inFrame() ? static_cast<jlong>(revision) : -1;
}

jboolean JNICALL canChange(JNIEnv*, jclass, jlong world) noexcept
{
    return nativeSurvivorCanChange(static_cast<uint64_t>(world)) ? JNI_TRUE : JNI_FALSE;
}

jlong JNICALL spawnAt(JNIEnv*, jclass, jlong world, jfloat x, jfloat y, jfloat z) noexcept
{
    if (!inFrame() || frameReadOnly || static_cast<uint64_t>(world) != revision ||
        nextId == std::numeric_limits<int64_t>::max() ||
        !onNativeFloor({x, y}, z))
        return 0;
    try {
        if (spawnActor(nextId, {x, y}, z))
            return nextId++;
    }
    catch (const std::exception& error) {
        log("Cannot create native survivor", error.what());
    }
    return 0;
}

jlong JNICALL spawn(JNIEnv* env, jclass type, jlong world, jfloat x, jfloat y) noexcept
{
    return spawnAt(env, type, world, x, y, 0.f);
}

jlongArray JNICALL roster(JNIEnv* env, jclass, jlong world) noexcept
{
    if (!inFrame() || static_cast<uint64_t>(world) != revision)
        return nullptr;
    try {
        std::vector<jlong> ids;
        for (const auto& actor : actors) {
            if (live(actor))
                ids.push_back(actor.id);
        }
        const auto size = static_cast<jsize>(ids.size());
        const auto result = env->NewLongArray(size);
        if (result && size != 0)
            env->SetLongArrayRegion(result, 0, size, ids.data());
        return result;
    }
    catch (const std::exception& error) {
        log("Cannot read native survivors", error.what());
        return nullptr;
    }
}

jfloatArray JNICALL sample(JNIEnv* env, jclass, jlong world, jlong id) noexcept
{
    const auto* actor = lookup(world, id);
    if (!actor)
        return nullptr;
    const auto* body = actor->body;
    const auto at = tilePosition(body);
    const auto facing = read<Point>(body + forward);
    const jfloat values[] = {at.x, at.y, read<float>(body + floor), facing.x, facing.y,
        std::clamp(read<float>(body + health), 0.f, 100.f) / 100.f,
        read<float>(body + endurance), read<uint8_t>(body + ready) != 0 ? 1.f : 0.f,
        read<uint8_t>(body + dead) != 0 ? 1.f : 0.f};
    constexpr auto size = static_cast<jsize>(std::size(values));
    const auto result = env->NewFloatArray(size);
    if (result)
        env->SetFloatArrayRegion(result, 0, size, values);
    return result;
}

jboolean JNICALL moveTo(JNIEnv*, jclass, jlong world, jlong id, jfloat x, jfloat y) noexcept
{
    const auto* actor = lookup(world, id, true);
    if (!actor || !valid({x, y}) || read<uint8_t>(actor->body + dead) != 0)
        return JNI_FALSE;
    setGoal(actor->body, {x, y});
    return JNI_TRUE;
}

jboolean JNICALL setEndurance(JNIEnv*, jclass, jlong world, jlong id, jfloat value) noexcept
{
    const auto* actor = lookup(world, id, true);
    if (!actor || !std::isfinite(value) || value < 0.f || value > 1.f)
        return JNI_FALSE;
    write(actor->body + endurance, value);
    return JNI_TRUE;
}

bool setNativeHealth(unsigned char* player, float fraction) noexcept
{
    if (!std::isfinite(fraction) || fraction < 0.f || fraction > 1.f)
        return false;
    if (read<uint8_t>(player + dead) != 0)
        return fraction == 0.f;

    auto* body = player + bodyDamage;
    const float rawMaximum = read<float>(body + maximumPartHealth);
    if (!std::isfinite(rawMaximum) || rawMaximum <= 0.f)
        return false;
    const float maximum = std::max(1.f, rawMaximum);
    const auto illness = read<int32_t>(body + illnessStage);
    const float ceiling = illness >= 12 ? 0.f : illness == 11 ? 20.f : illness == 10 ? 60.f : 100.f;
    const float requested = fraction * 100.f;
    if (requested > ceiling + 0.001f)
        return false;

    std::array<float, bodyPartCount> parts{};
    float lost = 0.f;
    float available = 0.f;
    for (size_t i = 0; i < parts.size(); ++i) {
        const float part = read<float>(body + 4 + i * partStride);
        if (!std::isfinite(part) || part < 0.f || part > maximum)
            return false;
        parts[i] = part;
        const float weight = read<float>(image + bodyPartWeights + i * sizeof(float)) / maximum * 100.f;
        lost += (maximum - part) * weight;
        available += part * weight;
    }

    const float wanted = std::max(0.f, ceiling - requested);
    const float delta = wanted - lost;
    if ((delta > 0.f && (available == 0.f || delta > available + 0.001f)) || (delta < 0.f && lost == 0.f))
        return false;
    // The fork derives overall health from these weighted parts and the illness stage.
    // Keep existing wound flags and timers while changing the same health the native simulation uses.
    if (delta != 0.f) {
        const float ratio = delta > 0.f ? delta / available : -delta / lost;
        for (size_t i = 0; i < parts.size(); ++i) {
            const float next = delta > 0.f ? parts[i] - parts[i] * ratio : parts[i] + (maximum - parts[i]) * ratio;
            write(body + 4 + i * partStride, std::clamp(next, 0.f, maximum));
        }
    }
    using Recompute = void (*)(unsigned char*, void*);
    native<Recompute>(recomputeBodyHealth)(body, frameContext);
    if (fraction == 0.f && read<float>(player + health) < 0.001f)
        write(player + health, 0.f);
    return true;
}

jboolean JNICALL setHealth(JNIEnv*, jclass, jlong world, jlong id, jfloat value) noexcept
{
    const auto* actor = lookup(world, id, true);
    return actor && setNativeHealth(actor->body, value) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL changeFacing(JNIEnv*, jclass, jlong world, jlong id, jfloat x, jfloat y) noexcept
{
    return id != 0 && setNativeActorFacing(static_cast<uint64_t>(world), id, x, y) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL teleport(JNIEnv*, jclass, jlong world, jlong id, jfloat x, jfloat y, jfloat z) noexcept
{
    const auto* actor = lookup(world, id, true);
    if (!actor || !onNativeFloor({x, y}, z) || read<uint8_t>(actor->body + dead) != 0)
        return JNI_FALSE;
    place(actor->body, {x, y}, z);
    return JNI_TRUE;
}

jboolean JNICALL setSceneCulled(JNIEnv*, jclass, jlong world, jlong id, jboolean culled) noexcept
{
    auto* actor = lookup(world, id);
    if (!actor)
        return JNI_FALSE;
    actor->culled = culled != JNI_FALSE;
    return JNI_TRUE;
}

jint JNICALL inventory(JNIEnv*, jclass, jlong world, jlong id) noexcept
{
    const auto* actor = lookup(world, id);
    if (!actor)
        return 0;
    const auto container = read<uint32_t>(actor->body + playerInventory);
    return nativeInventoryContainer(image, container) ? static_cast<jint>(container) : 0;
}

jboolean JNICALL remove(JNIEnv*, jclass, jlong world, jlong id) noexcept
{
    auto* actor = lookup(world, id, true);
    if (!actor)
        return JNI_FALSE;
    return retire(*actor, true) ? JNI_TRUE : JNI_FALSE;
}

jbyteArray JNICALL captureState(JNIEnv* env, jclass, jlong world, jlong id)
{
    const auto* actor = lookup(world, id);
    if (!actor)
        return nullptr;
    try {
        return javaBytes(env, captureSurvivorState(actor->body));
    } catch (const std::exception& failure) {
        log("Cannot snapshot native survivor state", failure.what());
        return nullptr;
    }
}

jboolean JNICALL restoreState(JNIEnv* env, jclass, jlong world, jlong id, jbyteArray saved)
{
    auto* actor = lookup(world, id, true);
    if (!actor || !saved)
        return JNI_FALSE;
    try {
        const auto bytes = javaByteString(env, saved, savedStateLimit);
        return restoreSurvivorState(image, actor->body, frameContext, bytes) ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& failure) {
        log("Cannot restore native survivor state", failure.what());
        return JNI_FALSE;
    }
}

jbyteArray JNICALL captureEquipment(JNIEnv* env, jclass, jlong world, jlong id)
{
    const auto* actor = lookup(world, id);
    if (!actor)
        return nullptr;
    try {
        return javaBytes(env, captureSurvivorEquipment(image, actor->body));
    } catch (const std::exception& failure) {
        log("Cannot snapshot native survivor equipment", failure.what());
        return nullptr;
    }
}

bool initializeEquipment(Actor& actor, std::string_view saved) noexcept
{
    return restoreSurvivorEquipment(image, actor.body, frameContext, saved) &&
        ensureSurvivorInventory(image, actor.body, frameContext) != 0;
}

jboolean JNICALL restoreEquipment(JNIEnv* env, jclass, jlong world, jlong id, jbyteArray saved)
{
    auto* actor = lookup(world, id, true);
    if (!actor)
        return JNI_FALSE;
    try {
        const auto bytes = saved ? javaByteString(env, saved, savedStateLimit) : std::string{};
        return initializeEquipment(*actor, bytes) ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& failure) {
        log("Cannot restore native survivor equipment", failure.what());
        return JNI_FALSE;
    }
}

jlong JNICALL drawSubmissions(JNIEnv*, jclass) noexcept
{
    return inFrame() ? static_cast<jlong>(survivorDrawSubmissions()) : 0;
}

bool pointField(lua_State* state, int row, lua_Integer index, Point& point)
{
    lua_rawgeti(state, row, index);
    const bool xNumber = lua_type(state, -1) == LUA_TNUMBER;
    point.x = static_cast<float>(lua_tonumber(state, -1));
    lua_rawgeti(state, row, index + 1);
    const bool yNumber = lua_type(state, -1) == LUA_TNUMBER;
    point.y = static_cast<float>(lua_tonumber(state, -1));
    lua_pop(state, 2);
    return xNumber && yNumber && valid(point);
}

std::optional<float> numberField(lua_State* state, int row, lua_Integer index)
{
    lua_rawgeti(state, row, index);
    const auto value = lua_type(state, -1) == LUA_TNUMBER ? std::optional<float>{static_cast<float>(lua_tonumber(state, -1))} : std::nullopt;
    lua_pop(state, 1);
    return value;
}

std::optional<std::string_view> appearanceText(lua_State* state, int row, const char* key)
{
    lua_getfield(state, row, key);
    std::optional<std::string_view> result;
    if (lua_type(state, -1) == LUA_TSTRING) {
        size_t length = 0;
        const char* text = lua_tolstring(state, -1, &length);
        result.emplace(text, length);
    }
    lua_pop(state, 1);
    return result;
}

std::optional<Rgb> appearanceColor(lua_State* state, int row, const char* key)
{
    lua_getfield(state, row, key);
    std::optional<Rgb> result;
    if (lua_istable(state, -1)) {
        const int channels = lua_gettop(state);
        Rgb rgb{};
        for (size_t i = 0; i < rgb.size(); ++i)
            rgb[i] = numberField(state, channels, static_cast<lua_Integer>(i + 1)).value_or(-1.f);
        if (validRgb(rgb))
            result = rgb;
    }
    lua_pop(state, 1);
    return result;
}

void restoreAppearance(lua_State* state, const Actor& actor)
{
    const int saved = lua_gettop(state);
    pushObjectModData(state, "survivor:" + std::to_string(actor.id));
    lua_getfield(state, -1, appearanceKey);
    if (lua_istable(state, -1)) {
        const int row = lua_gettop(state);
        lua_getfield(state, row, "female");
        const bool present = lua_isboolean(state, -1);
        const bool female = lua_toboolean(state, -1) != 0;
        lua_pop(state, 1);
        if (present) {
            lua_getfield(state, row, "skinTextureIndex");
            int validIndex = 0;
            const auto index = lua_tointegerx(state, -1, &validIndex);
            lua_pop(state, 1);
            const int skinIndex = validIndex && index >= 0 && index < 5 ? static_cast<int>(index) : -1;
            const AppearanceSelection choice{female, appearanceText(state, row, "hairModel"),
                appearanceText(state, row, "beardModel"), skinIndex, appearanceText(state, row, "skinTextureName"),
                appearanceColor(state, row, "hairColor"), appearanceColor(state, row, "beardColor")};
            applyLook(actor.body, choice);
        }
    }
    lua_settop(state, saved);
}

void pushRow(lua_State* state, const Actor& actor)
{
    const auto* body = actor.body;
    const auto at = tilePosition(body);
    const auto facing = read<Point>(body + forward);
    const auto goal = read<Point>(body + target);
    const float values[] = {at.x, at.y, facing.x, facing.y, read<float>(body + endurance), goal.x, goal.y,
        read<float>(body + floor), std::clamp(read<float>(body + health), 0.f, 100.f) / 100.f};
    lua_createtable(state, static_cast<int>(std::size(values) + 3), 0);
    lua_Integer index = 1;
    for (const float value : values) {
        lua_pushnumber(state, value);
        lua_rawseti(state, -2, index++);
    }
    const auto saved = captureSurvivorState(body);
    lua_pushlstring(state, saved.data(), saved.size());
    lua_rawseti(state, -2, index++);
    const auto equipment = captureSurvivorEquipment(image, body);
    lua_pushlstring(state, equipment.data(), equipment.size());
    lua_rawseti(state, -2, index++);
    pushExtendedAnimationVariables(state, body);
    lua_rawseti(state, -2, index);
}
}

NativeSurvivorFrame::NativeSurvivorFrame(const unsigned char* game, void* context, bool readOnly) noexcept
    : previousContext(frameContext), previousReadOnly(frameReadOnly)
{
    frameContext = nullptr;
    frameReadOnly = readOnly || previousReadOnly;
    if (!game || !context || !ef4Layout() || networkRole() != NetworkRole::Standalone)
        return;
    if (frameReadOnly) {
        if (image == game && GetCurrentThreadId() == ownerThread && revision == worldSaveState().revision)
            frameContext = context;
        return;
    }
    image = game;
    ownerThread = GetCurrentThreadId();
    frameContext = context;
    const auto world = worldSaveState().revision;
    if (revision != world) {
        for (auto& actor : actors)
            retire(actor, false);
        revision = world;
        nextId = 1;
    }
}

NativeSurvivorFrame::~NativeSurvivorFrame()
{
    frameContext = previousContext;
    frameReadOnly = previousReadOnly;
}

unsigned char* nativeSurvivorBody(uint64_t world, int64_t id, bool writable) noexcept
{
    if (const auto* actor = lookup(static_cast<jlong>(world), id, writable))
        return actor->body;
    return nullptr;
}

bool nativeSurvivorExists(uint64_t world, int64_t id) noexcept { return nativeSurvivorBody(world, id) != nullptr; }
bool nativeSurvivorCanChange(uint64_t world) noexcept { return inFrame() && !frameReadOnly && revision == world; }

bool setNativeActorHealth(uint64_t world, int64_t id, float fraction) noexcept
{
    if (!nativeSurvivorCanChange(world)) return false;
    // The local player and island actors share the verified Player core.
    auto* body = id == 0 ? const_cast<unsigned char*>(image + ef4PlayerRva) : nativeSurvivorBody(world, id, true);
    return body && setNativeHealth(body, fraction);
}

bool setNativeActorFacing(uint64_t world, int64_t id, float x, float y) noexcept
{
    if (!nativeSurvivorCanChange(world))
        return false;
    auto* body = id == 0 ? const_cast<unsigned char*>(image + ef4PlayerRva) : nativeSurvivorBody(world, id, true);
    const float length = std::hypot(x, y);
    if (!body || body[dead] || !std::isfinite(length) || length <= 0.f)
        return false;
    face(body, {x / length, y / length});
    return true;
}

void* nativeSurvivorContext(uint64_t world, bool writable) noexcept
{
    return inFrame() && revision == world && (!writable || !frameReadOnly) ? frameContext : nullptr;
}

void forEachNativeSurvivor(void (*visit)(unsigned char*, void*) noexcept, void* payload) noexcept
{
    if (GetCurrentThreadId() != ownerThread || revision != worldSaveState().revision || networkRole() != NetworkRole::Standalone)
        return;
    for (const auto& actor : actors) {
        if (live(actor) && !actor.culled && read<uint8_t>(actor.body + ready) != 0)
            visit(actor.body, payload);
    }
}

bool hasNativeSurvivorAt(int x, int y, int z) noexcept
{
    struct Search { int x, y, z; bool found; } search{x, y, z, false};
    forEachNativeSurvivor([](unsigned char* body, void* data) noexcept {
        auto& query = *static_cast<Search*>(data);
        if (query.found)
            return;
        const auto at = tilePosition(body);
        query.found = std::floor(at.x) == query.x && std::floor(at.y) == query.y &&
            std::floor(read<float>(body + floor)) == query.z;
    }, &search);
    return search.found;
}

bool bindNativeSurvivors(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeSurvivors");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("currentWorld"), const_cast<char*>("()J"), reinterpret_cast<void*>(currentWorld)},
        {const_cast<char*>("canChange"), const_cast<char*>("(J)Z"), reinterpret_cast<void*>(canChange)},
        {const_cast<char*>("spawn"), const_cast<char*>("(JFF)J"), reinterpret_cast<void*>(spawn)},
        {const_cast<char*>("spawn"), const_cast<char*>("(JFFF)J"), reinterpret_cast<void*>(spawnAt)},
        {const_cast<char*>("roster"), const_cast<char*>("(J)[J"), reinterpret_cast<void*>(roster)},
        {const_cast<char*>("sample"), const_cast<char*>("(JJ)[F"), reinterpret_cast<void*>(sample)},
        {const_cast<char*>("moveTo"), const_cast<char*>("(JJFF)Z"), reinterpret_cast<void*>(moveTo)},
        {const_cast<char*>("setEndurance"), const_cast<char*>("(JJF)Z"), reinterpret_cast<void*>(setEndurance)},
        {const_cast<char*>("setHealth"), const_cast<char*>("(JJF)Z"), reinterpret_cast<void*>(setHealth)},
        {const_cast<char*>("face"), const_cast<char*>("(JJFF)Z"), reinterpret_cast<void*>(changeFacing)},
        {const_cast<char*>("teleport"), const_cast<char*>("(JJFFF)Z"), reinterpret_cast<void*>(teleport)},
        {const_cast<char*>("setSceneCulled"), const_cast<char*>("(JJZ)Z"), reinterpret_cast<void*>(setSceneCulled)},
        {const_cast<char*>("inventory"), const_cast<char*>("(JJ)I"), reinterpret_cast<void*>(inventory)},
        {const_cast<char*>("applyAppearance"),
            const_cast<char*>("(JJZLjava/lang/String;Ljava/lang/String;ILjava/lang/String;[F[F)Z"),
            reinterpret_cast<void*>(applyAppearance)},
        {const_cast<char*>("remove"), const_cast<char*>("(JJ)Z"), reinterpret_cast<void*>(remove)},
        {const_cast<char*>("captureState"), const_cast<char*>("(JJ)[B"), reinterpret_cast<void*>(captureState)},
        {const_cast<char*>("restoreState"), const_cast<char*>("(JJ[B)Z"), reinterpret_cast<void*>(restoreState)},
        {const_cast<char*>("captureEquipment"), const_cast<char*>("(JJ)[B"), reinterpret_cast<void*>(captureEquipment)},
        {const_cast<char*>("restoreEquipment"), const_cast<char*>("(JJ[B)Z"), reinterpret_cast<void*>(restoreEquipment)},
        {const_cast<char*>("drawSubmissions"), const_cast<char*>("()J"), reinterpret_cast<void*>(drawSubmissions)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}

void loadNativeSurvivors(lua_State* state)
{
    if (!inFrame())
        return;
    pushObjectModData(state, dataKey);
    const int saved = lua_gettop(state);
    lua_getfield(state, saved, "version");
    const auto version = lua_isinteger(state, -1) ? lua_tointeger(state, -1) : 0;
    lua_pop(state, 1);
    if (version < 1 || version > 5) {
        lua_pop(state, 1);
        return;
    }
    lua_getfield(state, saved, "nextId");
    if (lua_isinteger(state, -1) && lua_tointeger(state, -1) > 0)
        nextId = lua_tointeger(state, -1);
    lua_pop(state, 1);
    lua_getfield(state, saved, "actors");
    if (lua_istable(state, -1)) {
        const int rows = lua_gettop(state);
        lua_pushnil(state);
        while (lua_next(state, rows) != 0) {
            const int row = lua_gettop(state);
            const auto id = lua_isinteger(state, -2) ? lua_tointeger(state, -2) : 0;
            if (id > 0 && id < nextId && lua_istable(state, row)) {
                Point at{}, facing{}, goal{};
                const float energy = numberField(state, row, 5).value_or(-1.f);
                const float level = version == 1 ? 0.f : numberField(state, row, 8).value_or(32.f);
                const float vitality = version == 1 ? 1.f : numberField(state, row, 9).value_or(-1.f);
                if (pointField(state, row, 1, at) && pointField(state, row, 3, facing) && pointField(state, row, 6, goal) &&
                    std::abs(facing.x) <= 1.01f && std::abs(facing.y) <= 1.01f && energy >= 0.f && energy <= 1.f &&
                    validFloor(level) && vitality >= 0.f && vitality <= 1.f) {
                    if (auto* actor = spawnActor(id, at, level)) {
                        face(actor->body, facing);
                        write(actor->body + endurance, energy);
                        setGoal(actor->body, goal);
                        bool captured = false;
                        if (version >= 3) {
                            lua_rawgeti(state, row, 10);
                            if (lua_type(state, -1) == LUA_TSTRING) {
                                size_t length = 0;
                                const auto* bytes = lua_tolstring(state, -1, &length);
                                captured = restoreSurvivorState(image, actor->body, frameContext, {bytes, length});
                            }
                            lua_pop(state, 1);
                            if (!captured)
                                log("Could not restore saved native wounds and skills for a survivor");
                        }
                        if (!captured && vitality < 1.f)
                            setNativeHealth(actor->body, vitality);
                        std::string_view equipment;
                        lua_rawgeti(state, row, 11);
                        if (lua_type(state, -1) == LUA_TSTRING) {
                            size_t length = 0;
                            const auto* bytes = lua_tolstring(state, -1, &length);
                            equipment = {bytes, length};
                        }
                        const bool restored = initializeEquipment(*actor, equipment);
                        lua_pop(state, 1);
                        if (restored) {
                            restoreAppearance(state, *actor);
                            if (version >= 5) {
                                lua_rawgeti(state, row, 12);
                                restoreExtendedAnimationVariables(state, -1, actor->body, frameContext);
                                lua_pop(state, 1);
                            }
                        } else {
                            retire(*actor, false);
                            log("Could not claim saved native survivor equipment");
                        }
                    }
                }
            }
            lua_pop(state, 1);
        }
    }
    lua_pop(state, 2);
}

void saveNativeSurvivors(lua_State* state)
{
    // Save encoding executes on the simulation owner thread before the native worker commits.
    if (GetCurrentThreadId() != ownerThread || revision != worldSaveState().revision ||
        networkRole() != NetworkRole::Standalone || nextId == 1)
        return;
    pushObjectModData(state, dataKey);
    lua_pushinteger(state, 5);
    lua_setfield(state, -2, "version");
    lua_pushinteger(state, nextId);
    lua_setfield(state, -2, "nextId");
    lua_newtable(state);
    for (const auto& actor : actors) {
        if (live(actor) && read<uint8_t>(actor.body + dead) == 0) {
            pushRow(state, actor);
            lua_rawseti(state, -2, actor.id);
        }
    }
    lua_setfield(state, -2, "actors");
    lua_pop(state, 1);
}
}

extern "C" __declspec(dllexport) void PzreClearNativeIslands(void* context) noexcept
{
    pzre::clearAnimationVariables();
    pzre::actors.clear();
    const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Clear = void (*)(void*);
    reinterpret_cast<Clear>(base + pzre::islandClear)(context);
}
