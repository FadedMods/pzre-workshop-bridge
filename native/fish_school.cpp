#include "fish_school.hpp"
#include "fork_world.hpp"
#include "java_population.hpp"
#include "java_thread.hpp"
#include "java_values.hpp"
#include "lauxlib.h"
#include "lua.h"
#include "save_hooks.hpp"
#include "survivor_state.hpp"
#include "zombie_updates.hpp"
#include "zombie_visuals.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iterator>
#include <limits>

namespace pzre {
namespace {
// ef4deb575 fishing, player visibility and town drawing.
constexpr uintptr_t fishCountRva = 0x5f52b0;
constexpr uintptr_t trashRateRva = 0x5f5ff0;
constexpr uintptr_t waterTileRva = 0x5f9800;
constexpr uintptr_t beginSplashRva = 0x61a3f0;
constexpr uintptr_t splashAtTileRva = 0x61c370;
constexpr uintptr_t townIndexRva = 0x1bb950;
constexpr uintptr_t playerFloorRva = 0x1a0690;
constexpr uintptr_t localPlayerRva = 0xba1910;
constexpr uintptr_t townRasterRva = 0x2c3f0a0;
constexpr uintptr_t viewBoundsRva = 0x2c3ef70;
constexpr uintptr_t playerSightRva = 0x2cd9b98;
constexpr uintptr_t squareLightRva = 0x290bf08;
constexpr uintptr_t lightReadyRva = 0x290bf1c;
constexpr uintptr_t simulationTickRva = 0x2c387d8;
constexpr uintptr_t deb8WaterTileRva = 0x4af580;
constexpr uintptr_t deb8BeginSplashRva = 0x4d0270;
constexpr uintptr_t deb8SplashAtTileRva = 0x4d21f0;
constexpr uintptr_t deb8ViewBoundsRva = 0x2c586a0;
constexpr int tilesPerChunk = 8;
inline int worldChunkCount() noexcept { return worldChunkAxis(); }
inline int worldSize() noexcept { return worldTileLimit(); }
constexpr int tilesPerRasterFloor = 0x4000;
constexpr int solidFloorFlag = 1;
constexpr int waterFloorFlag = 2;

struct ViewBounds {
    int32_t x;
    int32_t y;
    int64_t side;
};

template<typename T>
struct Slice {
    const T* data;
    int64_t size;
};

struct TileLight {
    float red;
    float green;
    float blue;
};
static_assert(sizeof(TileLight) == 12);

struct SplashRequest {
    int x;
    int y;
    void* ripples;
    bool forwarded = false;
};

thread_local const unsigned char* activeImage = nullptr;
thread_local const unsigned char* activeGridImage = nullptr;
thread_local void* activeContext = nullptr;
thread_local SplashRequest* activeSplash = nullptr;
thread_local uint64_t zombieTick = 0;
thread_local uint64_t zombieStamp = 0;
thread_local uint64_t zombieMutation = 0;
std::atomic<uint64_t> nextZombieStamp{1};
jclass dispatchClass = nullptr;
jmethodID dispatchMethod = nullptr;
std::atomic<JavaVM*> javaVm{nullptr};
std::atomic<bool> dispatchFailureLogged{false};
char luaManagerKey;

template<typename T>
T read(const void* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<typename Function>
Function nativeFunction(const unsigned char* image, uintptr_t rva) noexcept
{
    return reinterpret_cast<Function>(image + rva);
}

uint64_t currentWorld() noexcept
{
    if (!activeImage || !activeContext)
        return 0;
    return worldSaveState().revision;
}

bool currentWorld(jlong world, const unsigned char* image = activeImage) noexcept
{
    // A 5ac harness can start its first loaded scene before a save name is assigned.
    return image && activeContext && (world > 0 || (world == 0 && fiveAcLayout())) &&
        static_cast<uint64_t>(world) == worldSaveState().revision;
}

jlong JNICALL zombieSnapshotStamp(JNIEnv*, jclass, jlong world) noexcept
{
    if (!currentWorld(world))
        return 0;
    // The bridge's play wrapper encloses one completed native frame.
    const auto tick = ef4Layout() ? read<uint64_t>(activeImage + simulationTickRva) : 0;
    if (!zombieStamp || zombieTick != tick) {
        zombieTick = tick;
        zombieStamp = nextZombieStamp.fetch_add(1, std::memory_order_relaxed);
    }
    return static_cast<jlong>(zombieStamp);
}

jintArray JNICALL zombieSnapshotRows(JNIEnv* env, jclass, jlong world) noexcept
{
    if (!currentWorld(world))
        return nullptr;

    try {
        constexpr size_t wordsPerZombie = 11;
        static_assert(sizeof(jint) == sizeof(float) && sizeof(jint) == sizeof(uint32_t));
        std::vector<ZombieState> zombies;
        readDe755Zombies(activeImage, activeContext, zombies);
        if (zombies.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()) / wordsPerZombie)
            return nullptr;

        std::vector<jint> words;
        words.reserve(zombies.size() * wordsPerZombie);
        for (const auto& zombie : zombies) {
            words.push_back(read<jint>(&zombie.id));
            words.push_back(read<jint>(&zombie.x));
            words.push_back(read<jint>(&zombie.y));
            words.push_back(read<jint>(&zombie.z));
            words.push_back(zombie.dead ? 1 : 0);
            words.push_back(read<jint>(&zombie.health));
            jint flags = 0;
            flags |= zombie.crawling ? 1 << 0 : 0;
            flags |= zombie.fakeDead || zombie.mode == ZombieMode::FakeDead ? 1 << 1 : 0;
            flags |= zombie.mode == ZombieMode::Fall || zombie.mode == ZombieMode::Ground || zombie.mode == ZombieMode::GetUp
                ? 1 << 2 : 0;
            flags |= zombie.female ? 1 << 8 : 0;
            flags |= zombie.mode == ZombieMode::Attack || zombie.mode == ZombieMode::AttackVehicle ||
                zombie.mode == ZombieMode::Lunge ? 1 << 10 : 0;
            flags |= zombie.targetsLocalPlayer ? 1 << 11 : 0;
            flags |= zombie.fallOnFront ? 1 << 12 : 0;
            flags |= zombie.mode == ZombieMode::Lunge ? 1 << 13 : 0;
            if (bridgeLayout()) {
                const bool reanimated = deb8ZombieHasPlayerOrigin(activeImage, zombie.id);
                const bool wasFakeDead = deb8ZombieWasFakeDead(zombie);
                flags |= deb8ZombieOnFloor(activeImage, activeContext, zombie) ? 1 << 3 : 0;
                flags |= deb8ZombieIsSkeleton(zombie) ? 1 << 4 : 0;
                flags |= reanimated ? 1 << 5 : 0;
                flags |= wasFakeDead ? 1 << 6 : 0;
                flags |= zombie.dead || reanimated || wasFakeDead || deb8ZombieHasWornItems(activeImage, zombie.id) ? 1 << 7 : 0;
                flags |= 1 << 9; // Floor state is available in the native snapshot.
            }
            words.push_back(flags);
            words.push_back(zombie.outfitId);
            words.push_back(read<jint>(&zombie.facingX));
            words.push_back(read<jint>(&zombie.facingY));
            words.push_back(read<jint>(&zombie.outfitSeed));
        }

        const auto count = static_cast<jsize>(words.size());
        const auto array = env->NewIntArray(count);
        if (array && count != 0)
            env->SetIntArrayRegion(array, 0, count, words.data());
        return array;
    }
    catch (const std::exception& failure) {
        log("Reading the native zombie list failed", failure.what());
        return nullptr;
    }
}

jboolean JNICALL zombieFactoryAvailable(JNIEnv*, jclass, jlong world) noexcept
{
    return fiveAcLayout() && currentWorld(world) && networkRole() == NetworkRole::Standalone &&
        nativePlayerVitalsContext(static_cast<uint64_t>(world), true) == activeContext;
}

jlong JNICALL zombieCreate(JNIEnv* env, jclass type, jlong world, jfloat x, jfloat y, jfloat z,
    jfloat facingX, jfloat facingY) noexcept
{
    if (!zombieFactoryAvailable(env, type, world))
        return -1;
    const auto id = createFiveAcZombie(activeImage, activeContext, x, y, z, facingX, facingY);
    if (!id)
        return -1;
    ++zombieMutation;
    zombieStamp = 0;
    return static_cast<jlong>(*id);
}

jboolean JNICALL zombieRemove(JNIEnv* env, jclass type, jlong world, jint id) noexcept
{
    if (!zombieFactoryAvailable(env, type, world) ||
        !removeFiveAcZombie(activeImage, activeContext, static_cast<uint32_t>(id)))
        return JNI_FALSE;
    ++zombieMutation;
    zombieStamp = 0;
    return JNI_TRUE;
}

jboolean JNICALL zombiePosition(JNIEnv* env, jclass type, jlong world, jint id, jfloat x, jfloat y, jfloat z) noexcept
{
    if (!zombieFactoryAvailable(env, type, world) ||
        !positionFiveAcZombie(activeImage, static_cast<uint32_t>(id), x, y, z))
        return JNI_FALSE;
    ++zombieMutation;
    zombieStamp = 0;
    return JNI_TRUE;
}

jboolean JNICALL zombieHealth(JNIEnv* env, jclass type, jlong world, jint id, jfloat health) noexcept
{
    if (!zombieFactoryAvailable(env, type, world) ||
        !setFiveAcZombieHealth(activeImage, static_cast<uint32_t>(id), health))
        return JNI_FALSE;
    ++zombieMutation;
    zombieStamp = 0;
    return JNI_TRUE;
}

jboolean JNICALL zombieOutfit(JNIEnv* env, jclass type, jlong world, jint id, jint outfit, jint seed,
    jboolean initialized) noexcept
{
    if (!zombieFactoryAvailable(env, type, world) || !setFiveAcZombieOutfit(activeImage, static_cast<uint32_t>(id),
            static_cast<uint32_t>(outfit), static_cast<uint32_t>(seed), initialized == JNI_TRUE))
        return JNI_FALSE;
    ++zombieMutation;
    zombieStamp = 0;
    return JNI_TRUE;
}

jboolean JNICALL zombieFacing(JNIEnv* env, jclass type, jlong world, jint id, jfloat x, jfloat y) noexcept
{
    return zombieFactoryAvailable(env, type, world) && faceFiveAcZombie(activeImage, static_cast<uint32_t>(id), x, y);
}

jboolean JNICALL zombieFall(JNIEnv* env, jclass type, jlong world, jint id, jboolean orientationOnly,
    jboolean enabled) noexcept
{
    if (!zombieFactoryAvailable(env, type, world) || !changeFiveAcZombieFall(activeImage, activeContext,
        static_cast<uint32_t>(id), orientationOnly != JNI_FALSE, enabled != JNI_FALSE))
        return JNI_FALSE;
    ++zombieMutation;
    zombieStamp = 0;
    return JNI_TRUE;
}

bool validTile(int x, int y, int z) noexcept
{
    return x >= 0 && x < worldSize() && y >= 0 && y < worldSize() && z >= -32 && z < 32;
}

bool validChunk(int x, int y) noexcept
{
    return x >= 0 && x < worldChunkCount() && y >= 0 && y < worldChunkCount();
}

bool waterAt(int x, int y) noexcept
{
    if (fiveAcLayout() || eightELayout()) {
        const auto tile = townTileSurface(activeGridImage, x, y, 0, activeContext);
        return tile && tile->water;
    }
    using WaterTile = bool (*)(float, float, void*);
    return nativeFunction<WaterTile>(activeImage, deb8Layout() ? deb8WaterTileRva : waterTileRva)(
        static_cast<float>(x), static_cast<float>(y), activeContext);
}

std::optional<bool> liveFloor(jlong world, jint x, jint y, jint z) noexcept
{
    if (!currentWorld(world, activeGridImage) || !validTile(x, y, z))
        return std::nullopt;
    return de755TileFloor(activeGridImage, x, y, z, activeContext);
}

jintArray JNICALL tileSpriteIds(JNIEnv* env, jclass, jlong world, jint x, jint y, jint z) noexcept
{
    if (!currentWorld(world, activeGridImage) || !validTile(x, y, z) ||
        !townGridSquareExists(activeGridImage, x, y, z, activeContext))
        return nullptr;

    try {
        std::vector<uint32_t> sprites;
        readDe755TileSprites(activeGridImage, x, y, z, activeContext, sprites);
        if (sprites.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
            return nullptr;

        const auto count = static_cast<jsize>(sprites.size());
        const auto result = env->NewIntArray(count);
        if (result && count != 0) {
            static_assert(sizeof(jint) == sizeof(uint32_t));
            auto* elements = env->GetIntArrayElements(result, nullptr);
            if (!elements) {
                env->DeleteLocalRef(result);
                return nullptr;
            }
            std::memcpy(elements, sprites.data(), sprites.size() * sizeof(jint));
            env->ReleaseIntArrayElements(result, elements, 0);
        }
        return result;
    }
    catch (const std::exception& failure) {
        log("Reading the native tile stack failed", failure.what());
        return nullptr;
    }
}

jstring JNICALL tileSpriteName(JNIEnv* env, jclass, jlong world, jint id) noexcept
{
    if (!currentWorld(world, activeGridImage))
        return nullptr;
    const auto name = de755SpriteName(activeGridImage, static_cast<uint32_t>(id));
    if (name.empty())
        return nullptr;
    try {
        return javaString(env, name);
    }
    catch (const std::exception& failure) {
        log("Reading the native sprite name failed", failure.what());
        return nullptr;
    }
}

jboolean JNICALL tileHasStairs(JNIEnv*, jclass, jlong world, jint x, jint y, jint z) noexcept
{
    return currentWorld(world, activeGridImage) && validTile(x, y, z) &&
        townTileHasStairs(activeGridImage, x, y, z, activeContext);
}

jfloat JNICALL tileApparentZ(JNIEnv*, jclass, jlong world, jint x, jint y, jint z,
    jfloat localX, jfloat localY) noexcept
{
    if (!currentWorld(world, activeGridImage) || !validTile(x, y, z) || !std::isfinite(localX) || !std::isfinite(localY))
        return static_cast<jfloat>(z);
    return townTileApparentZ(activeGridImage, x, y, z, localX, localY, activeContext);
}

jlongArray JNICALL chunkGeometry(JNIEnv* env, jclass, jlong world, jint x, jint y) noexcept
{
    if (!currentWorld(world, activeGridImage) || !validChunk(x, y))
        return nullptr;
    const auto chunk = townChunkGeometry(activeGridImage, x, y, activeContext);
    if (!chunk)
        return nullptr;
    const jlong values[] = {chunk->minLevel, chunk->maxLevel, static_cast<jlong>(chunk->stamp)};
    const auto result = env->NewLongArray(static_cast<jsize>(std::size(values)));
    if (result)
        env->SetLongArrayRegion(result, 0, static_cast<jsize>(std::size(values)), values);
    return result;
}

jint JNICALL tileRoom(JNIEnv*, jclass, jlong world, jint x, jint y, jint z) noexcept
{
    if (!currentWorld(world, activeGridImage) || !validTile(x, y, z))
        return -1;
    return de755TileRoom(activeGridImage, x, y, z, activeContext).value_or(-1);
}

jint JNICALL roomBuilding(JNIEnv*, jclass, jlong world, jint id) noexcept
{
    const auto room = currentWorld(world, activeGridImage) ? de755Room(activeGridImage, id) : std::nullopt;
    return room ? room->building : -1;
}

jstring JNICALL roomName(JNIEnv* env, jclass, jlong world, jint id) noexcept
{
    const auto room = currentWorld(world, activeGridImage) ? de755Room(activeGridImage, id) : std::nullopt;
    if (!room)
        return nullptr;
    try {
        return javaString(env, room->name);
    }
    catch (const std::exception& failure) {
        log("Reading the native room name failed", failure.what());
        return nullptr;
    }
}

std::optional<uint64_t> townTileIndex(int x, int y, int z) noexcept
{
    using TownIndex = bool (*)(const unsigned char*, int64_t, int64_t, int64_t, uint64_t*);
    uint64_t index = 0;
    if (!nativeFunction<TownIndex>(activeImage, townIndexRva)(activeImage + townRasterRva, x, y, z, &index))
        return std::nullopt;
    return index;
}

void beginSplash(const unsigned char* image, int x, int y, int mode, void* ripples, void* context) noexcept
{
    using BeginSplash = void (*)(int, int, int, void*, void*);
    nativeFunction<BeginSplash>(image, deb8Layout() ? deb8BeginSplashRva : beginSplashRva)(x, y, mode, ripples, context);
}

void unsupportedTileQuery(JNIEnv* env, const char* message) noexcept
{
    if (const auto type = env->FindClass("java/lang/UnsupportedOperationException")) {
        env->ThrowNew(type, message);
        env->DeleteLocalRef(type);
    }
}

jboolean JNICALL hasSquare(JNIEnv*, jclass, jlong world, jint x, jint y, jint z) noexcept
{
    return currentWorld(world, activeGridImage) && validTile(x, y, z) &&
        townGridSquareExists(activeGridImage, x, y, z, activeContext);
}

struct GeneratorState {
    uint16_t definition;
    uint32_t sprite;
    float fuel;
    uint8_t condition;
    bool activated;
    bool connected;
    bool tuned;
    int64_t lastHour;
};
static_assert(sizeof(GeneratorState) == 24 && offsetof(GeneratorState, fuel) == 8 &&
    offsetof(GeneratorState, lastHour) == 16);

const GeneratorState* generatorState(jlong world, jint x, jint y, jint z, jint sprite) noexcept
{
    if (!eightELayout() || networkRole() != NetworkRole::Standalone || !currentWorld(world, activeGridImage) ||
        !validTile(x, y, z) || sprite < 0 || !townGridSquareExists(activeGridImage, x, y, z, activeContext))
        return nullptr;
    // The native lookup initializes a map-placed generator when its sprite is first inspected.
    using GeneratorAt = bool (*)(int64_t, int64_t, int64_t, const GeneratorState**, void*);
    const uintptr_t generatorAtRva = FamilyRva{0x7257d0, 0x39a510, 0x5861b0, 0x572e40, 0x619f10}.current();
    const GeneratorState* state = nullptr;
    if (!nativeFunction<GeneratorAt>(activeGridImage, generatorAtRva)(x, y, z, &state, activeContext) ||
        !state || !readable(state, sizeof(*state)) || state->sprite != static_cast<uint32_t>(sprite))
        return nullptr;
    return state;
}

jfloatArray JNICALL readGenerator(JNIEnv* env, jclass, jlong world, jint x, jint y, jint z, jint sprite) noexcept
{
    const auto* state = generatorState(world, x, y, z, sprite);
    if (!state)
        return nullptr;
    const std::array<jfloat, 4> values{state->fuel, static_cast<float>(state->condition),
        state->activated ? 1.f : 0.f, state->connected ? 1.f : 0.f};
    const auto result = env->NewFloatArray(static_cast<jsize>(values.size()));
    if (result)
        env->SetFloatArrayRegion(result, 0, static_cast<jsize>(values.size()), values.data());
    return result;
}

jfloat JNICALL generatorPower(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jint sprite) noexcept
{
    const auto* state = generatorState(world, x, y, z, sprite);
    if (!state)
        return std::numeric_limits<jfloat>::quiet_NaN();
    if (!state->activated)
        return 0.f;
    const std::array<int32_t, 3> key{x, y, z};
    struct UsageList { const void* entries; int64_t count; } uses{};
    // Odin returns the appliance list through RDX and the total through XMM0.
    using GeneratorUses = float (*)(const int32_t*, UsageList*, void*);
    const uintptr_t generatorUsesRva = FamilyRva{0x726280, 0x39afc0, 0x586c60, 0x5738f0, 0x61a9c0}.current();
    const uintptr_t generatorFuelConsumptionRva = FamilyRva{0x2f59710, 0x2c77fd0, 0x1242080, 0x2f224e0, 0x2faba70}.current();
    const auto total = nativeFunction<GeneratorUses>(activeGridImage, generatorUsesRva)(key.data(), &uses, activeContext);
    return total * read<float>(activeGridImage + generatorFuelConsumptionRva);
}

jint JNICALL floorFlags(JNIEnv*, jclass, jlong world, jint x, jint y, jint z) noexcept
{
    const auto solid = liveFloor(world, x, y, z);
    if (!solid)
        return 0;
    const bool water = z == 0 && waterAt(x, y);
    return (*solid ? solidFloorFlag : 0) | (water ? waterFloorFlag : 0);
}

jboolean JNICALL hasChunk(JNIEnv*, jclass, jlong world, jint x, jint y) noexcept
{
    return currentWorld(world, activeGridImage) && validChunk(x, y) &&
        de755TownChunkLoaded(activeGridImage, x, y, activeContext);
}

jboolean JNICALL canSee(JNIEnv* env, jclass type, jlong world, jint x, jint y, jint z, jint player) noexcept
{
    if (player != 0 || !hasSquare(env, type, world, x, y, z))
        return JNI_FALSE;
    if (fiveAcLayout())
        return fiveAcPopulationTileMayBeVisible(activeImage, activeContext, x, y, z);
    if (!ef4Layout()) {
        unsupportedTileQuery(env, "Player sight is unavailable on this fork build");
        return JNI_FALSE;
    }

    // vision_row runs the local sight rays on the same floor chosen by the town renderer.
    using PlayerFloor = int64_t (*)(const unsigned char*, void*);
    const auto playerFloor = nativeFunction<PlayerFloor>(activeImage, playerFloorRva);
    if (playerFloor(activeImage + localPlayerRva, activeContext) != z)
        return JNI_FALSE;

    const auto tile = townTileIndex(x, y, z);
    if (!tile)
        return JNI_FALSE;

    const auto sight = read<Slice<unsigned char>>(activeImage + playerSightRva);
    const auto index = *tile % tilesPerRasterFloor;
    return sight.size == tilesPerRasterFloor && readable(sight.data, tilesPerRasterFloor) &&
        (sight.data[index] & 1) != 0;
}

jfloat JNICALL lightLevel(JNIEnv* env, jclass type, jlong world, jint x, jint y, jint z, jint player) noexcept
{
    if (player != 0 || !hasSquare(env, type, world, x, y, z))
        return 0.f;
    if (!ef4Layout()) {
        unsupportedTileQuery(env, "Square lighting is unavailable on this fork build");
        return 0.f;
    }
    if (!activeImage[lightReadyRva])
        return 0.f;

    // light_combine publishes three normalized floats per town square. The fork's
    // lighting dump samples this array using the same full, floor-aware town index.
    const auto tile = townTileIndex(x, y, z);
    const auto lights = read<Slice<TileLight>>(activeImage + squareLightRva);
    if (!tile || !lights.data || lights.size <= 0 || *tile >= static_cast<uint64_t>(lights.size))
        return 0.f;
    const auto* entry = lights.data + *tile;
    if (!readable(entry, sizeof(TileLight)))
        return 0.f;
    const auto maximum = std::max({entry->red, entry->green, entry->blue});
    return std::isfinite(maximum) ? std::clamp(maximum, 0.f, 1.f) : 0.f;
}

jboolean JNICALL chunkVisible(JNIEnv* env, jclass type, jlong world, jint x, jint y, jint player) noexcept
{
    if (!activeImage || player != 0 || fiveAcLayout() || !hasChunk(env, type, world, x, y))
        return JNI_FALSE;

    const auto view = read<ViewBounds>(activeImage + (deb8Layout() ? deb8ViewBoundsRva : viewBoundsRva));
    const auto tileX = static_cast<int64_t>(x) * tilesPerChunk;
    const auto tileY = static_cast<int64_t>(y) * tilesPerChunk;
    return view.side > 0 && view.side <= tilesPerRasterFloor &&
        tileX < view.x + view.side && view.x < tileX + tilesPerChunk &&
        tileY < view.y + view.side && view.y < tileY + tilesPerChunk;
}

jint JNICALL waterTileCount(JNIEnv* env, jclass type, jlong world, jint x, jint y) noexcept
{
    if (!hasChunk(env, type, world, x, y))
        return 0;
    const int beginX = x * tilesPerChunk;
    const int beginY = y * tilesPerChunk;
    int count = 0;
    for (int tileY = beginY; tileY < beginY + tilesPerChunk; ++tileY) {
        for (int tileX = beginX; tileX < beginX + tilesPerChunk; ++tileX)
            count += waterAt(tileX, tileY);
    }
    return count;
}

void JNICALL startWaterSplash(JNIEnv* env, jclass type,
    jlong world, jint x, jint y, jint z, jboolean bigSplash) noexcept
{
    if (!activeImage || z != 0 || fiveAcLayout() || !hasSquare(env, type, world, x, y, z))
        return;
    if (activeSplash && activeSplash->x == x && activeSplash->y == y) {
        if (!activeSplash->forwarded) {
            activeSplash->forwarded = true;
            beginSplash(activeImage, x, y, bigSplash == JNI_TRUE, activeSplash->ripples, activeContext);
        }
        return;
    }
    if (waterAt(x, y)) {
        using SplashAtTile = void (*)(int, int, int, void*);
        nativeFunction<SplashAtTile>(activeImage, deb8Layout() ? deb8SplashAtTileRva : splashAtTileRva)(
            x, y, bigSplash == JNI_TRUE, activeContext);
    }
}

template<typename Result, uintptr_t Ef4Rva, uintptr_t Deb8Rva>
double readAbundance(int x, int y) noexcept
{
    if (fiveAcLayout() || !currentWorld() || !validTile(x, y, 0))
        return 0.0;
    using Abundance = Result (*)(int, int, void*);
    return static_cast<double>(nativeFunction<Abundance>(activeImage, deb8Layout() ? Deb8Rva : Ef4Rva)(x, y, activeContext));
}

template<typename Result, uintptr_t Ef4Rva, uintptr_t Deb8Rva>
jdouble JNICALL javaAbundance(JNIEnv*, jclass, jint x, jint y) noexcept
{
    return readAbundance<Result, Ef4Rva, Deb8Rva>(x, y);
}

template<typename Result, uintptr_t Ef4Rva, uintptr_t Deb8Rva>
int luaAbundance(lua_State* l)
{
    const auto x = luaL_checkinteger(l, 2);
    const auto y = luaL_checkinteger(l, 3);
    const double value = x >= 0 && x < worldSize() && y >= 0 && y < worldSize()
        ? readAbundance<Result, Ef4Rva, Deb8Rva>(static_cast<int>(x), static_cast<int>(y)) : 0.0;
    lua_pushnumber(l, value);
    return 1;
}

int luaGetFishSchool(lua_State* l)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &luaManagerKey);
    return 1;
}
}

