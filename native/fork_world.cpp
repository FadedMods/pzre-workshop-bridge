#include "fork_world.hpp"
#include "actor_status.hpp"
#include "survivor_locomotion.hpp"
#include "lua_mod_data.hpp"
#include "lua.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pzre {
namespace {
struct PlayerFrameAddresses {
    uintptr_t playerXY;
    uintptr_t playerZ;
    uintptr_t playerDead;
    uintptr_t worldClock;
    uintptr_t worldAgeHours;
};

constexpr PlayerFrameAddresses de755PlayerFrame{0xb7ae04, 0xb7ae24, 0xb7b918, 0xb77208, 0x3d3890};
constexpr PlayerFrameAddresses ef4PlayerFrame{
    0xba2f6c, 0xba2f8c, ef4PlayerRva + ef4PlayerDeadOffset, 0xb9f368, 0x7446a0};
constexpr PlayerFrameAddresses deb8PlayerFrame{
    deb8PlayerRva + 0x165c, deb8PlayerRva + 0x167c, deb8PlayerRva + 0x2170, 0xbcf210, 0x345dc0};
constexpr PlayerFrameAddresses fiveAcPlayerFrame{
    fiveAcPlayerRva + 0x165c, fiveAcPlayerRva + 0x167c, fiveAcPlayerRva + 0x2170, 0xbcef50, 0x440e60};
constexpr PlayerFrameAddresses f95PlayerFrame{
    f95PlayerRva + 0x165c, f95PlayerRva + 0x167c, f95PlayerRva + 0x2170, 0xb99828, 0xe1e40};
constexpr PlayerFrameAddresses eightEPlayerFrame{
    familyPlayerRva.eightE + 0x165c, familyPlayerRva.eightE + 0x167c, familyPlayerRva.eightE + 0x2170, 0xbe3be0, 0x777aa0};
constexpr PlayerFrameAddresses d4PlayerFrame{
    familyPlayerRva.d4 + 0x165c, familyPlayerRva.d4 + 0x167c, familyPlayerRva.d4 + 0x2170, 0xbe52a0, 0x53d520};
constexpr PlayerFrameAddresses a56PlayerFrame{
    familyPlayerRva.a56 + 0x165c, familyPlayerRva.a56 + 0x167c, familyPlayerRva.a56 + 0x2170, 0xbf14c0, 0x4f4e70};
constexpr PlayerFrameAddresses b1PlayerFrame{
    familyPlayerRva.b1 + 0x165c, familyPlayerRva.b1 + 0x167c, familyPlayerRva.b1 + 0x2170, 0xbf77a0, 0x4e7280};
constexpr PlayerFrameAddresses c7PlayerFrame{
    familyPlayerRva.c7 + 0x165c, familyPlayerRva.c7 + 0x167c, familyPlayerRva.c7 + 0x2170, 0xc61ca8, 0x4b8740};

const PlayerFrameAddresses& playerFrameAddresses() noexcept
{
    if (fiveAcLayout())
        return fiveAcPlayerFrame;
    if (f95Layout())
        return f95PlayerFrame;
    if (eightELayout())
        return pzre::c7Layout() ? c7PlayerFrame : pzre::b1Layout() ? b1PlayerFrame : pzre::a56Layout() ? a56PlayerFrame : pzre::d4Layout() ? d4PlayerFrame : eightEPlayerFrame;
    if (deb8Layout())
        return deb8PlayerFrame;
    return ef4Layout() ? ef4PlayerFrame : de755PlayerFrame;
}

struct TownTileAddresses {
    uintptr_t tile;
    uintptr_t chunk;
    uintptr_t stack;
    uintptr_t spriteNames;
    uintptr_t rooms;
    uintptr_t buildingRooms;
};

constexpr TownTileAddresses de755Tiles{0x3ccc80, 0x4c3020, 0x4cb1e0, 0x2ba4468, 0x2bb7460, 0x2bb74a0};
constexpr TownTileAddresses ef4Tiles{0x73db10, 0x1a6890, 0x1aef60, 0x28f8cd0, 0x290be58, 0x290be98};
constexpr TownTileAddresses deb8Tiles{0x33ee80, 0x9aa10, 0xa3090, 0x29125f0, 0x2925778, 0x29257b8};
constexpr TownTileAddresses fiveAcTiles{0x439d30, 0x66d480, 0x675b00, 0xbff9a0, 0xc13690, 0xc136d0};
constexpr TownTileAddresses f95Tiles{0xdb2b0, 0x5ee410, 0x5f6ae0, 0xe65af0, 0xe78c78, 0xe78cb8};
constexpr TownTileAddresses eightETiles{0x770970, 0x4071a0, 0x40fe00, 0x2c194c0, 0x2c2d1c0, 0x2c2d200};
constexpr TownTileAddresses d4Tiles{0x5363f0, 0x4bc930, 0x4c5a70, 0x2937d50, 0x294ba80, 0x294bac0};
constexpr TownTileAddresses a56Tiles{0x4edf50, 0x758f20, 0x762060, 0xf019f0, 0xf15720, 0xf15760};
constexpr TownTileAddresses b1Tiles{0x4e0350, 0x545550, 0x54e700, 0x2be1d20, 0x2bf5b10, 0x2bf5b50};
constexpr TownTileAddresses c7Tiles{0x4b2000, 0x39f00, 0x42700, 0x2c5d7f0, 0x2c717c0, 0x2c71800};
constexpr FamilyRva familySquareExists{0x771480, 0x536f00, 0x4ef820, 0x4e1c20, 0x4b38d0};
constexpr FamilyRva familyChunkLoaded{0x773490, 0x538f10, 0x4f0850, 0x4e2c50, 0x4b4900};

const TownTileAddresses& tileAddresses() noexcept
{
    if (fiveAcLayout())
        return fiveAcTiles;
    if (f95Layout())
        return f95Tiles;
    if (eightELayout())
        return pzre::c7Layout() ? c7Tiles : pzre::b1Layout() ? b1Tiles : pzre::a56Layout() ? a56Tiles : pzre::d4Layout() ? d4Tiles : eightETiles;
    if (deb8Layout())
        return deb8Tiles;
    return ef4Layout() ? ef4Tiles : de755Tiles;
}

struct TownWorldAddresses {
    uintptr_t networkRole;
    uintptr_t mainZombies;
    uintptr_t secondaryZombies;
    uintptr_t islands;
    uintptr_t zombieGridRows;
    size_t zombieMindStride;
    size_t zombieDeadOffset;
};

struct VehicleAddresses {
    uintptr_t vehicleIds;
    uintptr_t vehicleTypes;
    uintptr_t vehicleSkins;
    uintptr_t vehicleXY;
    uintptr_t vehicleZ;
    uintptr_t vehicleDriveStates;
    uintptr_t vehicleTowLinks;
    uintptr_t vehicleDefinitions;
    size_t definitionStride;
    uintptr_t vehicleAngles;
    size_t motionStride = 0x8c;
};

constexpr VehicleAddresses de755Vehicles{
    0x2eea060, 0x2eea088, 0x2eea0b0, 0x2eea0d8, 0x2eea100, 0x2eea290, 0x2eea3f8, 0x2f83ed8, 0x2c8, 0
};
constexpr VehicleAddresses ef4Vehicles{
    0x2c3f378, 0x2c3f3a0, 0x2c3f3c8, 0x2c3f3f0, 0x2c3f418, 0x2c3f5a8, 0x2c3f710, 0x2cd91f0, 0x2c8, 0
};
constexpr VehicleAddresses deb8Vehicles{
    0x2c58aa8, 0x2c58ad0, 0x2c58af8, 0x2c58b20, 0x2c58b48, 0x2c58cd8, 0x2c58e40, 0x2cf2920, 0x2d0, 0x2c58b70
};
constexpr VehicleAddresses fiveAcVehicles{
    0xf469b8, 0xf469e0, 0xf46a08, 0xf46a30, 0xf46a58, 0xf46be8, 0xf46d50, 0xfe0830, 0x2d0, 0xf46a80
};
constexpr VehicleAddresses f95Vehicles{
    0x11ac198, 0x11ac1c0, 0x11ac1e8, 0x11ac210, 0x11ac238, 0x11ac3c8, 0x11ac530, 0x1246010, 0x2c8, 0
};
constexpr VehicleAddresses eightEVehicles{
    0x2f60708, 0x2f60730, 0x2f60758, 0x2f60780, 0x2f607a8, 0x2f60938, 0x2f60aa0, 0x2ffa580, 0x2e0, 0x2f607d0, 0x90
};
constexpr VehicleAddresses d4Vehicles{
    0x2c7eff8, 0x2c7f020, 0x2c7f048, 0x2c7f070, 0x2c7f098, 0x2c7f228, 0x2c7f390, 0x2d18e70, 0x2e0, 0x2c7f0c0, 0x90
};
constexpr VehicleAddresses a56Vehicles{
    0x12490a8, 0x12490d0, 0x12490f8, 0x1249120, 0x1249148, 0x12492d8, 0x1249440, 0x12e2f20, 0x2e0, 0x1249170, 0x90
};
constexpr VehicleAddresses b1Vehicles{
    0x2f29508, 0x2f29530, 0x2f29558, 0x2f29580, 0x2f295a8, 0x2f29738, 0x2f298a0, 0x2fc3380, 0x2e0, 0x2f295d0, 0x90
};
constexpr VehicleAddresses c7Vehicles{
    0x2fb2ad8, 0x2fb2b00, 0x2fb2b28, 0x2fb2b50, 0x2fb2b78, 0x2fb2d08, 0x2fb2e70, 0x304c950, 0x2e0, 0x2fb2ba0, 0x90
};

constexpr TownWorldAddresses de755World{
    0x2bc4aa0, 0x2f8c338, 0xb873d0, 0x2bb6d40, 0x227f80, 0x150, 0x111};
constexpr TownWorldAddresses ef4World{
    0x2919498, 0x2ce16a0, 0xbaf538, 0x290b738, 0x51e1b0, 0x158, 0x119};

const TownWorldAddresses& addresses() noexcept
{
    return ef4Layout() ? ef4World : de755World;
}

const VehicleAddresses& vehicleAddresses() noexcept
{
    if (eightELayout())
        return pzre::c7Layout() ? c7Vehicles : pzre::b1Layout() ? b1Vehicles : pzre::a56Layout() ? a56Vehicles : pzre::d4Layout() ? d4Vehicles : eightEVehicles;
    if (f95Layout())
        return f95Vehicles;
    if (fiveAcLayout())
        return fiveAcVehicles;
    if (deb8Layout())
        return deb8Vehicles;
    return ef4Layout() ? ef4Vehicles : de755Vehicles;
}

constexpr size_t islandZombies = 0xbd28;
constexpr size_t zombieIdsOffset = 0x28;
constexpr size_t zombieLevelsOffset = 0x50;
constexpr size_t zombieFacingOffset = 0x78;
constexpr size_t ef4ZombieStateOffset = 0xa0;
constexpr size_t ef4ZombieTimeOffset = 0xf0;
constexpr size_t ef4ZombieMindOffset = 0x140;
constexpr size_t zombieColdOffset = 0x168;
constexpr size_t ef4ZombieHealthOffset = 0x114;
constexpr size_t ef4ZombieClimbKindOffset = 0xa8 + 0x10;
constexpr size_t ef4ZombieFakeDeathOffset = 0x13d;
constexpr uintptr_t fiveAcPrimaryZombies = 0xfe8cf0;
constexpr FamilyRva familyPrimaryZombies{0x3002a40, 0x2d21330, 0x12f45e8, 0x2fd4a68, 0x3054ed8};
constexpr FamilyRva familyIslandList{0x2c2caa0, 0x294b360, 0xf15000, 0x2bf53f0, 0x2c70ed0};
constexpr FamilyRva familyZombieSetState{0x1d62c0, 0x2a5bd0, 0x3146d0, 0x6499a0, 0x71a0f0};
constexpr FamilyRva familyZombieAppend{0x1bed20, 0x28e630, 0x2fd130, 0x6323d0, 0x7029f0};
constexpr FamilyRva familyZombieRemove{0x1c2830, 0x292140, 0x300c40, 0x635f10, 0x706530};
constexpr FamilyRva familyZombieGridMoved{0x201b80, 0x2d1490, 0x33ff90, 0x675800, 0x745f50};
constexpr uintptr_t fiveAcCreateDirectedZombie = 0x3348a0;
constexpr uintptr_t fiveAcEraseZombieRow = 0x337f50;
constexpr uintptr_t fiveAcBeginZombieFall = 0x348ad0;
constexpr uintptr_t fiveAcSetZombieState = 0x34b970;
constexpr uintptr_t ef4PrimaryZombiePlayers = 0x290b768;
constexpr size_t ef4IslandPlayers = 0xea00;
constexpr size_t vehicleDefinitionName = 0x80;
constexpr size_t bridgePlayerVehicle = 0xa640;
inline float worldLastTile() noexcept { return static_cast<float>(worldTileLimit() - 1); }
constexpr int64_t maxRows = INT32_MAX;

template<typename T>
T read(const unsigned char* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

struct XY {
    float x;
    float y;
};

struct VehicleTowLink {
    uint32_t towing;
    uint32_t towedBy;
    unsigned char hitchState[16];
};
static_assert(sizeof(VehicleTowLink) == 0x18);

struct VehicleDriveState {
    unsigned char beforeVelocity[0x8];
    XY velocity;
    unsigned char beforeEngine[0x15];
    uint8_t engine;
    unsigned char afterEngine[0x66];
};
static_assert(sizeof(VehicleDriveState) == 0x8c);
constexpr uint8_t engineRunning = 5;

template<typename T>
struct Slice {
    const T* data;
    int64_t size;

    bool valid(int64_t count) const noexcept
    {
        return count > 0 && count <= size && count <= maxRows && readable(data, static_cast<size_t>(count) * sizeof(T));
    }
};

struct CollisionTile {
    unsigned char collision[12];
    int32_t room;
    uint32_t flags;
};
static_assert(sizeof(CollisionTile) == 0x14);

struct TownContainerRecord {
    int32_t x;
    int32_t y;
    int8_t z;
    uint8_t slot;
    uint16_t padding;
    uint32_t sprite;
};
static_assert(sizeof(TownContainerRecord) == 0x10);

using RoomRect = TownRoomRect;

struct RoomDefinition {
    int32_t building;
    int32_t level;
    unsigned char otherFields[8];
    Slice<RoomRect> rects;
    Slice<char> name;
};
static_assert(sizeof(RoomDefinition) == 0x30);

struct BuildingRoomList {
    Slice<int32_t> ids;
    unsigned char arrayFields[24];
};
static_assert(sizeof(BuildingRoomList) == 0x28);

std::optional<CollisionTile> findTownTile(const unsigned char* image, int x, int y, int z, void* context,
    bool includeEmptySquares = false) noexcept
{
    if (!image || !context)
        return std::nullopt;
    using FindTile = bool (*)(int64_t, int64_t, int64_t, CollisionTile*, void*);
    const auto rva = includeEmptySquares && eightELayout() ? familySquareExists.current() : tileAddresses().tile;
    const auto find = reinterpret_cast<FindTile>(image + rva);
    CollisionTile tile{};
    if (!find(x, y, z, &tile, context))
        return std::nullopt;
    return tile;
}

const unsigned char* findTownChunk(const unsigned char* image, int wx, int wy, void* context) noexcept
{
    if (!image || !context)
        return nullptr;
    using FindChunk = const unsigned char* (*)(int32_t, int32_t, void*);
    return reinterpret_cast<FindChunk>(image + tileAddresses().chunk)(wx, wy, context);
}

const RoomDefinition* roomDefinition(const unsigned char* image, int32_t id) noexcept
{
    if (!image || id < 0)
        return nullptr;
    const auto rooms = read<Slice<RoomDefinition>>(image + tileAddresses().rooms);
    if (!rooms.valid(static_cast<int64_t>(id) + 1))
        return nullptr;
    return rooms.data + id;
}

struct OdinAllocator {
    const void* procedure;
    void* data;
};

enum class ZombieGoal : uint8_t { None, Target };

struct NativeZombieMind {
    unsigned char beforeLastSeen[0x10];
    int32_t lastSeen[3];
    unsigned char beforeGoal[0x34];
    ZombieGoal goal;
    uint8_t aimValid;
    uint8_t target;
    uint8_t spotted;
    uint8_t alerted;
    uint8_t attack;
    unsigned char beforePlayer[7];
    uint8_t player;
    unsigned char beforeCrawler[0x17];
    uint8_t crawler;
    unsigned char tail[6];
};
static_assert(sizeof(NativeZombieMind) == 0x7c && offsetof(NativeZombieMind, goal) == 0x50 &&
    offsetof(NativeZombieMind, target) == 0x52 && offsetof(NativeZombieMind, spotted) == 0x53 &&
    offsetof(NativeZombieMind, attack) == 0x55 && offsetof(NativeZombieMind, player) == 0x5d &&
    offsetof(NativeZombieMind, crawler) == 0x75);

struct BridgeZombieMindCold {
    unsigned char data[0x168];
};
struct F95ZombieMindCold {
    unsigned char data[0x158];
};
constexpr size_t bridgeZombieDeadOffset = 0x129;

template<typename T>
struct DynamicArray {
    Slice<T> values;
    int64_t capacity;
    OdinAllocator allocator;
};

using ZombieGridRows = void (*)(const unsigned char*, float, float, float, float, DynamicArray<int32_t>*, int64_t, void*);
static_assert(sizeof(DynamicArray<int64_t>) == 0x28);

std::optional<OdinAllocator> frameAllocator(const void* context) noexcept
{
    constexpr size_t offset = 0x10;
    if (!readable(context, offset + sizeof(OdinAllocator)))
        return std::nullopt;
    const auto allocator = read<OdinAllocator>(static_cast<const unsigned char*>(context) + offset);
    if (!allocator.procedure)
        return std::nullopt;
    return allocator;
}

void appendZombies(const unsigned char* image, const unsigned char* world, void* context,
    const OdinAllocator& allocator, std::vector<ZombieState>& zombies, Slice<const unsigned char*> players = {})
{
    if (!readable(world, 0x410))
        return;
    const auto xy = read<Slice<XY>>(world);
    const auto ids = read<Slice<uint32_t>>(world + zombieIdsOffset);
    const auto levels = read<Slice<float>>(world + zombieLevelsOffset);
    const auto minds = read<Slice<unsigned char>>(world + zombieColdOffset);
    const auto& layout = addresses();
    if (!xy.valid(xy.size) || !ids.valid(xy.size) || !levels.valid(xy.size) || minds.size < xy.size ||
        !readable(minds.data, static_cast<size_t>(xy.size) * layout.zombieMindStride))
        return;

    const bool ef4 = ef4Layout();
    const auto states = ef4 ? read<Slice<ZombieMode>>(world + ef4ZombieStateOffset) : Slice<ZombieMode>{};
    const auto hotMinds = ef4 ? read<Slice<NativeZombieMind>>(world + ef4ZombieMindOffset) : Slice<NativeZombieMind>{};
    const auto times = ef4 ? read<Slice<float>>(world + ef4ZombieTimeOffset) : Slice<float>{};
    const auto facings = ef4 ? read<Slice<XY>>(world + zombieFacingOffset) : Slice<XY>{};
    const bool hasStates = states.valid(xy.size);
    const bool hasMinds = hotMinds.valid(xy.size);
    const bool hasMarkers = hasMinds && times.valid(xy.size);
    const bool hasFacings = facings.valid(xy.size);
    const bool hasPlayers = players.size <= 256 && players.valid(players.size);
    const auto* localPlayer = ef4 ? image + ef4PlayerRva : nullptr;
    // Attack.Success uses zombie clip 0x0b. The contact threshold depends on the crawl flag.
    constexpr uintptr_t successClipLengthRva = 0x2ce3c88 + 0x0b * sizeof(float);
    const float successClipLength = hasMarkers ? read<float>(image + successClipLengthRva) : 0.f;

    // This is the same call the renderer uses. A zero per-square limit selects
    // all rows and skips the grid's mutable per-square sampling cache.
    const auto query = reinterpret_cast<ZombieGridRows>(image + layout.zombieGridRows);
    DynamicArray<int32_t> rows{{nullptr, 0}, 0, allocator};
    query(world, 0.f, 0.f, worldLastTile(), worldLastTile(), &rows, 0, context);
    if (!rows.values.valid(rows.values.size))
        return;
    zombies.reserve(zombies.size() + static_cast<size_t>(rows.values.size));
    for (int64_t i = 0; i < rows.values.size; ++i) {
        const int32_t row = rows.values.data[i];
        if (row < 0 || row >= xy.size)
            continue;
        const auto position = xy.data[row];
        const float z = levels.data[row];
        if (std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(z)) {
            const auto* cold = minds.data + row * layout.zombieMindStride;
            const bool dead = cold[layout.zombieDeadOffset] != 0;
            const float health = ef4 ? std::max(0.0f, read<float>(cold + ef4ZombieHealthOffset)) :
                std::numeric_limits<float>::quiet_NaN();
            const auto mode = hasStates ? states.data[row] : ZombieMode::Unknown;
            ZombieState observed{ids.data[row], position.x, position.y, z, dead, health, ef4 ? world : nullptr, mode};
            if (ef4) {
                if (mode == ZombieMode::Climb)
                    observed.climb = read<ZombieClimb>(cold + ef4ZombieClimbKindOffset);
                observed.fakeDead = cold[ef4ZombieFakeDeathOffset] != 0;
                observed.fallOnFront = cold[0xe8] != 0;
            }
            if (hasFacings) {
                observed.facingX = facings.data[row].x;
                observed.facingY = facings.data[row].y;
            }
            if (hasMinds) {
                const auto& mind = hotMinds.data[row];
                observed.crawling = mind.crawler != 0;
                observed.nativeBiteDone = mode == ZombieMode::Attack && hasMarkers && successClipLength > 0.f &&
                    mind.attack == 2 && times.data[row] >= successClipLength * (observed.crawling ? 0.5f : 0.2f);
                if (mind.target) {
                    // The one-player worker uses slot zero directly. Only the multi-player worker writes mind.player.
                    const uint8_t playerIndex = players.size == 1 ? 0 : mind.player;
                    observed.targetsLocalPlayer = hasPlayers && playerIndex < players.size &&
                        players.data[playerIndex] == localPlayer;
                    observed.targetLocationKnown = mind.lastSeen[0] >= 0 && mind.lastSeen[1] >= 0;
                }
            }
            zombies.push_back(observed);
        }
    }
}

std::optional<GameClock> readClock(const unsigned char* image, void* context, const PlayerFrameAddresses& frame) noexcept
{
    const auto* address = image + frame.worldClock;
    GameClock result{};
    result.timeOfDay = read<float>(address + 8);
    result.day = read<int64_t>(address + 16);
    if (!std::isfinite(result.timeOfDay) || result.timeOfDay < 0 || result.timeOfDay >= 24 ||
        result.day < 0 || result.day >= std::numeric_limits<int64_t>::max() / 1440)
        return std::nullopt;
    using AgeHours = double (*)(const unsigned char*, void*);
    result.hours = reinterpret_cast<AgeHours>(image + frame.worldAgeHours)(address, context);
    if (!std::isfinite(result.hours))
        return std::nullopt;
    return result;
}

template<class Cold>
void appendBridgeZombies(const unsigned char* collection, std::vector<ZombieState>& result, bool localTargets = false)
{
    constexpr size_t femaleOffset = 0x1e0;
    // The current profile removed 16 bytes ahead of the cold state and wardrobe fields.
    constexpr size_t coldShift = sizeof(BridgeZombieMindCold) - sizeof(Cold);
    if (!readable(collection, femaleOffset + sizeof(Slice<unsigned char>)))
        return;
    const auto positions = read<Slice<XY>>(collection);
    const auto ids = read<Slice<uint32_t>>(collection + zombieIdsOffset);
    const auto levels = read<Slice<float>>(collection + zombieLevelsOffset);
    const auto states = read<Slice<ZombieMode>>(collection + ef4ZombieStateOffset);
    const auto cold = read<Slice<Cold>>(collection + zombieColdOffset);
    const auto minds = read<Slice<NativeZombieMind>>(collection + ef4ZombieMindOffset);
    const auto female = read<Slice<unsigned char>>(collection + femaleOffset);
    const auto facings = read<Slice<XY>>(collection + zombieFacingOffset);
    const auto count = ids.size;
    if (!ids.valid(count) || !positions.valid(count) || !levels.valid(count) || !states.valid(count) ||
        !cold.valid(count) || !minds.valid(count) || !female.valid(count))
        return;
    result.reserve(result.size() + static_cast<size_t>(count));
    const bool haveFacings = facings.valid(count);
    for (int64_t row = 0; row < count; ++row) {
        const auto pos = positions.data[row];
        const float level = levels.data[row];
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(level))
            continue;
        const auto* record = cold.data[row].data;
        ZombieState zombie{ids.data[row], pos.x, pos.y, level, record[bridgeZombieDeadOffset - coldShift] != 0,
            read<float>(record + 0x124 - coldShift), collection, states.data[row]};
        const auto& mind = minds.data[row];
        zombie.crawling = mind.crawler != 0;
        zombie.targetsLocalPlayer = localTargets && mind.target != 0;
        zombie.targetLocationKnown = mind.target != 0 && mind.lastSeen[0] >= 0 && mind.lastSeen[1] >= 0;
        zombie.willCrawl = record[0x14c - coldShift] != 0;
        zombie.fakeDead = record[0x14d - coldShift] != 0;
        zombie.jawItem = read<uint32_t>(record + 0x148 - coldShift);
        zombie.fallOnFront = record[0xf8 - coldShift] != 0;
        zombie.female = female.data[row] != 0;
        zombie.row = row;
        if (haveFacings) {
            zombie.facingX = facings.data[row].x;
            zombie.facingY = facings.data[row].y;
        }
        const auto outfit = read<int16_t>(record + 0x12e - coldShift);
        zombie.outfitSeed = read<uint32_t>(record + 0x134 - coldShift);
        if (record[0x13c - coldShift] && outfit >= 0) {
            // Stock callers unpack sex, outfit ordinal and a 1-based variant from this ID.
            const auto variant = zombie.outfitSeed % 500 + 1;
            zombie.outfitId = static_cast<int32_t>((zombie.female ? 0x80000000u : 0u) |
                (static_cast<uint32_t>(outfit) << 16) | variant);
        }
        result.push_back(zombie);
    }
}

template<class Cold>
void readBridgeZombies(const unsigned char* image, std::vector<ZombieState>& result,
    uintptr_t primary, uintptr_t islandList, bool localTargets)
{
    constexpr size_t islandCollection = 0xbd20;
    appendBridgeZombies<Cold>(image + primary, result, localTargets);
    if (!readable(image + islandList, sizeof(Slice<const unsigned char*>)))
        return;
    const auto islands = read<Slice<const unsigned char*>>(image + islandList);
    if (islands.valid(islands.size))
        for (int64_t index = 0; index < islands.size; ++index)
            if (const auto* island = islands.data[index])
                appendBridgeZombies<Cold>(island + islandCollection, result);
}

const unsigned char* fiveAcZombieCollection(const unsigned char* image) noexcept
{
    if (!fiveAcLayout() || !image)
        return nullptr;
    const auto* collection = image + fiveAcPrimaryZombies;
    return readable(collection, zombieColdOffset + sizeof(Slice<BridgeZombieMindCold>)) ? collection : nullptr;
}

std::optional<int64_t> fiveAcZombieRow(const unsigned char* collection, uint32_t id) noexcept
{
    if (!collection || !readable(collection + zombieIdsOffset, sizeof(Slice<uint32_t>)))
        return std::nullopt;
    const auto ids = read<Slice<uint32_t>>(collection + zombieIdsOffset);
    if (!ids.valid(ids.size))
        return std::nullopt;
    for (int64_t row = 0; row < ids.size; ++row) {
        if (ids.data[row] == id)
            return row;
    }
    return std::nullopt;
}

struct FiveAcZombieRow {
    const unsigned char* collection;
    int64_t index;
};

std::optional<FiveAcZombieRow> findFiveAcZombieRow(const unsigned char* image, uint32_t id) noexcept
{
    const auto* primary = fiveAcZombieCollection(image);
    if (!primary || !id)
        return std::nullopt;
    if (const auto row = fiveAcZombieRow(primary, id))
        return FiveAcZombieRow{primary, *row};
    constexpr uintptr_t islandList = 0xc12f70;
    constexpr size_t zombieCollection = 0xbd20;
    const auto islands = read<Slice<const unsigned char*>>(image + islandList);
    if (!islands.valid(islands.size))
        return std::nullopt;
    for (int64_t index = 0; index < islands.size; ++index) {
        if (const auto* island = islands.data[index]) {
            const auto* collection = island + zombieCollection;
            if (const auto row = fiveAcZombieRow(collection, id))
                return FiveAcZombieRow{collection, *row};
        }
    }
    return std::nullopt;
}

uint64_t packXY(float x, float y) noexcept
{
    const XY pair{x, y};
    uint64_t packed{};
    static_assert(sizeof pair == sizeof packed);
    std::memcpy(&packed, &pair, sizeof packed);
    return packed;
}

bool deb8BodyRecord(const unsigned char* image, uintptr_t mapRva, size_t valueStride, uint32_t actor) noexcept
{
    if (!image || !actor || !readable(image + mapRva, 16))
        return false;
    const auto tagged = read<uintptr_t>(image + mapRva);
    const auto occupied = read<int64_t>(image + mapRva + sizeof(uintptr_t));
    const auto logCapacity = tagged & 63;
    if (occupied <= 0 || logCapacity > 28)
        return false;
    const size_t capacity = size_t{1} << logCapacity;
    if (static_cast<uint64_t>(occupied) > capacity)
        return false;
    const auto* keys = reinterpret_cast<const unsigned char*>(tagged & ~uintptr_t{63});
    const auto hashOffset = capacity * (sizeof(uint32_t) + valueStride);
    if (!readable(keys, hashOffset + capacity * sizeof(uint64_t)))
        return false;

    // The save redresser uses this actor-ID hash for its look and worn-item tables.
    using Seed = uint64_t (*)(const void*);
    using Hash = uint64_t (*)(const void*, uint64_t, size_t);
    const uintptr_t seedAddress = eightELayout() ? FamilyRva{0x47e890, 0x361ba0, 0x234a10, 0x11ad30, 0x7bd9b0}.current() : f95Layout() ? 0x6a3a60 : fiveAcLayout() ? 0x7b5120 : 0x67bd50;
    const uintptr_t hashAddress = eightELayout() ? FamilyRva{0x481370, 0x364680, 0x2374f0, 0x11d810, 0x7c0490}.current() : f95Layout() ? 0x6a6540 : fiveAcLayout() ? 0x7b7c00 : 0x67e830;
    const auto seed = reinterpret_cast<Seed>(image + seedAddress)(keys);
    const auto hash = reinterpret_cast<Hash>(image + hashAddress)(&actor, seed, sizeof actor);
    const auto mask = capacity - 1;
    for (size_t distance = 0; distance < capacity; ++distance) {
        const auto slot = (hash + distance) & mask;
        const auto stored = read<uint64_t>(keys + hashOffset + slot * sizeof(uint64_t));
        if (stored == hash) {
            if (read<uint32_t>(keys + slot * sizeof(uint32_t)) == actor)
                return true;
        } else if (!stored || ((slot - stored) & mask) < distance) {
            break;
        }
    }
    return false;
}
}

