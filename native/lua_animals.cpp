#include "lua_animals.hpp"
#include "java_lua.hpp"
#include "lua_grid.hpp"
#include "lua_mod_data.hpp"
#include "lua.h"
#include "lauxlib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <queue>
#include <sstream>
#include <unordered_map>

namespace pzre {
namespace {
constexpr char animalClass[] = "pzre.IsoAnimal";
constexpr char animalListClass[] = "pzre.AnimalList";
constexpr char animalStatsClass[] = "pzre.AnimalStats";
constexpr char animalDataClass[] = "pzre.AnimalData";
constexpr char animalBehaviorClass[] = "pzre.AnimalBehavior";
constexpr char saveKey[] = "pzre.animal-world";
constexpr int saveVersion = 1;
constexpr int worldEdge = 8192 * 8;
constexpr unsigned maxRouteNodes = 768;
constexpr int maxRouteLength = 48;
char cacheKey, listKey, breedKey, hostKey;

struct Handle {
    int64_t revision;
    uint32_t id;
};

enum class ListQuery { Size, Empty, Get, Contains };
enum class Field { Id, Type, Breed, Name, X, Y, Z, ForwardX, ForwardY, Square, Cell, ModData, Health, Animal, Dead,
    Wild, Female, Baby, Age, Size, Moving, Running, Exists, Stats, Data, Behavior,
    Hunger, Thirst, Stress, FeedAnimation, CanFeed, CanPet, Invincible, HungerBoost, ThirstBoost,
    Acceptance, PetTimer, PetReady };
enum class Action { Add, Remove, Name, X, Y, Z, Direction, Health, Wild, Run, Path, CancelPath, Invincible, Stress };
enum class StatOperation { Get, Set, Add, Remove };
enum class DataOperation { Size, MaxSize, Age, Weight, SetAge, SetWeight };

bool validPosition(double x, double y, double z) noexcept
{
    return x >= 0 && y >= 0 && x < worldEdge && y < worldEdge && z >= -32 && z < 32;
}

bool setFacing(float& facing, double x, double y) noexcept
{
    if (!std::isfinite(x) || !std::isfinite(y))
        return false;
    if (x != 0 || y != 0)
        facing = static_cast<float>(std::atan2(x, -y));
    return true;
}

void pushAnimalView(lua_State* l, int slot, const char* className)
{
    if (lua_getiuservalue(l, 1, slot) == LUA_TUSERDATA)
        return;
    lua_pop(l, 1);
    auto* view = static_cast<Handle*>(lua_newuserdatauv(l, sizeof(Handle), 0));
    *view = *static_cast<const Handle*>(lua_touserdata(l, 1));
    luaL_setmetatable(l, className);
    lua_pushvalue(l, -1);
    lua_setiuservalue(l, 1, slot);
}

std::string_view readText(lua_State* l, int index)
{
    size_t length = 0;
    const auto* value = lua_type(l, index) == LUA_TSTRING ? lua_tolstring(l, index, &length) : nullptr;
    return value ? std::string_view(value, length) : std::string_view{};
}

void rawField(lua_State* l, int table, const char* field)
{
    table = lua_absindex(l, table);
    lua_pushstring(l, field);
    lua_rawget(l, table);
}

std::string stringField(lua_State* l, int table, const char* field)
{
    rawField(l, table, field);
    std::string value(readText(l, -1));
    lua_pop(l, 1);
    return value;
}

double numberField(lua_State* l, int table, const char* field, double fallback)
{
    rawField(l, table, field);
    int present = 0;
    const double value = lua_tonumberx(l, -1, &present);
    lua_pop(l, 1);
    return present && std::isfinite(value) ? value : fallback;
}

bool boolField(lua_State* l, int table, const char* field)
{
    rawField(l, table, field);
    const bool value = lua_toboolean(l, -1) != 0;
    lua_pop(l, 1);
    return value;
}

void setNumber(lua_State* l, const char* key, double value)
{
    lua_pushnumber(l, value);
    lua_setfield(l, -2, key);
}

void setString(lua_State* l, const char* key, const std::string& value)
{
    lua_pushlstring(l, value.data(), value.size());
    lua_setfield(l, -2, key);
}

void setBool(lua_State* l, const char* key, bool value)
{
    lua_pushboolean(l, value);
    lua_setfield(l, -2, key);
}

void pushDefinition(lua_State* l, const std::string& type)
{
    const int top = lua_gettop(l);
    lua_pushglobaltable(l);
    rawField(l, -1, "AnimalDefinitions");
    if (lua_istable(l, -1)) {
        rawField(l, -1, "animals");
        if (lua_istable(l, -1)) {
            rawField(l, -1, type.c_str());
            lua_replace(l, top + 1);
            lua_settop(l, top + 1);
            return;
        }
    }
    lua_settop(l, top);
    lua_pushnil(l);
}

std::string modDataKey(uint32_t id)
{
    return "animal:" + std::to_string(id);
}

uint32_t nextRandom(uint32_t& seed) noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

constexpr char definitionsLua[] = R"lua(
local definitions = { animals = {}, breeds = {}, stages = {}, genome = {} }
AnimalDefinitions = definitions

local breed = {}
breed.__index = breed
function breed:getName() return self.name end
function breed:getTexture() return self.spec and self.spec.texture end
local function makeBreed(name, spec)
    return setmetatable({ name = name, spec = spec }, breed)
end

local definition = {}
definition.__index = definition
function definition:getAnimalType() return self.animalType end
function definition:getBreedByName(name)
    local spec = self.data.breeds and self.data.breeds[name]
    if spec then return makeBreed(spec.name or name, spec) end
end
function definition:getRandomBreed()
    local names = {}
    for name in pairs(self.data.breeds or {}) do names[#names + 1] = name end
    table.sort(names)
    if #names > 0 then return self:getBreedByName(names[ZombRand(#names) + 1]) end
end
function definitions.getDef(animalType)
    local data = definitions.animals[animalType]
    if data then return setmetatable({ animalType = animalType, data = data }, definition) end
end
return makeBreed
)lua";
}

LuaAnimals& LuaAnimals::host(lua_State* l)
{
    return *static_cast<LuaAnimals*>(lua_touserdata(l, lua_upvalueindex(1)));
}

bool LuaAnimals::supported() noexcept
{
    return de755WorldLayout() || fiveAcLayout();
}

bool LuaAnimals::isAnimalHandle(lua_State* l, int index) noexcept
{
    return luaL_testudata(l, index, animalClass) != nullptr;
}

bool LuaAnimals::pushWalkActor(lua_State* l, uint32_t id, int64_t revision)
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &hostKey);
    auto* world = static_cast<LuaAnimals*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    if (!world || !world->image || world->revision != revision)
        return false;
    const auto animal = world->animals.find(id);
    if (animal == world->animals.end() || !animal->second.active)
        return false;
    world->pushAnimal(l, id);
    return true;
}

LuaAnimals::Animal* LuaAnimals::findActor(lua_State* l, int index) noexcept
{
    const auto* handle = static_cast<const Handle*>(luaL_testudata(l, index, animalClass));
    if (!handle || networkRole() != NetworkRole::Standalone)
        return nullptr;
    lua_rawgetp(l, LUA_REGISTRYINDEX, &hostKey);
    auto* world = static_cast<LuaAnimals*>(lua_touserdata(l, -1));
    lua_pop(l, 1);
    if (!world || !world->image || world->revision != handle->revision)
        return nullptr;
    const auto found = world->animals.find(handle->id);
    return found == world->animals.end() ? nullptr : &found->second;
}

