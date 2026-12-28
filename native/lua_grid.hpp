#pragma once

#include "fork_corpses.hpp"
#include "fork_world.hpp"
#include "zombie_motion.hpp"
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

struct lua_State;

namespace pzre {
class LuaAnimals;
class LuaInventory;
class LuaMapObjects;
class LuaGrid {
public:
    void prepareVehicleItems(const Config& config);
    void expose(lua_State* l, LuaInventory& inventory, LuaAnimals& animals, int (*localPlayer)(lua_State*));
    void beginFrame(const unsigned char* image, void* context, int64_t generation, const PlayerState* player) noexcept;
    void refreshPlayerTile() noexcept;
    void endFrame() noexcept { image = nullptr; zombieImage = nullptr; context = nullptr; playerPosition = nullptr; }
    void retireZombies(lua_State* l) noexcept;
    void restoreDeb8ZombieHistory(lua_State* l);
    void saveDeb8ZombieHistory(lua_State* l);
    const std::vector<ZombieState>& zombieSnapshot();
    const ZombieState* findUpdatedZombie(uint32_t id, const void* collection);
    const ZombieState* zombieArgument(lua_State* l, int index);
    void pushZombie(lua_State* l, const ZombieState& zombie) const;
    // The name of the room holding a square, "" outside rooms or without town reads.
    std::string roomNameAt(int x, int y, int z) const;
    void pushCell(lua_State* l) const;
    void pushLocalPlayer(lua_State* l) const { localPlayer(l); }
    void pushPlayerVehicle(lua_State* l) const;
    void pushSquare(lua_State* l, double x, double y, double z) const;
    void pushKnownSquare(lua_State* l, double x, double y, double z) const;
    std::optional<std::array<int, 3>> inventoryFloor(lua_State* l, int index) const noexcept;
    const std::vector<uint32_t>& tileSprites(int x, int y, int z) const;
    bool isWindowObjectType(lua_State* l, int index, std::string_view type);
    void queuePlayerWindow(lua_State* l, int index, uint64_t world, bool frame);
    enum WalkFlag : unsigned char { Blocked = 1, NorthWall = 2, WestWall = 4 };
    unsigned char walkFlags(int x, int y, int z);
    void advanceZombiePaths(lua_State* l, float seconds);
    // Stock IsoObject answers for a class that is not a fire object (the metatable on top of the stack).
    static void exposeNonFireObjectMethods(lua_State* l);
    static void addVehicleExtents(lua_State* l, const unsigned char* image, uint16_t definition);

private:
    friend class LuaMapObjects;
    const unsigned char* image = nullptr;
    const unsigned char* zombieImage = nullptr;
    void* context = nullptr;
    int64_t generation = 0;
    std::vector<ZombieState> zombies;
    bool zombiesLoaded = false;
    uint64_t zombieMutation = 0;
    std::vector<std::pair<uint64_t, size_t>> zombiesByTile;
    bool zombieTilesIndexed = false;
    TownRoomIndex roomIndex;
    TileBuildingCache buildings;
    // Only copies survive a native query. Invalidate on every bridge frame.
    struct RoomCopy {
        int32_t id, building, z;
        std::string name;
        std::vector<TownRoomRect> rects;
    };
    int32_t scannedBuilding = -1;
    struct BuildingCopy {
        std::optional<TownBounds> bounds;
        std::vector<RoomCopy> rooms;
    };
    std::unordered_map<int32_t, BuildingCopy> buildingBatch;
    std::optional<RoomCopy> lastRoom;
    std::optional<TownBounds> scannedBounds;
    std::vector<RoomCopy> scannedRooms;
    size_t selectedRoom = 0;
    void scanBuilding(int32_t id);
    std::optional<TownRoom> roomDefinition(int32_t id);
    std::optional<uint64_t> playerTile;
    const PlayerState* playerPosition = nullptr;
    std::vector<VehicleState> vehicles;
    std::unordered_map<uint32_t,int64_t> scriptVehicles;
    unsigned placedThisFrame = 0;
    struct PartCapacity { float maximum; bool scales; };
    std::unordered_map<uint16_t, PartCapacity> vehicleItemCapacities;
    float partCapacity(const NativeVehiclePart& part) const noexcept;
    bool vehiclesLoaded = false;
    // Each vehicle's parts, read once per frame like `vehicles` (Lua has no part setters on these builds).
    std::unordered_map<uint32_t, std::vector<std::optional<NativeVehiclePart>>> vehiclePartCache;
    bool vehiclePartsLoaded = false;
    std::vector<NativeCorpse> corpses;
    bool corpsesLoaded = false;
    LuaInventory* inventory = nullptr;
    LuaMapObjects* mapObjects = nullptr;
    int (*localPlayer)(lua_State*) = nullptr;
    struct CachedTile {
        std::vector<uint32_t> sprites;
        std::optional<unsigned char> walkFlags;
        bool spritesLoaded = false;
    };
    mutable std::unordered_map<uint64_t, CachedTile> tileStacks;
    std::unordered_map<uint32_t, std::string> spriteNames;
    std::unordered_map<std::string, uint32_t> spriteIds;
    std::unordered_map<uint32_t, std::string> syntheticSpriteNames;
    std::unordered_map<std::string, uint32_t> syntheticSpriteIds;
    std::unordered_map<uint32_t, std::map<std::string, std::string, std::less<>>> spritePropertyEdits;
    uint32_t nextSyntheticSprite = 0x80000000;
    size_t spriteIdCount = 0;
    std::unordered_map<uint32_t, unsigned char> spriteWalkFlags;