namespace {
// Only the primary standalone simulation and its Lua callbacks own these records.
// Odin stores actors in parallel arrays. A population fold swaps the last row into
// the vacated slot, so an index is never an identity, even within one frame.
struct ControlledZombie {
    XY position;
    XY facing;
    unsigned int walking;
    ZombieMode beforeFold = ZombieMode::Unknown;
    SurvivorMotion motion{};
};
std::unordered_map<uint32_t, ControlledZombie> controlledZombies;
std::unordered_set<uint32_t> retiredZombies;

template<class T>
T* writableZombieField(const unsigned char* rows, size_t offset, int64_t row) noexcept
{
    const auto values = read<Slice<T>>(rows + offset);
    if (row < 0 || !values.valid(row + 1) || !readable(values.data + row, sizeof(T), true))
        return nullptr;
    return const_cast<T*>(values.data + row);
}

void clearZombieTarget(NativeZombieMind& mind) noexcept
{
    mind.goal = ZombieGoal::None;
    mind.aimValid = mind.target = mind.spotted = mind.alerted = mind.attack = 0;
    mind.lastSeen[0] = mind.lastSeen[1] = mind.lastSeen[2] = -1;
}

bool moveZombieRow(const unsigned char* image, const unsigned char* rows, void* context,
    int64_t row, XY where) noexcept
{
    auto* pos = writableZombieField<XY>(rows, 0, row);
    auto* next = writableZombieField<XY>(rows, 0x190, row);
    if (!pos || !next)
        return false;
    const bool moved = pos->x != where.x || pos->y != where.y;
    *pos = *next = where;
    if (moved) {
        using Moved = void (*)(const void*, int64_t, void*);
        reinterpret_cast<Moved>(image + familyZombieGridMoved.current())(rows, row, context);
    }
    return true;
}
}