std::optional<LuaAnimals::ActorState> LuaAnimals::actorState(lua_State* l, int index) noexcept
{
    const auto* animal = findActor(l, index);
    if (!animal)
        return std::nullopt;
    return ActorState{animal->id, animal->type, animal->name, static_cast<int>(animal->age), animal->stageAge,
        animal->x, animal->y, static_cast<float>(animal->z), animal->health, animal->size,
        std::sin(animal->facing), -std::cos(animal->facing), animal->weight, animal->stress * 100.f,
        animal->trailerBaseSize, animal->active,
        !animal->movementBlocked && animal->waypoint < animal->route.size(),
        animal->running, animal->wild, animal->female, animal->baby, animal->movementBlocked,
        animal->goal.has_value(), animal->failedPaths >= 3, animal->fleeZombies};
}

bool LuaAnimals::pushActorModData(lua_State* l, int index)
{
    const auto* animal = findActor(l, index);
    if (!animal)
        return false;
    pushObjectModData(l, modDataKey(animal->id));
    return true;
}

bool LuaAnimals::setActorDirection(lua_State* l, int index, float x, float y) noexcept
{
    auto* animal = findActor(l, index);
    return animal && setFacing(animal->facing, x, y);
}

bool LuaAnimals::setActorPath(lua_State* l, int index, int x, int y, int z) noexcept
{
    auto* animal = findActor(l, index);
    if (!animal || !animal->active || animal->health <= 0 || !validPosition(x, y, z))
        return false;
    animal->javaMovement = true;
    queuePath(*animal, {x, y, z});
    return true;
}

bool LuaAnimals::setActorMovementBlocked(lua_State* l, int index, bool blocked) noexcept
{
    auto* animal = findActor(l, index);
    if (!animal || !animal->active)
        return false;
    animal->javaMovement = true;
    animal->movementBlocked = blocked;
    return true;
}

bool LuaAnimals::setActorRunning(lua_State* l, int index, bool running) noexcept
{
    auto* animal = findActor(l, index);
    if (!animal || !animal->active)
        return false;
    animal->running = running;
    return true;
}

void LuaAnimals::expose(lua_State* l, int cell)
{
    cell = lua_absindex(l, cell);
    lua_pushlightuserdata(l, this);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &hostKey);
    auto method = [l, this](const char* name, lua_CFunction call, auto property) {
        lua_pushlightuserdata(l, this);
        lua_pushinteger(l, static_cast<lua_Integer>(property));
        lua_pushcclosure(l, call, 2);
        lua_setfield(l, -2, name);
    };
    auto metatable = [l](const char* className, const char* name) {
        luaL_newmetatable(l, className);
        lua_pushstring(l, name);
        lua_setfield(l, -2, "__metatable");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
    };

    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, list, 1);
    lua_setfield(l, cell, "getAnimals");

    lua_newtable(l);
    method("new", create, 0);
    lua_setglobal(l, "IsoAnimal");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, create, 1);
    lua_setglobal(l, "addAnimal");
    lua_pushlightuserdata(l, this);
    lua_pushcclosure(l, remove, 1);
    lua_setglobal(l, "removeAnimal");

    if (lua_getglobal(l, "CharacterStat") == LUA_TNIL) {
        lua_pop(l, 1);
        lua_newtable(l);
        for (const auto* token : {"HUNGER", "THIRST", "STRESS"}) {
            lua_pushstring(l, token);
            lua_setfield(l, -2, token);
        }
        lua_setglobal(l, "CharacterStat");
    } else {
        lua_pop(l, 1);
    }

    metatable(animalStatsClass, "Stats");
    method("get", stats, StatOperation::Get);
    method("set", stats, StatOperation::Set);
    method("add", stats, StatOperation::Add);
    method("remove", stats, StatOperation::Remove);
    lua_pop(l, 1);

    metatable(animalDataClass, "AnimalData");
    method("getSize", data, DataOperation::Size);
    method("getMinSize", data, DataOperation::Size);
    method("getMaxSize", data, DataOperation::MaxSize);
    method("getAge", data, DataOperation::Age);
    method("getWeight", data, DataOperation::Weight);
    method("setAge", data, DataOperation::SetAge);
    method("setWeight", data, DataOperation::SetWeight);
    lua_pop(l, 1);

    metatable(animalBehaviorClass, "AnimalBehavior");
    method("setBlockMovement", blockMovement, 0);
    lua_pop(l, 1);

    metatable(animalListClass, "ArrayList");
    method("size", listQuery, ListQuery::Size);
    method("isEmpty", listQuery, ListQuery::Empty);
    method("get", listQuery, ListQuery::Get);
    method("contains", listQuery, ListQuery::Contains);
    lua_pop(l, 1);

    metatable(animalClass, "IsoAnimal");
    method("getAnimalID", get, Field::Id);
    method("getAnimalType", get, Field::Type);
    method("getBreed", get, Field::Breed);
    method("getCustomName", get, Field::Name);
    method("getX", get, Field::X);
    method("getY", get, Field::Y);
    method("getZ", get, Field::Z);
    method("getForwardDirectionX", get, Field::ForwardX);
    method("getForwardDirectionY", get, Field::ForwardY);
    method("getSquare", get, Field::Square);
    method("getCurrentSquare", get, Field::Square);
    method("getCell", get, Field::Cell);
    method("getModData", get, Field::ModData);
    method("getHealth", get, Field::Health);
    method("isAnimal", get, Field::Animal);
    method("isDead", get, Field::Dead);
    method("isWild", get, Field::Wild);
    method("isFemale", get, Field::Female);
    method("isBaby", get, Field::Baby);
    method("getAge", get, Field::Age);
    method("getAnimalSize", get, Field::Size);
    method("isMoving", get, Field::Moving);
    method("isAnimalMoving", get, Field::Moving);
    method("isRunning", get, Field::Running);
    method("isExistInTheWorld", get, Field::Exists);
    method("getStats", get, Field::Stats);
    method("getData", get, Field::Data);
    method("getBehavior", get, Field::Behavior);
    method("getHunger", get, Field::Hunger);
    method("getThirst", get, Field::Thirst);
    method("getStress", get, Field::Stress);
    method("getFeedByHandAnim", get, Field::FeedAnimation);
    method("canBeFeedByHand", get, Field::CanFeed);
    method("canBePet", get, Field::CanPet);
    method("isInvincible", get, Field::Invincible);
    method("getHungerBoost", get, Field::HungerBoost);
    method("getThirstBoost", get, Field::ThirstBoost);
    method("getAcceptanceLevel", get, Field::Acceptance);
    method("getPetTimer", get, Field::PetTimer);
    method("petTimerDone", get, Field::PetReady);
    method("petAnimal", pet, 0);
    method("addToWorld", set, Action::Add);
    method("removeFromWorld", set, Action::Remove);
    method("setCustomName", set, Action::Name);
    method("setX", set, Action::X);
    method("setY", set, Action::Y);
    method("setZ", set, Action::Z);
    method("setForwardDirection", set, Action::Direction);
    method("setHealth", set, Action::Health);
    method("setWild", set, Action::Wild);
    method("setRunning", set, Action::Run);
    method("setInvincible", set, Action::Invincible);
    method("changeStress", set, Action::Stress);
    method("pathToLocation", set, Action::Path);
    method("cancelPathFind", set, Action::CancelPath);
    method("__gc", collect, 0);
    lua_pop(l, 1);

    const int loaded = luaL_loadbufferx(l, definitionsLua, sizeof(definitionsLua) - 1, "Bridge animal definitions", "t");
    if (loaded == LUA_OK && lua_pcall(l, 0, 1, 0) == LUA_OK) {
        lua_rawsetp(l, LUA_REGISTRYINDEX, &breedKey);
    } else {
        log("Animal definitions could not initialize", lua_tostring(l, -1));
        lua_pop(l, 1);
    }
}

void LuaAnimals::beginFrame(const unsigned char* gameImage, void* gameContext, const PlayerState& localPlayer) noexcept
{
    if (fiveAcLayout() && networkRole() != NetworkRole::Standalone) {
        endFrame();
        previousHours.reset();
        return;
    }
    image = gameImage;
    context = gameContext;
    player = localPlayer;
    visibleDirty = true;
}

