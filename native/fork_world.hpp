#pragma once

#include "runtime.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace pzre {
enum class ZombieMode : uint8_t {
    Idle, Walk, Toward, Path, Lunge, Turn, Attack, Thump, Climb, Stagger, Eat, Fall,
    Ground, GetUp, AttackVehicle, GetDown, Falling, FakeDead, Unknown = 0xff
};
enum class ZombieClimb : uint8_t { None, Fence, Window };

struct ZombieState {
    uint32_t id;
    float x;
    float y;
    float z;
    bool dead;
    float health;
    const void* collection = nullptr;
    ZombieMode mode = ZombieMode::Unknown;
    bool nativeBiteDone = false;
    ZombieClimb climb = ZombieClimb::None;
    bool crawling = false;
    bool fakeDead = false;
    bool targetsLocalPlayer = false;
    bool targetLocationKnown = false;
    float facingX = 0.f;
    float facingY = 0.f;
    bool female = false;
    int32_t outfitId = 0;
    uint32_t outfitSeed = 0;
    int64_t row = -1;
    bool willCrawl = false;
    uint32_t jawItem = 0;
    bool fallOnFront = false;
};

struct ZombieCombatTarget {
    unsigned char* collection;
    int32_t row;
    uint32_t id;
    float x;
    float y;
    float z;
    float facingX;
    float facingY;
};

struct VehicleState {
    uint32_t id;
    uint32_t towing;
    uint32_t towedBy;
    float x;
    float y;
    float z;
    uint16_t definition;
    uint8_t skin;
    bool engineRunning;
    int64_t row = -1;
    struct Footprint {
        float halfWidth, halfLength;
        float centerX, centerY;
        float axisX, axisY;
    };
    std::optional<Footprint> footprint;
    float speedKmHour = 0.f;
};

struct NativeVehiclePart {
    std::string_view name;
    uint32_t inventory;
    bool storage;
    int16_t seat;
    uint16_t installedItem;
    uint8_t condition;
    float amount;
    std::string_view area;
    float capacity = 0.f;
    bool open = false;
    bool locked = false;
};

struct WorkshopSeat {
    std::array<float, 3> inside, outside;
    std::string_view door;
};
std::optional<WorkshopSeat> workshopSeat(const unsigned char* image, const VehicleState& vehicle, int seat) noexcept;
enum class PartEdit { Condition, Amount, Open, Locked, Repair };
bool editVehiclePart(const unsigned char* image, const VehicleState& vehicle, int64_t index, PartEdit op, float value, float capacity) noexcept;
std::optional<std::array<float,4>> vehicleScriptArea(const unsigned char* image, uint16_t id, std::string_view name) noexcept;
std::optional<float> vehicleScriptForce(const unsigned char* image, uint16_t id) noexcept;
uint32_t placeScriptVehicle(const unsigned char* image, void* context, std::string_view name,
                            float x, float y, float z, float degrees, int skin) noexcept;
enum class VehicleEdit { Position, Remove, Awake, Headlights, Engine };
bool editScriptVehicle(const unsigned char* image, void* context, const VehicleState& vehicle,
                       VehicleEdit edit, float x, float y, float angle) noexcept;

struct NativeVehicleDashboard {
    uint32_t keyId;
    float rpm;
    float regulatorSpeed;
    int8_t gear;
    uint8_t engine;
    bool headlights;
    bool regulator;
    bool ignition;
    bool hotwired;
    uint8_t quality;
    float power;
};

struct NativeVehicleScript {
    std::string_view name;
    float wheelFriction;
    float suspensionDamping;
    float suspensionCompression;
};

struct VehicleSeat {
    uint32_t id;
    int8_t seat;
};

struct VehicleOccupancy {
    std::array<uint16_t, 8> actors{};
    size_t seatCount = 0;
    bool available = false;
};

using VehiclePassengerPlayers = std::array<int32_t, 8>;

struct TownRoomRect {
    int32_t x, y, w, h;
};

struct TownRoom {
    int32_t building;
    std::string_view name;
    int32_t z;
    const TownRoomRect* rects;
    size_t rectCount;
};