uint64_t nativeZombieMutation() noexcept { return zombieMutation; }

NativeFishFrame::NativeFishFrame(const unsigned char* image, void* context) noexcept
    : previousImage(activeImage), previousGridImage(activeGridImage), previousContext(activeContext),
      previousZombieTick(zombieTick), previousZombieStamp(zombieStamp)
{
    activeImage = ef4Layout() || bridgeLayout() ? image : nullptr;
    activeGridImage = eightELayout() ? image : activeImage;
    activeContext = context;
    zombieStamp = 0;
}

NativeFishFrame::~NativeFishFrame()
{
    activeImage = previousImage;
    activeGridImage = previousGridImage;
    activeContext = previousContext;
    zombieTick = previousZombieTick;
    zombieStamp = previousZombieStamp;
}

void* NativeFishFrame::contextFor(const unsigned char* image) noexcept
{
    return image && activeImage == image ? activeContext : nullptr;
}

void* NativeFishFrame::gridContextFor(const unsigned char* image) noexcept
{
    return image && activeGridImage == image ? activeContext : nullptr;
}

bool bindNativeZombies(JNIEnv* env) noexcept
{
    if (!ef4Layout() && !bridgeLayout())
        return true;
    const jclass type = env->FindClass("pzre/bridge/NativeZombieSnapshot");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("stamp"), const_cast<char*>("(J)J"), reinterpret_cast<void*>(zombieSnapshotStamp)},
        {const_cast<char*>("rows"), const_cast<char*>("(J)[I"), reinterpret_cast<void*>(zombieSnapshotRows)},
        {const_cast<char*>("factoryAvailable"), const_cast<char*>("(J)Z"), reinterpret_cast<void*>(zombieFactoryAvailable)},
        {const_cast<char*>("create"), const_cast<char*>("(JFFFFF)J"), reinterpret_cast<void*>(zombieCreate)},
        {const_cast<char*>("remove"), const_cast<char*>("(JI)Z"), reinterpret_cast<void*>(zombieRemove)},
        {const_cast<char*>("position"), const_cast<char*>("(JIFFF)Z"), reinterpret_cast<void*>(zombiePosition)},
        {const_cast<char*>("health"), const_cast<char*>("(JIF)Z"), reinterpret_cast<void*>(zombieHealth)},
        {const_cast<char*>("outfit"), const_cast<char*>("(JIIIZ)Z"), reinterpret_cast<void*>(zombieOutfit)},
        {const_cast<char*>("facing"), const_cast<char*>("(JIFF)Z"), reinterpret_cast<void*>(zombieFacing)},
        {const_cast<char*>("fall"), const_cast<char*>("(JIZZ)Z"), reinterpret_cast<void*>(zombieFall)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}