void LuaAnimals::readRanches(const fs::path& file)
{
    std::ifstream input(file);
    std::string line;
    while (std::getline(input, line)) {
        if (line.compare(0, 6, "Ranch ") != 0)
            continue;
        Ranch ranch{};
        std::istringstream fields(line.substr(6));
        auto& tile = ranch.origin;
        if (!(fields >> ranch.rule >> tile.x >> tile.y >> tile.z >> ranch.width >> ranch.height) ||
            !validPosition(tile.x, tile.y, tile.z) || ranch.width < 1 || ranch.height < 1 ||
            ranch.width > worldEdge - tile.x || ranch.height > worldEdge - tile.y)
            continue;
        ranch.key = ranch.rule + ":" + std::to_string(tile.x) + "," + std::to_string(tile.y) + "," +
            std::to_string(tile.z) + ":" + std::to_string(ranch.width) + "x" + std::to_string(ranch.height);
        ranches.push_back(std::move(ranch));
    }
}

void LuaAnimals::populateRanches(lua_State* l, float dt)
{
    if (ranches.empty() || !writable)
        return;
    nextRanchScan -= dt;
    if (nextRanchScan > 0)
        return;
    nextRanchScan = 0.5f;
    lua_pushglobaltable(l);
    rawField(l, -1, "RanchZoneDefinitions");
    lua_remove(l, -2);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        return;
    }
    rawField(l, -1, "type");
    if (lua_istable(l, -1)) {
        const auto definitions = lua_absindex(l, -1);
        for (const auto& ranch : ranches) {
            const auto& tile = ranch.origin;
            const float dx = std::abs(player.x - std::clamp(player.x, static_cast<float>(tile.x),
                static_cast<float>(tile.x + ranch.width)));
            const float dy = std::abs(player.y - std::clamp(player.y, static_cast<float>(tile.y),
                static_cast<float>(tile.y + ranch.height)));
            if (dx + dy <= 24.f && std::floor(player.z) == static_cast<float>(tile.z) &&
                populatedRanches.count(ranch.key) == 0 && populateRanch(l, ranch, definitions))
                populatedRanches.insert(ranch.key);
        }
    }
    lua_pop(l, 2);
}

bool LuaAnimals::populateRanch(lua_State* l, const Ranch& ranch, int definitions)
{
    const int top = lua_gettop(l);
    rawField(l, definitions, ranch.rule.c_str());
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        return false;
    }
    uint32_t seed = (static_cast<uint32_t>(ranch.origin.x) * 0x9e3779b9u ^
        static_cast<uint32_t>(ranch.origin.y) * 0x85ebca6bu) | 1u;
    rawField(l, -1, "possibleDef");
    if (lua_istable(l, -1) && lua_rawlen(l, -1) > 0) {
        const auto choice = static_cast<lua_Integer>(nextRandom(seed) % lua_rawlen(l, -1)) + 1;
        lua_rawgeti(l, -1, choice);
        const std::string key(readText(l, -1));
        lua_settop(l, top);
        rawField(l, definitions, key.c_str());
    } else {
        lua_pop(l, 1);
    }
    if (!lua_istable(l, -1)) {
        lua_settop(l, top);
        return false;
    }

    const int rule = lua_absindex(l, -1);
    const std::string female = stringField(l, rule, "femaleType");
    const std::string male = stringField(l, rule, "maleType");
    std::string breed = stringField(l, rule, "forcedBreed");
    auto quantity = [&](const char* minField, const char* maxField) {
        const int max = static_cast<int>(std::clamp(numberField(l, rule, maxField, 0), 0.0, 128.0));
        const int min = static_cast<int>(std::clamp(numberField(l, rule, minField, 0), 0.0, static_cast<double>(max)));
        return min + static_cast<int>(nextRandom(seed) % static_cast<uint32_t>(max - min + 1));
    };
    const int females = quantity("minFemaleNb", "maxFemaleNb");
    const int males = quantity("minMaleNb", "maxMaleNb");
    const double maleChance = numberField(l, rule, "maleChance", 100);
    const double babyChance = numberField(l, rule, "chanceForBaby", 0);
    pushDefinition(l, female);
    const std::string baby = lua_istable(l, -1) ? stringField(l, -1, "babyType") : std::string{};
    lua_settop(l, top);

    std::vector<Tile> used;
    auto spawn = [&](const std::string& type) {
        if (type.empty() || nextId > INT32_MAX)
            return false;
        const auto& origin = ranch.origin;
        for (int attempt = 0; attempt < 24; ++attempt) {
            const auto x = origin.x + static_cast<int>(nextRandom(seed) % static_cast<uint32_t>(ranch.width));
            const auto y = origin.y + static_cast<int>(nextRandom(seed) % static_cast<uint32_t>(ranch.height));
            const Tile tile{x, y, origin.z};
            if (std::find(used.begin(), used.end(), tile) != used.end() ||
                (grid.animalWalkFlags(x, y, tile.z) & LuaGrid::Blocked) != 0)
                continue;
            Animal animal;
            animal.id = nextId;
            animal.type = type;
            animal.breed = breed;
            animal.home = tile;
            if (!initialize(l, animal))
                return false;
            if (breed.empty()) breed = animal.breed;
            animal.active = true;
            animal.roams = true;
            animals.emplace(nextId++, std::move(animal));
            used.push_back(tile);
            visibleDirty = true;
            return true;
        }
        return false;
    };
    for (int i = 0; i < females; ++i) {
        if (spawn(female) && nextRandom(seed) % 100 < babyChance)
            spawn(baby);
    }
    for (int i = 0; i < males; ++i) {
        if (nextRandom(seed) % 100 < maleChance)
            spawn(male);
    }
    if (used.empty())
        return false;
    log("Populated native ranch", ranch.key.c_str());
    return true;
}

void LuaAnimals::clear() noexcept
{
    ++revision;
    animals.clear();
    visible.clear();
    visibleDirty = true;
    previousHours.reset();
    populatedRanches.clear();
    nextRanchScan = 0;
    nextId = 1;
    writable = true;
}

void LuaAnimals::refreshVisible() const
{
    if (!visibleDirty)
        return;
    visible.clear();
    for (const auto& [id, animal] : animals) {
        if (animal.active && de755TownChunkLoaded(image, static_cast<int>(animal.x) / 8,
            static_cast<int>(animal.y) / 8, context))
            visible.push_back(id);
    }
    visibleDirty = false;
}

void LuaAnimals::pushAnimal(lua_State* l, uint32_t id) const
{
    lua_rawgetp(l, LUA_REGISTRYINDEX, &cacheKey);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        lua_newtable(l);
        lua_newtable(l);
        lua_pushliteral(l, "v");
        lua_setfield(l, -2, "__mode");
        lua_setmetatable(l, -2);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &cacheKey);
    }
    lua_rawgeti(l, -1, id);
    const auto* cached = static_cast<const Handle*>(luaL_testudata(l, -1, animalClass));
    if (!cached || cached->revision != revision) {
        lua_pop(l, 1);
        auto* handle = static_cast<Handle*>(lua_newuserdatauv(l, sizeof(Handle), 3));
        *handle = {revision, id};
        luaL_setmetatable(l, animalClass);
        lua_pushvalue(l, -1);
        lua_rawseti(l, -3, id);
    }
    lua_remove(l, -2);
}

LuaAnimals::Animal& LuaAnimals::checkAnimal(lua_State* l, const char* className)
{
    const auto handle = *static_cast<const Handle*>(luaL_checkudata(l, 1, className));
    const auto record = animals.find(handle.id);
    if (!image || handle.revision != revision || record == animals.end())
        luaL_error(l, "Animal is no longer active in this world");
    return record->second;
}