    const unsigned char* tileImage() const noexcept { return deb8Layout() ? zombieImage : image; }
    bool solidFloor(int x, int y, int z) const noexcept;
    bool tileHasSpriteProperty(int x, int y, int z, std::string_view key);
    bool hasTileOccupants(int x, int y, int z);
    void loadZombies();
    void indexZombieTiles();
    void loadVehicles();
    void exposeVehicles(lua_State* l);
    void pushVehicleList(lua_State* l) const;
    void pushVehicle(lua_State* l, uint32_t id) const;
    void pushVehiclePart(lua_State* l, int vehicle, uint32_t id, int64_t part) const;
    void pushVehicleOnSquare(lua_State* l, int x, int y, int z);
    bool canReachVehiclePart(const VehicleState& vehicle, int64_t part) const;
    const std::vector<std::optional<NativeVehiclePart>>& cachedVehicleParts(const VehicleState& vehicle);
    static int vehicleList(lua_State* l);
    static int vehicleListQuery(lua_State* l);
    static int vehicleIteratorQuery(lua_State* l);
    static int vehicleValue(lua_State* l);
    static int vehicleById(lua_State* l);
    static int vehicleContainer(lua_State* l);
    static int vehiclePartValue(lua_State* l);
    static int cell(lua_State* l);
    static int addCellTileObject(lua_State* l);
    static int world(lua_State* l);
    static int worldName(lua_State* l);
    static int setDrawWorld(lua_State* l);
    static int worldSeed(lua_State* l);
    void exposeZombies(lua_State* l);
    void pushZombieList(lua_State* l) const;
    void pushMovingObjects(lua_State* l, int x, int y, int z);
    static int zombieList(lua_State* l);
    static int zombieListSize(lua_State* l);
    static int zombieListGet(lua_State* l);
    static int createZombie(lua_State* l);
    static int editZombie(lua_State* l);
    static int zombiePath(lua_State* l);
    static int zombieModData(lua_State* l);
    static int zombieValue(lua_State* l);
    static int zombieAttachments(lua_State* l);
    static int zombieAttachmentList(lua_State* l);
    static int zombieAttachmentValue(lua_State* l);
    static int zombieHumanVisual(lua_State* l);
    static int zombieSkinTexture(lua_State* l);
    static int zombieVisualList(lua_State* l);
    static int zombieHair(lua_State* l);
    static int zombieResetModel(lua_State* l);
    static int zombieMotion(lua_State* l);
    static int zombiePosture(lua_State* l);
    static int zombieVariable(lua_State* l);
    static int zombieSetVariable(lua_State* l);
    static int deb8ZombieVariable(lua_State* l);
    static int deb8ZombieSetVariable(lua_State* l);
    static int zombieSlotSet(lua_State* l);
    static int zombieSlotValue(lua_State* l);
    static int cameraCharacter(lua_State* l);
    static int square(lua_State* l);
    static int cellDrag(lua_State* l);
    static int adjacent(lua_State* l);
    static int chunk(lua_State* l);
    static int chunkSquare(lua_State* l);
    static int chunkField(lua_State* l);
    static int floor(lua_State* l);
    static int squareFloorWeight(lua_State* l);
    static int squareAddWorldItem(lua_State* l);
    static int squareRemoveWorldItem(lua_State* l);
    static int exterior(lua_State* l);
    static int squareLocation(lua_State* l);
    static int worldObjects(lua_State* l);
    static int squareObjects(lua_State* l);
    static int movingObjects(lua_State* l);
    static int staticMovingObjects(lua_State* l);
    static int corpseValue(lua_State* l);
    void exposeCorpses(lua_State* l);
    void loadCorpses();
    void pushCorpse(lua_State* l, uint32_t id) const;
    enum class WindowObjectKind : unsigned char { Pane, Frame, Thumpable };
    struct WindowObject { ZombieWindowEdge edge; WindowObjectKind kind; };
    std::optional<WindowObject> windowObject(lua_State* l, int index);
    std::optional<WindowObject> windowSprite(uint32_t sprite, int x, int y, int z);
    void pushWindowObject(lua_State* l, int squareIndex, int x, int y, int z, bool north, WindowObjectKind kind);
    static int windowBetween(lua_State* l);
    static int windowValue(lua_State* l);
    static int squareTerrain(lua_State* l);
    static int squareEdge(lua_State* l);
    void exposeTileObjects(lua_State* l);
    void exposeTileSprites(lua_State* l);
    void pushTileObjects(lua_State* l, int x, int y, int z, int squareIndex = 1) const;
    void pushTileObjectSnapshot(lua_State* l, int x, int y, int z) const;
    std::optional<uint32_t> tileObjectSprite(lua_State* l, int index) const;
    std::string_view spriteName(uint32_t id);
    std::optional<uint32_t> spriteId(std::string_view name);
    std::optional<uint32_t> spriteArgument(lua_State* l, int argument);
    std::optional<std::string_view> tileProperty(uint32_t sprite, std::string_view key);
    bool editTileObject(lua_State* l, int object, int list, uint32_t sprite, bool special = false);
    void invalidateTile(int x, int y, int z) noexcept;
    static int tileObjectList(lua_State* l);
    static int tileObjectValue(lua_State* l);
    static int tileFluidValue(lua_State* l);
    static int tileObjectNew(lua_State* l);
    static int mutateTileSquare(lua_State* l);
    static int spriteValue(lua_State* l);
    static int spriteSlope(lua_State* l);
    static int spriteByName(lua_State* l);
    static int addSprite(lua_State* l);
    static int spriteManager(lua_State* l);

    static int locationDefinition(lua_State* l);
    static int roomName(lua_State* l);
    static int roomBounds(lua_State* l);
    static int freeTile(lua_State* l);
    static int metaIntersections(lua_State* l);
    static int roomBuilding(lua_State* l);
    static int buildingBounds(lua_State* l);
    static int buildingRooms(lua_State* l);
    static int roomListSize(lua_State* l);
    static int roomListGet(lua_State* l);
    static int hasFlag(lua_State* l);
    static int modData(lua_State* l);
    static int coordinate(lua_State* l);
};

bool spriteHasTileProperty(const unsigned char* image, uint32_t sprite, std::string_view key);
}