bool bindNativeTileSprites(JNIEnv* env) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return true;
    const jclass type = env->FindClass("zombie/iso/NativeTileSprites");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("ids"), const_cast<char*>("(JIII)[I"), reinterpret_cast<void*>(tileSpriteIds)},
        {const_cast<char*>("name"), const_cast<char*>("(JI)Ljava/lang/String;"), reinterpret_cast<void*>(tileSpriteName)},
        {const_cast<char*>("hasStairs"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(tileHasStairs)},
        {const_cast<char*>("apparentZ"), const_cast<char*>("(JIIIFF)F"), reinterpret_cast<void*>(tileApparentZ)},
        {const_cast<char*>("chunkGeometry"), const_cast<char*>("(JII)[J"), reinterpret_cast<void*>(chunkGeometry)},
        {const_cast<char*>("room"), const_cast<char*>("(JIII)I"), reinterpret_cast<void*>(tileRoom)},
        {const_cast<char*>("roomBuilding"), const_cast<char*>("(JI)I"), reinterpret_cast<void*>(roomBuilding)},
        {const_cast<char*>("roomName"), const_cast<char*>("(JI)Ljava/lang/String;"), reinterpret_cast<void*>(roomName)},
        {const_cast<char*>("generatorState"), const_cast<char*>("(JIIII)[F"), reinterpret_cast<void*>(readGenerator)},
        {const_cast<char*>("generatorPower"), const_cast<char*>("(JIIII)F"), reinterpret_cast<void*>(generatorPower)}
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}