int LuaAnimals::create(lua_State* l)
{
    auto& world = host(l);
    world.grid.pushCell(l);
    const bool liveCell = !lua_isnil(l, -1) && lua_rawequal(l, 1, -1);
    lua_pop(l, 1);
    if (!world.image || !liveCell || !world.writable || networkRole() != NetworkRole::Standalone)
        return luaL_error(l, "Animal creation requires an active standalone world");
    const double x = luaL_checknumber(l, 2);
    const double y = luaL_checknumber(l, 3);
    const double z = luaL_checknumber(l, 4);
    if (!validPosition(x, y, z))
        return luaL_error(l, "Animal position is outside the map");
    if (world.nextId > INT32_MAX)
        return luaL_error(l, "No animal IDs remain in this world");

    Animal animal;
    animal.id = world.nextId;
    animal.type = luaL_checkstring(l, 5);
    if (lua_istable(l, 6))
        animal.breed = stringField(l, 6, "name");
    else
        animal.breed = readText(l, 6);
    animal.home = {static_cast<int>(x), static_cast<int>(y), static_cast<int>(std::floor(z))};
    if (!world.initialize(l, animal))
        return luaL_error(l, "Unknown animal type '%s'", animal.type.c_str());
    if (lua_toboolean(l, 7))
        animal.health = 0;
    const uint32_t id = animal.id;
    world.animals.emplace(id, std::move(animal));
    ++world.nextId;
    world.pushAnimal(l, id);
    return 1;
}

bool LuaAnimals::initialize(lua_State* l, Animal& animal)
{
    pushDefinition(l, animal.type);
    if (!lua_istable(l, -1)) {
        lua_pop(l, 1);
        return false;
    }
    animal.x = static_cast<float>(animal.home.x) + 0.5f;
    animal.y = static_cast<float>(animal.home.y) + 0.5f;
    animal.z = animal.home.z;
    animal.random = (animal.id * 0x9e3779b9u) | 1u;
    animal.wanderIn = 4.f + static_cast<float>(animal.random % 650) * 0.01f;
    animal.female = boolField(l, -1, "female");
    animal.wild = boolField(l, -1, "wild");
    animal.baby = numberField(l, -1, "animalSize", 0) == 1;
    animal.size = static_cast<float>(std::clamp(numberField(l, -1, "minSize", 1), 0.1, 4.0));
    animal.maxSize = static_cast<float>(std::clamp(numberField(l, -1, "maxSize", animal.size),
        static_cast<double>(animal.size), 4.0));
    animal.weight = static_cast<float>(std::max(0.01, numberField(l, -1, "minWeight", 1)));
    animal.trailerBaseSize = static_cast<float>(numberField(l, -1, "trailerBaseSize", 0));
    animal.age = static_cast<float>(std::clamp(numberField(l, -1, "minAge", 0), 0.0, 100000.0));
    animal.hungerRate = static_cast<float>(std::clamp(numberField(l, -1, "hungerMultiplier", 0), 0.0, 1.0));
    animal.thirstRate = static_cast<float>(std::clamp(numberField(l, -1, "thirstMultiplier", 0), 0.0, 1.0));
    animal.healthLoss = static_cast<float>(std::clamp(numberField(l, -1, "healthLossMultiplier", 0), 0.0, 100.0));
    animal.hungerBoost = static_cast<float>(std::clamp(numberField(l, -1, "hungerBoost", 1), 0.0, 100.0));
    animal.thirstBoost = static_cast<float>(std::clamp(numberField(l, -1, "thirstBoost", 1), 0.0, 100.0));
    animal.feedAnim = stringField(l, -1, "feedByHandAnim");
    animal.canFeed = boolField(l, -1, "canBeFeedByHand");
    animal.canPet = boolField(l, -1, "canBePet");
    animal.fleeZombies = boolField(l, -1, "fleeZombies");
    animal.bodyModel = stringField(l, -1, "bodyModel");
    animal.animset = stringField(l, -1, "animset");
    rawField(l, -1, "stages");
    if (lua_istable(l, -1)) {
        rawField(l, -1, animal.type.c_str());
        if (lua_istable(l, -1))
            animal.stageAge = static_cast<int>(std::clamp(numberField(l, -1, "ageToGrow", -1), -1.0, 100000.0));
        lua_pop(l, 1);
    }
    lua_pop(l, 1);
    rawField(l, -1, "breeds");
    if (lua_istable(l, -1)) {
        if (animal.breed.empty()) {
            std::vector<std::string> names;
            lua_pushnil(l);
            while (lua_next(l, -2)) {
                const auto name = readText(l, -2);
                if (!name.empty()) names.emplace_back(name);
                lua_pop(l, 1);
            }
            std::sort(names.begin(), names.end());
            if (!names.empty()) animal.breed = names[nextRandom(animal.random) % names.size()];
        }
        rawField(l, -1, animal.breed.c_str());
        if (lua_istable(l, -1)) {
            const char* field = animal.baby ? "textureBaby" : animal.female ? "texture" : "textureMale";
            auto texture = stringField(l, -1, field);
            if (texture.empty())
                texture = stringField(l, -1, "texture");
            // Breed tables can list several coats for the same sex and age.
            size_t start = 0;
            auto remaining = animal.id % (1 + static_cast<uint32_t>(std::count(texture.begin(), texture.end(), ',')));
            while (remaining--)
                start = texture.find(',', start) + 1;
            const auto end = texture.find(',', start);
            animal.bodyTexture = texture.substr(start, end == std::string::npos ? end : end - start);
        }
        lua_pop(l, 1);
    }
    lua_pop(l, 2);
    return true;
}

int LuaAnimals::remove(lua_State* l)
{
    auto& world = host(l);
    const auto id = luaL_checkinteger(l, 1);
    if (!world.image || networkRole() != NetworkRole::Standalone || id < 1 || id > INT32_MAX)
        return 0;
    if (world.animals.erase(static_cast<uint32_t>(id))) {
        world.visibleDirty = true;
        removeObjectModData(l, modDataKey(static_cast<uint32_t>(id)));
    }
    return 0;
}

int LuaAnimals::collect(lua_State* l)
{
    auto& world = host(l);
    const auto* handle = static_cast<const Handle*>(luaL_testudata(l, 1, animalClass));
    if (handle && handle->revision == world.revision) {
        const auto record = world.animals.find(handle->id);
        if (record != world.animals.end() && !record->second.active) {
            world.animals.erase(record);
            removeObjectModData(l, modDataKey(handle->id));
        }
    }
    return 0;
}

int LuaAnimals::list(lua_State* l)
{
    const auto& world = host(l);
    if (!world.image) {
        lua_pushnil(l);
        return 1;
    }
    lua_rawgetp(l, LUA_REGISTRYINDEX, &listKey);
    const auto* cached = static_cast<const int64_t*>(luaL_testudata(l, -1, animalListClass));
    if (!cached || *cached != world.revision) {
        lua_pop(l, 1);
        auto* owner = static_cast<int64_t*>(lua_newuserdatauv(l, sizeof(int64_t), 0));
        *owner = world.revision;
        luaL_setmetatable(l, animalListClass);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &listKey);
    }
    return 1;
}

int LuaAnimals::listQuery(lua_State* l)
{
    const auto& world = host(l);
    const auto owner = *static_cast<const int64_t*>(luaL_checkudata(l, 1, animalListClass));
    if (!world.image || owner != world.revision)
        return luaL_error(l, "Animal list belongs to a world that is no longer active");
    world.refreshVisible();
    switch (static_cast<ListQuery>(lua_tointeger(l, lua_upvalueindex(2)))) {
        case ListQuery::Size: lua_pushinteger(l, static_cast<lua_Integer>(world.visible.size())); break;
        case ListQuery::Empty: lua_pushboolean(l, world.visible.empty()); break;
        case ListQuery::Get: {
            const auto i = luaL_checkinteger(l, 2);
            if (i < 0 || static_cast<size_t>(i) >= world.visible.size())
                return luaL_argerror(l, 2, "list index out of bounds");
            world.pushAnimal(l, world.visible[static_cast<size_t>(i)]);
            break;
        }
        case ListQuery::Contains: {
            const auto* handle = static_cast<const Handle*>(luaL_testudata(l, 2, animalClass));
            lua_pushboolean(l, handle && handle->revision == owner &&
                std::binary_search(world.visible.begin(), world.visible.end(), handle->id));
            break;
        }
    }
    return 1;
}