void resetWorkshopZombies() noexcept
{
    controlledZombies.clear();
    retiredZombies.clear();
}

bool workshopZombieControlled(uint32_t id) noexcept { return controlledZombies.count(id) != 0; }

void updateSurvivorMotion(lua_State* state, float seconds)
{
    for (auto& [id, actor] : controlledZombies) {
        peekObjectModData(state, "zombie:" + std::to_string(id));
        bool human = false;
        if (lua_istable(state, -1)) {
            for (const char* marker : {"ProjectALifeOwned", "WorkshopHumanSurvivor"}) {
                lua_pushstring(state, marker);
                lua_rawget(state, -2);
                human = lua_isboolean(state, -1) && lua_toboolean(state, -1);
                lua_pop(state, 1);
                if (human) break;
            }
        }
        lua_pop(state, 1);
        if (!human) {
            actor.motion = {};
            continue;
        }
        actor.motion.enabled = true;
        actor.motion.advance(actor.position.x, actor.position.y, seconds);
    }
}

// The native pose sampler receives the address of the render row. Resolve its
// current owner every draw, since population folds compact these parallel arrays.
const SurvivorMotion* survivorMotionForPose(const void* pose) noexcept
{
    if (controlledZombies.empty())
        return nullptr;
    static const auto* rows = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) +
        familyPrimaryZombies.current();
    constexpr uintptr_t poseBytes = 0x18;
    const auto poses = read<Slice<unsigned char>>(rows + 0x2d0);
    const auto offset = reinterpret_cast<uintptr_t>(pose) - reinterpret_cast<uintptr_t>(poses.data);
    if (!poses.data || poses.size <= 0 || offset % poseBytes || offset / poseBytes >= static_cast<uint64_t>(poses.size))
        return nullptr;
    const auto row = static_cast<int64_t>(offset / poseBytes);
    const auto ids = read<Slice<uint32_t>>(rows + zombieIdsOffset);
    const auto modes = read<Slice<ZombieMode>>(rows + ef4ZombieStateOffset);
    if (!ids.data || !modes.data || row >= ids.size || row >= modes.size)
        return nullptr;
    const auto mode = modes.data[row];
    if (mode != ZombieMode::Idle && mode != ZombieMode::Walk && mode != ZombieMode::Toward &&
        mode != ZombieMode::Path && mode != ZombieMode::Turn)
        return nullptr;
    const auto found = controlledZombies.find(ids.data[row]);
    if (found == controlledZombies.end() || !found->second.motion.enabled)
        return nullptr;
    return &found->second.motion;
}
bool workshopZombieRetired(uint32_t id) noexcept { return retiredZombies.count(id) != 0; }
void clearWorkshopRetirements() noexcept { retiredZombies.clear(); }

extern "C" __declspec(dllexport) void PzreWorkshopPopulationFold(void* collection, const void* players,
    void* world, uint8_t local, void* context) noexcept
{
    if (b1Layout() || c7Layout()) return; // This export is not installed on 1b6561cfb or c7d4c2dc2.
    using Fold = void (*)(void*, const void*, void*, uint8_t, void*);
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    static const auto original = reinterpret_cast<Fold>(image + FamilyRva{0x4fcb70, 0x622630, 0x68b250, 0x0, 0x0}.current());
    if (!local || collection != image + familyPrimaryZombies.current() || controlledZombies.empty() ||
        networkRole() != NetworkRole::Standalone) {
        original(collection, players, world, local, context);
        return;
    }
    // population_fold discards individual IDs beyond 60 tiles. Its synchronous
    // busy-state check must skip script-owned actors until their owner parks them.
    // No AI, clip transitions or Lua callbacks run inside this pass. Other rows
    // can swap places, so both passes resolve the mode by ID, never by old row.
    const auto* rows = static_cast<const unsigned char*>(collection);
    const auto mark = [rows](bool entering) {
        const auto ids = read<Slice<uint32_t>>(rows + zombieIdsOffset);
        const auto modes = read<Slice<ZombieMode>>(rows + ef4ZombieStateOffset);
        if (!ids.valid(ids.size) || !modes.valid(ids.size) ||
            !readable(modes.data, static_cast<size_t>(ids.size) * sizeof(ZombieMode), true))
            return;
        for (int64_t i = 0; i < ids.size; ++i) {
            const auto entry = controlledZombies.find(ids.data[i]);
            if (entry == controlledZombies.end())
                continue;
            auto& state = const_cast<ZombieMode&>(modes.data[i]);
            auto& saved = entry->second.beforeFold;
            if (entering) {
                saved = state;
                state = ZombieMode::Stagger;
            } else if (saved != ZombieMode::Unknown) {
                state = saved;
                saved = ZombieMode::Unknown;
            }
        }
    };
    mark(true);
    original(collection, players, world, local, context);
    mark(false);
}

void finishWorkshopZombieStep(const unsigned char* image, void* collection, void* context) noexcept
{
    if (collection != image + familyPrimaryZombies.current() || !context || controlledZombies.empty() ||
        networkRole() != NetworkRole::Standalone)
        return;
    auto* rows = static_cast<const unsigned char*>(collection);
    const auto ids = read<Slice<uint32_t>>(rows + zombieIdsOffset);
    if (!ids.valid(ids.size))
        return;
    for (int64_t row = 0; row < ids.size; ++row) {
        const auto found = controlledZombies.find(ids.data[row]);
        if (found == controlledZombies.end())
            continue;
        auto* mind = writableZombieField<NativeZombieMind>(rows, ef4ZombieMindOffset, row);
        auto* cold = writableZombieField<BridgeZombieMindCold>(rows, zombieColdOffset, row);
        auto* mode = writableZombieField<ZombieMode>(rows, ef4ZombieStateOffset, row);
        auto* facing = writableZombieField<XY>(rows, zombieFacingOffset, row);
        if (!mind || !cold || !mode || !facing)
            continue;
        if (cold->data[bridgeZombieDeadOffset]) {
            controlledZombies.erase(found);
            continue;
        }
        // Keep native damage, falling, hit reactions and get-up transitions. Discard
        // the zombie AI's pursuit and displacement once the row workers have joined.
        clearZombieTarget(*mind);
        auto& actor = found->second;
        if (*mode == ZombieMode::Stagger || *mode == ZombieMode::Ground || *mode == ZombieMode::GetUp ||
            *mode == ZombieMode::Fall || *mode == ZombieMode::Falling || *mode == ZombieMode::Climb) {
            if (const auto* pos = writableZombieField<XY>(rows, 0, row))
                actor.position = *pos;
            continue;
        }
        moveZombieRow(image, rows, context, row, actor.position);
        *facing = actor.facing;
        const auto desired = actor.walking ? ZombieMode::Walk : ZombieMode::Idle;
        if (actor.walking)
            --actor.walking;
        if (*mode != desired) {
            using Transition = void (*)(void*, int64_t, ZombieMode, void*);
            reinterpret_cast<Transition>(image + familyZombieSetState.current())(collection, row, desired, context);
        }
    }
}

bool editWorkshopZombie(const unsigned char* image, void* context, ZombieState& actor, ZombieEdit edit,
    float value, float second) noexcept
{
    if (!eightELayout() || !image || !context || networkRole() != NetworkRole::Standalone ||
        actor.collection != image + familyPrimaryZombies.current() || !std::isfinite(value))
        return false;
    const auto* rows = static_cast<const unsigned char*>(actor.collection);
    const auto row = actor.row;
    const auto ids = read<Slice<uint32_t>>(rows + zombieIdsOffset);
    if (row < 0 || !ids.valid(row + 1) || ids.data[row] != actor.id || actor.dead)
        return false;
    auto* cold = writableZombieField<BridgeZombieMindCold>(rows, zombieColdOffset, row);
    if (!cold || cold->data[bridgeZombieDeadOffset])
        return false;
    const auto control = controlledZombies.find(actor.id);
    switch (edit) {
    case ZombieEdit::X:
    case ZombieEdit::Y: {
        if (value < 0 || value >= worldLastTile() + 1)
            return false;
        const XY next{edit == ZombieEdit::X ? value : actor.x, edit == ZombieEdit::Y ? value : actor.y};
        if (!moveZombieRow(image, rows, context, row, next))
            return false;
        if (control != controlledZombies.end() && (next.x != actor.x || next.y != actor.y)) {
            control->second.position = next;
            control->second.walking = 6;
        }
        actor.x = next.x;
        actor.y = next.y;
        return true;
    }
    case ZombieEdit::Z: {
        auto* level = writableZombieField<float>(rows, zombieLevelsOffset, row);
        if (!level || value < -32 || value >= 32)
            return false;
        actor.z = *level = value;
        return true;
    }
    case ZombieEdit::Facing: {
        const float length = std::hypot(value, second);
        auto* direction = writableZombieField<XY>(rows, zombieFacingOffset, row);
        if (!direction || !std::isfinite(length) || length <= 0)
            return false;
        *direction = {value / length, second / length};
        actor.facingX = direction->x;
        actor.facingY = direction->y;
        if (control != controlledZombies.end())
            control->second.facing = *direction;
        return true;
    }
    case ZombieEdit::Female: {
        auto* female = writableZombieField<uint8_t>(rows, 0x1e0, row);
        if (!female)
            return false;
        actor.female = value != 0;
        *female = static_cast<uint8_t>(actor.female);
        return true;
    }
    case ZombieEdit::Health:
        actor.health = std::max(0.f, value);
        if (actor.health == 0.f) {
            using Kill = void (*)(const void*, int64_t, void*);
            reinterpret_cast<Kill>(image + FamilyRva{0x1d3310, 0x2a2c20, 0x311720, 0x6469f0, 0x717130}.current())(rows, row, context);
            actor.dead = true;
            actor.mode = ZombieMode::Fall;
            controlledZombies.erase(actor.id);
            return true;
        }
        std::memcpy(cold->data + 0x124, &actor.health, sizeof actor.health);
        return true;
    case ZombieEdit::Remove: {
        using Remove = void (*)(const void*, int64_t, void*);
        reinterpret_cast<Remove>(image + familyZombieRemove.current())(rows, row, context);
        if (read<Slice<uint32_t>>(rows + zombieIdsOffset).size != ids.size - 1)
            return false;
        controlledZombies.erase(actor.id);
        retiredZombies.insert(actor.id);
        return true;
    }
    case ZombieEdit::Useless:
        if (value == 0) {
            controlledZombies.erase(actor.id);
            return true;
        }
        controlledZombies.try_emplace(actor.id, ControlledZombie{{actor.x, actor.y}, {actor.facingX, actor.facingY}, 0});
        [[fallthrough]];
    case ZombieEdit::ClearTarget:
        if (auto* mind = writableZombieField<NativeZombieMind>(rows, ef4ZombieMindOffset, row)) {
            clearZombieTarget(*mind);
            actor.targetsLocalPlayer = actor.targetLocationKnown = false;
            return true;
        }
        return false;
    }
    return false;
}

namespace {
std::optional<uint32_t> createDirectedZombie(const unsigned char* image, void* context, float x, float y,
    float z, float facingX, float facingY) noexcept
{
    const auto* collection = image && eightELayout() ? image + familyPrimaryZombies.current() : fiveAcZombieCollection(image);
    if (!collection || !context || networkRole() != NetworkRole::Standalone ||
        !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(facingX) ||
        !std::isfinite(facingY) || x < 0 || y < 0 || x >= worldLastTile() + 1 || y >= worldLastTile() + 1 ||
        z < -32 || z >= 32 || std::floor(z) != z)
        return std::nullopt;
    const auto tile = townTileSurface(image, static_cast<int>(x), static_cast<int>(y), static_cast<int>(z), context);
    if (!tile || !tile->floor || tile->solid || tile->water)
        return std::nullopt;
    const auto before = read<Slice<uint32_t>>(collection + zombieIdsOffset);
    if (before.size < 0 || before.size >= maxRows || (before.size && !before.valid(before.size)))
        return std::nullopt;
    const float length = std::hypot(facingX, facingY);
    if (!std::isfinite(length) || length == 0.f)
        return std::nullopt;

    // The population materializer uses this directed constructor before applying its saved actor state.
    const auto facing = packXY(facingX / length, facingY / length);
    if (eightELayout()) {
        using Append = void (*)(const void*, uint64_t, float, uint64_t, bool, void*);
        reinterpret_cast<Append>(image + familyZombieAppend.current())(collection, packXY(x, y), z, facing, false, context);
    } else {
        using Create = void (*)(const void*, uint64_t, float, uint64_t, void*);
        reinterpret_cast<Create>(image + fiveAcCreateDirectedZombie)(collection, packXY(x, y), z, facing, context);
    }
    const auto after = read<Slice<uint32_t>>(collection + zombieIdsOffset);
    if (after.size != before.size + 1 || !after.valid(after.size))
        return std::nullopt;
    return after.data[before.size];
}
}