bool bindNativeFishSchool(JNIEnv* env) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return true;
    if (javaVm.load(std::memory_order_acquire))
        return true;

    JavaVM* vm = nullptr;
    if (env->GetJavaVM(&vm) != JNI_OK)
        return false;
    const jclass type = env->FindClass("zombie/iso/NativeFishing");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("hasSquare"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(hasSquare)},
        {const_cast<char*>("floorFlags"), const_cast<char*>("(JIII)I"), reinterpret_cast<void*>(floorFlags)},
        {const_cast<char*>("hasChunk"), const_cast<char*>("(JII)Z"), reinterpret_cast<void*>(hasChunk)},
        {const_cast<char*>("canSee"), const_cast<char*>("(JIIII)Z"), reinterpret_cast<void*>(canSee)},
        {const_cast<char*>("lightLevel"), const_cast<char*>("(JIIII)F"), reinterpret_cast<void*>(lightLevel)},
        {const_cast<char*>("chunkVisible"), const_cast<char*>("(JIII)Z"), reinterpret_cast<void*>(chunkVisible)},
        {const_cast<char*>("waterTileCount"), const_cast<char*>("(JII)I"), reinterpret_cast<void*>(waterTileCount)},
        {const_cast<char*>("startWaterSplash"), const_cast<char*>("(JIIIZ)V"), reinterpret_cast<void*>(startWaterSplash)},
        {const_cast<char*>("fishAbundance"), const_cast<char*>("(II)D"),
            reinterpret_cast<void*>(javaAbundance<int, fishCountRva, 0x4ab060>)},
        {const_cast<char*>("trashAbundance"), const_cast<char*>("(II)D"),
            reinterpret_cast<void*>(javaAbundance<float, trashRateRva, 0x4ab7f0>)}
    };
    if (env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK) {
        dispatchMethod = env->GetStaticMethodID(type, "dispatch", "(JIIZ)V");
        if (dispatchMethod)
            dispatchClass = static_cast<jclass>(env->NewGlobalRef(type));
    }
    env->DeleteLocalRef(type);
    if (!dispatchClass)
        return false;
    javaVm.store(vm, std::memory_order_release);
    return true;
}