int LuaAnimals::get(lua_State* l)
{
    auto& world = host(l);
    const auto& animal = world.checkAnimal(l, animalClass);
    switch (static_cast<Field>(lua_tointeger(l, lua_upvalueindex(2)))) {
        case Field::Id: lua_pushinteger(l, animal.id); break;
        case Field::Type: lua_pushlstring(l, animal.type.data(), animal.type.size()); break;
        case Field::Breed:
            lua_rawgetp(l, LUA_REGISTRYINDEX, &breedKey);
            lua_pushlstring(l, animal.breed.data(), animal.breed.size());
            pushDefinition(l, animal.type);
            if (lua_istable(l, -1)) {
                lua_getfield(l, -1, "breeds");
                lua_remove(l, -2);
                if (lua_istable(l, -1)) {
                    lua_getfield(l, -1, animal.breed.c_str());
                    lua_remove(l, -2);
                }
            }
            lua_call(l, 2, 1);
            break;
        case Field::Name:
            if (animal.name.empty()) lua_pushnil(l);
            else lua_pushlstring(l, animal.name.data(), animal.name.size());
            break;
        case Field::X: lua_pushnumber(l, animal.x); break;
        case Field::Y: lua_pushnumber(l, animal.y); break;
        case Field::Z: lua_pushinteger(l, animal.z); break;
        case Field::ForwardX: lua_pushnumber(l, std::sin(animal.facing)); break;
        case Field::ForwardY: lua_pushnumber(l, -std::cos(animal.facing)); break;
        case Field::Square: world.grid.pushSquare(l, animal.x, animal.y, animal.z); break;
        case Field::Cell: world.grid.pushCell(l); break;
        case Field::ModData: pushObjectModData(l, modDataKey(animal.id)); break;
        case Field::Health: lua_pushnumber(l, animal.health); break;
        case Field::Animal: lua_pushboolean(l, true); break;
        case Field::Dead: lua_pushboolean(l, animal.health <= 0); break;
        case Field::Wild: lua_pushboolean(l, animal.wild); break;
        case Field::Female: lua_pushboolean(l, animal.female); break;
        case Field::Baby: lua_pushboolean(l, animal.baby); break;
        case Field::Age: lua_pushinteger(l, static_cast<lua_Integer>(animal.age)); break;
        case Field::Size: lua_pushnumber(l, animal.size); break;
        case Field::Moving: lua_pushboolean(l, !animal.movementBlocked && animal.waypoint < animal.route.size()); break;
        case Field::Running: lua_pushboolean(l, animal.running); break;
        case Field::Exists: lua_pushboolean(l, animal.active); break;
        case Field::Stats: pushAnimalView(l, 1, animalStatsClass); break;
        case Field::Data: pushAnimalView(l, 2, animalDataClass); break;
        case Field::Behavior: pushAnimalView(l, 3, animalBehaviorClass); break;
        case Field::Hunger: lua_pushnumber(l, animal.hunger); break;
        case Field::Thirst: lua_pushnumber(l, animal.thirst); break;
        case Field::Stress: lua_pushnumber(l, animal.stress * 100.f); break;
        case Field::FeedAnimation: lua_pushlstring(l, animal.feedAnim.data(), animal.feedAnim.size()); break;
        case Field::CanFeed: lua_pushboolean(l, animal.canFeed); break;
        case Field::CanPet: lua_pushboolean(l, animal.canPet); break;
        case Field::Invincible: lua_pushboolean(l, animal.invincible); break;
        case Field::HungerBoost: lua_pushnumber(l, animal.hungerBoost); break;
        case Field::ThirstBoost: lua_pushnumber(l, animal.thirstBoost); break;
        case Field::Acceptance: lua_pushnumber(l, animal.acceptance); break;
        case Field::PetTimer: lua_pushnumber(l, animal.petCooldown * 1000.f); break;
        case Field::PetReady: lua_pushboolean(l, animal.petCooldown <= 0); break;
    }
    return 1;
}

int LuaAnimals::set(lua_State* l)
{
    auto& world = host(l);
    auto& animal = world.checkAnimal(l, animalClass);
    if (networkRole() != NetworkRole::Standalone)
        return luaL_error(l, "Animal mutation requires a standalone world");
    const auto action = static_cast<Action>(lua_tointeger(l, lua_upvalueindex(2)));
    switch (action) {
        case Action::Add:
            if (world.grid.animalWalkFlags(static_cast<int>(animal.x), static_cast<int>(animal.y), animal.z) & LuaGrid::Blocked)
                return luaL_error(l, "Animal needs a loaded, walkable square");
            animal.active = true;
            world.visibleDirty = true;
            break;
        case Action::Remove: animal.active = false; world.visibleDirty = true; break;
        case Action::Name: animal.name = luaL_optstring(l, 2, ""); break;
        case Action::X:
        case Action::Y:
        case Action::Z: {
            const double value = luaL_checknumber(l, 2);
            const double x = action == Action::X ? value : animal.x;
            const double y = action == Action::Y ? value : animal.y;
            const double z = action == Action::Z ? value : animal.z;
            if (!validPosition(x, y, z))
                return luaL_argerror(l, 2, "position is outside the map");
            animal.x = static_cast<float>(x);
            animal.y = static_cast<float>(y);
            animal.z = static_cast<int>(std::floor(z));
            animal.route.clear();
            animal.goal.reset();
            world.visibleDirty = true;
            break;
        }
        case Action::Direction: {
            const auto x = luaL_checknumber(l, 2);
            const auto y = luaL_checknumber(l, 3);
            if (!setFacing(animal.facing, x, y))
                return luaL_argerror(l, 2, "forward direction must be finite");
            break;
        }
        case Action::Health: {
            const double value = luaL_checknumber(l, 2);
            if (!std::isfinite(value)) return luaL_argerror(l, 2, "expected finite health");
            animal.health = static_cast<float>(std::clamp(value, 0.0, 100.0));
            if (animal.health == 0) {
                animal.goal.reset();
                animal.route.clear();
            }
            break;
        }
        case Action::Wild: animal.wild = lua_toboolean(l, 2) != 0; break;
        case Action::Run: animal.running = lua_toboolean(l, 2) != 0; break;
        case Action::Invincible: animal.invincible = lua_toboolean(l, 2) != 0; break;
        case Action::Stress: {
            const double amount = luaL_checknumber(l, 2);
            if (!std::isfinite(amount)) return luaL_argerror(l, 2, "expected finite stress change");
            animal.stress = static_cast<float>(std::clamp(animal.stress + amount / 100, 0.0, 1.0));
            break;
        }
        case Action::Path: {
            const auto x = luaL_checkinteger(l, 2);
            const auto y = luaL_checkinteger(l, 3);
            const auto z = luaL_checkinteger(l, 4);
            if (x < 0 || x >= worldEdge || y < 0 || y >= worldEdge || z < -32 || z >= 32)
                return luaL_error(l, "Animal destination is outside the map");
            queuePath(animal, {static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)});
            break;
        }
        case Action::CancelPath: animal.goal.reset(); animal.route.clear(); animal.failedPaths = 0; break;
    }
    return 0;
}