std::optional<uint32_t> createWorkshopZombie(const unsigned char* image, void* context, float x, float y,
    float z, float facingX, float facingY) noexcept
{
    return eightELayout() ? createDirectedZombie(image, context, x, y, z, facingX, facingY) : std::nullopt;
}

std::optional<uint32_t> createFiveAcZombie(const unsigned char* image, void* context, float x, float y,
    float z, float facingX, float facingY) noexcept
{
    return fiveAcLayout() ? createDirectedZombie(image, context, x, y, z, facingX, facingY) : std::nullopt;
}

bool removeFiveAcZombie(const unsigned char* image, void* context, uint32_t id) noexcept
{
    const auto* collection = fiveAcZombieCollection(image);
    const auto row = fiveAcZombieRow(collection, id);
    if (!context || !row || networkRole() != NetworkRole::Standalone)
        return false;

    // The native fold path uses the same row erase to retire an actor without recording a death.
    const auto count = read<Slice<uint32_t>>(collection + zombieIdsOffset).size;
    using Erase = void (*)(const void*, int64_t, void*);
    const auto erase = reinterpret_cast<Erase>(image + fiveAcEraseZombieRow);
    erase(collection, *row, context);
    return read<Slice<uint32_t>>(collection + zombieIdsOffset).size == count - 1;
}

bool hasFiveAcZombie(const unsigned char* image, uint32_t id) noexcept
{
    return findFiveAcZombieRow(image, id).has_value();
}

bool faceFiveAcZombie(const unsigned char* image, uint32_t id, float x, float y) noexcept
{
    const auto row = findFiveAcZombieRow(image, id);
    const float length = std::hypot(x, y);
    if (!row || !readable(row->collection, zombieColdOffset + sizeof(Slice<BridgeZombieMindCold>)) ||
        !std::isfinite(length) || length <= 0.f)
        return false;
    const auto directions = read<Slice<XY>>(row->collection + zombieFacingOffset);
    const auto cold = read<Slice<BridgeZombieMindCold>>(row->collection + zombieColdOffset);
    if (!directions.valid(row->index + 1) || !cold.valid(row->index + 1) ||
        cold.data[row->index].data[bridgeZombieDeadOffset] || !readable(directions.data + row->index, sizeof(XY), true))
        return false;
    const_cast<XY&>(directions.data[row->index]) = {x / length, y / length};
    return true;
}

bool changeFiveAcZombieFall(const unsigned char* image, void* context, uint32_t id, bool orientationOnly,
    bool enabled) noexcept
{
    const auto row = findFiveAcZombieRow(image, id);
    if (!row || !context || !readable(row->collection, zombieColdOffset + sizeof(Slice<BridgeZombieMindCold>)))
        return false;
    const auto cold = read<Slice<BridgeZombieMindCold>>(row->collection + zombieColdOffset);
    const auto modes = read<Slice<ZombieMode>>(row->collection + ef4ZombieStateOffset);
    if (!cold.valid(row->index + 1) || !modes.valid(row->index + 1) ||
        !readable(cold.data + row->index, sizeof(BridgeZombieMindCold), true))
        return false;
    auto* record = const_cast<unsigned char*>(cold.data[row->index].data);
    if (record[bridgeZombieDeadOffset] || record[0x14d])
        return false;

    const auto mode = modes.data[row->index];
    const bool onGround = mode == ZombieMode::Ground || mode == ZombieMode::GetUp;
    auto* collection = const_cast<unsigned char*>(row->collection);
    constexpr size_t front = 0xf8;
    constexpr size_t tripped = 0xf9;
    if (orientationOnly) {
        if ((record[front] != 0) == enabled)
            return true;
        record[front] = static_cast<unsigned char>(enabled);
        if (mode != ZombieMode::Fall)
            return true;
    } else if (!enabled) {
        if (mode == ZombieMode::Fall || mode == ZombieMode::Ground) {
            using Transition = void (*)(unsigned char*, int64_t, uint8_t, void*);
            reinterpret_cast<Transition>(image + fiveAcSetZombieState)(collection, row->index,
                static_cast<uint8_t>(ZombieMode::GetUp), context);
        }
        return true;
    } else if (mode == ZombieMode::Fall || onGround) {
        return true;
    }

    // The native trip enters Fall with Run_Stumble and both orientation flags set.
    constexpr uint8_t stumble = 0x43;
    constexpr uint8_t fallBackward = 0x25;
    constexpr float fallRate = 0.8f;
    record[tripped] = record[front];
    using Fall = void (*)(unsigned char*, int64_t, uint8_t, float, void*);
    reinterpret_cast<Fall>(image + fiveAcBeginZombieFall)(collection, row->index,
        record[front] ? stumble : fallBackward, fallRate, context);
    return modes.data[row->index] == ZombieMode::Fall;
}

bool positionFiveAcZombie(const unsigned char* image, uint32_t id, float x, float y, float z) noexcept
{
    const auto* collection = fiveAcZombieCollection(image);
    const auto row = fiveAcZombieRow(collection, id);
    if (!row || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
        return false;
    const auto positions = read<Slice<XY>>(collection);
    const auto levels = read<Slice<float>>(collection + zombieLevelsOffset);
    if (!positions.valid(*row + 1) || !levels.valid(*row + 1))
        return false;
    const auto previous = positions.data[*row];
    // A materialized actor already belongs to the destination tile. Keep its native membership intact.
    if (std::floor(previous.x) != std::floor(x) || std::floor(previous.y) != std::floor(y) || levels.data[*row] != z)
        return false;
    const_cast<XY&>(positions.data[*row]) = {x, y};
    return true;
}

bool setFiveAcZombieHealth(const unsigned char* image, uint32_t id, float health) noexcept
{
    const auto* collection = fiveAcZombieCollection(image);
    const auto row = fiveAcZombieRow(collection, id);
    if (!row || !std::isfinite(health) || health <= 0.f)
        return false;
    const auto cold = read<Slice<BridgeZombieMindCold>>(collection + zombieColdOffset);
    if (!cold.valid(*row + 1) || cold.data[*row].data[bridgeZombieDeadOffset] != 0)
        return false;
    auto* record = const_cast<unsigned char*>(cold.data[*row].data);
    std::memcpy(record + 0x124, &health, sizeof health);
    return true;
}

bool setFiveAcZombieOutfit(const unsigned char* image, uint32_t id, uint32_t outfit, uint32_t seed,
    bool initialized) noexcept
{
    constexpr size_t femaleOffset = 0x1e0;
    const auto* collection = fiveAcZombieCollection(image);
    const auto row = fiveAcZombieRow(collection, id);
    if (!row || !readable(collection + femaleOffset, sizeof(Slice<uint8_t>)))
        return false;
    const auto cold = read<Slice<BridgeZombieMindCold>>(collection + zombieColdOffset);
    const auto female = read<Slice<uint8_t>>(collection + femaleOffset);
    if (!cold.valid(*row + 1) || !female.valid(*row + 1) || cold.data[*row].data[bridgeZombieDeadOffset] != 0)
        return false;

    const auto variant = outfit & 0xffffu;
    if ((outfit == 0 && initialized) || (outfit != 0 && variant != seed % 500 + 1))
        return false;
    auto* record = const_cast<unsigned char*>(cold.data[*row].data);
    if (outfit != 0) {
        const auto ordinal = static_cast<int16_t>((outfit >> 16) & 0x7fffu);
        const_cast<uint8_t&>(female.data[*row]) = (outfit & 0x80000000u) ? 1 : 0;
        std::memcpy(record + 0x12e, &ordinal, sizeof ordinal);
    }
    std::memcpy(record + 0x134, &seed, sizeof seed);
    record[0x13c] = initialized ? 1 : 0;
    return true;
}

bool deb8ZombieHasPlayerOrigin(const unsigned char* image, uint32_t id) noexcept
{
    if (eightELayout())
        return deb8BodyRecord(image, FamilyRva{0x2c19b38, 0x29383c8, 0xf02068, 0x2be2398, 0x2c5de68}.current(), 0x480, id);
    const uintptr_t map = f95Layout() ? 0xe66168 : fiveAcLayout() ? 0xc00018 : 0x2912c68;
    return (bridgeLayout() || f95Layout()) && deb8BodyRecord(image, map, 0x480, id);
}

bool deb8ZombieHasWornItems(const unsigned char* image, uint32_t id) noexcept
{
    if (eightELayout())
        return deb8BodyRecord(image, FamilyRva{0x2c19730, 0x2937fc0, 0xf01c60, 0x2be1f90, 0x2c5da60}.current(), 0x40, id);
    const uintptr_t map = f95Layout() ? 0xe65d60 : fiveAcLayout() ? 0xbffc10 : 0x2912860;
    return (bridgeLayout() || f95Layout()) && deb8BodyRecord(image, map, 0x40, id);
}

bool deb8ZombieOnFloor(const unsigned char* image, void* context, const ZombieState& zombie) noexcept
{
    if ((!bridgeLayout() && !f95Layout() && !eightELayout()) || !image || !context || !zombie.collection || zombie.row < 0)
        return false;
    const auto* collection = static_cast<const unsigned char*>(zombie.collection);
    if (!readable(collection + zombieIdsOffset, sizeof(Slice<uint32_t>)))
        return false;
    const auto ids = read<Slice<uint32_t>>(collection + zombieIdsOffset);
    if (!ids.valid(zombie.row + 1) || ids.data[zombie.row] != zombie.id)
        return false;
    using OnFloor = uint8_t (*)(const void*, int64_t, void*);
    const uintptr_t address = eightELayout() ? FamilyRva{0x1cfc20, 0x29f530, 0x30e030, 0x643300, 0x713a50}.current() : f95Layout() ? 0x5540e0 : fiveAcLayout() ? 0x3452d0 : 0xee3b0;
    return reinterpret_cast<OnFloor>(image + address)(collection, zombie.row, context) != 0;
}

bool setDeb8ZombiePosture(const unsigned char* image, void* context, ZombieState& zombie,
    std::optional<bool> crawling, std::optional<bool> canWalk) noexcept
{
    constexpr size_t mindStride = 0x7c, coldStride = 0x168;
    if (!image || !context || !zombie.collection || zombie.row < 0 || zombie.dead || zombie.fakeDead)
        return false;
    const auto* collection = static_cast<const unsigned char*>(zombie.collection);
    if (!readable(collection, zombieColdOffset + sizeof(Slice<unsigned char>)))
        return false;
    const auto ids = read<Slice<uint32_t>>(collection + zombieIdsOffset);
    const auto minds = read<Slice<unsigned char>>(collection + ef4ZombieMindOffset);
    const auto cold = read<Slice<unsigned char>>(collection + zombieColdOffset);
    const auto row = zombie.row;
    if (!ids.valid(row + 1) || ids.data[row] != zombie.id || !minds.data || row >= minds.size ||
        !cold.data || row >= cold.size)
        return false;
    auto* mind = const_cast<unsigned char*>(minds.data) + row * mindStride;
    auto* body = const_cast<unsigned char*>(cold.data) + row * coldStride;
    if (!readable(mind, mindStride, true) || !readable(body, coldStride, true))
        return false;

    if (canWalk.has_value()) {
        zombie.willCrawl = !*canWalk;
        body[0x14c] = static_cast<unsigned char>(zombie.willCrawl);
        if (!*canWalk)
            crawling = true;
    }
    if (!crawling.has_value() || *crawling == zombie.crawling)
        return true;
    if (zombie.mode == ZombieMode::Climb || zombie.mode == ZombieMode::Falling || zombie.mode == ZombieMode::Fall ||
        zombie.mode == ZombieMode::GetDown || zombie.mode == ZombieMode::GetUp)
        return true;

    // The native crawl transitions change the hot crawler flag, clear the path field and reenter Idle.
    mind[0x75] = static_cast<unsigned char>(*crawling);
    body[0x14f] = 0; // This is a regular crawl, rather than the temporary crawl beneath a vehicle.
    const int16_t noPathField = -1;
    std::memcpy(mind + 0x20, &noPathField, sizeof noPathField);
    using SetState = void (*)(void*, int64_t, uint8_t, void*);
    const uintptr_t address = eightELayout() ? familyZombieSetState.current() : f95Layout() ? 0x55a780 : 0xf4a50;
    reinterpret_cast<SetState>(image + address)(const_cast<unsigned char*>(collection), row,
        static_cast<uint8_t>(ZombieMode::Idle), context);
    zombie.crawling = mind[0x75] != 0;
    zombie.mode = ZombieMode::Idle;
    return true;
}

std::optional<PlayerState> de755Player(const unsigned char* image, void* context) noexcept
{
    if (!image)
        return std::nullopt;
    const auto& frame = playerFrameAddresses();
    const auto xy = read<XY>(image + frame.playerXY);
    const float z = read<float>(image + frame.playerZ);
    if (!std::isfinite(xy.x) || !std::isfinite(xy.y) || !std::isfinite(z))
        return std::nullopt;
    constexpr float unitsPerTile = 16.f;
    PlayerState player{xy.x / unitsPerTile, xy.y / unitsPerTile, z, image[frame.playerDead] != 0,
        readClock(image, context, frame), 0, 0};
    if (ef4Layout() || f95Layout()) {
        const auto* body = image + (f95Layout() ? f95PlayerRva : ef4PlayerRva);
        player.animationState = body[ef4PlayerStateOffset];
        player.actionCount = countEf4TimedActions(body);
        // The fixed-step speed controller observes this flag for the native awake transition.
        player.asleep = body[ef4PlayerAsleepOffset] != 0;
        player.actorStatus = readEf4ActorStatus(body);
        player.ghost = nativePlayerGhost(body);
    }
    else if (bridgeLayout() || eightELayout()) {
        const auto* body = image + (eightELayout() ? familyPlayerRva.current() : fiveAcLayout() ? fiveAcPlayerRva : deb8PlayerRva);
        player.animationState = body[deb8PlayerStateOffset];
        player.actionCount = countNativeTimedActions<8>(body);
        player.asleep = body[deb8PlayerAsleepOffset] != 0;
        player.actorStatus = readNativeActorStatus<8>(body);
        player.ghost = nativePlayerGhost(body);
    }
    return player;
}

namespace {
std::optional<VehicleSeat> readPassengerSeat(const unsigned char* vehicle) noexcept
{
    constexpr uint8_t seated = 2;
    const auto id = read<uint32_t>(vehicle);
    const auto seat = read<int8_t>(vehicle + 4);
    if (id == 0 || seat < 0 || seat >= 8 || read<uint8_t>(vehicle + 5) != seated)
        return std::nullopt;
    return VehicleSeat{id, seat};
}
}

std::optional<VehicleSeat> nativePlayerVehicle(const unsigned char* image) noexcept
{
    if (!image || (!ef4Layout() && !bridgeLayout() && !eightELayout()))
        return std::nullopt;
    // Player.vehicle, Player.seat and Player.vehicle_act in the reflected records.
    if (eightELayout())
        return readPassengerSeat(image + familyPlayerRva.current() + bridgePlayerVehicle);
    const uintptr_t vehicle = bridgeLayout() ? (fiveAcLayout() ? fiveAcPlayerRva : deb8PlayerRva) + bridgePlayerVehicle :
        ef4PlayerRva + 0xa648;
    return readPassengerSeat(image + vehicle);
}

NetworkRole de755NetworkRole(const unsigned char* image) noexcept
{
    constexpr uintptr_t deb8NetworkRole = 0x2932db0;
    constexpr uintptr_t fiveAcNetworkRole = 0xc20cc8;
    constexpr uintptr_t f95NetworkRole = 0xe862b8;
    if (fiveAcLayout())
        return static_cast<NetworkRole>(image[fiveAcNetworkRole]);
    if (f95Layout())
        return static_cast<NetworkRole>(image[f95NetworkRole]);
    if (eightELayout())
        return static_cast<NetworkRole>(image[FamilyRva{0x2c3a7f8, 0x29590b8, 0xf22d58, 0x2c03188, 0x2c7eeb0}.current()]);
    return static_cast<NetworkRole>(image[deb8Layout() ? deb8NetworkRole : addresses().networkRole]);
}

std::optional<bool> de755TileFloor(const unsigned char* image, int x, int y, int z, void* context) noexcept
{
    const auto tile = findTownTile(image, x, y, z, context);
    if (!tile)
        return std::nullopt;
    return (tile->flags & (1u << 13)) != 0;
}

bool townGridSquareExists(const unsigned char* image, int x, int y, int z, void* context) noexcept
{
    return findTownTile(image, x, y, z, context, true).has_value();
}

bool townTileHasStairs(const unsigned char* image, int x, int y, int z, void* context) noexcept
{
    const auto tile = townTileSurface(image, x, y, z, context);
    return tile && tile->stair != 0;
}

std::optional<TownTileSurface> townTileSurface(const unsigned char* image, int x, int y, int z, void* context) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return std::nullopt;
    const auto tile = findTownTile(image, x, y, z, context);
    if (!tile)
        return std::nullopt;
    const auto flags = tile->flags;
    const uint8_t stair = tile->collision[1];
    // The pinned fluid inspector and water query read these flags from the decoded square.
    const bool hasSurfaceFlags = fiveAcLayout() || eightELayout();
    const bool exterior = hasSurfaceFlags && tile->room == -1 && (tile->collision[0] & 0x10) != 0;
    const bool water = hasSurfaceFlags && (tile->collision[6] & 1) != 0;
    return TownTileSurface{(flags & (1u << 13)) != 0, (flags & 4) != 0, (flags & 0x501) != 0,
        (flags & 0xa02) != 0, stair >= 1 && stair <= 6 ? stair : uint8_t{0}, exterior, water};
}