struct TownRoomIndex {
    static constexpr int bucket = 128;
    static constexpr int columns = 262144 / bucket;
    std::unordered_map<int, std::vector<int32_t>> rooms;
    void build(const unsigned char* image);
    std::vector<int32_t> intersect(const unsigned char* image, int x, int y, int w, int h, bool buildings) const;
};

// Room membership is stable within a frame. Keep IDs only, and always
// query the live tile first so unloaded or changed squares stay visible.
struct TileBuildingCache {
    struct Entry { int32_t room = -1, building = -1; };
    std::array<Entry, 128> entries{};
    int32_t lookup(const unsigned char* image, int x, int y, int z, void* context) noexcept;
};

struct TownRoomIds {
    const int32_t* data;
    size_t size;
};

struct TownBounds {
    int64_t x;
    int64_t y;
    int64_t w;
    int64_t h;
};

struct TownChunkGeometry {
    int minLevel;
    int maxLevel;
    uint64_t stamp;
};

struct TownTileSurface {
    bool floor;
    bool solid;
    bool northBoundary;
    bool westBoundary;
    uint8_t stair;
    bool exterior;
    bool water;
};

std::optional<PlayerState> de755Player(const unsigned char* image, void* context) noexcept;
std::optional<VehicleSeat> nativePlayerVehicle(const unsigned char* image) noexcept;
NetworkRole de755NetworkRole(const unsigned char* image) noexcept;
std::optional<bool> de755TileFloor(const unsigned char* image, int x, int y, int z, void* context) noexcept;
bool townGridSquareExists(const unsigned char* image, int x, int y, int z, void* context) noexcept;
std::optional<TownTileSurface> townTileSurface(const unsigned char* image, int x, int y, int z,
    void* context) noexcept;
bool townBlockedBetween(const unsigned char* image, void* context, int x, int y, int toX, int toY, int z) noexcept;
bool townTileHasStairs(const unsigned char* image, int x, int y, int z, void* context) noexcept;
float townTileApparentZ(const unsigned char* image, int x, int y, int z, float localX, float localY,
    void* context) noexcept;
bool de755TownChunkLoaded(const unsigned char* image, int chunkX, int chunkY, void* context) noexcept;
std::optional<TownChunkGeometry> townChunkGeometry(const unsigned char* image, int chunkX, int chunkY,
    void* context) noexcept;
std::optional<uint8_t> de755TownContainerSlot(const unsigned char* image, int x, int y, int z,
    uint32_t sprite, uint32_t occurrence, void* context) noexcept;
void readDe755TileSprites(const unsigned char* image, int x, int y, int z, void* context,
    std::vector<uint32_t>& sprites);
std::string_view de755SpriteName(const unsigned char* image, uint32_t id) noexcept;
size_t townSpriteNameCount(const unsigned char* image) noexcept;
std::optional<int32_t> de755TileRoom(const unsigned char* image, int x, int y, int z, void* context) noexcept;
std::optional<TownRoom> de755Room(const unsigned char* image, int32_t id) noexcept;
TownRoomIds de755BuildingRooms(const unsigned char* image, int32_t id) noexcept;
std::optional<TownBounds> de755BuildingBounds(const unsigned char* image, int32_t id) noexcept;
void readDe755Zombies(const unsigned char* image, void* context, std::vector<ZombieState>& zombies);
std::optional<uint32_t> createWorkshopZombie(const unsigned char* image, void* context, float x, float y,
    float z, float facingX, float facingY) noexcept;
enum class ZombieEdit { X, Y, Z, Facing, Health, Female, Useless, ClearTarget, Remove };
bool editWorkshopZombie(const unsigned char* image, void* context, ZombieState& actor, ZombieEdit edit,
    float value, float second = 0.f) noexcept;
void finishWorkshopZombieStep(const unsigned char* image, void* collection, void* context) noexcept;
void resetWorkshopZombies() noexcept;
bool workshopZombieControlled(uint32_t id) noexcept;
bool workshopZombieRetired(uint32_t id) noexcept;
void clearWorkshopRetirements() noexcept;
std::optional<uint32_t> createFiveAcZombie(const unsigned char* image, void* context, float x, float y,
    float z, float facingX, float facingY) noexcept;