int LuaAnimals::stats(lua_State* l)
{
    auto& animal = host(l).checkAnimal(l, animalStatsClass);
    constexpr struct {
        const char* name;
        float Animal::* field;
    } fields[] = {{"HUNGER", &Animal::hunger}, {"THIRST", &Animal::thirst}, {"STRESS", &Animal::stress}};
    float* value = nullptr;
    if (lua_type(l, 2) == LUA_TSTRING) {
        const std::string_view key(lua_tostring(l, 2));
        for (const auto& field : fields)
            if (key == field.name) value = &(animal.*field.field);
    } else if (lua_type(l, 2) == LUA_TUSERDATA) {
        if (lua_getglobal(l, "CharacterStat") == LUA_TTABLE) {
            for (const auto& field : fields) {
                lua_getfield(l, -1, field.name);
                if (lua_rawequal(l, 2, -1)) value = &(animal.*field.field);
                lua_pop(l, 1);
            }
        }
        lua_pop(l, 1);
    }
    if (!value) return luaL_argerror(l, 2, "unsupported animal stat");
    const auto method = static_cast<StatOperation>(lua_tointeger(l, lua_upvalueindex(2)));
    if (method == StatOperation::Get) {
        lua_pushnumber(l, *value);
        return 1;
    }
    const double amount = luaL_checknumber(l, 3);
    if (!std::isfinite(amount)) return luaL_argerror(l, 3, "expected finite stat value");
    const double result = method == StatOperation::Set ? amount :
        *value + (method == StatOperation::Add ? amount : -amount);
    const float next = static_cast<float>(std::clamp(result, 0.0, 1.0));
    lua_pushboolean(l, next != *value);
    *value = next;
    return 1;
}

int LuaAnimals::data(lua_State* l)
{
    auto& animal = host(l).checkAnimal(l, animalDataClass);
    switch (static_cast<DataOperation>(lua_tointeger(l, lua_upvalueindex(2)))) {
        case DataOperation::Size: lua_pushnumber(l, animal.size); return 1;
        case DataOperation::MaxSize: lua_pushnumber(l, animal.maxSize); return 1;
        case DataOperation::Age: lua_pushinteger(l, static_cast<lua_Integer>(animal.age)); return 1;
        case DataOperation::Weight: lua_pushnumber(l, animal.weight); return 1;
        case DataOperation::SetAge:
            animal.age = static_cast<float>(std::clamp(luaL_checkinteger(l, 2), lua_Integer{0}, lua_Integer{100000}));
            return 0;
        case DataOperation::SetWeight: {
            const double weight = luaL_checknumber(l, 2);
            if (!(weight > 0 && weight <= 20000)) return luaL_argerror(l, 2, "expected a positive weight");
            animal.weight = static_cast<float>(weight);
            return 0;
        }
    }
    return 0;
}

int LuaAnimals::blockMovement(lua_State* l)
{
    auto& animal = host(l).checkAnimal(l, animalBehaviorClass);
    animal.movementBlocked = lua_toboolean(l, 2) != 0;
    return 0;
}

int LuaAnimals::pet(lua_State* l)
{
    auto& world = host(l);
    auto& animal = world.checkAnimal(l, animalClass);
    const float x = animal.x - world.player.x;
    const float y = animal.y - world.player.y;
    if (!animal.active || !animal.canPet || animal.health <= 0 || animal.petCooldown > 0 ||
        lua_isnoneornil(l, 2) || x * x + y * y >= 9.f || std::floor(world.player.z) != static_cast<float>(animal.z))
        return 0;
    const auto stressDrop = static_cast<float>(8 + nextRandom(animal.random) % 4) * 0.01f;
    const auto acceptance = static_cast<float>(2 + nextRandom(animal.random) % 5);
    animal.stress = std::max(0.f, animal.stress - stressDrop);
    animal.acceptance = std::min(100.f, animal.acceptance + acceptance);
    animal.petCooldown = 15.f + static_cast<float>(nextRandom(animal.random) % 10000) * 0.001f;
    return 0;
}

void LuaAnimals::load(lua_State* l)
{
    clear();
    if (networkRole() != NetworkRole::Standalone)
        return;
    const int top = lua_gettop(l);
    pushObjectModData(l, saveKey);
    const int saved = lua_absindex(l, -1);
    lua_getfield(l, saved, "version");
    if (lua_isnil(l, -1)) {
        lua_settop(l, top);
        return;
    }
    bool valid = lua_isinteger(l, -1) && lua_tointeger(l, -1) == saveVersion;
    lua_pop(l, 1);
    const double storedNext = numberField(l, saved, "nextId", 0);
    valid = valid && storedNext >= 1 && storedNext <= static_cast<double>(INT32_MAX) + 1 &&
        std::floor(storedNext) == storedNext;
    lua_getfield(l, saved, "animals");
    valid = valid && lua_istable(l, -1);
    const size_t count = valid ? lua_rawlen(l, -1) : 0;
    for (size_t i = 1; valid && i <= count; ++i) {
        lua_rawgeti(l, -1, static_cast<lua_Integer>(i));
        if (!lua_istable(l, -1)) {
            valid = false;
            break;
        }
        const int row = lua_absindex(l, -1);
        const double id = numberField(l, row, "id", 0);
        const double x = numberField(l, row, "x", -1);
        const double y = numberField(l, row, "y", -1);
        const double z = numberField(l, row, "z", -33);
        const double homeX = numberField(l, row, "homeX", -1);
        const double homeY = numberField(l, row, "homeY", -1);
        const double homeZ = numberField(l, row, "homeZ", -33);
        if (id < 1 || id >= storedNext || std::floor(id) != id || !validPosition(x, y, z) ||
            !validPosition(homeX, homeY, homeZ)) {
            valid = false;
            break;
        }
        Animal animal;
        animal.id = static_cast<uint32_t>(id);
        animal.type = stringField(l, row, "type");
        animal.breed = stringField(l, row, "breed");
        animal.name = stringField(l, row, "name");
        animal.home = {static_cast<int>(homeX), static_cast<int>(homeY), static_cast<int>(homeZ)};
        initialize(l, animal);
        animal.x = static_cast<float>(x);
        animal.y = static_cast<float>(y);
        animal.z = static_cast<int>(z);
        animal.size = static_cast<float>(std::clamp(numberField(l, row, "size", 1), 0.1, 4.0));
        animal.maxSize = std::max(animal.maxSize, animal.size);
        animal.health = static_cast<float>(std::clamp(numberField(l, row, "health", 100), 0.0, 100.0));
        animal.facing = static_cast<float>(std::clamp(numberField(l, row, "facing", animal.facing), -4.0, 4.0));
        animal.age = static_cast<float>(std::clamp(numberField(l, row, "age", 0), 0.0, 100000.0));
        animal.weight = static_cast<float>(std::clamp(numberField(l, row, "weight", animal.weight), 0.01, 20000.0));
        animal.hunger = static_cast<float>(std::clamp(numberField(l, row, "hunger", 0), 0.0, 1.0));
        animal.thirst = static_cast<float>(std::clamp(numberField(l, row, "thirst", 0), 0.0, 1.0));
        animal.stress = static_cast<float>(std::clamp(numberField(l, row, "stress", 0), 0.0, 1.0));
        animal.acceptance = static_cast<float>(std::clamp(numberField(l, row, "acceptance", 0), 0.0, 100.0));
        animal.petCooldown = static_cast<float>(std::clamp(numberField(l, row, "petCooldown", 0), 0.0, 25.0));
        animal.female = boolField(l, row, "female");
        animal.baby = boolField(l, row, "baby");
        animal.wild = boolField(l, row, "wild");
        animal.roams = boolField(l, row, "roams");
        animal.running = boolField(l, row, "running");
        animal.invincible = boolField(l, row, "invincible");
        animal.active = true;
        const double random = numberField(l, row, "random", animal.id | 1u);
        if (random >= 1 && random <= UINT32_MAX)
            animal.random = static_cast<uint32_t>(random);
        animal.wanderIn = static_cast<float>(std::clamp(numberField(l, row, "wanderIn", 2), 0.0, 60.0));
        const double goalX = numberField(l, row, "goalX", -1);
        const double goalY = numberField(l, row, "goalY", -1);
        const double goalZ = numberField(l, row, "goalZ", -33);
        if (validPosition(goalX, goalY, goalZ))
            animal.goal = Tile{static_cast<int>(goalX), static_cast<int>(goalY), static_cast<int>(goalZ)};
        const auto animalId = animal.id;
        valid = !animal.type.empty() && animals.emplace(animalId, std::move(animal)).second;
        lua_pop(l, 1);
    }
    if (valid) {
        lua_getfield(l, saved, "ranches");
        if (lua_istable(l, -1)) {
            lua_pushnil(l);
            while (lua_next(l, -2)) {
                const auto name = readText(l, -2);
                if (!name.empty() && lua_toboolean(l, -1)) populatedRanches.emplace(name);
                lua_pop(l, 1);
            }
        }
    }
    lua_settop(l, top);
    if (!valid) {
        animals.clear();
        writable = false;
        log("Animal save data unavailable", "Unsupported or invalid animal world. Existing data is retained.");
        return;
    }
    nextId = static_cast<uint32_t>(storedNext);
}

