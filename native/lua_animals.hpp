#pragma once

#include "runtime.hpp"
#include <map>
#include <set>

struct lua_State;

namespace pzre {
class LuaGrid;

class LuaAnimals {
public:
    explicit LuaAnimals(LuaGrid& grid) : grid(grid) {}
    static bool supported() noexcept;
    struct ActorState {
        uint32_t id;
        std::string_view type;
        std::string_view name;
        int age, stageAge;
        float x, y, z, health, size, forwardX, forwardY, weight, stress, trailerBaseSize;
        bool active, moving, running, wild, female, baby;
        bool movementBlocked, pathQueued, pathFailed, fleeZombies;
    };
    static bool isAnimalHandle(lua_State* l, int index) noexcept;
    static bool pushWalkActor(lua_State* l, uint32_t id, int64_t revision);
    static std::optional<ActorState> actorState(lua_State* l, int index) noexcept;
    static bool pushActorModData(lua_State* l, int index);
    static bool setActorDirection(lua_State* l, int index, float x, float y) noexcept;
    static bool setActorPath(lua_State* l, int index, int x, int y, int z) noexcept;
    static bool setActorMovementBlocked(lua_State* l, int index, bool blocked) noexcept;
    static bool setActorRunning(lua_State* l, int index, bool running) noexcept;
    void expose(lua_State* l, int cell);
    void readRanches(const fs::path& file);
    void beginFrame(const unsigned char* image, void* context, const PlayerState& player) noexcept;
    void endFrame() noexcept { image = nullptr; context = nullptr; }
    void load(lua_State* l);
    void save(lua_State* l) const;
    void step(lua_State* l, float seconds);
    void clear() noexcept;
    void readVisuals(std::vector<AnimalVisual>& visuals) const;

private:
    struct Tile {
        int x;
        int y;
        int z;
        bool operator==(const Tile& other) const noexcept { return x == other.x && y == other.y && z == other.z; }
    };

    struct Animal {
        uint32_t id = 0;
        std::string type;
        std::string breed;
        std::string name;
        std::string bodyModel;
        std::string bodyTexture;
        std::string animset;
        float x = 0;
        float y = 0;
        float facing = -0.78539816f;
        float animationSeconds = 0;
        AnimalPose pose = AnimalPose::Idle;
        int z = 0;
        Tile home{};
        float size = 1;
        float maxSize = 1;
        float health = 100;
        float age = 0;
        float weight = 1;
        float trailerBaseSize = 0;
        float hunger = 0;
        float thirst = 0;
        float stress = 0;
        float hungerRate = 0;
        float thirstRate = 0;
        float healthLoss = 0;
        float hungerBoost = 1;
        float thirstBoost = 1;
        float acceptance = 0;
        float petCooldown = 0;
        int stageAge = -1;
        std::string feedAnim;
        bool female = false;
        bool baby = false;
        bool wild = false;
        bool roams = false;
        bool running = false;
        bool active = false;
        bool canFeed = false;
        bool canPet = false;
        bool invincible = false;
        bool movementBlocked = false;
        bool javaMovement = false;
        bool fleeZombies = false;
        std::optional<Tile> goal;
        std::vector<Tile> route;
        size_t waypoint = 0;
        float nextSearch = 0;
        float wanderIn = 2;
        unsigned failedPaths = 0;
        uint32_t random = 1;
    };

    struct Ranch {
        std::string rule;
        std::string key;
        Tile origin;
        int width;
        int height;
    };

    LuaGrid& grid;
    const unsigned char* image = nullptr;
    void* context = nullptr;
    PlayerState player{};
    std::map<uint32_t, Animal> animals;
    uint32_t nextId = 1;
    int64_t revision = 0;
    bool writable = true;
    std::optional<double> previousHours;
    std::vector<Ranch> ranches;
    std::set<std::string> populatedRanches;
    float nextRanchScan = 0;
    mutable std::vector<uint32_t> visible;
    mutable bool visibleDirty = true;

    void refreshVisible() const;
    void pushAnimal(lua_State* l, uint32_t id) const;
    Animal& checkAnimal(lua_State* l, const char* className);
    static Animal* findActor(lua_State* l, int index) noexcept;
    static LuaAnimals& host(lua_State* l);
    static int create(lua_State* l);
    static int remove(lua_State* l);
    static int collect(lua_State* l);
    static int list(lua_State* l);
    static int listQuery(lua_State* l);
    static int get(lua_State* l);
    static int set(lua_State* l);
    static int stats(lua_State* l);
    static int data(lua_State* l);
    static int blockMovement(lua_State* l);
    static int pet(lua_State* l);
    bool initialize(lua_State* l, Animal& animal);
    void populateRanches(lua_State* l, float dt);
    bool populateRanch(lua_State* l, const Ranch& ranch, int definitions);
    std::vector<Tile> findRoute(float x, float y, Tile from, Tile to);
    bool clearRoute(float x, float y, Tile from, Tile to);
    bool canStep(Tile from, Tile to);
    static void queuePath(Animal& animal, Tile target) noexcept;
    void chooseWander(Animal& animal);
    bool prepareRoute(Animal& animal, float dt, unsigned& routeBudget);
    bool move(lua_State* l, Animal& animal, float dt, unsigned& routeBudget);
    bool advanceRoute(Animal& animal, float dt);
};
}