bool townBlockedBetween(const unsigned char* image, void* context, int x, int y, int toX, int toY, int z) noexcept
{
    if ((!ef4Layout() && !bridgeLayout() && !f95Layout() && !eightELayout()) || !image || !context)
        return true;
    // 8e26fe268: pz_collide.odin's collide_step_refused(ax, ay, bx, by, z, doors_open), matched to the source
    // build by code and an identical prologue.
    const uintptr_t blockedBetween = eightELayout() ? FamilyRva{0x77f480, 0x544f00, 0x4fc850, 0x4eec60, 0x4c0540}.current() : f95Layout() ? 0xe9b60 :
        fiveAcLayout() ? 0x448840 : deb8Layout() ? 0x34d730 : 0x74c3c0;
    // The walking check uses zero so doors participate in collision.
    using Blocked = bool (*)(int64_t, int64_t, int64_t, int64_t, int64_t, uint8_t, void*);
    return reinterpret_cast<Blocked>(image + blockedBetween)(x, y, toX, toY, z, 0, context);
}

float townTileApparentZ(const unsigned char* image, int x, int y, int z, float localX, float localY,
    void* context) noexcept
{
    const uintptr_t apparentZ = fiveAcLayout() ? 0x667870 : deb8Layout() ? 0x94e00 : 0x1a0c80;
    const auto tile = townTileSurface(image, x, y, z, context);
    if (!tile || tile->stair == 0)
        return static_cast<float>(z);

    if (eightELayout()) {
        // stair_height in pz_town.odin uses the same three segments for north and west stairs.
        constexpr float endpoints[][2] = {{0.01f, 0.3333f + 0.1f}, {0.3333f + 0.1f, 0.6666f + 0.1f},
            {0.6666f + 0.1f, 1.f}};
        const auto& segment = endpoints[(tile->stair - 1) % 3];
        const float fraction = 1.f - std::clamp(tile->stair <= 3 ? localY : localX, 0.f, 1.f);
        return static_cast<float>(z) + segment[0] + (segment[1] - segment[0]) * fraction;
    }

    // Use the same height function as the fork's character support update.
    using StairHeight = float (*)(int64_t, uint8_t, float, float, void*);
    return reinterpret_cast<StairHeight>(image + apparentZ)(z, tile->stair, localX, localY, context);
}

bool de755TownChunkLoaded(const unsigned char* image, int chunkX, int chunkY, void* context) noexcept
{
    if (eightELayout()) {
        if (!image || !context)
            return false;
        using ChunkLoaded = bool (*)(int64_t, int64_t, void*);
        const auto query = reinterpret_cast<ChunkLoaded>(image + familyChunkLoaded.current());
        return query(static_cast<int64_t>(chunkX) * 8, static_cast<int64_t>(chunkY) * 8, context);
    }
    return findTownChunk(image, chunkX, chunkY, context) != nullptr;
}

std::optional<TownChunkGeometry> townChunkGeometry(const unsigned char* image, int chunkX, int chunkY,
    void* context) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !eightELayout())
        return std::nullopt;
    const auto* chunk = findTownChunk(image, chunkX, chunkY, context);
    if (!chunk)
        return std::nullopt;

    // The town and collision readers use the packed sprite buffer and the loaded collision slab.
    const auto* collision = read<const unsigned char*>(chunk + 0x80);
    if (!readable(collision, 0x18))
        return std::nullopt;
    const auto first = read<int64_t>(collision);
    const auto count = read<int64_t>(collision + 0x10);
    if (first < 0 || first >= 64 || count <= 0 || count > 64 - first)
        return std::nullopt;

    uint64_t stamp = read<uint64_t>(chunk + 0x18);
    stamp ^= read<uint64_t>(chunk + 0x10) * 0x9e3779b97f4a7c15ull;
    stamp ^= read<uint64_t>(collision + 0x08) * 0xbf58476d1ce4e5b9ull;
    stamp ^= stamp >> 31;
    return TownChunkGeometry{static_cast<int>(first - 32), static_cast<int>(first + count - 33), stamp};
}

std::optional<uint8_t> de755TownContainerSlot(const unsigned char* image, int x, int y, int z,
    uint32_t sprite, uint32_t occurrence, void* context) noexcept
{
    const auto* chunk = findTownChunk(image, x / 8, y / 8, context);
    if (!chunk)
        return std::nullopt;
    const auto containers = read<Slice<TownContainerRecord>>(chunk + 0x98);
    if (!containers.valid(containers.size))
        return std::nullopt;
    for (int64_t i = 0; i < containers.size; ++i) {
        const auto& row = containers.data[i];
        if (row.x == x && row.y == y && row.z == z && row.sprite == sprite) {
            if (occurrence == 0)
                return row.slot;
            --occurrence;
        }
    }
    return std::nullopt;
}

void readDe755TileSprites(const unsigned char* image, int x, int y, int z, void* context,
    std::vector<uint32_t>& sprites)
{
    sprites.clear();
    const auto allocator = frameAllocator(context);
    if (!image || !allocator)
        return;
    using FindStack = uint8_t (*)(int64_t, int64_t, int64_t, DynamicArray<int64_t>*, void*);
    const auto find = reinterpret_cast<FindStack>(image + tileAddresses().stack);
    DynamicArray<int64_t> stack{{nullptr, 0}, 0, *allocator};
    find(x, y, z, &stack, context);
    if (!stack.values.valid(stack.values.size))
        return;
    sprites.reserve(static_cast<size_t>(stack.values.size));
    for (int64_t i = 0; i < stack.values.size; ++i) {
        const auto id = stack.values.data[i];
        if (id >= 0 && id <= UINT32_MAX)
            sprites.push_back(static_cast<uint32_t>(id));
    }
}

std::string_view de755SpriteName(const unsigned char* image, uint32_t id) noexcept
{
    if (!image)
        return {};
    const auto names = read<Slice<Slice<char>>>(image + tileAddresses().spriteNames);
    if (!names.valid(static_cast<int64_t>(id) + 1))
        return {};
    const auto name = names.data[id];
    if (!name.valid(name.size))
        return {};
    return {name.data, static_cast<size_t>(name.size)};
}

size_t townSpriteNameCount(const unsigned char* image) noexcept
{
    if (!image)
        return 0;
    const auto names = read<Slice<Slice<char>>>(image + tileAddresses().spriteNames);
    return names.size <= 65535 && names.valid(names.size) ? static_cast<size_t>(names.size) : 0;
}

int32_t TileBuildingCache::lookup(const unsigned char* image, int x, int y, int z, void* context) noexcept
{
    const auto tile = findTownTile(image, x, y, z, context);
    if (!tile || tile->room < 0) return -1;
    auto& entry = entries[static_cast<size_t>(tile->room) % entries.size()];
    if (entry.room != tile->room) {
        const auto* room = roomDefinition(image, tile->room);
        if (!room) return -1;
        entry = {tile->room, room->building};
    }
    return entry.building;
}

std::optional<int32_t> de755TileRoom(const unsigned char* image, int x, int y, int z, void* context) noexcept
{
    const auto tile = findTownTile(image, x, y, z, context);
    if (!tile || !roomDefinition(image, tile->room))
        return std::nullopt;
    return tile->room;
}

std::optional<TownRoom> de755Room(const unsigned char* image, int32_t id) noexcept
{
    const auto* room = roomDefinition(image, id);
    if (!room)
        return std::nullopt;
    std::string_view name;
    if (room->name.valid(room->name.size))
        name = {room->name.data, static_cast<size_t>(room->name.size)};
    const size_t count = eightELayout() && room->rects.valid(room->rects.size) ?
        static_cast<size_t>(room->rects.size) : 0;
    return TownRoom{room->building, name, room->level, room->rects.data, count};
}

void TownRoomIndex::build(const unsigned char* image)
{
    if (!eightELayout() || !image || !rooms.empty())
        return;
    const ReadableScope memory;
    const auto definitions = read<Slice<RoomDefinition>>(image + tileAddresses().rooms);
    if (!definitions.valid(definitions.size))
        return;
    for (int64_t i = 0; i < definitions.size; ++i) {
        const auto& room = definitions.data[i];
        if (!room.rects.valid(room.rects.size))
            continue;
        for (int64_t j = 0; j < room.rects.size; ++j) {
            const auto& rect = room.rects.data[j];
            if (rect.x < 0 || rect.y < 0 || rect.w <= 0 || rect.h <= 0 ||
                rect.w > worldTileLimit() - rect.x || rect.h > worldTileLimit() - rect.y)
                continue;
            for (int y = rect.y / bucket; y <= (rect.y + rect.h - 1) / bucket; ++y) {
                for (int x = rect.x / bucket; x <= (rect.x + rect.w - 1) / bucket; ++x) {
                    auto& ids = rooms[y * columns + x];
                    if (ids.empty() || ids.back() != i)
                        ids.push_back(static_cast<int32_t>(i));
                }
            }
        }
    }
}