void LuaAnimals::save(lua_State* l) const
{
    if (!writable || networkRole() != NetworkRole::Standalone || (animals.empty() && nextId == 1))
        return;
    pushObjectModData(l, saveKey);
    lua_pushinteger(l, saveVersion);
    lua_setfield(l, -2, "version");
    setNumber(l, "nextId", nextId);
    lua_createtable(l, 0, static_cast<int>(populatedRanches.size()));
    for (const auto& key : populatedRanches)
        setBool(l, key.c_str(), true);
    lua_setfield(l, -2, "ranches");
    lua_newtable(l);
    lua_Integer index = 1;
    for (const auto& [id, animal] : animals) {
        if (!animal.active)
            continue;
        lua_createtable(l, 0, 22);
        setNumber(l, "id", id);
        setString(l, "type", animal.type);
        setString(l, "breed", animal.breed);
        setString(l, "name", animal.name);
        setNumber(l, "x", animal.x);
        setNumber(l, "y", animal.y);
        setNumber(l, "z", animal.z);
        setNumber(l, "homeX", animal.home.x);
        setNumber(l, "homeY", animal.home.y);
        setNumber(l, "homeZ", animal.home.z);
        setNumber(l, "size", animal.size);
        setNumber(l, "health", animal.health);
        setNumber(l, "facing", animal.facing);
        setNumber(l, "age", animal.age);
        setNumber(l, "weight", animal.weight);
        setNumber(l, "hunger", animal.hunger);
        setNumber(l, "thirst", animal.thirst);
        setNumber(l, "stress", animal.stress);
        setNumber(l, "acceptance", animal.acceptance);
        setNumber(l, "petCooldown", animal.petCooldown);
        setBool(l, "female", animal.female);
        setBool(l, "baby", animal.baby);
        setBool(l, "wild", animal.wild);
        setBool(l, "roams", animal.roams);
        setBool(l, "running", animal.running);
        setBool(l, "invincible", animal.invincible);
        setNumber(l, "random", animal.random);
        setNumber(l, "wanderIn", animal.wanderIn);
        if (animal.goal) {
            setNumber(l, "goalX", animal.goal->x);
            setNumber(l, "goalY", animal.goal->y);
            setNumber(l, "goalZ", animal.goal->z);
        }
        lua_rawseti(l, -2, index++);
    }
    lua_setfield(l, -2, "animals");
    lua_pop(l, 1);
}

bool LuaAnimals::canStep(Tile from, Tile to)
{
    if (from.z != to.z || !validPosition(to.x, to.y, to.z))
        return false;
    const int dx = to.x - from.x;
    const int dy = to.y - from.y;
    if (std::abs(dx) > 1 || std::abs(dy) > 1)
        return false;
    if (dx && dy) {
        const Tile horizontal{to.x, from.y, to.z}, vertical{from.x, to.y, to.z};
        return canStep(from, horizontal) && canStep(horizontal, to) &&
            canStep(from, vertical) && canStep(vertical, to);
    }
    const auto flags = grid.animalWalkFlags(to.x, to.y, to.z);
    if (flags & LuaGrid::Blocked)
        return false;
    if (from == to)
        return true;
    if (to.x > from.x) return (flags & LuaGrid::WestWall) == 0;
    if (to.y > from.y) return (flags & LuaGrid::NorthWall) == 0;
    const auto start = grid.animalWalkFlags(from.x, from.y, from.z);
    return (start & (to.x < from.x ? LuaGrid::WestWall : LuaGrid::NorthWall)) == 0;
}

bool LuaAnimals::clearRoute(float x, float y, Tile from, Tile to)
{
    const float dx = static_cast<float>(to.x) + 0.5f - x;
    const float dy = static_cast<float>(to.y) + 0.5f - y;
    const int xDirection = dx > 0 ? 1 : -1;
    const int yDirection = dy > 0 ? 1 : -1;
    while (!(from == to)) {
        const float tx = from.x != to.x ? (static_cast<float>(from.x + (xDirection > 0)) - x) / dx : 2.f;
        const float ty = from.y != to.y ? (static_cast<float>(from.y + (yDirection > 0)) - y) / dy : 2.f;
        constexpr float corner = 0.0001f;
        const Tile next{from.x + (tx <= ty + corner ? xDirection : 0),
            from.y + (ty <= tx + corner ? yDirection : 0), from.z};
        if (!canStep(from, next))
            return false;
        from = next;
    }
    return true;
}

std::vector<LuaAnimals::Tile> LuaAnimals::findRoute(float x, float y, Tile from, Tile to)
{
    if (from.z != to.z || std::abs(to.x - from.x) + std::abs(to.y - from.y) > maxRouteLength)
        return {};
    if (from == to)
        return canStep(from, to) ? std::vector<Tile>{to} : std::vector<Tile>{};
    if (clearRoute(x, y, from, to))
        return {to};

    struct Node { Tile tile; int parent; int distance; };
    using Candidate = std::pair<int, size_t>;
    const auto remaining = [&](Tile tile) {
        const int dx = std::abs(to.x - tile.x), dy = std::abs(to.y - tile.y);
        return std::max(dx, dy) * 10 + std::min(dx, dy) * 4;
    };
    std::vector<Node> nodes{{from, -1, 0}};
    nodes.reserve(maxRouteNodes);
    std::priority_queue<Candidate, std::vector<Candidate>, std::greater<Candidate>> frontier;
    frontier.emplace(remaining(from), 0);
    std::unordered_map<uint32_t, int> best;
    const auto key = [](Tile tile) { return static_cast<uint32_t>(tile.y) * worldEdge + static_cast<uint32_t>(tile.x); };
    best.emplace(key(from), 0);
    constexpr std::array<std::array<int, 2>, 8> directions{{
        {1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}
    }};
    while (!frontier.empty() && nodes.size() < maxRouteNodes) {
        const auto index = frontier.top().second;
        frontier.pop();
        const auto node = nodes[index];
        if (node.tile == to) {
            std::vector<Tile> route;
            for (int at = static_cast<int>(index); nodes[at].parent >= 0; at = nodes[at].parent)
                route.push_back(nodes[at].tile);
            std::reverse(route.begin(), route.end());
            return route;
        }
        if (node.distance != best.at(key(node.tile)) || node.distance >= maxRouteLength * 10)
            continue;
        for (const auto& direction : directions) {
            const Tile next{node.tile.x + direction[0], node.tile.y + direction[1], to.z};
            const int distance = node.distance + (direction[0] && direction[1] ? 14 : 10);
            const int estimate = distance + remaining(next);
            if (estimate > maxRouteLength * 10 ||
                !canStep(node.tile, next))
                continue;
            const auto [row, fresh] = best.try_emplace(key(next), distance);
            if (!fresh && row->second <= distance)
                continue;
            row->second = distance;
            frontier.emplace(estimate, nodes.size());
            nodes.push_back({next, static_cast<int>(index), distance});
        }
    }
    return {};
}