void bindLuaFishSchool(lua_State* l)
{
    if (!ef4Layout() && !deb8Layout())
        return;
    const luaL_Reg methods[] = {
        {"getFishAbundance", luaAbundance<int, fishCountRva, 0x4ab060>},
        {"getTrashAbundance", luaAbundance<float, trashRateRva, 0x4ab7f0>},
        {nullptr, nullptr}
    };
    luaL_newlib(l, methods);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &luaManagerKey);

    lua_newtable(l);
    lua_pushcfunction(l, luaGetFishSchool);
    lua_setfield(l, -2, "getInstance");
    lua_setglobal(l, "FishSchoolManager");
}
}

extern "C" __declspec(dllexport) void PzreFishSchoolSplash(int x, int y, int mode,
    void* ripples, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const pzre::NativeFishFrame frame(image, context);
    const auto world = pzre::currentWorld();
    auto* vm = pzre::javaVm.load(std::memory_order_acquire);
    auto* env = vm && world && !pzre::activeSplash ? pzre::javaEnvironment(vm) : nullptr;
    pzre::SplashRequest splash{x, y, ripples};
    if (env && !env->ExceptionCheck()) {
        pzre::activeSplash = &splash;
        env->CallStaticVoidMethod(pzre::dispatchClass, pzre::dispatchMethod,
            static_cast<jlong>(world), x, y, static_cast<jboolean>((mode & 0xff) != 0));
        pzre::activeSplash = nullptr;
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            if (!pzre::dispatchFailureLogged.exchange(true, std::memory_order_relaxed))
                pzre::log("FishSchoolManager callback failed. Native fishing splashes continued.");
        }
    }
    if (!splash.forwarded)
        pzre::beginSplash(image, x, y, mode, ripples, context);
}