std::vector<int32_t> TownRoomIndex::intersect(const unsigned char* image, int x, int y, int w, int h,
    bool buildings) const
{
    const ReadableScope memory;
    std::vector<int32_t> result;
    const int right = static_cast<int>(std::min<int64_t>(worldTileLimit(), static_cast<int64_t>(x) + w));
    const int bottom = static_cast<int>(std::min<int64_t>(worldTileLimit(), static_cast<int64_t>(y) + h));
    if (w <= 0 || h <= 0 || right <= 0 || bottom <= 0 || x >= worldTileLimit() || y >= worldTileLimit())
        return result;
    std::unordered_set<int32_t> seen;
    for (int by = std::max(y, 0) / bucket; by <= (bottom - 1) / bucket; ++by) {
        for (int bx = std::max(x, 0) / bucket; bx <= (right - 1) / bucket; ++bx) {
            const auto found = rooms.find(by * columns + bx);
            if (found == rooms.end())
                continue;
            for (const auto id : found->second) {
                const auto room = de755Room(image, id);
                if (!room || room->name == "emptyoutside")
                    continue;
                const int32_t key = buildings ? room->building : id;
                if (key < 0 || seen.count(key))
                    continue;
                for (size_t j = 0; j < room->rectCount; ++j) {
                    const auto& r = room->rects[j];
                    if (r.x < right && r.y < bottom && static_cast<int64_t>(r.x) + r.w > x &&
                        static_cast<int64_t>(r.y) + r.h > y) {
                        seen.insert(key);
                        result.push_back(key);
                        break;
                    }
                }
            }
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

TownRoomIds de755BuildingRooms(const unsigned char* image, int32_t id) noexcept
{
    if (!image || id < 0)
        return {};
    const auto buildings = read<Slice<BuildingRoomList>>(image + tileAddresses().buildingRooms);
    if (!buildings.valid(static_cast<int64_t>(id) + 1))
        return {};
    const auto& rooms = buildings.data[id].ids;
    if (!rooms.valid(rooms.size))
        return {};
    return {rooms.data, static_cast<size_t>(rooms.size)};
}

std::optional<TownBounds> de755BuildingBounds(const unsigned char* image, int32_t id) noexcept
{
    const auto rooms = de755BuildingRooms(image, id);
    int64_t left = INT64_MAX, top = INT64_MAX, right = INT64_MIN, bottom = INT64_MIN;
    for (size_t i = 0; i < rooms.size; ++i) {
        const auto* room = roomDefinition(image, rooms.data[i]);
        if (!room || !room->rects.valid(room->rects.size))
            continue;
        for (int64_t j = 0; j < room->rects.size; ++j) {
            const RoomRect& rect = room->rects.data[j];
            if (rect.w <= 0 || rect.h <= 0)
                continue;
            left = std::min<int64_t>(left, rect.x);
            top = std::min<int64_t>(top, rect.y);
            right = std::max(right, static_cast<int64_t>(rect.x) + rect.w);
            bottom = std::max(bottom, static_cast<int64_t>(rect.y) + rect.h);
        }
    }
    if (left == INT64_MAX)
        return std::nullopt;
    return TownBounds{left, top, right - left, bottom - top};
}

void readDe755Zombies(const unsigned char* image, void* context, std::vector<ZombieState>& zombies)
{
    zombies.clear();
    if (!image)
        return;
    if (eightELayout()) {
        // Windows Odin RTTI confirms the full 0x168 cold row and Island.zombies at +0xbd20.
        readBridgeZombies<BridgeZombieMindCold>(image, zombies, familyPrimaryZombies.current(), familyIslandList.current(), false);
    } else if (f95Layout()) {
        readBridgeZombies<F95ZombieMindCold>(image, zombies, 0x124e4c0, 0xe78558, false);
    } else if (bridgeLayout()) {
        // The 5ac primary standalone worker uses the local player as its sole target candidate.
        const bool fiveAc = fiveAcLayout();
        readBridgeZombies<BridgeZombieMindCold>(image, zombies, fiveAc ? fiveAcPrimaryZombies : 0x2cfadd8,
            fiveAc ? 0xc12f70 : 0x2925058, fiveAc && de755NetworkRole(image) == NetworkRole::Standalone);
    } else {
        const auto allocator = frameAllocator(context);
        if (!allocator)
            return;
        const bool ef4 = ef4Layout();
        const auto primaryPlayers = ef4 ? read<Slice<const unsigned char*>>(image + ef4PrimaryZombiePlayers) :
            Slice<const unsigned char*>{};
        appendZombies(image, image + addresses().mainZombies, context, *allocator, zombies, primaryPlayers);
        appendZombies(image, image + addresses().secondaryZombies, context, *allocator, zombies);
        const auto active = read<Slice<const unsigned char*>>(image + addresses().islands);
        if (active.valid(active.size)) {
            for (int64_t i = 0; i < active.size; ++i) {
                if (const auto* island = active.data[i]) {
                    const auto* players = island + ef4IslandPlayers;
                    const auto islandPlayers = ef4 && readable(players, sizeof(Slice<const unsigned char*>)) ?
                        read<Slice<const unsigned char*>>(players) : Slice<const unsigned char*>{};
                    appendZombies(image, island + islandZombies, context, *allocator, zombies, islandPlayers);
                }
            }
        }
    }

    // A stable ID order lets a Lua mod scan the list across multiple ticks.
    std::stable_sort(zombies.begin(), zombies.end(), [](const ZombieState& a, const ZombieState& b) { return a.id < b.id; });
    const auto uniqueEnd = std::unique(zombies.begin(), zombies.end(),
        [](const ZombieState& a, const ZombieState& b) { return a.id == b.id; });
    zombies.erase(uniqueEnd, zombies.end());
}

void forgetFiveAcLocalZombieTargets(const unsigned char* player, const void* players, void* collection) noexcept
{
    if (!fiveAcLayout() || !player || !readable(players, sizeof(Slice<const unsigned char*>)) ||
        !readable(collection, zombieColdOffset + sizeof(Slice<BridgeZombieMindCold>)))
        return;
    const auto candidates = read<Slice<const unsigned char*>>(static_cast<const unsigned char*>(players));
    // The native one-player worker at 0x37a390 always uses candidate slot zero.
    if (candidates.size != 1 || !candidates.valid(1) || candidates.data[0] != player)
        return;

    const auto* rows = static_cast<const unsigned char*>(collection);
    const auto ids = read<Slice<uint32_t>>(rows + zombieIdsOffset);
    const auto minds = read<Slice<NativeZombieMind>>(rows + ef4ZombieMindOffset);
    const auto cold = read<Slice<BridgeZombieMindCold>>(rows + zombieColdOffset);
    const auto count = read<Slice<XY>>(rows).size;
    if (ids.size != count || minds.size != count || cold.size != count || !ids.valid(count) || !cold.valid(count) ||
        !readable(minds.data, static_cast<size_t>(count) * sizeof(NativeZombieMind), true))
        return;

    auto* writableMinds = const_cast<NativeZombieMind*>(minds.data);
    for (int64_t row = 0; row < count; ++row) {
        auto& mind = writableMinds[row];
        if (!mind.target || !ids.data[row] || cold.data[row].data[bridgeZombieDeadOffset])
            continue;
        // Match the sight step's native target-loss transition at 0x33f223.
        mind.target = 0;
        mind.spotted = 0;
        if (mind.goal == ZombieGoal::Target)
            mind.goal = ZombieGoal::None;
    }
}

std::optional<ZombieCombatTarget> findEf4ZombieCombatTarget(const unsigned char* image, void* context,
    uint32_t id, float x, float y) noexcept
{
    const auto allocator = frameAllocator(context);
    if (!ef4Layout() || !image || !allocator || !std::isfinite(x) || !std::isfinite(y) ||
        x < 0 || x >= worldLastTile() + 1.f || y < 0 || y >= worldLastTile() + 1.f)
        return std::nullopt;
    const auto query = reinterpret_cast<ZombieGridRows>(image + ef4World.zombieGridRows);
    const auto find = [&](const unsigned char* world) -> std::optional<ZombieCombatTarget> {
        if (!readable(world, 0x410))
            return std::nullopt;
        const auto ids = read<Slice<uint32_t>>(world + zombieIdsOffset);
        const auto levels = read<Slice<float>>(world + zombieLevelsOffset);
        const auto positions = read<Slice<XY>>(world);
        const auto facings = read<Slice<XY>>(world + zombieFacingOffset);
        if (!ids.valid(ids.size) || !levels.valid(ids.size) || !positions.valid(ids.size) || !facings.valid(ids.size))
            return std::nullopt;
        // The actor position is from the current Java snapshot. Query only its neighboring native blocks.
        constexpr float margin = 2.f;
        DynamicArray<int32_t> rows{{nullptr, 0}, 0, *allocator};
        query(world, std::max(0.f, x - margin), std::max(0.f, y - margin),
            std::min(worldLastTile(), x + margin), std::min(worldLastTile(), y + margin), &rows, 0, context);
        if (!rows.values.valid(rows.values.size))
            return std::nullopt;
        for (int64_t i = 0; i < rows.values.size; ++i) {
            const int32_t row = rows.values.data[i];
            if (row >= 0 && row < ids.size && ids.data[row] == id && std::isfinite(levels.data[row])) {
                const auto at = positions.data[row];
                const auto facing = facings.data[row];
                return ZombieCombatTarget{const_cast<unsigned char*>(world), row, id,
                    at.x, at.y, levels.data[row], facing.x, facing.y};
            }
        }
        return std::nullopt;
    };
    if (const auto target = find(image + ef4World.mainZombies))
        return target;
    if (const auto target = find(image + ef4World.secondaryZombies))
        return target;
    const auto active = read<Slice<const unsigned char*>>(image + ef4World.islands);
    if (active.valid(active.size)) {
        for (int64_t i = 0; i < active.size; ++i) {
            if (active.data[i]) {
                if (const auto target = find(active.data[i] + islandZombies))
                    return target;
            }
        }
    }
    return std::nullopt;
}

std::optional<float> readEf4ZombieCombatHealth(const ZombieCombatTarget& target) noexcept
{
    const auto ids = read<Slice<uint32_t>>(target.collection + zombieIdsOffset);
    const auto cold = read<Slice<unsigned char>>(target.collection + zombieColdOffset);
    const auto row = target.row;
    if (row < 0 || !ids.valid(static_cast<int64_t>(row) + 1) || ids.data[row] != target.id ||
        row >= cold.size || !cold.data)
        return std::nullopt;
    const auto* data = cold.data + row * ef4World.zombieMindStride;
    if (!readable(data, ef4World.zombieMindStride))
        return std::nullopt;
    const auto health = read<float>(data + ef4ZombieHealthOffset);
    return std::isfinite(health) ? std::optional<float>{std::max(0.f, health)} : std::nullopt;
}

bool ef4ZombieOnFloor(const unsigned char* image, void* context, const ZombieCombatTarget& target) noexcept
{
    constexpr uintptr_t onFloor = 0x4ec320;
    using OnFloor = uint8_t (*)(const unsigned char*, int64_t, void*);
    return reinterpret_cast<OnFloor>(image + onFloor)(target.collection, target.row, context) != 0;
}

void readNativeVehicles(const unsigned char* image, std::vector<VehicleState>& vehicles)
{
    vehicles.clear();
    if (!image)
        return;
    const auto& fields = vehicleAddresses();
    const auto ids = read<Slice<uint32_t>>(image + fields.vehicleIds);
    const auto types = read<Slice<uint16_t>>(image + fields.vehicleTypes);
    const auto skins = read<Slice<uint8_t>>(image + fields.vehicleSkins);
    const auto xy = read<Slice<XY>>(image + fields.vehicleXY);
    const auto levels = read<Slice<float>>(image + fields.vehicleZ);
    const auto drive = read<Slice<unsigned char>>(image + fields.vehicleDriveStates);
    const auto links = read<Slice<VehicleTowLink>>(image + fields.vehicleTowLinks);
    if (!ids.valid(ids.size) || !types.valid(ids.size) || !skins.valid(ids.size) ||
        !xy.valid(ids.size) || !levels.valid(ids.size) || !links.valid(ids.size) || drive.size < ids.size ||
        !readable(drive.data, static_cast<size_t>(ids.size) * fields.motionStride))
        return;

    const auto definitions = read<Slice<unsigned char>>(image + fields.vehicleDefinitions);
    const auto angles = fields.vehicleAngles ? read<Slice<float>>(image + fields.vehicleAngles) : Slice<float>{};
    const bool eightE = eightELayout();
    const bool hasAngles = angles.valid(ids.size);
    const bool hasFootprints = hasAngles && definitions.size > 0 && definitions.size <= maxRows &&
        readable(definitions.data, static_cast<size_t>(definitions.size) * fields.definitionStride);
    vehicles.reserve(static_cast<size_t>(ids.size));
    for (int64_t row = 0; row < ids.size; ++row) {
        const auto position = xy.data[row];
        const float level = levels.data[row];
        if (!ids.data[row] || !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(level))
            continue;
        const auto& link = links.data[row];
        const auto* motion = drive.data + row * fields.motionStride;
        VehicleState vehicle{ids.data[row], link.towing, link.towedBy, position.x, position.y, level,
            types.data[row], skins.data[row], motion[offsetof(VehicleDriveState, engine)] == engineRunning, row, std::nullopt};
        const bool hasFootprint = hasFootprints && vehicle.definition < definitions.size;
        if (hasAngles && (eightE || hasFootprint) && std::isfinite(angles.data[row])) {
            // Match the two axes used by the native world-to-vehicle transform.
            using Axis = float (*)(float);
            const auto angle = angles.data[row];
            const auto axisX = eightE ? std::cos(angle) : reinterpret_cast<Axis>(image + (fiveAcLayout() ? 0x1253c0 : 0x7b0560))(angle);
            const auto axisY = eightE ? std::sin(angle) : reinterpret_cast<Axis>(image + (fiveAcLayout() ? 0x1253a0 : 0x7b0540))(angle);
            if (eightE) {
                const auto velocity = read<XY>(motion + offsetof(VehicleDriveState, velocity));
                const auto speed = std::hypot(velocity.x, velocity.y) * 3.6f;
                const auto direction = axisY * velocity.x + axisX * velocity.y;
                if (std::isfinite(speed) && std::isfinite(direction))
                    vehicle.speedKmHour = direction < 0.f ? -speed : speed;
            }
            if (hasFootprint) {
                const auto* box = definitions.data + vehicle.definition * fields.definitionStride;
                const size_t extents = eightE ? 0xec : 0xdc;
                const size_t center = eightE ? 0xf8 : 0xe8;
                vehicle.footprint = VehicleState::Footprint{
                    read<float>(box + extents) * 0.5f, read<float>(box + extents + 8) * 0.5f,
                    read<float>(box + center), read<float>(box + center + 8), axisX, axisY
                };
            }
        }
        vehicles.push_back(vehicle);
    }
}

bool ef4PointUnderVehicle(const unsigned char* image, void* context, const std::vector<VehicleState>& vehicles,
    float x, float y, float z) noexcept
{
    if (!image || !context || !ef4Layout())
        return false;
    const auto definitions = read<Slice<unsigned char>>(image + ef4Vehicles.vehicleDefinitions);
    if (definitions.size <= 0 || definitions.size > maxRows ||
        !readable(definitions.data, static_cast<size_t>(definitions.size) * ef4Vehicles.definitionStride))
        return false;

    constexpr float margin = 0.3f;
    constexpr uintptr_t containsPoint = 0x00515b70;
    const XY point{x, y};
    uint64_t packed = 0;
    std::memcpy(&packed, &point, sizeof packed);
    using Contains = uint8_t (*)(int64_t, uint64_t, float, void*);
    const auto contains = reinterpret_cast<Contains>(image + containsPoint);
    const float floor = std::floor(z);
    for (const auto& vehicle : vehicles) {
        if (vehicle.row < 0 || vehicle.definition >= definitions.size || std::floor(vehicle.z) != floor)
            continue;
        const auto* box = definitions.data + vehicle.definition * ef4Vehicles.definitionStride;
        const float reachX = std::abs(read<float>(box + 0xe8)) + read<float>(box + 0xdc) * 0.5f + margin;
        const float reachY = std::abs(read<float>(box + 0xf0)) + read<float>(box + 0xe4) * 0.5f + margin;
        const float dx = x - vehicle.x;
        const float dy = y - vehicle.y;
        if (dx * dx + dy * dy <= reachX * reachX + reachY * reachY && contains(vehicle.row, packed, margin, context))
            return true;
    }
    return false;
}

namespace {
const unsigned char* vehicleDefinition(const unsigned char* image, uint16_t definition) noexcept
{
    if (!image)
        return nullptr;
    const auto& fields = vehicleAddresses();
    const auto definitions = read<Slice<unsigned char>>(image + fields.vehicleDefinitions);
    if (!definitions.data || definition >= definitions.size)
        return nullptr;
    return definitions.data + definition * fields.definitionStride;
}

std::string_view vehicleDefinitionNameAt(const unsigned char* definition) noexcept
{
    if (!definition)
        return {};
    const auto* address = definition + (eightELayout() ? 0x90 : vehicleDefinitionName);
    if (!readable(address, sizeof(Slice<char>)))
        return {};
    const auto text = read<Slice<char>>(address);
    if (text.size > 512 || !text.valid(text.size))
        return {};
    return {text.data, static_cast<size_t>(text.size)};
}
}

std::string_view nativeVehicleScriptName(const unsigned char* image, uint16_t definition) noexcept
{
    // Vehicle definitions are baked and do not change while their table stays in place. Mods ask for script
    // names many times a frame, and each live read paid two VirtualQuery checks, so a name is copied once.
    struct NameCache {
        std::mutex lock;
        const void* table = nullptr;
        int64_t count = -1;
        std::vector<std::optional<std::string>> names;
    };
    static NameCache cache;
    if (!image)
        return {};
    const auto definitions = read<Slice<unsigned char>>(image + vehicleAddresses().vehicleDefinitions);
    try {
        const std::lock_guard<std::mutex> guard(cache.lock);
        if (definitions.data != cache.table || definitions.size != cache.count) {
            cache.table = definitions.data;
            cache.count = definitions.size;
            cache.names.assign(definitions.size > 0 && definitions.size <= UINT16_MAX + 1 ?
                static_cast<size_t>(definitions.size) : 0, std::nullopt);
        }
        if (definition >= cache.names.size())
            return {};
        auto& name = cache.names[definition];
        if (!name) {
            const auto live = vehicleDefinitionNameAt(vehicleDefinition(image, definition));
            if (live.empty())
                return {};
            name.emplace(live);
        }
        return *name;
    } catch (const std::exception&) {
        return vehicleDefinitionNameAt(vehicleDefinition(image, definition));
    }
}

std::optional<std::array<float, 3>> nativeVehicleExtents(const unsigned char* image, uint16_t definition) noexcept
{
    if (!image || (!eightELayout() && !fiveAcLayout()))
        return std::nullopt;
    const auto* script = vehicleDefinition(image, definition);
    // The same scaled XYZ box used by the native vehicle footprint.
    const auto offset = eightELayout() ? 0xec : 0xdc;
    if (!script || !readable(script + offset, 3 * sizeof(float)))
        return std::nullopt;
    const auto size = read<std::array<float, 3>>(script + offset);
    for (const auto value : size)
        if (!std::isfinite(value) || value <= 0.f)
            return std::nullopt;
    return size;
}

std::vector<std::pair<uint16_t, std::string_view>> nativeVehicleScriptNames(const unsigned char* image)
{
    std::vector<std::pair<uint16_t, std::string_view>> names;
    if ((!fiveAcLayout() && !eightELayout()) || !image)
        return names;
    const auto& fields = vehicleAddresses();
    const auto definitions = read<Slice<unsigned char>>(image + fields.vehicleDefinitions);
    const auto stride = fields.definitionStride;
    if (definitions.size <= 0 || definitions.size > UINT16_MAX + 1 ||
        !readable(definitions.data, static_cast<size_t>(definitions.size) * stride))
        return names;
    names.reserve(static_cast<size_t>(definitions.size));
    for (int64_t index = 0; index < definitions.size; ++index) {
        const auto name = vehicleDefinitionNameAt(definitions.data + index * stride);
        if (!name.empty())
            names.emplace_back(static_cast<uint16_t>(index), name);
    }
    return names;
}

std::optional<NativeVehicleScript> nativeVehicleScript(const unsigned char* image, uint32_t id) noexcept
{
    const bool eightE = eightELayout();
    if ((!fiveAcLayout() && !eightE) || !image || !id)
        return std::nullopt;
    const auto& fields = vehicleAddresses();
    const auto ids = read<Slice<uint32_t>>(image + fields.vehicleIds);
    const auto types = read<Slice<uint16_t>>(image + fields.vehicleTypes);
    if (ids.size <= 0 || !ids.valid(ids.size) || !types.valid(ids.size))
        return std::nullopt;
    const auto* end = ids.data + ids.size;
    const auto* vehicle = std::find(ids.data, end, id);
    if (vehicle == end)
        return std::nullopt;
    const auto* definition = vehicleDefinition(image, types.data[vehicle - ids.data]);
    const auto name = vehicleDefinitionNameAt(definition);
    if (name.empty())
        return std::nullopt;

    // vehicle_defs_load writes these script fields before publishing the definition.
    const size_t compressionOffset = eightE ? 0x140 : 0x130;
    const size_t dampingOffset = eightE ? 0x144 : 0x134;
    const size_t frictionOffset = eightE ? 0x150 : 0x140;
    if (!readable(definition + compressionOffset, frictionOffset - compressionOffset + sizeof(float)))
        return std::nullopt;
    const auto friction = read<float>(definition + frictionOffset);
    const auto damping = read<float>(definition + dampingOffset);
    const auto compression = read<float>(definition + compressionOffset);
    if (!std::isfinite(friction) || !std::isfinite(damping) || !std::isfinite(compression))
        return std::nullopt;
    return NativeVehicleScript{name, friction, damping, compression};
}

std::optional<float> nativeVehicleSpeedKmHour(const unsigned char* image, uint32_t id) noexcept
{
    if ((!fiveAcLayout() && !eightELayout()) || !image || !id)
        return std::nullopt;
    const auto& fields = vehicleAddresses();
    const auto ids = read<Slice<uint32_t>>(image + fields.vehicleIds);
    const auto motion = read<Slice<unsigned char>>(image + fields.vehicleDriveStates);
    const auto angles = read<Slice<float>>(image + fields.vehicleAngles);
    if (ids.size <= 0 || !ids.valid(ids.size) || !angles.valid(ids.size) || motion.size < ids.size ||
        !readable(motion.data, static_cast<size_t>(ids.size) * fields.motionStride))
        return std::nullopt;
    const auto* end = ids.data + ids.size;
    const auto* vehicle = std::find(ids.data, end, id);
    if (vehicle == end)
        return std::nullopt;
    const auto row = vehicle - ids.data;
    const auto velocity = read<XY>(motion.data + row * fields.motionStride + offsetof(VehicleDriveState, velocity));
    const float angle = angles.data[row];
    if (!std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !std::isfinite(angle))
        return std::nullopt;

    // Match the pinned vehicle trace's heading projection and conversion to kilometers per hour.
    const float direction = std::sin(angle) * velocity.x + std::cos(angle) * velocity.y;
    const float speed = std::hypot(velocity.x, velocity.y) * 3.6f;
    if (!std::isfinite(speed))
        return std::nullopt;
    return direction < 0.f ? -speed : speed;
}

bool vehicleIntersectsTile(const VehicleState& vehicle, int x, int y, int z) noexcept
{
    if (!vehicle.footprint || std::floor(vehicle.z + 0.001f) != z)
        return false;
    const auto& box = *vehicle.footprint;
    const auto dx = x + 0.5f - vehicle.x;
    const auto dy = y + 0.5f - vehicle.y;
    const auto localX = box.axisX * dx - box.axisY * dy - box.centerX;
    const auto localY = box.axisY * dx + box.axisX * dy - box.centerY;
    const auto axisX = std::abs(box.axisX);
    const auto axisY = std::abs(box.axisY);
    const auto tileRadius = 0.5f * (axisX + axisY);
    if (!(std::abs(localX) <= box.halfWidth + tileRadius && std::abs(localY) <= box.halfLength + tileRadius))
        return false;
    // Test along the square's axes as well as along the vehicle's axes.
    const auto squareX = box.axisX * localX + box.axisY * localY;
    const auto squareY = -box.axisY * localX + box.axisX * localY;
    return std::abs(squareX) <= 0.5f + axisX * box.halfWidth + axisY * box.halfLength &&
        std::abs(squareY) <= 0.5f + axisY * box.halfWidth + axisX * box.halfLength;
}

namespace {
struct VehiclePartState {
    uint16_t installedItem;
    uint8_t condition;
    unsigned char flags[5];
    float amount;
    uint32_t inventory;
};
static_assert(sizeof(VehiclePartState) == 0x10 && offsetof(VehiclePartState, amount) == 8);
constexpr int64_t maxVehicleParts = 256;

struct VehicleAreaDefinition {
    Slice<char> name;
    std::array<float, 4> rectangle;
};
static_assert(sizeof(VehicleAreaDefinition) == 0x20);

Slice<VehicleAreaDefinition> eightEVehicleAreas(const unsigned char* definition) noexcept
{
    constexpr size_t areas = 0x250;
    if (!definition || !readable(definition + areas, sizeof(Slice<VehicleAreaDefinition>)))
        return {};
    const auto rows = read<Slice<VehicleAreaDefinition>>(definition + areas);
    return rows.valid(rows.size) ? rows : Slice<VehicleAreaDefinition>{};
}

std::string_view vehicleAreaName(const VehicleAreaDefinition& area) noexcept
{
    return area.name.size <= 512 && area.name.valid(area.name.size) ?
        std::string_view{area.name.data, static_cast<size_t>(area.name.size)} : std::string_view{};
}

Slice<VehiclePartState> vehicleParts(const unsigned char* image, const VehicleState& vehicle) noexcept
{
    if (!image || (!bridgeLayout() && !f95Layout() && !eightELayout()) || vehicle.row < 0)
        return {};
    const uintptr_t vehiclePartStates = eightELayout() ? vehicleAddresses().vehicleIds + 0x2a8 :
        f95Layout() ? 0x11ac440 : fiveAcLayout() ? 0xf46c60 : 0x2c58d50;
    const auto rows = read<Slice<Slice<VehiclePartState>>>(image + vehiclePartStates);
    if (!rows.valid(vehicle.row + 1))
        return {};
    const auto parts = rows.data[vehicle.row];
    return parts.size <= maxVehicleParts && parts.valid(parts.size) ? parts : Slice<VehiclePartState>{};
}
}

int nativeVehiclePartCount(const unsigned char* image, const VehicleState& vehicle) noexcept
{
    return static_cast<int>(vehicleParts(image, vehicle).size);
}

std::optional<NativeVehiclePart> nativeVehiclePart(const unsigned char* image, const VehicleState& vehicle,
    int64_t index) noexcept
{
    const auto live = vehicleParts(image, vehicle);
    if (index < 0 || index >= live.size)
        return std::nullopt;
    const size_t partDefinitionOffset = eightELayout() ? 0x270 : f95Layout() ? 0x258 : 0x260;
    constexpr size_t partDefinitionStride = 0x168;
    constexpr size_t partSeat = 0x34;
    constexpr size_t partCapacity = 0x48;
    const auto& layout = vehicleAddresses();
    const auto definitions = read<Slice<unsigned char>>(image + layout.vehicleDefinitions);
    if (!definitions.data || vehicle.definition >= definitions.size)
        return std::nullopt;
    const auto* definition = definitions.data + vehicle.definition * layout.definitionStride;
    const auto* address = definition + partDefinitionOffset;
    if (!readable(address, sizeof(Slice<unsigned char>)))
        return std::nullopt;
    const auto parts = read<Slice<unsigned char>>(address);
    if (!parts.data || index >= parts.size)
        return std::nullopt;
    const auto* part = parts.data + index * partDefinitionStride;
    if (!readable(part, partCapacity + sizeof(float)))
        return std::nullopt;
    const auto name = read<Slice<char>>(part);
    if (name.size > 512 || !name.valid(name.size))
        return std::nullopt;
    const auto capacity = read<float>(part + partCapacity);
    std::string_view area;
    if (eightELayout()) {
        const auto areaIndex = read<int16_t>(part + 0x30);
        if (areaIndex >= 0) {
            const auto areas = eightEVehicleAreas(definition);
            if (areaIndex < areas.size)
                area = vehicleAreaName(areas.data[areaIndex]);
        }
    }
    const auto& partState = live.data[index];
    return NativeVehiclePart{{name.data, static_cast<size_t>(name.size)}, partState.inventory,
        std::isfinite(capacity) && capacity >= 0.f, read<int16_t>(part + partSeat), partState.installedItem,
        partState.condition, partState.amount, area, std::isfinite(capacity) ? capacity : 0.f,
        partState.flags[0] != 0, partState.flags[1] != 0};
}

std::optional<WorkshopSeat> workshopSeat(const unsigned char* image, const VehicleState& vehicle, int seat) noexcept
{
    if (!eightELayout() || seat < 0 || seat >= 16)
        return {};
    const auto* def = vehicleDefinition(image, vehicle.definition);
    if (!def || !readable(def, 0x250))
        return {};
    const auto seats = read<Slice<unsigned char>>(def + 0x240);
    if (!seats.data || seat >= seats.size || seats.size > 16)
        return {};
    // Vehicle_Seat_Def has two 3-vectors followed by the area and door names.
    const auto* row = seats.data + seat * 0x80;
    if (!readable(row, 0x80))
        return {};
    const auto door = read<Slice<char>>(row + 0x38);
    WorkshopSeat result{read<std::array<float,3>>(row+0x10), read<std::array<float,3>>(row+0x1c), {}};
    if (door.size > 0 && door.size <= 128 && door.valid(door.size))
        result.door = {door.data, static_cast<size_t>(door.size)};
    const auto offset = read<std::array<float,3>>(def + 0xa4);
    for (int i = 0; i < 3; ++i) {
        result.inside[i] += offset[i];
        result.outside[i] += offset[i];
        if (!(std::abs(result.inside[i]) < 64 && std::abs(result.outside[i]) < 64))
            return {};
    }
    return result;
}

std::optional<std::array<float,4>> vehicleScriptArea(const unsigned char* image, uint16_t id, std::string_view name) noexcept
{
    if (!image || !eightELayout() || name.empty()) return {};
    const auto areas = eightEVehicleAreas(vehicleDefinition(image,id));
    for (int64_t i=0; i<areas.size; ++i) {
        const auto& area = areas.data[i];
        if (vehicleAreaName(area) == name && std::all_of(area.rectangle.begin(), area.rectangle.end(),
                [](float f){ return std::isfinite(f); }))
            return area.rectangle;
    }
    return {};
}

std::optional<float> vehicleScriptForce(const unsigned char* image, uint16_t id) noexcept
{
    if (!image || !eightELayout()) return {};
    const auto* definition = vehicleDefinition(image,id);
    if (definition && readable(definition + 0x128, sizeof(float))) {
        const auto force = read<float>(definition+0x128);
        if (std::isfinite(force) && force > 0.f) return force;
    }
    return {};
}

bool editVehiclePart(const unsigned char* image, const VehicleState& vehicle, int64_t index, PartEdit op, float value, float capacity) noexcept
{
    if (!eightELayout() || !image || vehicle.row < 0 || !std::isfinite(value) || networkRole() != NetworkRole::Standalone)
        return false;
    const auto ids = read<Slice<uint32_t>>(image + vehicleAddresses().vehicleIds);
    if (!ids.valid(vehicle.row+1) || ids.data[vehicle.row] != vehicle.id)
        return false;
    const auto part = nativeVehiclePart(image, vehicle, index);
    const auto parts = vehicleParts(image, vehicle);
    if (!part || index < 0 || index >= parts.size || !readable(parts.data + index, sizeof(VehiclePartState), true))
        return false;
    auto& row = const_cast<VehiclePartState&>(parts.data[index]);
    switch (op) {
        case PartEdit::Condition: row.condition = static_cast<uint8_t>(std::clamp(value, 0.f, 100.f)); break;
        case PartEdit::Open: row.flags[0] = value != 0.f; break;
        case PartEdit::Locked: row.flags[1] = value != 0.f; break;
        case PartEdit::Amount: {
            if (!std::isfinite(capacity) || !(capacity > 0.f) || !part->installedItem)
                return false;
            row.amount = std::clamp(value, 0.f, capacity);
            break;
        }
        case PartEdit::Repair:
            if (!row.installedItem && part->name != "Engine")
                return false;
            if (part->name == "Engine") {
                const auto motion = read<Slice<std::array<unsigned char,0x90>>>(image+vehicleAddresses().vehicleDriveStates);
                if (!motion.valid(vehicle.row+1)) return false;
                auto* quality = const_cast<unsigned char*>(motion.data[vehicle.row].data())+0x34;
                if (!readable(quality,1,true)) return false;
                *quality = 100;
            }
            row.condition = 100;
            row.flags[2] = 0;
            if (part->name == "Battery")
                row.amount = 1.f;
            break;
    }
    return true;
}

namespace {
bool localVehicleTile(const unsigned char* image, void* context, float x, float y, float z) noexcept
{
    return image && context && eightELayout() && networkRole()==NetworkRole::Standalone &&
        std::abs(x)<100000.f && std::abs(y)<100000.f && z>=-32.f && z<=64.f &&
        townGridSquareExists(image,static_cast<int>(std::floor(x)),static_cast<int>(std::floor(y)),
                             static_cast<int>(std::floor(z)),context);
}
}

uint32_t placeScriptVehicle(const unsigned char* image, void* context, std::string_view name,
                            float x, float y, float z, float degrees, int skin) noexcept
{
    if (name.empty() || name.size()>512 || !std::isfinite(degrees) || skin < -1 || skin > 255 ||
        !localVehicleTile(image,context,x,y,z)) return 0;
    // The fork's own vehicle_place validates the script, selects a skin and
    // initializes parts, keys, spatial indexing and the pathfinding field.
    using Place = int64_t (*)(const Slice<char>*,uint64_t,float,float,int64_t,void*);
    const auto place = reinterpret_cast<Place>(image+FamilyRva{0x568750,0x179070,0x3e810, 0x1ca8d0, 0xf2320}.current());
    const auto& fields = vehicleAddresses();
    const auto before = read<Slice<uint32_t>>(image+fields.vehicleIds).size;
    if (before<0 || before>=maxRows) return 0;
    const auto tryName = [&](std::string_view key) {
        const Slice<char> text{key.data(),static_cast<int64_t>(key.size())};
        return place(&text,packXY(x,y),z,degrees,skin,context);
    };
    auto row = tryName(name);
    if (row<0 && name.substr(0,5)=="Base.") row=tryName(name.substr(5));
    const auto ids = read<Slice<uint32_t>>(image+fields.vehicleIds);
    return row==before && ids.valid(row+1) ? ids.data[row] : 0;
}

bool editScriptVehicle(const unsigned char* image, void* context, const VehicleState& vehicle,
                       VehicleEdit edit, float x, float y, float angle) noexcept
{
    if (!image || !context || !eightELayout() || networkRole()!=NetworkRole::Standalone ||
        vehicle.row<0 || vehicle.towing || vehicle.towedBy) return false;
    const auto row = vehicle.row;
    const auto& fields = vehicleAddresses();
    const auto ids=read<Slice<uint32_t>>(image+fields.vehicleIds);
    if (!ids.valid(row+1) || ids.data[row]!=vehicle.id) return false;
    const auto passengers=nativeVehicleOccupancy(image,vehicle);
    if (!passengers.available || std::any_of(passengers.actors.begin(),passengers.actors.end(),
            [](uint16_t player){return player!=0;})) return false;
    if (edit==VehicleEdit::Engine || edit==VehicleEdit::Awake || edit==VehicleEdit::Headlights) {
        const auto motion=read<Slice<std::array<unsigned char,0x90>>>(image+fields.vehicleDriveStates);
        if (!motion.valid(row+1)) return false;
        if (edit==VehicleEdit::Engine) {
            auto* drive = const_cast<unsigned char*>(motion.data[row].data());
            const auto force = vehicleScriptForce(image,vehicle.definition);
            if (!force || !std::isfinite(x) || x<0 || x>100 || !std::isfinite(y) || y<0 || y>*force*8.f ||
                !readable(drive,0x90,true)) return false;
            drive[0x34]=static_cast<uint8_t>(x);
            std::memcpy(drive+0x5c,&y,sizeof(y));
            return true;
        }
        auto* field=const_cast<unsigned char*>(motion.data[row].data()) + (edit==VehicleEdit::Awake ? 0x41 : 0x38);
        if (!readable(field,1,true) || *field>1) return false;
        *field=x!=0.f;
        return true;
    }
    if (edit==VehicleEdit::Remove) {
        using Remove = void (*)(int64_t,void*);
        reinterpret_cast<Remove>(image+FamilyRva{0x563260,0x173b80,0x39320, 0x1c53e0, 0xe82d0}.current())(row,context);
        return read<Slice<uint32_t>>(image+fields.vehicleIds).size == ids.size-1;
    }
    if (edit!=VehicleEdit::Position || !std::isfinite(angle) ||
        std::abs(x-vehicle.x)>8.f || std::abs(y-vehicle.y)>8.f ||
        !localVehicleTile(image,context,x,y,vehicle.z)) return false;
    const auto xy=read<Slice<XY>>(image+fields.vehicleXY);
    const auto yaw=read<Slice<float>>(image+fields.vehicleAngles);
    if (!xy.valid(row+1) || !yaw.valid(row+1) || !readable(xy.data+row,sizeof(XY),true) ||
        !readable(yaw.data+row,sizeof(float),true)) return false;
    // Keep the engine's chunk index in sync as both location and heading
    // affect which chunks contain this vehicle.
    using Index = void (*)(int64_t,uint8_t,void*);
    const auto index=reinterpret_cast<Index>(image+FamilyRva{0x564a90,0x1753b0,0x3ab50, 0x1c6c10, 0xeb1a0}.current());
    index(row,0,context);
    const_cast<XY*>(xy.data)[row]={x,y};
    const_cast<float*>(yaw.data)[row]=angle;
    index(row,1,context);
    return true;
}

std::optional<NativeVehicleDashboard> nativeVehicleDashboard(const unsigned char* image, const VehicleState& vehicle) noexcept
{
    if (!image || !eightELayout() || vehicle.row < 0)
        return std::nullopt;
    const auto row = vehicle.row;
    const auto ids = read<Slice<uint32_t>>(image + vehicleAddresses().vehicleIds);
    const auto motion = read<Slice<std::array<unsigned char, 0x90>>>(image + vehicleAddresses().vehicleDriveStates);
    const auto keys = read<Slice<std::array<unsigned char, 0x0c>>>(image + vehicleAddresses().vehicleIds + 0x2f8);
    if (!ids.valid(row + 1) || ids.data[row] != vehicle.id || !motion.valid(row + 1) || !keys.valid(row + 1))
        return std::nullopt;
    const auto* drive = motion.data[row].data();
    const auto* key = keys.data[row].data();
    const float rpm = read<float>(drive + 0x18);
    const float regulatorSpeed = read<float>(drive + 0x70);
    if (!std::isfinite(rpm) || !std::isfinite(regulatorSpeed))
        return std::nullopt;
    return NativeVehicleDashboard{read<uint32_t>(key), rpm, regulatorSpeed, read<int8_t>(drive + 0x24),
        drive[0x25], drive[0x38] != 0, drive[0x6c] != 0, key[5] != 0, key[6] != 0, drive[0x34], read<float>(drive+0x5c)};
}

std::optional<float> nativeVehicleFuelArea(const unsigned char* image, const VehicleState& vehicle) noexcept
{
    if (!eightELayout())
        return std::nullopt;
    const auto areas = eightEVehicleAreas(vehicleDefinition(image, vehicle.definition));
    for (int64_t index = 0; index < areas.size; ++index) {
        const auto& area = areas.data[index];
        if (vehicleAreaName(area) == "GasTank" && std::isfinite(area.rectangle[0]))
            return area.rectangle[0];
    }
    return std::nullopt;
}

VehicleOccupancy nativeVehicleOccupancy(const unsigned char* image, const VehicleState& vehicle) noexcept
{
    VehicleOccupancy result;
    if (!image || (!bridgeLayout() && !eightELayout()) || vehicle.row < 0)
        return result;
    constexpr uintptr_t seatOffset = 0x1e0; // Vehicles.seats follows the ID array at the start of the record.
    const auto rows = read<Slice<decltype(result.actors)>>(image + vehicleAddresses().vehicleIds + seatOffset);
    if (!rows.valid(vehicle.row + 1))
        return result;
    result.available = true;
    result.actors = rows.data[vehicle.row];
    for (size_t index = 0; index < result.actors.size(); ++index)
        if (result.actors[index] != 0)
            result.seatCount = index + 1;
    if (eightELayout()) {
        const auto* definition = vehicleDefinition(image, vehicle.definition);
        constexpr size_t seatDefinitions = 0x240;
        if (definition && readable(definition + seatDefinitions, sizeof(Slice<unsigned char>))) {
            const auto seats = read<Slice<unsigned char>>(definition + seatDefinitions);
            if (seats.size > 0 && seats.size <= static_cast<int64_t>(result.actors.size()))
                result.seatCount = std::max(result.seatCount, static_cast<size_t>(seats.size));
        }
        return result;
    }
    const auto parts = nativeVehiclePartCount(image, vehicle);
    for (int index = 0; index < parts; ++index) {
        const auto part = nativeVehiclePart(image, vehicle, index);
        if (part && part->seat >= 0 && static_cast<size_t>(part->seat) < result.actors.size())
            result.seatCount = std::max(result.seatCount, static_cast<size_t>(part->seat) + 1);
    }
    return result;
}

namespace {
bool fiveAcServerPassenger(const unsigned char* image, uint16_t playerId, uint32_t vehicleId, size_t seat) noexcept
{
    // net_roster_send resolves active peer islands through the world Player list.
    constexpr uintptr_t peersRva = 0xc20d30;
    constexpr uintptr_t islandsRva = 0xc12f70;
    constexpr size_t peerIsland = 0x20;
    constexpr size_t peerUnavailable = 0xee0;
    const auto peers = read<Slice<std::array<unsigned char, 0xf00>>>(image + peersRva);
    const auto islands = read<Slice<const unsigned char*>>(image + islandsRva);
    if (peers.size > 255 || !peers.valid(peers.size) || !islands.valid(islands.size))
        return false;

    bool found = false;
    for (int64_t index = 0; index < peers.size; ++index) {
        const auto& peer = peers.data[index];
        const auto island = read<int64_t>(peer.data() + peerIsland);
        if (peer[peerUnavailable] || island < 0 || island >= islands.size)
            continue;
        const auto* player = islands.data[island];
        if (!readable(player, bridgePlayerVehicle + 6) || read<uint16_t>(player) != playerId)
            continue;
        const auto mounted = readPassengerSeat(player + bridgePlayerVehicle);
        if (found || !mounted || mounted->id != vehicleId || static_cast<size_t>(mounted->seat) != seat)
            return false;
        found = true;
    }
    return found;
}

bool fiveAcClientRosterPlayer(const unsigned char* image, uint16_t playerId) noexcept
{
    // net_roster_take retains the server's Player.who at offset zero in each live row.
    constexpr uintptr_t rosterRva = 0xfe8bd8;
    const auto roster = read<Slice<std::array<unsigned char, 0x20>>>(image + rosterRva);
    if (roster.size > 255 || !roster.valid(roster.size))
        return false;
    const auto* end = roster.data + roster.size;
    return std::count_if(roster.data, end, [playerId](const auto& row) {
        return read<uint16_t>(row.data()) == playerId;
    }) == 1;
}
}

std::optional<VehiclePassengerPlayers> nativeVehiclePassengerPlayers(const unsigned char* image,
    const VehicleState& vehicle, const VehicleOccupancy& occupancy) noexcept
{
    if (!image || !fiveAcLayout() || !occupancy.available || !occupancy.seatCount ||
        occupancy.seatCount > occupancy.actors.size())
        return std::nullopt;
    const auto role = de755NetworkRole(image);
    if (role != NetworkRole::Standalone && role != NetworkRole::Server && role != NetworkRole::Client)
        return std::nullopt;
    const auto* local = image + fiveAcPlayerRva;
    const auto localWho = read<uint16_t>(local);
    const auto localToken = static_cast<uint32_t>(localWho) + 1;
    const auto mounted = nativePlayerVehicle(image);
    if (read<uint32_t>(local + bridgePlayerVehicle) == vehicle.id &&
        (!mounted || occupancy.actors[static_cast<size_t>(mounted->seat)] != localToken))
        return std::nullopt;

    int32_t localRosterId = localWho;
    if (role == NetworkRole::Client) {
        // Welcome stores the server island index. Seat ingress exchanges the host
        // and local tokens, and the sender saturates raw tokens at 255.
        constexpr uintptr_t serverIslandRva = 0xc20d60;
        const auto island = read<int64_t>(image + serverIslandRva);
        if (localWho != 0 || island < 0 || island > 252)
            return std::nullopt;
        localRosterId = static_cast<int32_t>(island) + 1;
    }

    VehiclePassengerPlayers players;
    players.fill(-1);
    for (size_t seat = 0; seat < occupancy.seatCount; ++seat) {
        const auto token = occupancy.actors[seat];
        if (!token)
            continue;

        int32_t playerId = token - 1;
        if (token == localToken) {
            if (!mounted || mounted->id != vehicle.id || static_cast<size_t>(mounted->seat) != seat)
                return std::nullopt;
            playerId = localRosterId;
        } else if (role == NetworkRole::Client) {
            if (token >= 255)
                return std::nullopt;
            if (playerId == localRosterId)
                playerId = 0;
            if (!fiveAcClientRosterPlayer(image, static_cast<uint16_t>(playerId)))
                return std::nullopt;
        } else if (role != NetworkRole::Server ||
            !fiveAcServerPassenger(image, static_cast<uint16_t>(playerId), vehicle.id, seat)) {
            return std::nullopt;
        }

        if (std::find(players.begin(), players.begin() + seat, playerId) != players.begin() + seat)
            return std::nullopt;
        players[seat] = playerId;
    }
    return players;
}

bool nativeVehiclePartAccessible(const unsigned char* image, void* context, const VehicleState& vehicle, int64_t part) noexcept
{
    const bool eightE = eightELayout();
    if (!context || !image || (!deb8Layout() && !f95Layout() && !eightE))
        return false;
    const auto storage = nativeVehiclePart(image, vehicle, part);
    if (!storage || !storage->storage)
        return false;
    // The native nearby-loot scan calls this routine for each eligible part.
    using Access = bool (*)(const void*, int64_t, int64_t, void*);
    const auto access = eightE ? FamilyRva{0x5a4250, 0x1b4b70, 0x7a2a0, 0x206350, 0x1356e0}.current() : f95Layout() ? 0x146440 : 0x2441f0;
    const auto player = eightE ? familyPlayerRva.current() : f95Layout() ? f95PlayerRva : deb8PlayerRva;
    return reinterpret_cast<Access>(image + access)(image + player, vehicle.row, part, context);
}

uint32_t exploreVehiclePart(const unsigned char* image, void* context, const VehicleState& vehicle, int64_t part) noexcept
{
    if (!image || !context || (!deb8Layout() && !f95Layout()) || de755NetworkRole(image) != NetworkRole::Standalone)
        return 0;
    const auto storage = nativeVehiclePart(image, vehicle, part);
    if (!storage || !storage->storage)
        return 0;
    if (storage->inventory)
        return storage->inventory;
    using Open = uint32_t (*)(int64_t, int64_t, void*);
    return reinterpret_cast<Open>(image + (f95Layout() ? 0x147340 : 0x2450f0))(vehicle.row, part, context);
}
}