void LuaAnimals::chooseWander(Animal& animal)
{
    const auto x = static_cast<int>(nextRandom(animal.random) % 9) - 4;
    const auto y = static_cast<int>(nextRandom(animal.random) % 9) - 4;
    const Tile target{animal.home.x + x, animal.home.y + y, animal.home.z};
    if (validPosition(target.x, target.y, target.z)) {
        animal.goal = target;
        animal.nextSearch = 0;
        animal.failedPaths = 0;
    }
    animal.wanderIn = 4.0f + static_cast<float>(nextRandom(animal.random) % 800) * 0.01f;
}

void LuaAnimals::queuePath(Animal& animal, Tile target) noexcept
{
    if (animal.goal && *animal.goal == target)
        return;
    animal.goal = target;
    animal.route.clear();
    animal.nextSearch = 0;
    animal.failedPaths = 0;
}

bool LuaAnimals::prepareRoute(Animal& animal, float dt, unsigned& routeBudget)
{
    if (animal.movementBlocked)
        return false;
    if (!animal.goal) {
        animal.wanderIn -= dt;
        if ((animal.wild || animal.roams) && animal.wanderIn <= 0)
            chooseWander(animal);
        return false;
    }
    if (animal.route.empty()) {
        animal.nextSearch -= dt;
        if (animal.nextSearch > 0 || routeBudget == 0)
            return false;
        --routeBudget;
        const Tile from{static_cast<int>(animal.x), static_cast<int>(animal.y), animal.z};
        animal.route = findRoute(animal.x, animal.y, from, *animal.goal);
        animal.waypoint = 0;
        if (animal.route.empty()) {
            animal.nextSearch = 0.5f;
            if (++animal.failedPaths == 3)
                animal.goal.reset();
            return false;
        }
    }
    return true;
}

bool LuaAnimals::move(lua_State* l, Animal& animal, float dt, unsigned& routeBudget)
{
    const bool ready = prepareRoute(animal, dt, routeBudget);
    if (!ready && !animal.javaMovement)
        return false;
    if (fiveAcLayout() && hasJavaLuaWorldScope()) {
        struct Walk {
            LuaAnimals& world;
            int64_t revision;
            uint32_t id;
            float seconds;
        } walk{*this, revision, animal.id, dt};
        const auto result = dispatchJavaAnimalWalk(l, walk.id, walk.revision, [](void* context) {
            const auto& request = *static_cast<const Walk*>(context);
            auto& world = request.world;
            if (world.revision != request.revision)
                return false;
            const auto found = world.animals.find(request.id);
            if (found == world.animals.end())
                return false;
            auto& current = found->second;
            return current.active && current.health > 0 && !current.movementBlocked &&
                world.advanceRoute(current, request.seconds);
        }, &walk);
        if (result)
            return *result;
    }
    return ready && advanceRoute(animal, dt);
}

bool LuaAnimals::advanceRoute(Animal& animal, float dt)
{
    Tile from{static_cast<int>(animal.x), static_cast<int>(animal.y), animal.z};
    float travel = dt * (animal.running ? 2.6f : 1.35f);
    float facing = animal.facing;
    bool moved = false;
    while (travel > 0 && animal.waypoint < animal.route.size()) {
        const auto target = animal.route[animal.waypoint];
        const float targetX = static_cast<float>(target.x) + 0.5f;
        const float targetY = static_cast<float>(target.y) + 0.5f;
        const float dx = targetX - animal.x, dy = targetY - animal.y;
        const float distance = std::hypot(dx, dy);
        const bool arrived = distance <= travel;
        const float x = arrived ? targetX : animal.x + dx * (travel / distance);
        const float y = arrived ? targetY : animal.y + dy * (travel / distance);
        const Tile next{static_cast<int>(x), static_cast<int>(y), target.z};
        if (!(from == next) && !canStep(from, next)) {
            animal.route.clear();
            animal.nextSearch = 0.1f;
            break;
        }
        if (distance > 0.001f)
            facing = std::atan2(dx, -dy); // The authored animal models face local -Z.
        moved = moved || x != animal.x || y != animal.y;
        if (!(from == next))
            visibleDirty = true;
        animal.x = x;
        animal.y = y;
        from = next;
        if (!arrived)
            break;
        travel -= distance;
        if (++animal.waypoint == animal.route.size()) {
            animal.goal.reset();
            animal.route.clear();
            break;
        }
    }
    if (moved) {
        constexpr float radiansPerTurn = 6.2831853f;
        const float turn = std::remainder(facing - animal.facing, radiansPerTurn);
        animal.facing = std::remainder(animal.facing +
            std::clamp(turn, -radiansPerTurn * dt, radiansPerTurn * dt), radiansPerTurn);
    }
    return moved;
}

void LuaAnimals::step(lua_State* l, float seconds)
{
    if (!image || networkRole() != NetworkRole::Standalone || !std::isfinite(seconds) || seconds <= 0)
        return;
    const float dt = std::min(seconds, 0.1f);
    populateRanches(l, dt);
    const auto hours = player.clock ? std::optional<double>(player.clock->hours) : std::nullopt;
    const float elapsedDays = hours && previousHours ?
        static_cast<float>(std::max(0.0, *hours - *previousHours) / 24) : 0;
    previousHours = hours;
    unsigned routeBudget = 4;
    refreshVisible();
    // Java callbacks can query the list or remove a record while walking it.
    const auto frameAnimals = visible;
    const auto frameRevision = revision;
    for (const auto id : frameAnimals) {
        auto current = animals.find(id);
        if (current == animals.end() || !current->second.active)
            continue;
        auto& beforeWalk = current->second;
        if (beforeWalk.health > 0) {
            beforeWalk.age = std::min(100000.0f, beforeWalk.age + elapsedDays);
            beforeWalk.petCooldown = std::max(0.f, beforeWalk.petCooldown - dt);
            if (!beforeWalk.wild && !beforeWalk.invincible) {
                const auto minutes = elapsedDays * (24.f * 60.f);
                beforeWalk.hunger = std::min(1.f, beforeWalk.hunger + beforeWalk.hungerRate * minutes);
                beforeWalk.thirst = std::min(1.f, beforeWalk.thirst + beforeWalk.thirstRate * minutes);
                if (beforeWalk.hunger >= 1.f || beforeWalk.thirst >= 1.f)
                    beforeWalk.health = std::max(0.f, beforeWalk.health - elapsedDays * 24.f * beforeWalk.healthLoss);
            }
        }
        const bool moved = beforeWalk.health > 0 && move(l, beforeWalk, dt, routeBudget);
        if (revision != frameRevision)
            return;
        current = animals.find(id);
        if (current == animals.end() || !current->second.active)
            continue;
        auto& animal = current->second;
        const auto pose = animal.health <= 0 ? AnimalPose::Dead :
            moved ? (animal.running ? AnimalPose::Run : AnimalPose::Walk) : AnimalPose::Idle;
        if (pose != animal.pose) {
            animal.pose = pose;
            animal.animationSeconds = 0;
        }
        animal.animationSeconds += dt;
    }
}

void LuaAnimals::readVisuals(std::vector<AnimalVisual>& visuals) const
{
    if (fiveAcLayout() && networkRole() != NetworkRole::Standalone)
        return;
    constexpr float range = 32.f;
    for (const auto id : visible) {
        const auto record = animals.find(id);
        if (record == animals.end() || !record->second.active)
            continue;
        const auto& animal = record->second;
        const float dx = animal.x - player.x;
        const float dy = animal.y - player.y;
        if (dx * dx + dy * dy > range * range || std::floor(player.z) != static_cast<float>(animal.z))
            continue;
        if (!animal.bodyModel.empty() && !animal.bodyTexture.empty())
            visuals.push_back({animal.x, animal.y, static_cast<float>(animal.z), animal.size, animal.facing,
                animal.animationSeconds, animal.pose, animal.bodyModel, animal.bodyTexture, animal.animset});
    }
    std::sort(visuals.begin(), visuals.end(), [](const AnimalVisual& a, const AnimalVisual& b) {
        return a.x + a.y < b.x + b.y;
    });
}
}