bool removeFiveAcZombie(const unsigned char* image, void* context, uint32_t id) noexcept;
bool hasFiveAcZombie(const unsigned char* image, uint32_t id) noexcept;
bool faceFiveAcZombie(const unsigned char* image, uint32_t id, float x, float y) noexcept;
bool changeFiveAcZombieFall(const unsigned char* image, void* context, uint32_t id, bool orientationOnly,
    bool enabled) noexcept;
bool positionFiveAcZombie(const unsigned char* image, uint32_t id, float x, float y, float z) noexcept;
bool setFiveAcZombieHealth(const unsigned char* image, uint32_t id, float health) noexcept;
bool setFiveAcZombieOutfit(const unsigned char* image, uint32_t id, uint32_t outfit, uint32_t seed,
    bool initialized) noexcept;
void forgetFiveAcLocalZombieTargets(const unsigned char* player, const void* players, void* collection) noexcept;
bool deb8ZombieHasPlayerOrigin(const unsigned char* image, uint32_t id) noexcept;
bool deb8ZombieHasWornItems(const unsigned char* image, uint32_t id) noexcept;
bool deb8ZombieOnFloor(const unsigned char* image, void* context, const ZombieState& zombie) noexcept;
bool setDeb8ZombiePosture(const unsigned char* image, void* context, ZombieState& zombie,
    std::optional<bool> crawling, std::optional<bool> canWalk) noexcept;
std::optional<ZombieCombatTarget> findEf4ZombieCombatTarget(const unsigned char* image, void* context,
    uint32_t id, float x, float y) noexcept;
std::optional<float> readEf4ZombieCombatHealth(const ZombieCombatTarget& target) noexcept;
bool ef4ZombieOnFloor(const unsigned char* image, void* context, const ZombieCombatTarget& target) noexcept;
void readNativeVehicles(const unsigned char* image, std::vector<VehicleState>& vehicles);
bool ef4PointUnderVehicle(const unsigned char* image, void* context, const std::vector<VehicleState>& vehicles,
    float x, float y, float z) noexcept;
std::string_view nativeVehicleScriptName(const unsigned char* image, uint16_t definition) noexcept;
std::vector<std::pair<uint16_t, std::string_view>> nativeVehicleScriptNames(const unsigned char* image);
std::optional<std::array<float, 3>> nativeVehicleExtents(const unsigned char* image, uint16_t definition) noexcept;
std::optional<NativeVehicleScript> nativeVehicleScript(const unsigned char* image, uint32_t id) noexcept;
std::optional<float> nativeVehicleSpeedKmHour(const unsigned char* image, uint32_t id) noexcept;
bool vehicleIntersectsTile(const VehicleState& vehicle, int x, int y, int z) noexcept;
int nativeVehiclePartCount(const unsigned char* image, const VehicleState& vehicle) noexcept;
VehicleOccupancy nativeVehicleOccupancy(const unsigned char* image, const VehicleState& vehicle) noexcept;
std::optional<VehiclePassengerPlayers> nativeVehiclePassengerPlayers(const unsigned char* image,
    const VehicleState& vehicle, const VehicleOccupancy& occupancy) noexcept;
std::optional<NativeVehiclePart> nativeVehiclePart(const unsigned char* image, const VehicleState& vehicle,
    int64_t index) noexcept;
std::optional<NativeVehicleDashboard> nativeVehicleDashboard(const unsigned char* image, const VehicleState& vehicle) noexcept;
std::optional<float> nativeVehicleFuelArea(const unsigned char* image, const VehicleState& vehicle) noexcept;
bool nativeVehiclePartAccessible(const unsigned char* image, void* context, const VehicleState& vehicle, int64_t part) noexcept;
uint32_t exploreVehiclePart(const unsigned char* image, void* context, const VehicleState& vehicle, int64_t part) noexcept;
}
