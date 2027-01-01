#include "offline_text.hpp"
#include "runtime.hpp"
#include "dev_debug.hpp"
#include "survivor_locomotion.hpp"
#include "runtime_performance.hpp"
#include "mod_profiler.hpp"
#include "lua_api_profile.hpp"
#include <windows.h>
#include <intrin.h>
#include <deque>
#include "actor_status.hpp"
#include "animation_variables.hpp"
#include "climate.hpp"
#include "context_menu.hpp"
#include "craft_outcomes.hpp"
#include "craft_recipes.hpp"
#include "java_transactions.hpp"
#include "fish_school.hpp"
#include "fpe_simulation.hpp"
#include "fjl_runtime.hpp"
#include "fork_corpses.hpp"
#include "java_actors.hpp"
#include "java_game_time.hpp"
#include "java_lua.hpp"
#include "java_population.hpp"
#include "java_sandbox.hpp"
#include "java_ui_bridge.hpp"
#include "lua_actor_states.hpp"
#include "lua_array_list.hpp"
#include "lua_body_damage.hpp"
#include "lua_core.hpp"
#include "lua_craft_recipes.hpp"
#include "lua_gamepad.hpp"
#include "lua_game_entities.hpp"
#include "lua_script_item.hpp"
#include "lua_grid.hpp"
#include "lua_animals.hpp"
#include "lua_global_objects.hpp"
#include "lua_map_objects.hpp"
#include "lua_keyboard.hpp"
#include "lua_mod_data.hpp"
#include "lua_registries.hpp"
#include "lua_sandbox.hpp"
#include "lua_stock_fallback.hpp"
#include "lua_zombie_gear.hpp"
#include "lua_named_outfits.hpp"
#include "lua_player_support.hpp"
#include "lua_legacy_skills.hpp"
#include "lua_tile_edges.hpp"
#include "lua_tile_objects.hpp"
#include "lua_tile_overlays.hpp"
#include "item_model_render.hpp"
#include "lua_vehicle_control.hpp"
#include "lua_vehicle_keys.hpp"
#include "lua_weapon_items.hpp"
#include "lua_model_scripts.hpp"
#include "lua_skills.hpp"
#include "lua_text_files.hpp"
#include "lua_traits.hpp"
#include "lua_timed_actions.hpp"
#include "lua_vitals.hpp"
#include "lua_wardrobe.hpp"
#include "lua_item_visuals.hpp"
#include "lua_ui_assets.hpp"
#include "lua_ui_widgets.hpp"
#include <charconv>
#include "lua_ui_textbox.hpp"
#include "loot.hpp"
#include "model_preview.hpp"
#include "native_survivors.hpp"
#include "player_motion.hpp"
#include "save_hooks.hpp"
#include "survivor_draw.hpp"
#include "survivor_equipment.hpp"
#include "survivor_state.hpp"
#include "survivor_traversal.hpp"
#include "ui_text.hpp"
#include "ui_sound.hpp"
#include "lua_inventory.hpp"
#include "zombie_updates.hpp"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <future>
#include <cmath>
#include <functional>
#include <unordered_map>
#include <cstdio>
#include <new>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <memory>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace pzre {
void exposeStockValues(lua_State* l, const char* language);

namespace {
char animationStateKey;
char fallingClimbToken;
constexpr const char* fenceParameters[] = {"START_X", "START_Y", "Z", "END_X", "END_Y", "SHEET_ROPE"};
char fenceTokens[std::size(fenceParameters)];
constexpr float fallAcceleration = 5.0010414f;

class LuaHost {
    struct CallbackStatus {
        bool reportedSuccess = false;
        std::vector<std::string> failures;

        bool firstFailure(std::string_view message)
        {
            if (failures.size() == 16 || std::find(failures.begin(), failures.end(), message) != failures.end())
                return false;
            failures.emplace_back(message);
            return true;
        }
    };

    struct Callback {
        LuaHost& owner;
        int reference;
        int line = 0;
        std::string source;
        std::string label;
        CallbackStatus status;

        Callback(LuaHost& owner, lua_State* l, std::string_view name, int function = 1) : owner(owner), label(name)
        {
            lua_Debug info{};
            lua_pushvalue(l, function);
            if (lua_getinfo(l, ">S", &info) && info.srclen > 1 && info.source[0] == '@') {
                source.assign(info.source + 1, info.srclen - 1);
                line = info.linedefined;
            }
            if (!source.empty())
                label += " (" + source + ")";
            lua_pushvalue(l, function);
            reference = luaL_ref(l, LUA_REGISTRYINDEX);
        }

        ~Callback()
        {
            // The main state owns the shared registry. lua_close frees it during shutdown.
            if (!owner.closing)
                luaL_unref(owner.state.get(), LUA_REGISTRYINDEX, reference);
        }
    };

    enum Event : size_t { GameBoot, PreDistribution, Distribution, PostDistribution, InitWorld,
        InitGlobalModData, GlobalObjectServerInit, GlobalObjectClientInit,
        GameTimeLoaded, NewGame, CreatePlayer, GameStart, Load, PlayerUpdate, Tick,
        PlayerDeath, Day, Hour, TenMinutes, Minute, ClientCommand, ServerCommand, ReceiveGlobalModData,
        Save, PostSave, MainMenuEnter, KeyStarted, KeyHeld, KeyReleased,
        WeaponHitCharacter, PlayerGetDamage, ZombieUpdate, PlayerStateChange, PreUiDraw, PostUiDraw,
        ResolutionChange, EventCount };
    inline static constexpr std::array<const char*, EventCount> eventNames{
        "OnGameBoot", "OnPreDistributionMerge", "OnDistributionMerge", "OnPostDistributionMerge", "OnInitWorld",
        "OnInitGlobalModData", "OnSGlobalObjectSystemInit", "OnCGlobalObjectSystemInit",
        "OnGameTimeLoaded", "OnNewGame", "OnCreatePlayer", "OnGameStart", "OnLoad",
        "OnPlayerUpdate", "OnTick", "OnPlayerDeath", "EveryDays", "EveryHours", "EveryTenMinutes", "EveryOneMinute",
        "OnClientCommand", "OnServerCommand", "OnReceiveGlobalModData", "OnSave", "OnPostSave", "OnMainMenuEnter",
        "OnKeyStartPressed", "OnKeyKeepPressed", "OnKeyPressed", "OnWeaponHitCharacter", "OnPlayerGetDamage", "OnZombieUpdate",
        "OnAIStateChange", "OnPreUIDraw", "OnPostUIDraw", "OnResolutionChange"
    };
    struct ResolutionSizes { WindowSize previous; WindowSize current; };
    using Listeners = std::vector<std::shared_ptr<Callback>>;
    using Events = std::map<std::string, std::shared_ptr<Listeners>, std::less<>>;
    struct ListenerUndo {
        size_t originalSize;
        std::shared_ptr<Listeners> beforeRemoval;
    };
    struct SimulationSystem {
        std::string id;
        lua_Integer period;
        std::shared_ptr<Callback> callback;
    };
    using SimulationSystems = std::vector<SimulationSystem>;

public:
    LuaHost(const Config& config, std::shared_ptr<ItemEdits> edits, std::shared_ptr<LootEdits> lootEdits,
            const fs::path& wardrobe, const SandboxView* sandbox)
        : state(lua_newstate(allocate, &heap), lua_close), itemOwner(std::move(edits)),
          items(*itemOwner), loot(std::move(lootEdits)), activeMods(config.activeMods), plan(config.lua),
          wardrobeFile(wardrobe), luaCacheRoot(config.profilePath.parent_path() / L"lua-cache"),
          animals(grid), inventory(items, uiText, grid, uiAssets)
    {
        if (!state)
            throw std::runtime_error("Cannot create Lua state");
        replaceNativeUi = config.replaceNativeUi;
        classicVanillaUi = config.classicVanillaUi;
        userLuaRoot = config.userLuaRoot;
        for (const auto& source : plan) {
            sources.emplace(source.module, &source);
            indexModule(source.module, true);
        }

        lua_State* l = state.get();
        *static_cast<LuaHost**>(lua_getextraspace(l)) = this;
        const luaL_Reg libraries[] = {
            {LUA_GNAME, luaopen_base}, {LUA_COLIBNAME, luaopen_coroutine}, {LUA_TABLIBNAME, luaopen_table},
            {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}
        };
        for (const auto& lib : libraries) {
            luaL_requiref(l, lib.name, lib.func, 1);
            lua_pop(l, 1);
        }
        installLuaApiProfile(l);
        installScriptHelpers(l);
        exposeLuaModStorage(l, luaCacheRoot, config);
        exposeModInfo(l, config);
        exposeStockValues(l, config.language.c_str());
        exposeCore(l, config.stockVersion);
        // Kahlua's __classmetatables reach the bridge's shared class metatables through this (UI chunk).
        lua_pushcfunction(l, [](lua_State* current) {
            luaL_getmetatable(current, luaL_checkstring(current, 1));
            return 1;
        });
        lua_setglobal(l, "pzreBridgeMetatable");
        installUiSurface(l);
        if (bridgeLayout() || f95Layout() || eightELayout())
            installSpeedControls(l);
        installHotbarApi(l);
        exposeArrayList(l);
        if (eightELayout()) {
            exposeBloodClothing(l);
            animationLookup = makeAnimationLookup(config);
            lua_pushcfunction(l, [](lua_State* current) {
                const auto* model = luaL_checkstring(current, 1);
                try {
                    const auto names = host(current).animationLookup(model);
                    pushArrayList(current);
                    for (const auto& name : names) {
                        lua_pushlstring(current, name.data(), name.size());
                        appendArrayList(current, -2, -1);
                        lua_pop(current, 1);
                    }
                    return 1;
                } catch (const std::exception& error) {
                    lua_pushstring(current, error.what());
                }
                return lua_error(current);
            });
            lua_setglobal(l, "__modelClips");
        }
        if (nativeZombieAppearanceAvailable())
            exposeItemVisuals(l, items);
        if (eightELayout() && nativeZombieAppearanceAvailable()) {
            if (luaL_loadstring(l, R"lua(
-- Keep preview layers separate from equipped items. A descriptor holds its
-- source player for the renderer and an independently mutable outfit for Lua.
local styles = {m={},f={},beard={}}
for line in (...):gmatch("[^\r\n]+") do
    local kind, name, level = line:match("^hair ([mf]) (%S+) (%d+)")
    if not kind then
        name,level=line:match("^beard (%S+) (%d+)")
        kind="beard"
    end
    if name then
        local style = {name=name, level=tonumber(level)}
        function style:getName() return self.name end
        function style:getLevel() return self.level end
        local group=styles[kind]
        local prior=group[name:lower()]
        local slot=prior and prior.slot or #group+1
        style.slot=slot
        group[slot]=style
        group[name:lower()]=style
    end
end
local function all(group)
    local result=ArrayList.new()
    for _,entry in ipairs(group) do result:add(entry) end
    return result
end
local function find(group,name)
    if type(name)=="string" then return group[name:lower()] end
end
local hair,beard={},{}
function hair:FindMaleStyle(name) return find(styles.m,name) end
function hair:FindFemaleStyle(name) return find(styles.f,name) end
function hair:getAllMaleStyles() return all(styles.m) end
function hair:getAllFemaleStyles() return all(styles.f) end
function beard:FindStyle(name) return find(styles.beard,name) end
function beard:getAllStyles() return all(styles.beard) end
function getHairStylesInstance() return hair end
function getBeardStylesInstance() return beard end
-- The standalone fork has no PvP toggle or administrator instant-action mode.
local safety={}
function safety:isEnabled() return true end
function safety:isCurrent() return true end
function safety:isToggleAllowed() return false end
function safety:getCooldown() return 0 end
function safety:getToggle() return 0 end
function pzre.playerSafety() return safety end
local function human(owner)
    local result = {owner=owner, layers=ArrayList.new(), hair="", beard=""}
    function result:getBodyVisuals() return self.layers end
    result.blood={}
    result.dirt={}
    function result:getBlood(part) return self.blood[BloodBodyPartType.ToIndex(part)] or 0 end
    function result:setBlood(part,amount)
        self.blood[BloodBodyPartType.ToIndex(part)]=math.min(1,math.max(0,amount))
    end
    function result:getDirt(part) return self.dirt[BloodBodyPartType.ToIndex(part)] or 0 end
    function result:setDirt(part,amount)
        self.dirt[BloodBodyPartType.ToIndex(part)]=math.min(1,math.max(0,amount))
    end
    function result:getHairModel() return self.hair or "" end
    function result:getBeardModel() return self.beard or "" end
    function result:setHairModel(name) self.hair=name or "" end
    function result:setBeardModel(name) self.beard=name or "" end
    function result:getSkinTextureIndex() return self.skinTextureIndex or 0 end
    function result:setSkinTextureIndex(idx) self.skinTextureIndex=tonumber(idx) or 0 end
    function result:copyFrom(other)
        if self==other then return end
        self.owner,self.hair,self.beard=other.owner,other:getHairModel(),other:getBeardModel()
        self.blood={}
        for part,value in pairs(other.blood or {}) do self.blood[part]=value end
        self.layers:clear()
        local src=other:getBodyVisuals()
        for i=0,src:size()-1 do self.layers:add(src:get(i)) end
    end
    return result
end
local humans = setmetatable({}, {__mode="k"})
function pzre.playerVisual(player)
    local h=humans[player]
    if not h then h=human(player) humans[player]=h end
    return h
end
local function location(item)
    if item then return item:getBodyLocation() or item:canBeEquipped() end
end
SurvivorDesc = SurvivorDesc or {}
function SurvivorDesc.new(female)
    local worn={}
    function worn:size() return #self end
    function worn:getItemByIndex(i) return self[i+1] end
    function worn:getBodyLocationGroup() return BodyLocations.getGroup("Human") end
    function worn:getLocation(item) if self:contains(item) then return location(item) end end
    function worn:contains(item)
        for i=1,#self do if self[i]==item then return true end end
        return false
    end
    function worn:remove(item)
        for i=#self,1,-1 do if self[i]==item then table.remove(self,i) end end
    end
    function worn:copyFrom(other)
        if other==self then return end
        for i=#self,1,-1 do self[i]=nil end
        for i=0,other:size()-1 do self[i+1]=other:getItemByIndex(i) end
    end
    local desc={female=female,visual=human()}
    function desc:getHumanVisual() return self.visual end
    function desc:setFemale(value) self.female=value end
    function desc:isFemale() return self.female end
    function desc:getInstance() return self.visual.owner end
    function desc:getWornItems() return worn end
    function desc:setWornItem(slot,item)
        local group=worn:getBodyLocationGroup()
        for i=#worn,1,-1 do
            local other=location(worn[i])
            if other==slot or (other and group:getLocation(other) and group:isExclusive(slot,other)) then
                table.remove(worn,i)
            end
        end
        if item then worn[#worn+1]=item end
    end
    return desc
end
)lua") != LUA_OK) lua_error(l);
            // Mod grooming bakes may contain only a handful of additions.
            const auto stock = config.profilePath.parent_path().parent_path().parent_path() / L"data/zombie/grooming.txt";
            const auto overlay = wardrobeFile.parent_path() / L"grooming.txt";
            std::string grooming;
            const auto appendStyles = [&](const fs::path& path) {
                std::ifstream styles(path, std::ios::binary);
                grooming.append(std::istreambuf_iterator<char>(styles), std::istreambuf_iterator<char>());
                grooming += '\n';
            };
            appendStyles(stock);
            if (overlay != stock) appendStyles(overlay);
            lua_pushlstring(l, grooming.data(), grooming.size());
            lua_call(l, 1, 0);
        }
        exposeModData(l, modDataNames);
        exposeRegistries(l);
        exposeWardrobe(l, wardrobeFile);
        keyboard.expose(l);
        for (const char* name : {"load", "loadfile", "dofile"}) {
            lua_pushnil(l);
            lua_setglobal(l, name);
        }
        lua_pushcfunction(l, require);
        lua_setglobal(l, "require");
        lua_pushcfunction(l, scriptManager);
        lua_setglobal(l, "getScriptManager");
        lua_pushcfunction(l, allItems);
        lua_setglobal(l, "getAllItems");
        lua_pushcfunction(l, activatedMods);
        lua_setglobal(l, "getActivatedMods");
        lua_pushcfunction(l, playerInstance);
        lua_setglobal(l, "getPlayer");
        lua_pushcfunction(l, specificPlayer);
        lua_setglobal(l, "getSpecificPlayer");
        lua_pushcfunction(l, activePlayerCount);
        lua_setglobal(l, "getNumActivePlayers");
        lua_pushcfunction(l, instanceOf);
        lua_setglobal(l, "instanceof");
        lua_pushcfunction(l, onlinePlayers);
        lua_setglobal(l, "getOnlinePlayers");
        lua_pushcfunction(l, playerByOnlineId);
        lua_setglobal(l, "getPlayerByOnlineID");
        lua_newtable(l);
        method(l, "getInstance", playerInstance);
        if (bridgeLayout() || eightELayout())
            method(l, "getPlayers", localPlayers);
        method(l, "getPlayerIndex", [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
        method(l, "getUnwantedModDataString", unwantedModDataString);
        lua_setglobal(l, "IsoPlayer");

        lua_newtable(l);
        method(l, "isSafehouseAllowLoot", [](lua_State* state) { lua_pushboolean(state, 1); return 1; });
        method(l, "isSafeHouse", [](lua_State* state) { lua_pushnil(state); return 1; });
        method(l, "hasSafehouse", [](lua_State* state) { lua_pushnil(state); return 1; });
        method(l, "getSafeHouseList", [](lua_State* state) { pushArrayList(state); return 1; });
        lua_setglobal(l, "SafeHouse");

        lua_pushcfunction(l, [](lua_State* state) {
            lua_newtable(state);
            lua_pushcfunction(state, [](lua_State*) { return 0; });
            lua_setfield(state, -2, "renderline");
            lua_pushcfunction(state, [](lua_State*) { return 0; });
            lua_setfield(state, -2, "DrawLine");
            return 1;
        });
        lua_setglobal(l, "getRenderer");
        lua_pushcfunction(l, [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
        lua_setglobal(l, "getLoosingXpTick");
        luaL_newmetatable(l, "pzre.Player");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        method(l, "getX", playerX);
        method(l, "getY", playerY);
        if (eightELayout()) {
            method(l, "getForwardDirectionX", playerFacing<-1>);
            method(l, "getForwardDirectionY", playerFacing<1>);
            method(l, "getForwardDirection", playerFacing<0>);
        }
        method(l, "getZ", playerZ);
        if (fiveAcLayout() || eightELayout()) {
            method(l, "Say", playerSay);
            method(l, "SayShout", playerSay);
            method(l, "SayWhisper", playerSay);
            method(l, "isSpeaking", [](lua_State* s) {
                checkedPlayer(s);
                lua_pushboolean(s, host(s).speech.visible());
                return 1;
            });
            method(l, "getSayLine", [](lua_State* s) {
                checkedPlayer(s);
                const auto& current = host(s).speech;
                if (current.visible()) lua_pushlstring(s, current.text.data(), current.text.size());
                else lua_pushnil(s);
                return 1;
            });
        }
        method(l, "DistToSquared", playerDistanceSquared);
        method(l, "getPlayerNum", playerNumber);
        if (fiveAcLayout())
            method(l, "getUsername", [](lua_State* current) {
                checkedPlayer(current);
                const auto username = nativePlayerUsername();
                lua_pushlstring(current, username.data(), username.size());
                return 1;
            });
        method(l, "getOnlineID", playerOnlineId);
        method(l, "isLocalPlayer", playerIsLocal);
        method(l, "isDead", playerIsDead);
        method(l, "getInventory", playerInventory);
        if (f95Layout()) {
            method(l, "getEmitter", playerSoundEmitter);
            method(l, "playSound", [](lua_State* current) { return playLuaPlayerSound(current, checkedPlayer(current)); });
        }
        method(l, "getPrimaryHandItem", playerHandItem<false>);
        method(l, "getSecondaryHandItem", playerHandItem<true>);
        if (f95Layout() || eightELayout()) {
            method(l, "setPrimaryHandItem", playerEquip<PlayerEquipment::Primary>);
            method(l, "setSecondaryHandItem", playerEquip<PlayerEquipment::Secondary>);
            method(l, "setWornItem", playerEquip<PlayerEquipment::Worn>);
            method(l, "removeWornItem", playerEquip<PlayerEquipment::RemoveWorn>);
            method(l, "isHandItem", playerIsHandItem);
            method(l, "removeFromHands", playerRemoveHeldItem);
        }
        if (f95Layout() || eightELayout()) {
            method(l, "setAttachedItem", playerAttachment<false>);
            method(l, "removeAttachedItem", playerAttachment<true>);
            method(l, "getAttachedItem", playerAttachedItem);
            method(l, "isAttachedItem", [](lua_State* current) {
                checkedPlayer(current);
                lua_pushboolean(current, host(current).inventory.playerItemAttached(current, 2));
                return 1;
            });
            if (eightELayout())
                method(l, "__attachedItems", [](lua_State* current) {
                    checkedPlayer(current);
                    return host(current).inventory.pushPlayerAttachments(current);
                });
            method(l, "hasTrait", playerHasTrait);
        }
        // Stock ISPlayerDataObject hides the animal designation zones while it builds the player's UI.
        method(l, "setSeeDesignationZone", [](lua_State* current) {
            host(current).seeDesignationZone = lua_toboolean(current, 2) != 0;
            return 0;
        });
        method(l, "isSeeDesignationZone", [](lua_State* current) {
            lua_pushboolean(current, host(current).seeDesignationZone);
            return 1;
        });
        method(l, "getMaxWeight", playerCarryLimit);
        method(l, "getSquare", playerSquare);
        method(l, "getCurrentSquare", playerSquare);
        method(l, "getBuilding", [](lua_State* current) {
            playerSquare(current);
            if (lua_isnil(current, -1)) return 1;
            lua_getfield(current, -1, "getBuilding");
            if (!lua_isfunction(current, -1)) {
                lua_pushnil(current);
                return 1;
            }
            lua_pushvalue(current, -2);
            lua_call(current, 1, 1);
            return 1;
        });
        // Stock IsoPlayer.isGhostMode delegates to isInvisible.
        if (ef4Layout() || fiveAcLayout() || eightELayout())
            for (const auto* name : {"isGhostMode", "isInvisible"})
                method(l, name, [](lua_State* current) {
                    lua_pushboolean(current, checkedPlayer(current).ghost);
                    return 1;
                });
        method(l, "isInvPageDirty", [](lua_State* current) {
            checkedPlayer(current);
            const auto& owner = host(current);
            lua_pushboolean(current, !owner.cleanInventory ||
                *owner.cleanInventory != owner.inventory.playerInventoryStamp());
            return 1;
        });
        method(l, "setInvPageDirty", [](lua_State* current) {
            checkedPlayer(current);
            auto& owner = host(current);
            if (lua_toboolean(current, 2)) owner.cleanInventory.reset();
            else owner.cleanInventory = owner.inventory.playerInventoryStamp();
            return 0;
        });
        // The stock furniture flag is independent of ground sitting and vehicle seats.
        method(l, "isSittingOnFurniture", [](lua_State* current) {
            checkedPlayer(current);
            lua_pushboolean(current, host(current).sittingOnFurniture);
            return 1;
        });
        method(l, "setSittingOnFurniture", [](lua_State* current) {
            checkedPlayer(current);
            host(current).sittingOnFurniture = lua_toboolean(current, 2) != 0;
            return 0;
        });
        method(l, "isOnKillDone", [](lua_State* current) {
            checkedPlayer(current);
            lua_pushboolean(current, host(current).playerKillDone);
            return 1;
        });
        method(l, "setOnKillDone", [](lua_State* current) {
            checkedPlayer(current);
            host(current).playerKillDone = lua_toboolean(current, 2) != 0;
            return 0;
        });
        method(l, "getCell", playerCell);
        method(l, "getCurrentState", playerAnimationState);
        method(l, "getCharacterActions", playerActions);
        method(l, "getModData", playerModData);
        method(l, "hasModData", [](lua_State* current) {
            checkedPlayer(current);
            peekObjectModData(current, localPlayerModData);
            lua_pushboolean(current, modDataTableHasEntries(current, -1));
            return 1;
        });
        // This handle represents the local human player, never a survivor or animal.
        for (const auto* name : {"isAnimal", "isNpc", "isZombie", "isReanimatedForGrappleOnly"})
            method(l, name, [](lua_State* current) {
                checkedPlayer(current);
                lua_pushboolean(current, 0);
                return 1;
            });
        if (networkRole() == NetworkRole::Standalone)
            method(l, "getAccessLevel", [](lua_State* current) {
                checkedPlayer(current);
                lua_pushliteral(current, "None");
                return 1;
            });
        method(l, "getJoypadBind", playerJoypadBind);
        method(l, "isUnwanted", playerUnwanted<false>);
        method(l, "setUnwanted", playerUnwanted<true>);
        method(l, "getWornItems", playerWornItems);
        method(l, "getBodyPartClothingDefense", [](lua_State* current) {
            lua_pushnumber(current, 0.0);
            return 1;
        });
        if (eightELayout() && nativeZombieAppearanceAvailable()) {
            method(l, "getDir", [](lua_State* current) {
                playerFacing<0>(current);
                if (lua_isnil(current, -1)) return 1;
                lua_getglobal(current, "IsoDirections");
                lua_getfield(current, -1, "fromAngle");
                lua_pushvalue(current, -3);
                lua_call(current, 1, 1);
                return 1;
            });
            if (networkRole() == NetworkRole::Standalone) {
                method(l, "getSafety", [](lua_State* current) {
                    checkedPlayer(current);
                    lua_getglobal(current, "pzre");
                    lua_getfield(current, -1, "playerSafety");
                    lua_call(current, 0, 1);
                    return 1;
                });
                method(l, "isTimedActionInstant", [](lua_State* current) {
                    checkedPlayer(current);
                    lua_pushboolean(current, false);
                    return 1;
                });
            }
            if ((a56Layout() || b1Layout()) && networkRole() == NetworkRole::Standalone) {
                // Post World settings, byte 3 is the built-in Night vision goggles switch.
                // Check both the settings base and renderer read before exposing it.
                const auto base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
                const auto goggles = b1Layout() ? 0xa421c7 : 0xa37f57;
                const bool mapped = base && (b1Layout() ?
                    (std::memcmp(base + 0x13f5d5, "\x48\x8d\x3d\xe8\x2b\x90\x00", 7) == 0 &&
                     std::memcmp(base + 0x53eaad, "\x0f\xb6\x05\x13\x37\x50\x00", 7) == 0) :
                    (std::memcmp(base + 0x7b9f15, "\x48\x8d\x3d\x38\xe0\x27\x00", 7) == 0 &&
                        std::memcmp(base + 0x75247d, "\x0f\xb6\x05\xd3\x5a\x2e\x00", 7) == 0));
                if (mapped && base[goggles] <= 1) {
                    nightVision = reinterpret_cast<volatile char*>(base + goggles);
                    method(l, "isWearingNightVisionGoggles", [](lua_State* current) {
                        checkedPlayer(current);
                        lua_pushboolean(current, *host(current).nightVision != 0);
                        return 1;
                    });
                    method(l, "setWearingNightVisionGoggles", [](lua_State* current) {
                        checkedPlayer(current);
                        luaL_checktype(current, 2, LUA_TBOOLEAN);
                        auto& owner = host(current);
                        if (lua_toboolean(current, 2)) {
                            if (_InterlockedCompareExchange8(owner.nightVision, 1, 0) == 0)
                                owner.ownsNightVision = true;
                        } else owner.releaseNightVision();
                        return 0;
                    });
                }
            }
            method(l, "resetModelNextFrame", [](lua_State* current) {
                checkedPlayer(current);
                auto& owner = host(current);
                if (!owner.refreshingClothes) owner.refreshClothes = true;
                return 0;
            });
        }
        if (eightELayout() && nativeZombieAppearanceAvailable())
            method(l, "getHumanVisual", [](lua_State* current) {
                checkedPlayer(current);
                lua_getglobal(current, "pzre");
                lua_getfield(current, -1, "playerVisual");
                lua_pushvalue(current, 1);
                lua_call(current, 1, 1);
                return 1;
            });
        if (eightELayout())
            method(l, "getWornItem", [](lua_State* current) {
                checkedPlayer(current);
                luaL_checkany(current, 2);
                lua_newtable(current);
                host(current).inventory.pushPlayerWorn(current);
                const int list = lua_gettop(current);
                for (lua_Integer i = static_cast<lua_Integer>(lua_rawlen(current, list)); i > 0; --i) {
                    lua_rawgeti(current, list, i);
                    for (const char* key : {"getBodyLocation", "canBeEquipped"}) {
                        lua_getfield(current, -1, key);
                        lua_pushvalue(current, -2);
                        lua_call(current, 1, 1);
                        const bool found = !lua_isnil(current, -1) && lua_rawequal(current, -1, 2);
                        lua_pop(current, 1);
                        if (found) return 1;
                    }
                    lua_pop(current, 1);
                }
                lua_pushnil(current);
                return 1;
            });
        if (eightELayout()) {
            luaL_newmetatable(l, "pzre.WornItem");
            lua_pushvalue(l, -1);
            lua_setfield(l, -2, "__index");
            method(l, "getItem", [](lua_State* current) {
                lua_rawgeti(current, 1, 1);
                return 1;
            });
            method(l, "getLocation", wornLocation);
            method(l, "isBandageOrWound", wornBandageOrWound);
            lua_pop(l, 1);
        }
        if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) {
            method(l, "isEquipped", [](lua_State* current) {
                checkedPlayer(current);
                lua_pushboolean(current, host(current).inventory.playerItemEquipped(current, 2));
                return 1;
            });
            method(l, "getBodyDamage", playerBodyDamage);
            method(l, "getHealth", [](lua_State* current) {
                const auto& self = checkedPlayer(current);
                if (self.dead) lua_pushnumber(current, 0);
                else host(current).bodyDamage.pushPlayerHealth(current);
                return 1;
            });
            method(l, "getMoodles", playerMoodles);
            method(l, "getStats", playerStats);
        }
        if (ef4Layout() || bridgeLayout() || eightELayout())
            method(l, "getNutrition", playerNutrition);
        if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) {
            method(l, "isAsleep", playerIsAsleep);
            method(l, "isMoving", playerHasStatus<ActorStatusFlag::Moving>);
            method(l, "isRunning", playerHasStatus<ActorStatusFlag::Running>);
            method(l, "isSprinting", playerHasStatus<ActorStatusFlag::Sprinting>);
            method(l, "isSneaking", playerHasStatus<ActorStatusFlag::Sneaking>);
            method(l, "isFalling", playerHasStatus<ActorStatusFlag::Falling>);
            method(l, "isbFalling", playerHasStatus<ActorStatusFlag::Falling>);
            method(l, "isClimbingRope", playerIsClimbingRope);
            method(l, "isCurrentState", playerIsCurrentState);
            method(l, "isOnFloor", playerHasStatus<ActorStatusFlag::OnFloor>);
            method(l, "isGettingUp", playerHasStatus<ActorStatusFlag::GettingUp>);
            method(l, "isKnockedDown", playerHasStatus<ActorStatusFlag::KnockedDown>);
            method(l, "isAttacking", playerHasStatus<ActorStatusFlag::Attacking>);
            method(l, "isAttackStarted", playerHasStatus<ActorStatusFlag::AttackStarted>);
            method(l, "isAiming", playerHasStatus<ActorStatusFlag::Aiming>);
            method(l, "isAimAtFloor", playerHasStatus<ActorStatusFlag::AimAtFloor>);
            method(l, "isDoShove", playerHasStatus<ActorStatusFlag::DoShove>);
            method(l, "isPerformingShoveAnimation", playerHasStatus<ActorStatusFlag::ShoveAnimation>);
            method(l, "isRangedWeaponEmpty", playerHasStatus<ActorStatusFlag::RangedWeaponEmpty>);
            method(l, "isBlockMovement", playerHasStatus<ActorStatusFlag::BlockMovement>);
            method(l, "getIgnoreMovement", playerHasStatus<ActorStatusFlag::IgnoreMovement>);
            method(l, "hasTimedActions", playerHasTimedActions);
        }
        if (f95Layout()) {
            method(l, "isPlayerMoving", playerIsMovingWithGait);
            method(l, "isClimbing", playerHasStatus<ActorStatusFlag::Climbing>);
            method(l, "isDraggingCorpse", playerIsDraggingCorpse);
            method(l, "isTurning", playerIsTurning);
            method(l, "getTimedActionTimeModifier", playerTimedActionTimeModifier);
        }
        if (bridgeLayout() || f95Layout() || eightELayout())
            method(l, "getCharacterTraits", playerTraits);
        if (eightELayout()) {
            method(l, "setIgnoreMovement", setPlayerMovementLock<ef4IgnoreMovementOffset>);
            method(l, "setBlockMovement", setPlayerMovementLock<ef4BlockMovementOffset>);
            // Single player has no account; mods key per-player data by this name.
            const auto fork = config.profilePath.parent_path().parent_path().parent_path();
            traits.loadProfessions(fork / L"data" / L"skills" / L"skills.txt");
            method(l, "__skillRecipes", [](lua_State* state) {
                checkedPlayer(state);
                return host(state).traits.pushSkillRecipes(state);
            });
            method(l, "getProfessionId", [](lua_State* state) {
                checkedPlayer(state);
                return host(state).traits.pushProfessionId(state);
            });
            method(l, "getUsername", [](lua_State* state) { lua_pushliteral(state, "Player"); return 1; });
            method(l, "getZombieKills", [](lua_State* state) {
                checkedPlayer(state);
                const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
                // Player.kills follows corpse and immediately precedes born.
                uint32_t count = 0;
                std::memcpy(&count,image+familyPlayerRva.current()+0x2184,sizeof(count));
                lua_pushinteger(state,count);
                return 1;
            });
            method(l, "isFemale", [](lua_State* state) {
                checkedPlayer(state);
                const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
                // Player.look follows the u16 player slot. Player_Look starts with female.
                lua_pushboolean(state, image[familyPlayerRva.current()+2] != 0);
                return 1;
            });
        }
        // Pages read and torch strength are still placeholders.
        if (bridgeLayout() || eightELayout()) {
            method(l, "isClimbing", playerHasStatus<ActorStatusFlag::Climbing>);
            method(l, "getHoursSurvived", getHoursSurvived);
            method(l, "modifyTraitXPBoost", modifyTraitXPBoost);
            method(l, "getAlreadyReadPages", [](lua_State* state) { lua_pushinteger(state, 0); return 1; });
            method(l, "getTorchStrength", [](lua_State* state) { lua_pushnumber(state, 0); return 1; });
            // Older layouts retain their original descriptor.
            if (bridgeLayout()) method(l, "getDescriptor", [](lua_State* state) {
                lua_newtable(state);
                lua_pushcfunction(state, [](lua_State* current) {
                    lua_newtable(current);
                    lua_pushcfunction(current, [](lua_State* profession) {
                        lua_pushliteral(profession, "unemployed");
                        return 1;
                    });
                    lua_setfield(current, -2, "getName");
                    return 1;
                });
                lua_setfield(state, -2, "getCharacterProfession");
                lua_pushcfunction(state, [](lua_State* current) {
                    lua_pushliteral(current, "unemployed");
                    return 1;
                });
                lua_setfield(state, -2, "getProfession");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushboolean(current, 0); return 1; });
                lua_setfield(state, -2, "isFemale");
                return 1;
            });
        }
        if (deb8Layout() || eightELayout())
            method(l, "getVehicle", playerVehicle);
        if (eightELayout()) {
            method(l, "isPlayerMoving", playerIsMovingWithGait);
            method(l, "isClimbing", playerHasStatus<ActorStatusFlag::Climbing>);
            method(l, "getTimedActionTimeModifier", playerTimedActionTimeModifier);
            method(l, "IsRunning", playerHasStatus<ActorStatusFlag::Running>);
            method(l, "isLocal", [](lua_State* state) { checkedPlayer(state); lua_pushboolean(state, 1); return 1; });
            method(l, "getIndex", [](lua_State* state) { checkedPlayer(state); lua_pushinteger(state, 0); return 1; });
            method(l, "getID", [](lua_State* state) { checkedPlayer(state); lua_pushinteger(state, 0); return 1; });
            method(l, "getVoicePrefix", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushliteral(state, "VoiceMale");
                return 1;
            });
            method(l, "getCurrentExeStiffnessTimer", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushnumber(state, 0);
                return 1;
            });
            method(l, "getIsNPC", [](lua_State* state) { checkedPlayer(state); lua_pushboolean(state, 0); return 1; });
            method(l, "isExistInTheWorld", [](lua_State* state) { checkedPlayer(state); lua_pushboolean(state, 1); return 1; });
            method(l, "getSteamID", [](lua_State* state) { checkedPlayer(state); lua_pushinteger(state, 0); return 1; });
            method(l, "isDriving", [](lua_State* state) {
                checkedPlayer(state);
                playerVehicle(state);
                const bool driving = !lua_isnil(state, -1);
                lua_pop(state, 1);
                lua_pushboolean(state, driving);
                return 1;
            });
            method(l, "getUseableVehicle", playerVehicle);
            method(l, "getNearVehicle", playerVehicle);
            method(l, "isOutside", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushcfunction(state, playerSquare);
                lua_pushvalue(state, 1);
                if (lua_pcall(state, 1, 1, 0) == LUA_OK && !lua_isnil(state, -1)) {
                    lua_getfield(state, -1, "isOutside");
                    if (lua_isfunction(state, -1)) {
                        lua_pushvalue(state, -2);
                        if (lua_pcall(state, 1, 1, 0) == LUA_OK)
                            return 1;
                        lua_pop(state, 1);
                    } else {
                        lua_pop(state, 1);
                    }
                    lua_pop(state, 1);
                } else {
                    lua_pop(state, 1);
                }
                lua_pushboolean(state, 1);
                return 1;
            });
            method(l, "isSitOnGround", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushboolean(state, host(state).sittingOnFurniture);
                return 1;
            });
            method(l, "getDirectionAngleRadians", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushnumber(state, 0.0);
                return 1;
            });
            method(l, "getFallTime", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushnumber(state, 0.0);
                return 1;
            });
            method(l, "nullifyAiming", [](lua_State* state) {
                checkedPlayer(state);
                return 0;
            });
            method(l, "getTimeSurvived", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushliteral(state, "0 hours");
                return 1;
            });
            method(l, "getActionStateName", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushliteral(state, "idle");
                return 1;
            });
            method(l, "getContainer", [](lua_State* state) { checkedPlayer(state); lua_pushnil(state); return 1; });
            method(l, "getClothingItem_Back", [](lua_State* state) { checkedPlayer(state); lua_pushnil(state); return 1; });
            method(l, "getActiveLightItem", [](lua_State* state) { checkedPlayer(state); lua_pushnil(state); return 1; });
            method(l, "getAttackingWeapon", [](lua_State* state) { checkedPlayer(state); lua_pushnil(state); return 1; });
            method(l, "getContextDoorOrWindowOrWindowFrame", [](lua_State* state) { checkedPlayer(state); lua_pushnil(state); return 1; });
            method(l, "getEmitter", [](lua_State* state) {
                checkedPlayer(state);
                lua_newtable(state);
                lua_pushcfunction(state, [](lua_State* s) { lua_pushinteger(s, 0); return 1; });
                lua_setfield(state, -2, "playSound");
                lua_pushcfunction(state, [](lua_State* s) { lua_pushinteger(s, 0); return 1; });
                lua_setfield(state, -2, "playSoundImpl");
                lua_pushcfunction(state, [](lua_State* s) { lua_pushinteger(s, 0); return 1; });
                lua_setfield(state, -2, "playAmbientSound");
                lua_pushcfunction(state, [](lua_State* s) { lua_pushboolean(s, 0); return 1; });
                lua_setfield(state, -2, "isPlaying");
                lua_pushcfunction(state, [](lua_State* s) { lua_pushboolean(s, 1); return 1; });
                lua_setfield(state, -2, "isEmpty");
                lua_pushcfunction(state, [](lua_State* s) { lua_pushboolean(s, 0); return 1; });
                lua_setfield(state, -2, "hasSoundsToStart");
                for (const char* noop : {"stopSound", "stopSoundByName", "stopOrTriggerSound", "stopAll", "setPos", "setVolume", "setPitch", "setParameterValueByName"}) {
                    lua_pushcfunction(state, [](lua_State*) { return 0; });
                    lua_setfield(state, -2, noop);
                }
                return 1;
            });
            method(l, "getSprite", [](lua_State* state) { checkedPlayer(state); lua_pushnil(state); return 1; });
            method(l, "playSound", [](lua_State* state) { checkedPlayer(state); lua_pushinteger(state, 0); return 1; });
            method(l, "resetModel", [](lua_State* state) {
                checkedPlayer(state);
                host(state).refreshClothes = true;
                return 0;
            });
            method(l, "isEquippedClothing", [](lua_State* state) {
                checkedPlayer(state);
                lua_pushboolean(state, host(state).inventory.playerItemEquipped(state, 2));
                return 1;
            });
            method(l, "isPrimaryHandItem", [](lua_State* state) {
                checkedPlayer(state);
                host(state).inventory.pushPlayerHand(state, false);
                const bool match = !lua_isnil(state, -1) && lua_rawequal(state, 2, -1);
                lua_pop(state, 1);
                lua_pushboolean(state, match);
                return 1;
            });
            method(l, "isSecondaryHandItem", [](lua_State* state) {
                checkedPlayer(state);
                host(state).inventory.pushPlayerHand(state, true);
                const bool match = !lua_isnil(state, -1) && lua_rawequal(state, 2, -1);
                lua_pop(state, 1);
                lua_pushboolean(state, match);
                return 1;
            });
            for (const char* falseMethod : {
                "getNoDamage", "isInventive", "isBeingGrappled", "isGrappling", "isMeleePressed",
                "isDoStomp", "isAttackButtonDown", "isIgnoreAutoVault", "isIgnoringAimingInput", "isRandXp",
                "isDraggingCorpse", "isWearingAwkwardGloves", "isTurning", "shouldBeTurning", "pressedMovement",
                "tooDarkToRead"
            }) {
                method(l, falseMethod, [](lua_State* state) { checkedPlayer(state); lua_pushboolean(state, 0); return 1; });
            }
            for (const char* noopMethod : {
                "setNoDamage", "setDoShove", "setTurnDelta", "setIgnoreAimingInput", "setIsAiming",
                "setHaloNote", "transmitModData", "updateDiscomfortModifiers", "updateWornItemsVisionModifier",
                "setOutlineHighlight", "setOutlineHighlightCol", "setOutlineHlAttached",
                "reportEvent", "stopOrTriggerSound", "SetClothing", "faceThisObject",
                "setMetabolicTarget", "updateEquippedRadioFreq"
            }) {
                method(l, noopMethod, [](lua_State* state) { checkedPlayer(state); return 0; });
            }
        }
        if (ef4Layout()) {
            method(l, "getVehicle", playerVehicle);
            method(l, "isClimbing", playerIsClimbing);
            method(l, "setbClimbing", playerSetControl<Ef4PlayerControl::Climbing>);
            method(l, "isDeferredMovementEnabled", playerControl<Ef4PlayerControl::DeferredMovement>);
            method(l, "setDeferredMovementEnabled", playerSetControl<Ef4PlayerControl::DeferredMovement>);
            method(l, "isIgnoreContextKey", playerControl<Ef4PlayerControl::IgnoreContext>);
            method(l, "setIgnoreContextKey", playerSetControl<Ef4PlayerControl::IgnoreContext>);
            method(l, "isHideWeaponModel", playerControl<Ef4PlayerControl::HideWeaponModel>);
            method(l, "setHideWeaponModel", playerSetControl<Ef4PlayerControl::HideWeaponModel>);
            method(l, "setX", playerSetCoordinate<Ef4PlayerCoordinate::X>);
            method(l, "setY", playerSetCoordinate<Ef4PlayerCoordinate::Y>);
            method(l, "setZ", playerSetCoordinate<Ef4PlayerCoordinate::Z>);
            method(l, "setForceX", playerSetCoordinate<Ef4PlayerCoordinate::X, false>);
            method(l, "setForceY", playerSetCoordinate<Ef4PlayerCoordinate::Y, false>);
            method(l, "getLastZ", playerLastZ);
            method(l, "setLastZ", playerSetLastZ);
            method(l, "setCurrentSquareFromPosition", playerRefreshSquare);
            method(l, "StopAllActionQueue", playerStopActions);
            method(l, "get", playerStateParameter);
            method(l, "set", playerSetStateParameter);
            method(l, "setDefaultState", playerFinishFence);
            method(l, "setFallOnFront", playerSetFallOnFront);
            method(l, "getForwardDirectionX", playerFacing<-1>);
            method(l, "getForwardDirectionY", playerFacing<1>);
            method(l, "getForwardDirection", playerFacing<0>);
            method(l, "setTargetAndCurrentDirection", playerSetFacing);
            method(l, "climbOverFence", playerClimbFence);
            method(l, "climbThroughWindow", playerClimbWindow<false>);
            method(l, "climbThroughWindowFrame", playerClimbWindow<true>);
            method(l, "setRunning", playerSetMovement<Ef4PlayerMovement::Run>);
            method(l, "setSprinting", playerSetMovement<Ef4PlayerMovement::Sprint>);
            method(l, "setIgnoreMovement", playerSetMovement<Ef4PlayerMovement::IgnoreInput>);
            method(l, "setbFalling", playerSetMovement<Ef4PlayerMovement::Fall>);
            method(l, "getFallTime", playerFallMeasure<true>);
            method(l, "setFallTime", playerSetFallMeasure<true>);
            method(l, "getLastFallSpeed", playerFallMeasure<false>);
            method(l, "setLastFallSpeed", playerSetFallMeasure<false>);
        }
        if (ef4Layout() || f95Layout()) {
            method(l, "getActionStateName", playerActionStateName);
            method(l, "reportEvent", playerReportAnimationEvent);
        }
        if (ef4Layout() || f95Layout() || eightELayout()) {
            method(l, "getVariable", playerVariableSlot);
            method(l, "getVariableBoolean", playerVariable<1>);
            method(l, "getVariableFloat", playerVariable<2>);
            method(l, "getVariableString", playerVariable<3>);
            method(l, "GetVariable", playerVariable<3>);
            method(l, "setVariable", playerSetVariable);
            method(l, "SetVariable", playerSetVariable);
            method(l, "clearVariable", playerClearVariable);
            method(l, "ClearVariable", playerClearVariable);
            method(l, "containsVariable", playerVariable<0>);
        }
        if (townFrameLayout() || f95Layout() || eightELayout()) {
            method(l, "getPerkLevel", playerPerkLevel);
            method(l, "getXp", playerXp);
        }
        lua_pushvalue(l, -1);
        lua_pushcclosure(l, playerLookup, 1);
        lua_setfield(l, -2, "__index");
        lua_pushliteral(l, "IsoPlayer");
        lua_setfield(l, -2, "__metatable");
        lua_pop(l, 1);
        if (ef4Layout() || f95Layout() || eightELayout()) {
            luaL_newmetatable(l, "pzre.AnimationVariableSlot");
            lua_pushvalue(l, -1);
            lua_setfield(l, -2, "__index");
            method(l, "getKey", slotKey);
            method(l, "getValueBool", slotVariable<1>);
            method(l, "getValueFloat", slotVariable<2>);
            method(l, "getValueString", slotVariable<3>);
            method(l, "setValue", slotSetVariable);
            method(l, "clear", slotClearVariable);
            lua_pushliteral(l, "IAnimationVariableSlot");
            lua_setfield(l, -2, "__metatable");
            lua_pop(l, 1);
        }
        luaL_newmetatable(l, "pzre.CharacterActions");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        method(l, "size", characterActionCount<false>);
        method(l, "isEmpty", characterActionCount<true>);
        lua_pushliteral(l, "List");
        lua_setfield(l, -2, "__metatable");
        lua_pop(l, 1);
        // 8e26fe268 reads the player's native action count the same way; without this stock timed actions
        // (equipping from the hotbar, reading, crafting) cannot start: ISBaseTimedAction needs LuaTimedActionNew.
        if (f95Layout() || eightELayout())
            installTimedActions(l);
        if (f95Layout() || eightELayout()) {
            lua_pushcfunction(l, [](lua_State* current) {
                if (networkRole() != NetworkRole::Standalone)
                    return luaL_error(current, "SyncItemFields has no native multiplayer mapping");
                return 0;
            });
            lua_setglobal(l, "syncItemFields");
        }
        exposeAnimationStates(l);
        if (townFrameLayout() || f95Layout() || eightELayout())
            skills.expose(l);
        if (bridgeLayout() || f95Layout() || eightELayout())
            traits.expose(l);
        lua_newtable(l);
        method(l, "getTimeOfDay", getTimeOfDay);
        method(l, "getWorldAgeHours", getWorldAgeHours);
        method(l, "getWorldAgeDays", getWorldAgeDays);
        method(l, "getWorldAgeDaysSinceBegin", getWorldAgeDays);
        method(l, "getHour", getHour);
        method(l, "getMinutes", getMinutes);
        if (eightELayout()) {
            method(l, "getYear", calendar<0>);
            method(l, "getMonth", calendar<1>);
            method(l, "getDay", calendar<2>);
            method(l, "getDayPlusOne", calendar<3>);
        }
        method(l, "getNightsSurvived", getNightsSurvived);
        method(l, "getMinutesStamp", getMinutesStamp);
        method(l, "getMinutesPerDay", getMinutesPerDay);
        method(l, "getStartTimeOfDay", getStartTimeOfDay);
        method(l, "getHelicopterDay", getHelicopterDay);
        method(l, "setHelicopterDay", setHelicopterDay);
        method(l, "getHelicopterStartHour", helicopterHour);
        method(l, "getHelicopterEndHour", helicopterHour);
        if (ef4Layout() || eightELayout())
            method(l, "getNight", getNight);
        if (nativeWorldLifecycle()) {
            method(l, "getRealworldSecondsSinceLastUpdate", getWorldFrameSeconds);
            method(l, "getGameWorldSecondsSinceLastUpdate", getWorldFrameSeconds);
            method(l, "getTimeDelta", getWorldFrameSeconds);
        }
        if (bridgeLayout() || eightELayout()) {
            method(l, "getMultiplier", gameTimeMultiplier);
            method(l, "getTrueMultiplier", gameTimeMultiplier);
        }
        method(l, "getModData", gameTimeModData);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &clockKey);
        lua_pushcfunction(l, gameTime);
        lua_setglobal(l, "getGameTime");
        if (ef4Layout() || nativeUiHooksAvailable()) {
            lua_pushcfunction(l, [](lua_State* currentState) {
                lua_pushboolean(currentState, nativeGamePaused());
                return 1;
            });
            lua_setglobal(l, "isGamePaused");
        }
        lua_newtable(l);
        method(l, "getInstance", gameTime);
        lua_setglobal(l, "GameTime");
        lua_pushcfunction(l, isClient);
        lua_setglobal(l, "isClient");
        lua_pushcfunction(l, isServer);
        lua_setglobal(l, "isServer");
        lua_pushcfunction(l, isMultiplayer);
        lua_setglobal(l, "isMultiplayer");
        lua_pushcfunction(l, serverSoftReset);
        lua_setglobal(l, "isServerSoftReset");
        lua_pushcfunction(l, queueClientCommand);
        lua_setglobal(l, "sendClientCommand");
        lua_pushcfunction(l, sendServerCommand);
        lua_setglobal(l, "sendServerCommand");
        lua_pushcfunction(l, timestamp);
        lua_setglobal(l, "getTimestamp");
        lua_pushcfunction(l, timestampMs);
        lua_setglobal(l, "getTimestampMs");
        lua_pushcfunction(l, timestampMs);
        lua_setglobal(l, "getTimeInMillis");
        if (!config.stockLuaRoot.empty()) {
            std::error_code error;
            stockLuaRoot = fs::canonical(config.stockLuaRoot, error);
            if (!error)
                log("Stock Lua module root", stockLuaRoot.u8string().c_str());
            else
                log("Stock Lua module root unavailable", config.stockLuaRoot.u8string().c_str());
        }
        uiText.expose(l, stockLuaRoot.parent_path(), config.translations, config.language);
        if (sandbox)
            exposeSandbox(l, *sandbox);
        if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) {
            bodyDamage.expose(l, items);
            vitals.expose(l);
        }
        if (ef4Layout() || fiveAcLayout() || eightELayout())
            exposeCraftRecipe(l, inventory);
        if (ef4Layout() || bridgeLayout() || f95Layout())
            exposeUiSound(l);
        if (ef4Layout() || bridgeLayout() || eightELayout())
            exposeClimate(l);
        uiAssets.expose(l, config, stockLuaRoot.parent_path());
        if (!nativeZombieAppearanceAvailable())
            exposeDetachedItems(l);
        inventory.expose(l);
        if (eightELayout()) grid.prepareVehicleItems(config);
        grid.expose(l, inventory, animals, playerInstance);
        if (fiveAcLayout() || eightELayout())
            mapObjects.expose(l, grid, invokeMapObject);
        if (ef4Layout() || deb8Layout())
            bindLuaFishSchool(l);
        if (townWorldLayout())
            exposeSimulation(l);
        if (config.legacyJava)
            exposeFjlRuntime(l);
        if (!config.modelScripts.empty()) {
            if (luaL_loadstring(l, modelScriptApi) != LUA_OK)
                throw std::runtime_error(lua_tostring(l, -1));
            lua_createtable(l, 0, static_cast<int>(config.modelScripts.size()));
            for (const auto& [key, body] : config.modelScripts) {
                lua_pushlstring(l, body.data(), body.size());
                lua_setfield(l, -2, key.c_str());
            }
            if (lua_pcall(l, 1, 1, 0) != LUA_OK)
                throw std::runtime_error(lua_tostring(l, -1));
            lua_setfield(l, LUA_REGISTRYINDEX, "pzre.modelScript");
        }
        lua_newtable(l);
        scriptManager(l);
        lua_setfield(l, -2, "instance");
        lua_setglobal(l, "ScriptManager");
        luaL_newmetatable(l, "pzre.Item");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        method(l, "getActualWeight", getWeight);
        method(l, "setActualWeight", setWeight);
        method(l, "getName", getName);
        method(l, "getDisplayName", getItemDisplayName);
        method(l, "getDisplayCategory", getItemDisplayCategory);
        if (eightELayout()) {
            method(l, "getBloodClothingType", [](lua_State* state) {
                return pushBloodClothing(state, host(state).items, itemId(state));
            });
            method(l, "getCanHaveHoles", [](lua_State* state) {
                return pushCanHaveHoles(state, host(state).items, itemId(state));
            });
        }
        if (fiveAcLayout() || nativeZombieAppearanceAvailable() || eightELayout())
            method(l, "getBodyLocation", [](lua_State* current) {
                const auto overrideLocation = host(current).items.scriptProperty(itemId(current), "bodylocation");
                if (!overrideLocation.empty() && eightELayout())
                    pushBodyLocation(current, overrideLocation);
                else if (!overrideLocation.empty())
                    lua_pushlstring(current, overrideLocation.data(), overrideLocation.size());
                else
                    pushWardrobeBodyLocation(current, host(current).items.clothingName(itemId(current)));
                return 1;
            });
        method(l, "getModuleName", getModuleName);
        method(l, "getFullName", getFullName);
        method(l, "getItemType", scriptItemType);
        method(l, "isItemType", scriptIsItemType);
        method(l, "isUnwanted", scriptItemUnwanted<0>);
        method(l, "setUnwanted", scriptItemUnwanted<1>);
        method(l, "setWanted", scriptItemUnwanted<2>);
        if (nativeZombieAppearanceAvailable() || fiveAcLayout() || eightELayout())
            method(l, "getClothingItem", getItemClothing);
        if (nativeZombieAppearanceAvailable())
            method(l, "getClothingItemAsset", [](lua_State* current) {
                pushClothingAsset(current, host(current).items.clothingName(itemId(current)));
                return 1;
            });
        method(l, "hasTag", scriptHasTag);
        method(l, "getTags", getTags);
        if (fiveAcLayout() || eightELayout()) {
            method(l, "getDoubleClickRecipe", getScriptText<ItemTextField::DoubleClickRecipe>);
            method(l, "getTooltip", getScriptText<ItemTextField::Tooltip>);
            method(l, "getAmmoType", [](lua_State* state) {
                pushAmmoType(state, host(state).items.scriptText(itemId(state), ItemTextField::AmmoType));
                return 1;
            });
            method(l, "getAmmoBox", getScriptText<ItemTextField::AmmoBox>);
            method(l, "getMagazineType", getScriptText<ItemTextField::MagazineType>);
            method(l, "getPartType", getScriptText<ItemTextField::PartType>);
            method(l, "getMountOn", getScriptText<ItemTextField::MountOn>);
            method(l, "__weaponField", [](lua_State* state) {
                const auto* key = luaL_checkstring(state, 2);
                return pushScriptTextProperty(state, key);
            });
            method(l, "getMaxAmmo", [](lua_State* state) {
                const auto text = host(state).items.scriptText(itemId(state), ItemTextField::MaxAmmo);
                int count = 0;
                if (!text.empty())
                    std::from_chars(text.data(), text.data() + text.size(), count);
                lua_pushinteger(state, count);
                return 1;
            });
            method(l, "isRanged", [](lua_State* state) {
                const auto text = host(state).items.scriptText(itemId(state), ItemTextField::Ranged);
                lua_pushboolean(state, text == "true" || text == "TRUE" || text == "True" || text == "1");
                return 1;
            });
            method(l, "setDoubleClickRecipe", setDoubleClickRecipe);
            method(l, "getCapacity", getScriptNumber<ItemNumberField::Capacity>);
            method(l, "getWeightReduction", getScriptNumber<ItemNumberField::WeightReduction>);
            method(l, "getRunSpeedModifier", getScriptNumber<ItemNumberField::RunSpeedModifier>);
            method(l, "getConditionMax", getScriptNumber<ItemNumberField::ConditionMax>);
            method(l, "getConditionLowerChanceOneIn", getScriptNumber<ItemNumberField::ConditionLowerChanceOneIn>);
            method(l, "getLightStrength", getScriptNumber<ItemNumberField::LightStrength>);
            method(l, "getLightDistance", getScriptNumber<ItemNumberField::LightDistance>);
            method(l, "getCombatSpeedModifier", getScriptNumber<ItemNumberField::CombatSpeedModifier>);
        }
        if (fiveAcLayout() || eightELayout()) {
            method(l, "setKeepOnDeplete", setKeepOnDeplete);
            method(l, "isKeepOnDeplete", isKeepOnDeplete);
            method(l, "getStaticModel", getStaticModel);
            method(l, "getWorldStaticModel", [](lua_State* state) { return pushScriptTextProperty(state,"worldstaticmodel"); });
            method(l, "getIcon", [](lua_State* state) { return pushScriptTextProperty(state,"icon"); });
            method(l, "getAttachmentType", getAttachmentType);
            method(l, "getNormalTexture", [](lua_State* current) {
                return host(current).uiAssets.pushItemIcon(current, itemId(current));
            });
            method(l, "InstanceItem", instanceScriptItem);
            method(l, "setBodyLocation", setBodyLocation);
            method(l, "Load", loadScriptItem);
            const auto numberProperty = [](lua_State* state, const char* name, const char* key, lua_CFunction reader) {
                lua_pushstring(state, key);
                lua_pushcclosure(state, reader, 1);
                lua_setfield(state, -2, name);
            };
            numberProperty(l, "getWeightEmpty", "weightempty", readScriptNumberProperty);
            numberProperty(l, "getWeightWet", "weightwet", readScriptNumberProperty);
            method(l, "getReplaceOnDeplete", [](lua_State* state) { return pushScriptTextProperty(state, "replaceondeplete"); });
            method(l, "getReplaceOnUse", [](lua_State* state) { return pushScriptTextProperty(state, "replaceonuse"); });
            method(l, "getReplaceOnUseOn", [](lua_State* state) { return pushScriptTextProperty(state, "replaceonuseon"); });
            method(l, "getOpeningRecipe", [](lua_State* state) { return pushScriptTextProperty(state, "openingrecipe"); });
            method(l, "isCantEat", [](lua_State* state) {
                const auto text = host(state).items.scriptProperty(itemId(state), "canteat");
                lua_pushboolean(state, text == "true" || text == "TRUE" || text == "True" || text == "1");
                return 1;
            });
            numberProperty(l, "setWeightEmpty", "weightempty", writeScriptNumberProperty);
            numberProperty(l, "getDiscomfortModifier", "discomfortmodifier", readScriptNumberProperty);
            numberProperty(l, "getInsulation", "insulation", readScriptNumberProperty);
            numberProperty(l, "getWindresist", "windresistance", readScriptNumberProperty);
            numberProperty(l, "getWaterresist", "waterresistance", readScriptNumberProperty);
            numberProperty(l, "getUseDelta", "usedelta", readScriptNumberProperty);
            numberProperty(l, "setUseDelta", "usedelta", writeScriptNumberProperty);
            numberProperty(l, "getMinDamage", "mindamage", readScriptNumberProperty);
            numberProperty(l, "setMinDamage", "mindamage", writeScriptNumberProperty);
            numberProperty(l, "getMaxDamage", "maxdamage", readScriptNumberProperty);
            numberProperty(l, "setMaxDamage", "maxdamage", writeScriptNumberProperty);
        }
        method(l, "DoParam", doParam);
        lua_pushliteral(l, "Item");
        lua_setfield(l, -2, "__metatable");
        lua_pop(l, 1);
        luaL_newmetatable(l, "pzre.List");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        method(l, "size", listSize);
        method(l, "isEmpty", listEmpty);
        method(l, "get", listGet);
        method(l, "contains", listContains);
        lua_pushliteral(l, "List");
        lua_setfield(l, -2, "__metatable");
        lua_pop(l, 1);

        // The launch profile is immutable. Mod selector edits live in separate Lua lists.
        const int profilesLoaded = luaL_loadstring(l, R"lua(
local revision = ...
local loaded = getActivatedMods()
local profiles, order = {}, {}
local methods = {}
-- getMods() exposes a mutable ArrayList. Its content revision also changes
-- on set(), where the list length and iterator revision remain unchanged.
local index = setmetatable({}, {__mode="k"})
local function selection(mods)
    local current = revision(mods)
    local cached = index[mods]
    if cached and cached.revision == current then return cached end
    local count = mods:size()
    local reset = count ~= loaded:size()
    local ids = {}
    for i=0,count-1 do
        local id = mods:get(i)
        if type(id) == "string" then ids[id] = true end
        if not reset and id ~= loaded:get(i) then reset = true end
    end
    cached = {revision=current, ids=ids, reset=reset}
    index[mods] = cached
    return cached
end
local function copy(target, source)
    if target == source then return end
    target:clear()
    for i=0,source:size()-1 do target:add(source:get(i)) end
end
function methods:getMods() return self.mods end
function methods:getMapOrder() return self.maps end
function methods:isModActive(id)
    if type(id) ~= "string" then return self.mods:contains(id) end
    return selection(self.mods).ids[id] == true
end
function methods:setModActive(id, enabled)
    if not enabled then self.mods:remove(id)
    elseif not self.mods:contains(id) then self.mods:add(id) end
end
function methods:removeMod(id) self.mods:remove(id) end
function methods:removeMapOrder(id) self.maps:remove(id) end
function methods:clear() self.mods:clear() self.maps:clear() end
function methods:copyFrom(other)
    copy(self.mods, other:getMods())
    copy(self.maps, other:getMapOrder())
end
ActiveMods = {}
function ActiveMods.getById(id)
    local key = string.lower(id)
    if not profiles[key] then
        local profile = setmetatable({mods=ArrayList.new(), maps=ArrayList.new()}, {__index=methods})
        if key == "default" or key == "currentgame" then copy(profile.mods, loaded) end
        profiles[key] = profile
        order[#order+1] = profile
    end
    return profiles[key]
end
function ActiveMods.getByIndex(index) return order[index+1] end
function ActiveMods.requiresResetLua(profile)
    return selection(profile:getMods()).reset
end
ActiveMods.getById("default")
)lua");
        if (profilesLoaded == LUA_OK)
            lua_pushcfunction(l, [](lua_State* current) {
                lua_pushinteger(current, static_cast<lua_Integer>(arrayListContentRevision(current, 1)));
                return 1;
            });
        if (profilesLoaded != LUA_OK || lua_pcall(l, 1, 0, 0) != LUA_OK) {
            log("Cannot initialize active mod profiles", lua_tostring(l, -1));
            lua_pop(l, 1);
        }

        if (loot)
            loot->expose(l);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        eventsRef = luaL_ref(l, LUA_REGISTRYINDEX);
        lua_setglobal(l, "Events");
        for (size_t index = 0; index < eventNames.size(); ++index) {
            if (index >= PreDistribution && index <= InitWorld && !loot)
                continue;
            if (index == ZombieUpdate && !ef4Layout() && !eightELayout())
                continue;
            createEvent(l, eventNames[index]);
            lua_pop(l, 1);
        }
        lua_newtable(l);
        method(l, "AddEvent", addEventType);
        lua_setglobal(l, "LuaEventManager");
        lua_pushcfunction(l, triggerEvent);
        lua_setglobal(l, "triggerEvent");
        lua_rawgeti(l, LUA_REGISTRYINDEX, eventsRef);
        lua_newtable(l);
        lua_pushcfunction(l, missingEvent);
        lua_setfield(l, -2, "__index");
        lua_setmetatable(l, -2);
        lua_pop(l, 1);
        installMenu(l);
        installEngineStubs(l);
        if (eightELayout() && nativeUiHooksAvailable()) {
            // In a direct world launch there is no character-creation screen.
            // The stock initWorld callback checks MainScreen.instance before
            // using a menu descriptor. Publish the instance only in play.
            {
                int mapMinX = 0, mapMinY = 0, mapMaxX = 77, mapMaxY = 62;
                fs::path cells;
                const auto baked = config.bakedAssets.find("data/town/cells.txt");
                if (baked != config.bakedAssets.end()) {
                    cells = fs::u8path(baked->second);
                    if (!cells.is_absolute()) {
                        const auto runtime = config.profilePath.parent_path();
                        const auto fork = runtime.parent_path().parent_path();
                        if (fs::exists(fork / cells)) cells = fork / cells;
                        else if (fs::exists(runtime / cells)) cells = runtime / cells;
                    }
                }
                if (!cells.empty() && fs::exists(cells)) {
                    std::ifstream input(cells);
                    std::string line;
                    while (std::getline(input, line)) {
                        if (line.rfind("box ", 0) != 0) continue;
                        std::istringstream parse(line.substr(4));
                        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
                        if (parse >> x0 >> y0 >> x1 >> y1 && x1 >= x0 && y1 >= y0) {
                            mapMinX = x0; mapMinY = y0; mapMaxX = x1; mapMaxY = y1;
                        }
                        break;
                    }
                }
                lua_pushinteger(l, worldTileLimit());
                lua_setglobal(l, "pzreWorldTileLimit");
                lua_pushinteger(l, worldChunkAxis());
                lua_setglobal(l, "pzreWorldChunkAxis");
                lua_pushinteger(l, mapMinX);
                lua_setglobal(l, "pzreMapMinX");
                lua_pushinteger(l, mapMinY);
                lua_setglobal(l, "pzreMapMinY");
                lua_pushinteger(l, mapMaxX);
                lua_setglobal(l, "pzreMapMaxX");
                lua_pushinteger(l, mapMaxY);
                lua_setglobal(l, "pzreMapMaxY");
                lua_pushboolean(l, !replaceNativeUi);
                lua_setglobal(l, "pzreForkKeepsMap");
            }
            if (luaL_dostring(l, R"lua(
MainScreen = MainScreen or {}
do
    -- Map panels still need real UIElement layout and parent/child state.
    -- Keep the existing map data fallback separate from the panel itself.
    local newApi=UIWorldMap.new
    function UIWorldMap.new(widget)
        local panel=UIElement.new(widget)
        local rawApi=newApi()
        local state={cx=0.0, cy=0.0, zoom=14.0, bools={Isometric=false}}
        local minX, minY = pzreMapMinX or 0, pzreMapMinY or 0
        local maxX, maxY = pzreMapMaxX or 77, pzreMapMaxY or 62
        local api=setmetatable({
            getCenterWorldX=function() return state.cx end,
            getCenterWorldY=function() return state.cy end,
            getZoomF=function() return state.zoom end,
            centerOn=function(_, x, y) state.cx=tonumber(x) or state.cx; state.cy=tonumber(y) or state.cy end,
            setZoom=function(_, z) state.zoom=tonumber(z) or state.zoom end,
            getMinXInCells=function() return minX end,
            getMinYInCells=function() return minY end,
            getMaxXInCells=function() return maxX end,
            getMaxYInCells=function() return maxY end,
            getWidthInCells=function() return maxX - minX + 1 end,
            getHeightInCells=function() return maxY - minY + 1 end,
            getMinXInSquares=function() return minX * 256 end,
            getMinYInSquares=function() return minY * 256 end,
            getMaxXInSquares=function() return (maxX + 1) * 256 - 1 end,
            getMaxYInSquares=function() return (maxY + 1) * 256 - 1 end,
            getWidthInSquares=function() return (maxX - minX + 1) * 256 end,
            getHeightInSquares=function() return (maxY - minY + 1) * 256 end,
            isIsometric=function() return state.bools.Isometric == true end,
            getBoolean=function(_, k) return state.bools[k] == true end,
            setBoolean=function(_, k, v) state.bools[k] = (v == true) end,
            worldToUIX=function(_, wx, wy)
                local w = (panel.getWidth and panel:getWidth()) or 800
                return w * 0.5 + ((tonumber(wx) or 0) - state.cx) * 0.5
            end,
            worldToUIY=function(_, wx, wy)
                local h = (panel.getHeight and panel:getHeight()) or 600
                return h * 0.5 + ((tonumber(wy) or 0) - state.cy) * 0.5
            end,
            uiToWorldX=function(_, ux, uy)
                local w = (panel.getWidth and panel:getWidth()) or 800
                return state.cx + ((tonumber(ux) or 0) - w * 0.5) * 2.0
            end,
            uiToWorldY=function(_, ux, uy)
                local h = (panel.getHeight and panel:getHeight()) or 600
                return state.cy + ((tonumber(uy) or 0) - h * 0.5) * 2.0
            end,
        }, { __index = rawApi })
        function panel:getAPIv1() return api end
        panel.getAPIv2=panel.getAPIv1
        panel.getAPIv3=panel.getAPIv1
        return panel
    end
end
do
    -- Guard ISHotbar:canBeAttached against nil slot when releasing drag outside a valid slot.
    local function patchHotbar()
        if type(ISHotbar) == "table" and type(ISHotbar.canBeAttached) == "function" and not ISHotbar._pzreCanBeAttachedPatched then
            local orig = ISHotbar.canBeAttached
            ISHotbar.canBeAttached = function(self, slot, item)
                if not slot or not slot.def or not item then return false end
                return orig(self, slot, item)
            end
            ISHotbar._pzreCanBeAttachedPatched = true
        end
    end
    if Events and Events.OnGameStart and Events.OnGameStart.Add then
        Events.OnGameStart.Add(patchHotbar)
    end
    patchHotbar()
end
do
    local known = {}
    local function cellKey(x, y) return tostring(x) .. "_" .. tostring(y) end
    local visited = {
        setKnownInSquares = function(_, x1, y1, x2, y2)
            x1, y1 = math.floor(tonumber(x1) or 0), math.floor(tonumber(y1) or 0)
            x2, y2 = math.floor(tonumber(x2) or x1), math.floor(tonumber(y2) or y1)
            if x2 < x1 then x1, x2 = x2, x1 end
            if y2 < y1 then y1, y2 = y2, y1 end
            for y = math.floor(y1 / 256), math.floor(y2 / 256) do
                for x = math.floor(x1 / 256), math.floor(x2 / 256) do
                    known[cellKey(x, y)] = true
                end
            end
        end,
        isKnownInSquares = function(_, x1, y1, x2, y2)
            local x = math.floor(((tonumber(x1) or 0) + (tonumber(x2) or x1 or 0)) / 2 / 256)
            local y = math.floor(((tonumber(y1) or 0) + (tonumber(y2) or y1 or 0)) / 2 / 256)
            return known[cellKey(x, y)] == true
        end,
        forget = function() known = {} end,
    }
    WorldMapVisited = WorldMapVisited or {
        getInstance = function() return visited end,
        Reset = function() known = {} end,
    }
    WorldMapVisitedServer = WorldMapVisitedServer or WorldMapVisited
    local function markAroundPlayer()
        local player = getSpecificPlayer and getSpecificPlayer(0)
        if not player or not player.getX then return end
        local x, y = player:getX(), player:getY()
        visited:setKnownInSquares(x - 80, y - 80, x + 80, y + 80)
    end
    if Events and Events.OnTick and Events.OnTick.Add then Events.OnTick.Add(markAroundPlayer) end
    if Events and Events.OnGameStart and Events.OnGameStart.Add then Events.OnGameStart.Add(markAroundPlayer) end
end
do
    -- While the fork keeps its own UI, its native world map and minimap answer the Map key. Stock
    -- ISWorldMap.lua listens for the same key and opened a second map screen on top of it. That screen
    -- has no map to draw here, and its key, symbol panel and buttons stayed over the world after the
    -- native map closed. ISMiniMap.IsAllowed asks ISWorldMap.IsAllowed, so this covers both.
    local function keepForkMap()
        if not pzreForkKeepsMap or type(ISWorldMap) ~= "table" or ISWorldMap._pzreForkMap then return end
        ISWorldMap._pzreForkMap = true
        ISWorldMap.IsAllowed = function() return false end
    end
    if Events and Events.OnGameStart and Events.OnGameStart.Add then Events.OnGameStart.Add(keepForkMap) end
    keepForkMap()
end
do
    local function patchMapClose()
        if type(ISWorldMap) ~= "table" or type(ISWorldMap.close) ~= "function" or ISWorldMap._pzreClosePatched then return end
        local orig = ISWorldMap.close
        ISWorldMap.close = function(self, ...)
            if self then
                if self.keyUI then self.keyUI:setVisible(false) end
                if self.symbolsUI then
                    if self.symbolsUI.undisplay then self.symbolsUI:undisplay() end
                    self.symbolsUI:setVisible(false)
                end
            end
            local ok, err = pcall(orig, self, ...)
            if self and UIManager and UIManager.RemoveElement then
                if self.javaObject then UIManager.RemoveElement(self.javaObject) end
                UIManager.RemoveElement(self)
            end
            if not ok then error(err) end
        end
        ISWorldMap._pzreClosePatched = true
    end
    if Events and Events.OnGameStart and Events.OnGameStart.Add then Events.OnGameStart.Add(patchMapClose) end
    patchMapClose()
end
)lua") != LUA_OK) {
                log("Cannot install world map widget", lua_tostring(l, -1));
                lua_pop(l, 1);
            }
        }
        // Pure Lua stand-ins (ServerOptions, IsoObjectType, Capability ...); none reads build memory.
        if (bridgeLayout() || eightELayout())
            exposeBridgeCatalog(l);
        if (luaL_dostring(l, classMetatables) != LUA_OK) {
            log("Cannot install __classmetatables", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (eightELayout() && luaL_dostring(l, tileEdgeApi) != LUA_OK) {
            log("Cannot install tile edge queries", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (eightELayout() && luaL_dostring(l, tileOverlayApi) != LUA_OK) {
            log("Cannot install tile overlay registry", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (eightELayout() && luaL_dostring(l, playerSupportApi) != LUA_OK) {
            log("Cannot install player support", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (eightELayout() && luaL_dostring(l, legacySkillApi) != LUA_OK) {
            log("Cannot install Lua recipe and trait support", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (eightELayout() && luaL_dostring(l, zombieGearApi) != LUA_OK) {
            log("Cannot install zombie inventory", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (eightELayout() && !config.outfitTemplates.empty()) {
            if (luaL_loadbuffer(l, namedOutfitApi, sizeof(namedOutfitApi) - 1, "=named-outfits") == LUA_OK) {
                lua_newtable(l);
                int ordinal = 8192;
                for (const auto& [name, sex] : config.outfitTemplates) {
                    lua_createtable(l, 0, 2);
                    lua_pushinteger(l, ordinal++);
                    lua_setfield(l, -2, "ordinal");
                    lua_pushinteger(l, sex);
                    lua_setfield(l, -2, "sex");
                    lua_setfield(l, -2, name.c_str());
                }
                lua_newtable(l);
                for (const auto& [name, timing] : config.bumpEvents) {
                    lua_pushinteger(l, timing);
                    lua_setfield(l, -2, name.c_str());
                }
                if (lua_pcall(l, 2, 0, 0) != LUA_OK) {
                    log("Cannot install named outfit support", lua_tostring(l, -1));
                    lua_pop(l, 1);
                }
            } else {
                log("Cannot load named outfit support", lua_tostring(l, -1));
                lua_pop(l, 1);
            }
        }
        if (eightELayout() && luaL_dostring(l, vehicleControlApi) != LUA_OK) {
            log("Cannot install vehicle control", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (luaL_dostring(l, vehicleKeyApi) != LUA_OK) {
            log("Cannot install vehicle keys", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if ((fiveAcLayout() || eightELayout()) && luaL_dostring(l, weaponItemApi) != LUA_OK) {
            log("Cannot install Lua weapon items", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        if (townWorldLayout() || fiveAcLayout() || f95Layout() || eightELayout())
            globalObjects.expose(l);
        if (!stockLuaRoot.empty()) {
            lua_pushglobaltable(l);
            lua_newtable(l);
            method(l, "__index", stockClass);
            lua_setmetatable(l, -2);
            lua_pop(l, 1);
        }
        installStockFallback(l);
    }

    void releaseNightVision() noexcept
    {
        if (ownsNightVision && nightVision) _InterlockedCompareExchange8(nightVision, 0, 1);
        ownsNightVision = false;
    }

    ~LuaHost()
    {
        closing = true;
        releaseNightVision();
        if (f95Layout()) {
            captureLocalAnimationEvents(false);
            clearLocalActionHandItems();
        }
        grid.retireZombies(state.get());
        retireJavaLuaWorld(state.get());
        detachPublishedLuaState(state.get());
        previousCallbacks.clear();
        events.clear();
        state.reset();
        items.discard();
    }

    void boot(bool worldReload = false)
    {
        const LuaLoadBatch reportBatch;
        lua_State* l = state.get();
        javaLua = initializeJavaLua(l);
        if (javaLua && (ef4Layout() || fiveAcLayout() || f95Layout()))
            publishJavaSandbox(l);
        if (!plan.empty()) {
            activePhase = LuaPhase::Shared;
            loadStockAtStartup("defines");
            // Stock's own helpers (round, strsplit, isTable, math.clamp, math.rangesOverlap ...).
            loadStockAtStartup("env");
            loadStockAtStartup("luautils");
            loadStockAtStartup("Definitions/HairOutfitDefinitions");
            loadStockAtStartup("VehicleZoneDefinition");
            if (f95Layout() || eightELayout()) {
                loadStockAtStartup("Logs/ISLogSystem", true);
                loadStockAtStartup("TimedActions/ISTransferAction", true);
            }
            // Stock loads all of its shared definitions before any mod; mods extend this one without a require.
            if (bridgeLayout() || eightELayout())
                loadStockAtStartup("Definitions/MakeUpDefinitions");
            // Stock fills the shared symbol tabs before mods add custom icons.
            // The stock button layout expects each tab to have complete rows.
            if (eightELayout() && nativeUiHooksAvailable())
                loadStockAtStartup("Definitions/MapSymbolDefinitions");
            if (eightELayout()) {
                loadStockAtStartup("Definitions/ClothingSelectionDefinitions");
                loadStockAtStartup("Items/OnBreak");
                loadStockAtStartup("Foraging/forageSystem");
                loadStockAtStartup("Definitions/animal/AnimalGenomeDefinitions");
                loadStockAtStartup("Definitions/animal/AnimalAvatarDefinition");
                loadStockAtStartup("Definitions/animal/AnimalPartsDefinitions");
            }
            loadStockAtStartup("FeedingTrough/Definitions/FeedingTroughDefinitions");
            activePhase = LuaPhase::Client;
            loadStockAtStartup("PZAPI/ModOptions");
            loadStockAtStartup("TimedActions/ISContextualActions");
            if (eightELayout()) {
                loadStockAtStartup("ISUI/ISPanel");
                loadStockAtStartup("ISUI/Animal/ISAnimalContextMenu");
                loadStockAtStartup("ISUI/ISButton");
                loadStockAtStartup("ISUI/ISResizeableButton");
                loadStockAtStartup("ISUI/ISScrollBar");
                loadStockPlayerData();
            }
            if (nativeUiHooksAvailable()) {
                constexpr const char* uiModules[] = {
                    "PZAPI/ui/atoms/AtomExtensions", "PZAPI/ui/atoms/Meta", "PZAPI/ui/atoms/Node",
                    "PZAPI/ui/atoms/Text", "PZAPI/ui/atoms/TextEntry", "PZAPI/ui/atoms/Texture",
                    "PZAPI/ui/molecules/Panel", "PZAPI/ui/molecules/ImageButton", "PZAPI/ui/molecules/TextButton",
                    "PZAPI/ui/molecules/ScrollBarVertical", "PZAPI/ui/organisms/Window"
                };
                for (const auto name : uiModules)
                    loadStockAtStartup(name);
                activePhase = LuaPhase::Shared;
                loadStockAtStartup("keyBinding");
                activePhase = LuaPhase::Client;
                if (replaceNativeUi) {
                    loadStockAtStartup("ISUI/ISContextMenu");
                    loadStockAtStartup("ISUI/ISInventoryPaneContextMenu");
                    loadStockAtStartup("ISUI/ISWorldObjectContextMenu");
                    loadStockPlayerData();
                }
            }
            activePhase = LuaPhase::Server;
            loadStockAtStartup("BuildingObjects/ISBuildingObject");
            if (eightELayout())
                loadStockAtStartup("BuildingObjects/ISMoveableCursor");
            loadStockAtStartup("XpSystem/XpSystem_text");
            loadStockAtStartup("XpSystem/XPSystem_SkillBook");
            activePhase = LuaPhase::Registry;
        }
        if (LuaAnimals::supported() || (eightELayout() && !plan.empty())) {
            // Registration is pure stock Lua. Native ranch access is layout-specific.
            if (LuaAnimals::supported())
                animals.readRanches(wardrobeFile.parent_path().parent_path() / L"town" / L"zones.txt");
            activePhase = LuaPhase::Shared;
            constexpr const char* animalModules[] = {
                "Definitions/animal/ChickenDefinitions", "Definitions/animal/CowDefinitions",
                "Definitions/animal/DeerDefinitions", "Definitions/animal/MouseDefinitions",
                "Definitions/animal/PigDefinitions", "Definitions/animal/RabbitDefinitions",
                "Definitions/animal/RaccoonDefinitions", "Definitions/animal/RatDefinitions",
                "Definitions/animal/SheepDefinitions", "Definitions/animal/TurkeyDefinitions",
                "Definitions/animal/RanchZoneDefinitions"
            };
            for (const auto name : animalModules)
                loadStockAtStartup(name);
            activePhase = LuaPhase::Registry;
        }
        if (loot) {
            activePhase = LuaPhase::Server;
            loadStockAtStartup("Items/Distribution_BagsAndContainers");
            if (eightELayout()) {
                loadStockAtStartup("Items/WorldFiller");
                for (const auto* module : {"Items/ApplianceOverlays", "Items/CounterOverlays",
                    "Items/FixturesOverlays", "Items/FloorStreetOverlays", "Items/FloorTileOverlays",
                    "Items/FloorWoodOverlays", "Items/FurnitureOfficeOverlays", "Items/SeatingOverlays",
                    "Items/StorageOverlays", "Items/TileOverlays", "Items/TileOverlaysSmooth",
                    "Items/WallsBrickOverlays"})
                    loadStockAtStartup(module);
                loadStockAtStartup("RandomizedWorldContent/StoryClutter/StoryClutter_Definitions");
            }
            constexpr const char* clutterModules[] = {
                "Items/Distribution_BinJunk", "Items/Distribution_ClosetJunk",
                "Items/Distribution_CounterJunk", "Items/Distribution_DeskJunk",
                "Items/Distribution_ShelfJunk", "Items/Distribution_SideTableJunk",
                "Vehicles/VehicleDistribution_GloveBoxJunk", "Vehicles/VehicleDistribution_SeatJunk",
                "Vehicles/VehicleDistribution_TrunkJunk"
            };
            for (const auto name : clutterModules)
                loadStockAtStartup(name);
            loot->linkStockClutter(l);
            activePhase = LuaPhase::Registry;
        }
        bool exhausted = false;
        for (const auto& source : plan) {
            if (activePhase < LuaPhase::Client && source.phase >= LuaPhase::Client) {
                activePhase = LuaPhase::Shared;
                if (!exhausted)
                    loadStockAtStartup("TimedActions/ISInventoryTransferUtil");
            }
            if ((fiveAcLayout() || eightELayout()) && !exhausted && activePhase < LuaPhase::Server &&
                    source.phase >= LuaPhase::Server) {
                activePhase = LuaPhase::Server;
                // Stock loads its server crop definitions and map callbacks before selected mod files.
                constexpr const char* farmingModules[] = {
                    "Farming/farming_vegetableconf", "Farming/farming_vegetableconf_herbs",
                    "Farming/farming_vegetableconf_herbs_sprites", "Farming/farming_vegetableconf_vegetables",
                    "Farming/farming_vegetableconf_vegetables_sprites", "Map/MapObjects/MOFarming"
                };
                for (const auto name : farmingModules)
                    loadStockAtStartup(name, true);
            }
            activePhase = source.phase;
            const std::string key = source.path.u8string();
            if (loaded.count(key))
                continue;
            if (exhausted) {
                noteLoad("lua", key.c_str(), false, "not enough memory");
                continue;
            }
            begin();
            const bool ok = load(l, source, key);
            if (!ok) {
                const char* failure = lua_tostring(l, -1);
                exhausted = failure && std::string(failure).find("not enough memory") != std::string::npos;
            }
            finish(ok, key.c_str());
            lua_pop(l, 1);
        }

        activePhase = LuaPhase::All;
        // Object classification otherwise parses all stock tile files on
        // the first town scan. This immutable table uses no Lua/game state.
        std::future<void> tileLoad;
        if (!worldReload && eightELayout() && (listening("OnFillContainer") || listening("OnZombieUpdate") ||
                listening("LoadGridsquare"))) {
            try { tileLoad = std::async(std::launch::async, preloadTileProperties); }
            catch (const std::exception&) {} // The lazy path is still available.
        }
        dispatch(GameBoot);
        loadModOptions();
        for (size_t event = PreDistribution; event < InitWorld; ++event)
            dispatch(static_cast<Event>(event));
        dispatchBootstrapWorldInit();
        flushHotbarRegistrations();
        captureHotbar();
        if (worldReload && loot)
            loot->finishLuaRegistration(l, items);
        // The loaded mod graph is long-lived. Collect short-lived UI tables
        // separately instead of repeatedly traversing every loaded script.
        lua_gc(l, LUA_GCGEN, 4, 100);
    }

    bool needsWorldReload(bool playerReady, bool playing, UiScene scene) const noexcept
    {
        return openedWorld && (scene == UiScene::MainMenu ||
            (playerReady && playing && boundWorld != worldSaveState().revision));
    }

    void retireWorldUi()
    {
        hideModUi();
        showModPanels({});
        if (modelPreviewsSupported())
            publishModelPreviews({});
    }

    void loadStockAtStartup(const char* module, bool resolveSelected = false)
    {
        const auto* source = resolveSelected ? moduleSource(module) : stockSource(module);
        if (!source)
            return;
        const auto key = source->path.u8string();
        if (loaded.count(key))
            return;
        lua_State* l = state.get();
        begin();
        finish(load(l, *source, key), key.c_str());
        lua_pop(l, 1);
    }

    void loadStockPlayerData()
    {
        loadStockAtStartup("ISUI/PlayerData/ISPlayerData");
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        lua_rawgeti(l, LUA_REGISTRYINDEX, eventsRef);
        lua_getfield(l, -1, "OnPostSave");
        lua_getfield(l, -1, "Remove");
        lua_getglobal(l, "destroyAllPlayerData");
        if (lua_isfunction(l, -1)) {
            // The fork also emits OnPostSave for in-game saves. The stock UI lifetime follows the world.
            if (lua_pcall(l, 1, 0, 0) != LUA_OK)
                log("Stock player UI save callback", lua_tostring(l, -1));
            previousCallbacks.clear();
        }
        lua_settop(l, top);
    }

    void loadModOptions()
    {
        lua_State* l = state.get();
        lua_getglobal(l, "PZAPI");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            return;
        }
        lua_getfield(l, -1, "ModOptions");
        lua_remove(l, -2);
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            return;
        }
        lua_getfield(l, -1, "load");
        if (!lua_isfunction(l, -1)) {
            lua_pop(l, 2);
            return;
        }
        lua_insert(l, -2);
        begin();
        const bool ok = lua_pcall(l, 1, 0, 0) == LUA_OK;
        finish(ok, "PZAPI.ModOptions:load");
        if (!ok)
            lua_pop(l, 1);
    }

    void worldFrame(std::optional<PlayerState> position, bool playing, const unsigned char* image, void* context,
        bool renderModUi, float seconds, bool dispatchTick = true,
        const std::vector<ZombieUpdateBatch>* zombieUpdates = nullptr, UiScene uiScene = UiScene::None)
    {
        if (!position) {
            simulation.leave();
            resetDerivedEvents();
            if (fiveAcLayout()) {
                clearDryingCraftCompletions();
                clearHandcraftCompletions();
            }
            if (modelPreviewsSupported())
                publishModelPreviews({});
            if (nativeWorldLifecycle()) {
                if (renderModUi) {
                    // No player frame means a front-end sub-screen or a transition:
                    // the root-menu brand must not survive it, whatever painted last.
                    lua_State* l = state.get();
                    const int top = lua_gettop(l);
                    lua_getglobal(l, "pzre");
                    if (lua_istable(l, -1)) {
                        lua_pushboolean(l, 0);
                        lua_setfield(l, -2, "brandMenu");
                    }
                    lua_settop(l, top);
                }
                if (boundWorld) {
                    retireJavaLuaWorld(state.get());
                    clearAnimationVariables();
                    animals.clear();
                    globalObjects.clear(state.get());
                    clearStockUi();
                }
                boundWorld.reset();
                releaseMenuRefs();
                if (renderModUi && player) {
                    hideModUi();
                    showModPanels({});
                } else if (renderModUi && nativeUiHooksAvailable() && uiScene != UiScene::MainMenu) {
                    hideModUi();
                }
            }
            clearPlayer();
            return;
        }
        if (playing && !boundWorld) {
            // A named harness run has a transient player before its save_world
            // command. Opening the anonymous world here boots every mod twice.
            static const bool namedHarness = [] {
                wchar_t value[2]{};
                return GetEnvironmentVariableW(L"PZRE_WORKSHOP_NAMED_HARNESS", value, 2) == 1 && value[0] == L'1';
            }();
            if (waitingForNativePopulationWorldName() || (namedHarness && eightELayout() && nativeSaveWorldUnnamedHarness())) {
                profileWorldEntry();
                return;
            }
        }
        const auto world = worldSaveState();
        const bool newSession = boundWorld != world.revision;
        const bool newCharacter = !newSession && player && player->dead && !position->dead;
        const bool entered = (!player || newSession || newCharacter) && playing;
        if (!entered && (!player || newSession))
            return;
        if (entered && newCharacter) {
            removeObjectModData(state.get(), localPlayerModData);
            forgetAnimationVariables(world.revision, 0);
            clearPlayer();
        }
        if (newSession) {
            simulation.leave();
            if (boundWorld)
                clearStockUi();
            clearPlayer();
        }
        const auto widgetScene = uiScene == UiScene::Pause ? UiScene::Pause : UiScene::World;
        if (nativeUiHooksAvailable() && (entered || uiScene == UiScene::World || uiScene == UiScene::Pause))
            selectStockUiScene(widgetScene);
        const auto previous = player;
        player = position;
        if (entered) {
            profileWorldEntry();
            mainMenuEntered = false;
            ++playerGeneration;
            cleanInventory.reset();
            sittingOnFurniture = false;
            playerKillDone = player->dead;
            scriptVariables.clear();
            speech = {};
            worldTicks = 0;
        }
        LiveBindings live(*this, image, context, playing && networkRole() == NetworkRole::Standalone);
        const bool initializeWorld = entered && newSession;
        const bool initGlobalObjects = initializeWorld &&
            (townWorldLayout() || fiveAcLayout() || f95Layout() || eightELayout()) &&
            networkRole() == NetworkRole::Standalone;
        if (initializeWorld) {
            const auto saved = world.loaded ? readWorldModData(image) : std::string{};
            resetModData(state.get(), saved);
            restoreSandboxOverrides(state.get());
            if (nativeZombieAppearanceAvailable())
                grid.restoreDeb8ZombieHistory(state.get());
            if (javaLua)
                resetJavaLuaWorld(state.get());
            if ((fiveAcLayout() || f95Layout()) && !publishJavaSandbox(state.get()))
                refreshSandboxVars(state.get());
            if (ef4Layout()) {
                if (auto* recipes = activeCraftRecipes())
                    recipes->applyPendingEdits();
                if (!publishJavaSandbox(state.get()))
                    refreshSandboxVars(state.get());
                peekObjectModData(state.get(), localAnimationModData);
                restoreExtendedAnimationVariables(state.get(), -1, image + ef4PlayerRva, context);
                lua_pop(state.get(), 1);
                loadNativeSurvivors(state.get());
            }
            if (LuaAnimals::supported())
                animals.load(state.get());
            if (initGlobalObjects)
                globalObjects.load(state.get());
            boundWorld = world.revision;
            openedWorld = true;
            newWorld = !world.loaded;
        }
        const JavaLuaWorldScope javaWorld(javaLua ? state.get() : nullptr, world.revision, playerGeneration);
        if ((ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) && image && playing)
            runFjlWorldFrame(true, true, dispatchTick);
        // The harness can start the native clock before its save_world or load command names a world.
        if (playing && player->clock && !deferredWorldInit.empty() && !nativeSaveWorldDirectory().empty()) {
            auto pending = std::exchange(deferredWorldInit, {});
            pending.erase(std::remove_if(pending.begin(), pending.end(), [this](const auto& callback) {
                return !hasCallback(eventNames[InitWorld], callback);
            }), pending.end());
            dispatchTo(InitWorld, pending, callbacksRevision, 0, nullptr, true);
        }
        if (entered) {
            if (initializeWorld) {
                dispatch(InitGlobalModData);
                if (initGlobalObjects) {
                    dispatch(GlobalObjectServerInit);
                    dispatch(GlobalObjectClientInit);
                }
                if (player->clock)
                    dispatch(GameTimeLoaded);
                if (newWorld)
                    dispatch(NewGame);
            }
            if (eightELayout() && nativeUiHooksAvailable()) {
                auto* l = state.get();
                if (luaL_dostring(l, "pzre.bindWorldScreen()") != LUA_OK) {
                    log("Cannot install world pause panel", lua_tostring(l, -1));
                    lua_pop(l, 1);
                }
            }
            for (const Event event : {CreatePlayer, GameStart, Load}) {
                log("Dispatching native Lua event", eventNames[event]);
                dispatch(event);
                if ((event == CreatePlayer && (f95Layout() || eightELayout())) ||
                        (event == GameStart && eightELayout()))
                    ensureStockHotbar();
            }
            // Classes the bridge registers lazily exist by now; cover them too.
            installStockFallback(state.get());
            dumpLuaApi(state.get());
        }
        if (playing && image && context && fiveAcLayout() && networkRole() == NetworkRole::Standalone)
            recipeCallbacksReady = true;
        if (!dispatchTick)
            return;
        // One memory-check cache for the whole dispatch: the game thread stays
        // parked while Lua runs, and mods re-read the same heap regions in
        // thousands of getter calls per frame. Per-call scopes kept paying
        // VirtualQuery for each of them. The cache dies with this frame.
        const ReadableScope frameReads;
        if (playing && recipeCallbacksReady)
            dispatchRecipeCallbacks();
        if (luaActionCount && player->dead)
            advanceTimedActions(0.f, true);
        if (previous && !previous->dead && player->dead) {
            playerKillDone = true;
            dispatch(PlayerDeath);
            fire("OnCharacterDeath", pushPlayerOnly);
        }
        if (didSaveWorld(world.revision))
            dispatch(PostSave);
        worldFrameSeconds = std::isfinite(seconds) ? std::max(0.f, seconds) : 0.f;
        if (playing) {
            const GameplayTimingScope timing(GameplayPhase::LuaEvents);
            if (fiveAcLayout())
                mapObjects.dispatch(state.get(), grid);
            dispatchSimulation();
            if (LuaAnimals::supported())
                animals.step(state.get(), seconds);
            if (refreshClothes) {
                refreshClothes = false;
                refreshingClothes = true;
                fire("OnClothingUpdated", pushPlayerOnly);
                refreshingClothes = false;
            }
            dispatchKeys(true);
            deliverClientCommands();
            if (previous && previous->clock && player->clock)
                advanceClock(*previous->clock, *player->clock);
            if (ef4Layout()) {
                const auto changes = takeEf4PlayerTransitions(world.revision);
                for (size_t i = 0; i < changes.count; ++i) {
                    const auto change = changes.entries[i];
                    dispatch(PlayerStateChange, (change.previous << 8) | change.current);
                }
            }
            if (eightELayout() && !nativeGamePaused()) {
                grid.advanceZombiePaths(state.get(), worldFrameSeconds * nativeGameSpeedMultiplier());
                updateSurvivorMotion(state.get(), worldFrameSeconds * nativeGameSpeedMultiplier());
            }
            if (zombieUpdates && !zombieUpdates->empty()) {
                if (javaLua && wantsJavaZombieUpdates()) {
                    std::vector<jint> ids;
                    std::unordered_set<uint32_t> seen;
                    for (const auto& batch : *zombieUpdates) {
                        for (const auto id : batch.ids) {
                            const auto* zombie = grid.findUpdatedZombie(id, batch.collection);
                            if (zombie && !zombie->dead && seen.insert(id).second)
                                ids.push_back(static_cast<jint>(id));
                        }
                    }
                    dispatchJavaZombieUpdates(world.revision, ids);
                }
                dispatchZombieUpdates(*zombieUpdates);
            }
            if (luaActionCount && !player->dead && worldFrameSeconds > 0.f && !nativeGamePaused()) {
                // Stock timed actions advance in 30 Hz game-time units.
                const float elapsed = worldFrameSeconds * 30.f * nativeGameSpeedMultiplier();
                if (std::isfinite(elapsed) && elapsed > 0.f)
                    advanceTimedActions(elapsed, false);
            }
            fireDerivedTickEvents(previous);
            dispatch(PlayerUpdate);
            dispatch(Tick);
            ++worldTicks;
        } else if (renderModUi && uiScene == UiScene::Pause) {
            dispatchKeys();
            const auto ticks = worldTicks;
            fire("OnTickEvenPaused", [ticks](lua_State* l) {
                lua_pushnumber(l, static_cast<lua_Number>(ticks));
                return 1;
            });
        }
        if (renderModUi) {
            if (!nativeUiHooksAvailable()) {
                if (!modNoticeShown) {
                    modNoticeShown = true;
                    showModNotice();
                }
                serviceMenu();
            }
            if ((playing || uiScene == UiScene::Pause) && (!nativeUiHooksAvailable() || stockUiScene == widgetScene))
                handForkToMods(uiScene);
            else
                hideModUi();
        }
    }

    bool hasZombieUpdateListeners() const
    {
        const auto found = events.find(eventNames[ZombieUpdate]);
        return found != events.end() && !found->second->empty();
    }

    bool testDryingRecipe(const DryingCraftTest& selected, const unsigned char* image, void* context)
    {
        const auto world = worldSaveState();
        if (!recipeCallbacksReady || !player || boundWorld != world.revision || !image || !context ||
            liveGameContext || lua_gethook(state.get()) || networkRole() != NetworkRole::Standalone)
            return false;
        const auto actor = de755Player(image, context);
        if (!actor || actor->dead)
            return false;

        struct RestorePlayer {
            std::optional<PlayerState>& current;
            std::optional<PlayerState> previous;
            ~RestorePlayer() { current = std::move(previous); }
        } restorePlayer{player, std::exchange(player, actor)};
        const LiveBindings live(*this, image, context);
        const JavaLuaWorldScope javaWorld(javaLua ? state.get() : nullptr, world.revision, playerGeneration);
        lua_State* l = state.get();
        struct RestoreStack {
            lua_State* state;
            int top;
            ~RestoreStack() { lua_settop(state, top); }
        } restoreStack{l, lua_gettop(l)};
        playerInstance(l);
        return runDryingRecipeTest(l, inventory, selected, -1, recipeCallbackRunner());
    }

    void javaWorldCallback(const unsigned char* image, void* context, const PlayerState* position,
        void (*callback)(void*), void* argument)
    {
        const auto revision = worldSaveState().revision;
        if (position && (!player || boundWorld != revision))
            worldFrame(*position, true, image, context, false, 0.f, false);
        if (!player || boundWorld != revision) {
            callback(argument);
            return;
        }
        const auto previous = player;
        if (position)
            player = *position;
        LiveBindings live(*this, image, context);
        const JavaLuaWorldScope javaWorld(javaLua ? state.get() : nullptr, revision, playerGeneration);
        callback(argument);
        player = previous;
    }

    void javaModBoot(JNIEnv* env, jclass type, jmethodID method, const jvalue* arguments)
    {
        if (javaLua)
            callJavaInLuaScope(state.get(), env, type, method, arguments);
        else
            env->CallStaticVoidMethodA(type, method, arguments);
    }

    std::string captureSave(const unsigned char* image, void* context, std::string& populationCheckpoint)
    {
        if (!player || boundWorld != worldSaveState().revision || networkRole() == NetworkRole::Client)
            return {};
        const NativeFishFrame fishFrame(image, context);
        const UiSoundFrame sound(image, context);
        LiveBindings live(*this, image, context);
        const JavaLuaWorldScope javaWorld(javaLua ? state.get() : nullptr, *boundWorld, playerGeneration);
        const NativeSurvivorFrame survivorFrame(image, context);
        const NativePlayerVitalsFrame vitalsFrame(image, context, fiveAcLayout() && networkRole() == NetworkRole::Standalone);
        if (recipeCallbacksReady && image && context)
            dispatchRecipeCallbacks();
        dispatch(Save);
        if (fiveAcLayout())
            populationCheckpoint = captureFjlPopulationCheckpoint(*boundWorld);
        if (nativeZombieAppearanceAvailable())
            grid.saveDeb8ZombieHistory(state.get());
        if (LuaAnimals::supported())
            animals.save(state.get());
        if (ef4Layout()) {
            pushExtendedAnimationVariables(state.get(), image + ef4PlayerRva);
            setObjectModData(state.get(), localAnimationModData, -1);
            lua_pop(state.get(), 1);
            saveNativeSurvivors(state.get());
        }
        if (townWorldLayout() || fiveAcLayout() || f95Layout() || eightELayout())
            globalObjects.save(state.get());
        saveSandboxOverrides(state.get());
        return snapshotModData(state.get());
    }

    void getAnimalVisuals(std::vector<AnimalVisual>& visuals) const
    {
        if (boundWorld && player)
            animals.readVisuals(visuals);
    }

    void mergeWardrobe(std::optional<std::string>& overlay)
    {
        applyWardrobe(state.get(), wardrobeFile, overlay);
    }

    // Front-end sub-screens run no bridge frame; the engine's native UI draw
    // hook calls this so the root-menu brand cannot linger there.
    void clearBrandMenu()
    {
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        lua_getglobal(l, "pzre");
        if (lua_istable(l, -1)) {
            lua_pushboolean(l, 0);
            lua_setfield(l, -2, "brandMenu");
        }
        lua_settop(l, top);
        hideModUi();
    }

    void menuFrame(bool renderModUi, float seconds)
    {
        if (nativeUiHooksAvailable())
            selectStockUiScene(UiScene::MainMenu);
        if (renderModUi)
            worldFrameSeconds = std::isfinite(seconds) ? std::max(0.f, seconds) : 0.f;
        if (!mainMenuEntered) {
            mainMenuEntered = true;
            dispatch(MainMenuEnter);
            if (fiveAcLayout())
                loadModOptions();
        }
        if (renderModUi && stockUiScene == UiScene::MainMenu) {
            dispatchKeys();
            handForkToMods(UiScene::MainMenu);
        }
    }

    void unmappedFrame()
    {
        ensureUnmappedPlayer();
        int clickX = 0;
        int clickY = 0;
        int clickZ = 0;
        if (player && forkClick(clickX, clickY, clickZ)) {
            player->x = static_cast<float>(clickX);
            player->y = static_cast<float>(clickY);
            player->z = static_cast<float>(clickZ);
        }
        if (!unmappedEntered) {
            unmappedEntered = true;
            mainMenuEntered = false;
            log("Dispatching Lua world events without the native player layout");
            dispatch(GameStart);
            dispatch(Load);
            captureHotbar();
        }
        dispatch(Tick);
        ++worldTicks;
        if (!modNoticeShown) {
            modNoticeShown = true;
            showModNotice();
        }
        serviceMenu();
        handForkToMods();
    }

    static float luaFloat(lua_State* l, int table, const char* field)
    {
        lua_getfield(l, table, field);
        const float value = static_cast<float>(lua_tonumber(l, -1));
        lua_pop(l, 1);
        return value;
    }

    static int luaPixel(lua_State* l, int table, const char* field)
    {
        const float value = luaFloat(l, table, field);
        return std::isfinite(value) ? static_cast<int>(std::clamp(value, -1048576.f, 1048576.f)) : 0;
    }

    std::optional<ModelPreview> readModelPreview(lua_State* l, int table, const ModDraw& command) const
    {
        lua_getfield(l, table, "model");
        const int model = lua_gettop(l);
        if (!lua_istable(l, model)) {
            lua_pop(l, 1);
            return std::nullopt;
        }
        lua_getfield(l, model, "character");
        const auto* generation = static_cast<const lua_Integer*>(luaL_testudata(l, -1, "pzre.Player"));
        const bool currentPlayer = player && generation && *generation == playerGeneration;
        lua_pop(l, 1);
        if (!currentPlayer || command.w <= 0 || command.h <= 0) {
            lua_pop(l, 1);
            return std::nullopt;
        }

        ModelPreview request;
        request.world = worldSaveState().revision;
        request.x = static_cast<float>(command.x);
        request.y = static_cast<float>(command.y);
        request.width = static_cast<float>(command.w);
        request.height = static_cast<float>(command.h);
        request.clip = command.clip;
        request.yaw = luaFloat(l, model, "yaw");
        lua_getfield(l, model, "previewId");
        request.widget = static_cast<uint64_t>(lua_tointeger(l, -1));
        lua_pop(l, 1);
        lua_getfield(l, model, "animate");
        request.animate = lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        lua_getfield(l, model, "state");
        if (const char* value = lua_tostring(l, -1))
            request.state = animationVariableKey(value);
        lua_pop(l, 1);
        lua_getfield(l, model, "variables");
        if (lua_istable(l, -1)) {
            lua_pushnil(l);
            while (lua_next(l, -2)) {
                if (lua_type(l, -2) == LUA_TSTRING) {
                    const char* name = lua_tostring(l, -2);
                    switch (lua_type(l, -1)) {
                    case LUA_TBOOLEAN: request.variables.emplace_back(name, lua_toboolean(l, -1) != 0); break;
                    case LUA_TNUMBER: request.variables.emplace_back(name, static_cast<float>(lua_tonumber(l, -1))); break;
                    case LUA_TSTRING: request.variables.emplace_back(name, std::string(lua_tostring(l, -1))); break;
                    }
                }
                lua_pop(l, 1);
            }
        }
        lua_pop(l, 2);
        return request.widget && std::isfinite(request.yaw) ? std::optional<ModelPreview>(std::move(request)) : std::nullopt;
    }

    void clearStockUi()
    {
        if (!nativeUiHooksAvailable())
            return;
        hideModUi();
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        lua_getglobal(l, "pzre");
        lua_getfield(l, -1, "clearStockUi");
        if (lua_isfunction(l, -1))
            lua_pcall(l, 0, 0, 0);
        lua_settop(l, top);
    }

    void hideModUi()
    {
        setNativeUiSuppressed(UiScene::None);
        clearJavaUiFrame();
        if (modSurfaceShown)
            showModDraw(0, 0, 0, 0, {}, {});
        modSurfaceShown = false;
    }

    void selectStockUiScene(UiScene scene)
    {
        if (scene == stockUiScene)
            return;
        hideModUi();
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        lua_getglobal(l, "pzre");
        if (lua_istable(l, -1)) {
            lua_getfield(l, -1, "selectStockUiScene");
            if (lua_isfunction(l, -1)) {
                constexpr const char* names[] = {"", "world", "pause", "main-menu"};
                const char* name = names[static_cast<size_t>(scene)];
                lua_pushstring(l, name);
                if (lua_pcall(l, 1, 0, 0) == LUA_OK) {
                    stockUiScene = scene;
                    noteLoad("ui", "scene", true, name);
                } else {
                    log("PZ: RE Lua UI scene could not be activated", lua_tostring(l, -1));
                }
            }
        }
        lua_settop(l, top);
    }

    void handForkToMods(UiScene uiScene = UiScene::None)
    {
        const GameplayTimingScope timing(GameplayPhase::LuaUi);
        const ReadableScope uiReads;
        const bool previewSupported = modelPreviewsSupported();
        const bool stockWidgets = nativeUiHooksAvailable();
        if (previewSupported)
            publishModelPreviews({});
        if (!stockWidgets && !forkInWorld()) {
            hideModUi();
            return;
        }
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        bool hotbarActive = false;
        if (!stockWidgets) {
            lua_getglobal(l, "ISHotbar");
            bool hotbarTakeover = false;
            if (lua_istable(l, -1)) {
                lua_getfield(l, -1, "__csr_clearview_hotbar");
                hotbarTakeover = lua_toboolean(l, -1) != 0;
                lua_pop(l, 1);
            }
            lua_pop(l, 1);
            if (hotbarTakeover && !forkHotbarStopped())
                forkMethodStop("hotbar");
            hotbarActive = forkHotbarSeen();
        }
        if (!hotbarActive && !stockWidgets) {
            if (!previewSupported)
                return;
            lua_getglobal(l, "pzre");
            lua_getfield(l, -1, "hasModelPreviews");
            const bool previewVisible = lua_isfunction(l, -1) && lua_pcall(l, 0, 1, 0) == LUA_OK &&
                lua_toboolean(l, -1) != 0;
            lua_settop(l, top);
            if (!previewVisible) {
                hideModUi();
                return;
            }
        }
        pumpModWindow();
        if (stockWidgets)
            dispatchResolutionChange();
        for (;;) {
            const auto input = takeModInput();
            if (input.kind == ModPointer::None)
                break;
            lastUiMouseX = input.x;
            lastUiMouseY = input.y;
            if (input.kind == ModPointer::WorldRightClick) {
                if (stockWidgets && replaceNativeUi && uiScene == UiScene::World) {
                    lua_getglobal(l, "pzre");
                    lua_getfield(l, -1, "worldRightClick");
                    if (lua_isfunction(l, -1)) {
                        lua_pushinteger(l, input.x);
                        lua_pushinteger(l, input.y);
                        if (lua_pcall(l, 2, 1, 0) != LUA_OK) {
                            const char* err = lua_tostring(l, -1);
                            noteLoad("menu", "world-rclick", false, err ? err : "error");
                            lua_pop(l, 1);
                        }
                    }
                }
                lua_settop(l, top);
                continue;
            }
            lua_getglobal(l, "pzre");
            lua_getfield(l, -1, "clickUi");
            if (lua_isfunction(l, -1)) {
                constexpr const char* phases[] = {"", "down", "up", "move", "rightDown", "rightUp", "wheel", "leave", "cancel", "doubleClick", ""};
                lua_pushinteger(l, input.x);
                lua_pushinteger(l, input.y);
                lua_pushstring(l, phases[static_cast<size_t>(input.kind)]);
                lua_pushinteger(l, input.wheel);
                if (lua_pcall(l, 4, 1, 0) != LUA_OK) {
                    const char* err = lua_tostring(l, -1);
                    noteLoad("menu", "ui-click", false, err ? err : "error");
                    lua_pop(l, 1);
                } else if (input.kind == ModPointer::Up) {
                    lua_getglobal(l, "pzre");
                    lua_getfield(l, -1, "lastClick");
                    const char* detail = lua_tostring(l, -1);
                    noteLoad("menu", "ui-click", lua_toboolean(l, -3) != 0, detail ? detail : "miss");
                }
            }
            lua_settop(l, top);
        }
        if (hotbarActive) {
            lua_getglobal(l, "pzre");
            if (!lua_istable(l, -1)) {
                lua_settop(l, top);
                return;
            }
            lua_getfield(l, -1, "prepareMods");
            if (lua_isfunction(l, -1))
                lua_pcall(l, 0, 0, 0);
            lua_settop(l, top);
            lua_getglobal(l, "pzre");
            lua_getfield(l, -1, "useForkHotbar");
            if (lua_isfunction(l, -1) && lua_pcall(l, 0, 1, 0) != LUA_OK) {
                static bool noted = false;
                if (!noted) {
                    noted = true;
                    const char* failure = lua_tostring(l, -1);
                    noteLoad("fork", "hotbar", false, failure ? failure : "no hotbar");
                }
            }
            lua_settop(l, top);
        }
        // GameWindow.onRender fires OnRenderTick on every frame; IngameState fires OnPostRender after the world.
        fire("OnRenderTick", [](lua_State*) { return 0; });
        if (uiScene != UiScene::MainMenu && player)
            fire("OnPostRender", [](lua_State*) { return 0; });
        if (stockWidgets) {
            lua_getglobal(l, "pzre");
            lua_getfield(l, -1, "beginStockUiFrame");
            if (lua_isfunction(l, -1)) {
                lua_pushnumber(l, worldFrameSeconds);
                lua_pcall(l, 1, 0, 0);
            }
            lua_settop(l, top);
            dispatch(PreUiDraw);
        }
        lua_getglobal(l, "pzre");
        lua_pushboolean(l, uiScene == UiScene::MainMenu);
        lua_setfield(l, -2, "brandMenu");
        lua_pop(l, 1);
        lua_getglobal(l, "pzre");
        lua_getfield(l, -1, "renderMods");
        if (!lua_isfunction(l, -1) || lua_pcall(l, 0, 0, 0) != LUA_OK) {
            static bool noted = false;
            if (!noted) {
                noted = true;
                const char* failure = lua_tostring(l, -1);
                noteLoad("fork", "ui", false, failure ? failure : "render failed");
            }
            lua_settop(l, top);
            hideModUi();
            return;
        }
        lua_settop(l, top);
        if (stockWidgets)
            dispatch(PostUiDraw);
        lua_getglobal(l, "pzre");
        lua_getfield(l, -1, "drawList");
        std::vector<ModDraw> draws;
        std::vector<ModelPreview> previews;
        if (lua_istable(l, -1)) {
            const int count = std::min(2000, static_cast<int>(lua_rawlen(l, -1)));
            draws.reserve(static_cast<size_t>(count));
            for (int index = 1; index <= count; ++index) {
                lua_rawgeti(l, -1, index);
                if (lua_istable(l, -1)) {
                    ModDraw command;
                    lua_getfield(l, -1, "k");
                    if (const char* kind = lua_tostring(l, -1))
                        command.kind = kind;
                    lua_pop(l, 1);
                    if (command.kind == "text") {
                        lua_getfield(l, -1, "text");
                        if (const char* text = lua_tostring(l, -1))
                        {
                            command.text = offlineText(text);
                            if (command.text.empty()) command.text = text;
                        }
                        lua_pop(l, 1);
                        lua_getfield(l, -1, "align");
                        if (const char* align = lua_tostring(l, -1))
                            command.align = align;
                        lua_pop(l, 1);
                    } else if (command.kind == "tex" || command.kind == "nine-patch") {
                        lua_getfield(l, -1, "path");
                        if (const char* path = lua_tostring(l, -1)) {
                            const int chars = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
                            command.path.assign(chars > 0 ? static_cast<size_t>(chars) : 0, L'\0');
                            if (chars > 0)
                                MultiByteToWideChar(CP_UTF8, 0, path, -1, command.path.data(), chars);
                            if (!command.path.empty() && command.path.back() == L'\0')
                                command.path.pop_back();
                        }
                        lua_pop(l, 1);
                        lua_getfield(l, -1, "texture");
                        if (const auto region = uiAtlasRegion(l, -1)) {
                            command.atlasSource = ModHit{region->x, region->y, region->width, region->height};
                            command.atlasFile = uiAssets.atlasFile(l, -1).native();
                        }
                        lua_pop(l, 1);
                        lua_getfield(l, -1, "linearSampling");
                        command.linearSampling = lua_toboolean(l, -1) != 0;
                        lua_pop(l, 1);
                        lua_getfield(l, -1, "tiled");
                        command.tiled = lua_toboolean(l, -1) != 0;
                        lua_pop(l, 1);
                    }
                    command.x = luaPixel(l, lua_gettop(l), "x");
                    command.y = luaPixel(l, lua_gettop(l), "y");
                    command.w = luaPixel(l, lua_gettop(l), "w");
                    command.h = luaPixel(l, lua_gettop(l), "h");
                    command.r = luaFloat(l, lua_gettop(l), "r");
                    command.g = luaFloat(l, lua_gettop(l), "g");
                    command.b = luaFloat(l, lua_gettop(l), "b");
                    command.a = luaFloat(l, lua_gettop(l), "a");
                    if (command.kind == "sector") {
                        const auto draw = lua_gettop(l);
                        command.sector = {luaFloat(l, draw, "innerRadius"),
                            luaFloat(l, draw, "startAngle"), luaFloat(l, draw, "sweepAngle")};
                    }
                    if (stockWidgets && replaceNativeUi) {
                        lua_getfield(l, -1, "replacesNativeUi");
                        command.replacesNativeUi = lua_toboolean(l, -1) != 0;
                        lua_pop(l, 1);
                    }
                    lua_getfield(l, -1, "clip");
                    if (lua_istable(l, -1)) {
                        const int clip = lua_gettop(l);
                        command.clip = ModHit{luaPixel(l, clip, "x"), luaPixel(l, clip, "y"),
                            luaPixel(l, clip, "w"), luaPixel(l, clip, "h")};
                    }
                    lua_pop(l, 1);
                    if (command.kind == "model") {
                        if (previewSupported) {
                            if (auto preview = readModelPreview(l, lua_gettop(l), command)) {
                                previews.push_back(std::move(*preview));
                                draws.push_back(std::move(command));
                            }
                        }
                    } else if (!command.kind.empty()) {
                        draws.push_back(std::move(command));
                    }
                }
                lua_pop(l, 1);
            }
        }
        lua_settop(l, top);
        lua_getglobal(l, "pzre");
        lua_getfield(l, -1, "hitUi");
        std::vector<ModHit> hits;
        if (lua_istable(l, -1)) {
            const auto count = static_cast<lua_Integer>(lua_rawlen(l, -1));
            hits.reserve(static_cast<size_t>(count));
            for (lua_Integer index = 1; index <= count; ++index) {
                lua_rawgeti(l, -1, index);
                if (lua_istable(l, -1)) {
                    ModHit hit;
                    hit.x = luaPixel(l, lua_gettop(l), "x");
                    hit.y = luaPixel(l, lua_gettop(l), "y");
                    hit.width = luaPixel(l, lua_gettop(l), "w");
                    hit.height = luaPixel(l, lua_gettop(l), "h");
                    lua_getfield(l, -1, "modal");
                    hit.modal = lua_toboolean(l, -1) != 0;
                    lua_pop(l, 1);
                    if (hit.width > 0 && hit.height > 0)
                        hits.push_back(hit);
                }
                lua_pop(l, 1);
            }
        }
        lua_settop(l, top);
        if (previewSupported)
            publishModelPreviews(std::move(previews));
        if (player && !player->dead && uiScene != UiScene::MainMenu && speech.visible())
            drawPlayerSpeech(draws);
        {
            bool anyModal = false;
            for (const auto& h : hits) {
                if (h.modal) { anyModal = true; break; }
            }
            collectJavaUiFrame(lastUiMouseX, lastUiMouseY, anyModal, stockWidgets && replaceNativeUi, draws, hits);
        }
        if (draws.empty()) {
            hideModUi();
            return;
        }
        static bool notedHits = false;
        if (!notedHits && !hits.empty()) {
            notedHits = true;
            const ModHit* largest = &hits.front();
            int64_t largestArea = static_cast<int64_t>(largest->width) * largest->height;
            for (const auto& candidate : hits) {
                const int64_t area = static_cast<int64_t>(candidate.width) * candidate.height;
                if (area > largestArea) {
                    largest = &candidate;
                    largestArea = area;
                }
            }
            char detail[128];
            std::snprintf(detail, sizeof detail, "max=%d %d %d %d modal=%d n=%d",
                largest->x, largest->y, largest->width, largest->height, largest->modal ? 1 : 0, static_cast<int>(hits.size()));
            noteLoad("menu", "hits", true, detail);
        }
        static bool handed = false;
        if (!handed) {
            handed = true;
            char detail[32];
            std::snprintf(detail, sizeof detail, "mod-render %d", static_cast<int>(hits.size()));
            noteLoad("fork", stockWidgets ? "ui" : "hotbar", true, detail);
        }
        bool replacementVisible = false;
        modSurfaceShown = showModDraw(0, 0, 0, 0, draws, hits, &replacementVisible);
        setNativeUiSuppressed(replacementVisible ? uiScene : UiScene::None);
    }

    static void pushLocalPlayer(lua_State* l) { playerInstance(l); }
    static std::optional<uint32_t> liveItemId(lua_State* l, int index) noexcept
    {
        return host(l).inventory.liveItemId(l, index);
    }

    static bool pushItemById(lua_State* l, uint32_t id)
    {
        host(l).inventory.pushItemById(l, id);
        if (!lua_isnil(l, -1)) return true;
        lua_pop(l, 1);
        return false;
    }

    static std::optional<uint32_t> liveZombieId(lua_State* l, int index)
    {
        if (const auto* zombie = host(l).grid.zombieArgument(l, index)) return zombie->id;
        return std::nullopt;
    }

    static bool pushZombieById(lua_State* l, uint32_t id)
    {
        auto& grid = host(l).grid;
        const auto& zombies = grid.zombieSnapshot();
        const auto found = std::lower_bound(zombies.begin(), zombies.end(), id,
            [](const ZombieState& actor, uint32_t key) { return actor.id < key; });
        if (found == zombies.end() || found->id != id) return false;
        grid.pushZombie(l, *found);
        return true;
    }

    static bool pushSquareByCoordinates(lua_State* l, int x, int y, int z)
    {
        host(l).grid.pushSquare(l, x, y, z);
        if (!lua_isnil(l, -1)) return true;
        lua_pop(l, 1);
        return false;
    }

    void paintModUi()
    {
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        std::vector<ModPanel> panels;
        lua_getglobal(l, "pzreCollectUi");
        if (lua_isfunction(l, -1) && lua_pcall(l, 0, 1, 0) == LUA_OK && lua_istable(l, -1)) {
            const int count = std::min(24, static_cast<int>(lua_rawlen(l, -1)));
            for (int index = 1; index <= count; ++index) {
                lua_rawgeti(l, -1, index);
                if (lua_istable(l, -1)) {
                    ModPanel panel;
                    lua_getfield(l, -1, "x");
                    panel.x = static_cast<int>(lua_tonumber(l, -1));
                    lua_pop(l, 1);
                    lua_getfield(l, -1, "y");
                    panel.y = static_cast<int>(lua_tonumber(l, -1));
                    lua_pop(l, 1);
                    lua_getfield(l, -1, "w");
                    panel.width = static_cast<int>(lua_tonumber(l, -1));
                    lua_pop(l, 1);
                    lua_getfield(l, -1, "h");
                    panel.height = static_cast<int>(lua_tonumber(l, -1));
                    lua_pop(l, 1);
                    lua_getfield(l, -1, "title");
                    if (const char* title = lua_tostring(l, -1)) {
                        if (title[0] != '\0')
                            panel.title = menuLabel(title);
                    }
                    lua_pop(l, 1);
                    if (!panel.title.empty())
                        panels.push_back(std::move(panel));
                }
                lua_pop(l, 1);
            }
        }
        lua_settop(l, top);
        showModPanels(panels);
    }

private:
    struct LiveBindings {
        LuaHost& host;
        void* previousRecipeContext;
        void* previousGameContext;
        LuaVitals previousVitals;

        LiveBindings(LuaHost& host, const unsigned char* image, void* context, bool writableVitals = false)
            : host(host), previousRecipeContext(setCraftRecipeContext(ef4Layout() ? context : nullptr)),
              previousGameContext(host.liveGameContext), previousVitals(host.vitals)
        {
            host.liveGameContext = image && !f95Layout() && !eightELayout() ? context : nullptr;
            host.inventory.beginFrame(image, context, host.playerGeneration);
            host.grid.beginFrame(image, context, host.playerGeneration, host.player ? &*host.player : nullptr);
            if (LuaAnimals::supported() && host.player)
                host.animals.beginFrame(image, context, *host.player);
            if ((townFrameLayout() || f95Layout() || eightELayout()) && host.player)
                host.skills.beginFrame(image, context, host.playerGeneration);
            if ((bridgeLayout() || f95Layout() || eightELayout()) && host.player)
                host.traits.beginFrame(image, host.playerGeneration);
            if ((ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) && host.player) {
                host.bodyDamage.beginFrame(image, host.playerGeneration);
                host.vitals.beginFrame(image, context, host.playerGeneration, writableVitals);
            }
        }

        ~LiveBindings()
        {
            host.inventory.endFrame();
            host.grid.endFrame();
            host.animals.endFrame();
            host.skills.endFrame();
            host.traits.endFrame();
            host.bodyDamage.endFrame();
            host.vitals = previousVitals;
            host.liveGameContext = previousGameContext;
            setCraftRecipeContext(previousRecipeContext);
        }
    };

    void clearPlayer()
    {
        if (ef4Layout())
            clearEf4PlayerMotion();
        if (timedActionsClear != LUA_NOREF && playerRef != LUA_NOREF) {
            lua_State* l = state.get();
            lua_rawgeti(l, LUA_REGISTRYINDEX, timedActionsClear);
            lua_rawgeti(l, LUA_REGISTRYINDEX, playerRef);
            if (lua_pcall(l, 1, 0, 0) != LUA_OK) {
                log("Retire Lua timed actions", lua_tostring(l, -1));
                lua_pop(l, 1);
            }
        }
        if (f95Layout())
            stopLuaPlayerSounds();
        grid.retireZombies(state.get());
        releaseNightVision();
        refreshClothes = false;
        player.reset();
        speech = {};
        recipeCallbacksReady = false;
        worldFrameSeconds = 0;
        clearCommands();
        if (playerRef != LUA_NOREF) {
            luaL_unref(state.get(), LUA_REGISTRYINDEX, playerRef);
            playerRef = LUA_NOREF;
        }
    }

    void installTimedActions(lua_State* l)
    {
        if (luaL_loadbufferx(l, stockLuaTimedActions, sizeof stockLuaTimedActions - 1,
                "=LuaTimedActionNew", "t") != LUA_OK)
            throw std::runtime_error(lua_tostring(l, -1));
        luaL_getmetatable(l, "pzre.Player");
        luaL_getmetatable(l, "pzre.CharacterActions");
        lua_pushcfunction(l, [](lua_State* current) { checkedPlayer(current); return 0; });
        lua_pushcfunction(l, [](lua_State* current) {
            lua_pushinteger(current, checkCharacterActions(current).player->actionCount);
            return 1;
        });
        lua_pushcfunction(l, [](lua_State* current) {
            host(current).luaActionCount = lua_tointeger(current, 1);
            lua_pushvalue(current, 2);
            lua_setfield(current, LUA_REGISTRYINDEX, "pzre.currentTimedAction");
            captureLocalAnimationEvents(host(current).luaActionCount != 0);
            clearLocalActionHandItems();
            return 0;
        });
        lua_pushcfunction(l, [](lua_State* current) {
            const auto& position = checkedPlayer(current);
            if (!host(current).inventory.gameContext() || networkRole() != NetworkRole::Standalone)
                return luaL_error(current, "Lua timed actions require an active standalone player");
            lua_pushboolean(current, !position.dead && !nativeGamePaused());
            return 1;
        });
        lua_pushcfunction(l, [](lua_State* current) { pushLocalAnimationEvents(current); return 1; });
        lua_pushcfunction(l, [](lua_State* current) {
            checkedPlayer(current);
            if (lua_gettop(current) == 1) {
                clearLocalActionHandItems();
                return 0;
            }
            const auto& items = host(current).inventory;
            const auto primary = items.liveItemId(current, 2);
            const auto secondary = items.liveItemId(current, 3);
            luaL_argcheck(current, primary || lua_isnoneornil(current, 2), 2, "expected a live item model");
            luaL_argcheck(current, secondary || lua_isnoneornil(current, 3), 3, "expected a live item model");
            setLocalActionHandItems(primary.value_or(0), secondary.value_or(0));
            return 0;
        });
        if (lua_pcall(l, 8, 2, 0) != LUA_OK)
            throw std::runtime_error(lua_tostring(l, -1));
        timedActionsClear = luaL_ref(l, LUA_REGISTRYINDEX);
        timedActionsStep = luaL_ref(l, LUA_REGISTRYINDEX);
    }

    void advanceTimedActions(float elapsed, bool dead)
    {
        if (!inventory.gameContext() || networkRole() != NetworkRole::Standalone)
            return;
        lua_State* l = state.get();
        lua_rawgeti(l, LUA_REGISTRYINDEX, timedActionsStep);
        lua_pushnumber(l, elapsed);
        lua_pushboolean(l, dead);
        begin();
        const bool ok = lua_pcall(l, 2, 0, 0) == LUA_OK;
        finish(ok, "Lua timed action", false, &timedActionsStatus);
        if (!ok)
            lua_pop(l, 1);
    }

    void advanceClock(const GameClock& previous, const GameClock& now)
    {
        if (previous.day != now.day)
            dispatch(Day);
        const int previousHour = static_cast<int>(previous.timeOfDay);
        const int hour = static_cast<int>(now.timeOfDay);
        const int previousMinute = minuteOfHour(previous);
        const int minute = minuteOfHour(now);
        if (previousHour != hour)
            dispatch(Hour);
        if (previousMinute / 10 != minute / 10)
            dispatch(TenMinutes);
        if (minutesStamp(previous) != minutesStamp(now))
            dispatch(Minute);
    }

    int gameplayButtons()
    {
        auto* l = state.get();
        const int top = lua_gettop(l);
        lua_pushglobaltable(l);
        lua_pushliteral(l, "keyBinding");
        if (lua_rawget(l, -2) != LUA_TTABLE) {
            lua_settop(l, top);
            return 0;
        }
        constexpr const char* actions[] = {"Aim", "Attack/Click", "Run", "Sprint", "ReloadWeapon", "Rack Firearm"};
        constexpr int mouse[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
        int mask = 0;
        for (lua_Integer i = 1, n = lua_rawlen(l, -1); i <= n; ++i) {
            if (lua_rawgeti(l, -1, i) == LUA_TTABLE) {
                lua_pushliteral(l, "value");
                if (lua_rawget(l, -2) == LUA_TSTRING) {
                    const std::string_view name(lua_tostring(l, -1));
                    for (unsigned bit = 0; bit < std::size(actions); ++bit) {
                        if (name != actions[bit]) continue;
                        for (auto field : {"key", "alt"}) {
                            lua_pushstring(l, field);
                            lua_rawget(l, -3);
                            const auto key = lua_tointeger(l, -1);
                            lua_pop(l, 1);
                            if ((key > 0 && key < LuaKeyboard::limit &&
                                (keyboard.changed(static_cast<int>(key), LuaKeyboard::Event::Held) ||
                                 keyboard.changed(static_cast<int>(key), LuaKeyboard::Event::Pressed))) ||
                                (key >= 10000 && key < 10005 && (GetAsyncKeyState(mouse[key-10000]) & 0x8000)))
                                mask |= 1 << bit;
                        }
                        break;
                    }
                }
                lua_pop(l, 1);
            }
            lua_pop(l, 1);
        }
        lua_settop(l, top);
        return mask;
    }

    void dispatchKeys(bool gameplay = false)
    {
        const bool keyStateAvailable = keyboard.poll();
        if (javaLua)
            publishJavaButtons(gameplay && keyStateAvailable && !keyboard.textInputActive() ? gameplayButtons() : 0);
        if (keyboard.textInputActive()) {
            lua_State* l = state.get();
            const int top = lua_gettop(l);
            lua_getglobal(l, "pzre");
            lua_getfield(l, -1, "editTextInput");
            if (lua_isfunction(l, -1)) {
                const auto text = keyboard.takeTextInput();
                lua_pushlstring(l, text.data(), text.size());
                lua_newtable(l);
                int count = 0;
                for (int key = 1; keyStateAvailable && key < LuaKeyboard::limit; ++key) {
                    if (keyboard.changed(key, LuaKeyboard::Event::Pressed)) {
                        lua_pushinteger(l, key);
                        lua_rawseti(l, -2, ++count);
                    }
                }
                if (lua_pcall(l, 2, 0, 0) != LUA_OK)
                    log("Stock text input", lua_tostring(l, -1));
            }
            lua_settop(l, top);
            return;
        }
        if (!keyStateAvailable)
            return;
        for (int key = 1; key < LuaKeyboard::limit; ++key) {
            if (keyboard.changed(key, LuaKeyboard::Event::Pressed))
                dispatch(KeyStarted, key);
            else if (keyboard.changed(key, LuaKeyboard::Event::Held))
                dispatch(KeyHeld, key);
            else if (keyboard.changed(key, LuaKeyboard::Event::Released))
                dispatch(KeyReleased, key);
        }
    }

    static void exposeSimulation(lua_State* l)
    {
        lua_createtable(l, 0, 6);
        lua_pushinteger(l, 1);
        lua_setfield(l, -2, "apiVersion");
        method(l, "status", simulationStatus);
        method(l, "nearby", simulationNearby);
        method(l, "nearbyBatch", simulationNearbyBatch);
        method(l, "addSystem", addSimulationSystem);
        method(l, "removeSystem", removeSimulationSystem);
        lua_setglobal(l, "FpeSimulation");
    }

    static void simulationArguments(lua_State* l, int count)
    {
        if (lua_gettop(l) != count)
            luaL_error(l, "Expected %d FpeSimulation arguments", count);
    }

    static int simulationInteger(lua_State* l, int index)
    {
        luaL_checktype(l, index, LUA_TNUMBER);
        const auto value = luaL_checkinteger(l, index);
        luaL_argcheck(l, value >= INT32_MIN && value <= INT32_MAX, index, "Expected a 32-bit simulation integer");
        return static_cast<int>(value);
    }

    static FpeSimulation::Query simulationQuery(lua_State* l, int first)
    {
        luaL_checktype(l, first, LUA_TNUMBER);
        luaL_checktype(l, first + 1, LUA_TNUMBER);
        luaL_checktype(l, first + 3, LUA_TNUMBER);
        FpeSimulation::Query query{lua_tonumber(l, first), lua_tonumber(l, first + 1),
            simulationInteger(l, first + 2), lua_tonumber(l, first + 3)};
        if (!FpeSimulation::finiteTile(query.x) || !FpeSimulation::finiteTile(query.y) ||
            !std::isfinite(query.radius) || query.radius < 0 || query.radius > 128)
            luaL_error(l, "Use finite tile coordinates and a radius from 0 to 128");
        return query;
    }

    static void simulationField(lua_State* l, const char* name, lua_Integer value)
    {
        lua_pushinteger(l, value);
        lua_setfield(l, -2, name);
    }

    static int simulationStatus(lua_State* l)
    {
        simulationArguments(l, 0);
        auto& simulation = host(l).simulation;
        simulation.request();
        const auto& status = simulation.status();
        lua_createtable(l, 0, 14);
        lua_pushboolean(l, status.available);
        lua_setfield(l, -2, "available");
        lua_pushstring(l, FpeSimulation::backend);
        lua_setfield(l, -2, "backend");
        simulationField(l, "world", status.world);
        simulationField(l, "tick", status.tick);
        simulationField(l, "zombies", status.zombies);
        simulationField(l, "nativeSteps", status.nativeSteps);
        simulationField(l, "javaSteps", 0);
        simulationField(l, "nativeBatches", status.nativeBatches);
        simulationField(l, "queries", status.queries);
        simulationField(l, "callbacks", status.callbacks);
        simulationField(l, "rejectedFrames", status.rejectedFrames);
        simulationField(l, "captureNanos", status.captureNanos);
        simulationField(l, "nativeStepNanos", status.nativeStepNanos);
        simulationField(l, "nativeQueryNanos", status.nativeQueryNanos);
        return 1;
    }

    static void pushNeighborhood(lua_State* l, const FpeSimulation::Status& status,
        const FpeSimulation::Nearby& result)
    {
        lua_createtable(l, 0, 4);
        simulationField(l, "world", status.world);
        simulationField(l, "tick", status.tick);
        simulationField(l, "zombies", result.hits);
        if (result.nearest) {
            lua_createtable(l, 0, 3);
            lua_pushnumber(l, result.nearest->x);
            lua_setfield(l, -2, "x");
            lua_pushnumber(l, result.nearest->y);
            lua_setfield(l, -2, "y");
            simulationField(l, "floor", result.nearest->floor);
            lua_setfield(l, -2, "nearest");
        }
    }

    static int simulationNearby(lua_State* l)
    {
        simulationArguments(l, 4);
        const auto query = simulationQuery(l, 1);
        auto& simulation = host(l).simulation;
        FpeSimulation::Nearby result;
        if (simulation.nearbyBatch(&query, 1, &result) == 0)
            lua_pushnil(l);
        else
            pushNeighborhood(l, simulation.status(), result);
        return 1;
    }

    static int simulationNearbyBatch(lua_State* l)
    {
        simulationArguments(l, 1);
        luaL_checktype(l, 1, LUA_TTABLE);
        const auto count = lua_rawlen(l, 1);
        luaL_argcheck(l, count <= FpeSimulation::queryLimit, 1, "Provide at most 128 simulation queries");
        std::array<FpeSimulation::Query, FpeSimulation::queryLimit> queries;
        for (size_t i = 0; i < count; ++i) {
            lua_rawgeti(l, 1, i + 1);
            luaL_checktype(l, 2, LUA_TTABLE);
            for (int field = 1; field <= 4; ++field)
                lua_rawgeti(l, 2, field);
            queries[i] = simulationQuery(l, 3);
            lua_settop(l, 1);
        }
        auto& simulation = host(l).simulation;
        std::array<FpeSimulation::Nearby, FpeSimulation::queryLimit> results;
        const auto ready = simulation.nearbyBatch(queries.data(), count, results.data());
        lua_createtable(l, static_cast<int>(ready), 0);
        for (size_t i = 0; i < ready; ++i) {
            pushNeighborhood(l, simulation.status(), results[i]);
            lua_rawseti(l, -2, i + 1);
        }
        return 1;
    }

    static std::string_view simulationSystemId(lua_State* l)
    {
        luaL_checktype(l, 1, LUA_TSTRING);
        size_t size;
        const char* id = lua_tolstring(l, 1, &size);
        return {id, size};
    }

    static bool validSimulationSystemId(std::string_view id)
    {
        if (id.empty() || id.size() > 96)
            return false;
        bool hasSeparator = false;
        bool hasSegment = false;
        for (char ch : id) {
            if (ch == '.' && hasSegment) {
                hasSeparator = true;
                hasSegment = false;
            } else if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
                hasSegment = true;
            } else {
                return false;
            }
        }
        return hasSeparator && hasSegment;
    }

    static int addSimulationSystem(lua_State* l)
    {
        simulationArguments(l, 3);
        const auto id = simulationSystemId(l);
        luaL_argcheck(l, validSimulationSystemId(id), 1, "Expected a namespaced simulation system ID");
        const auto period = simulationInteger(l, 2);
        luaL_argcheck(l, period > 0, 2, "Expected a positive tick period");
        luaL_checktype(l, 3, LUA_TFUNCTION);
        auto& bridge = host(l);
        auto& systems = bridge.simulationSystems;
        const bool added = systems.size() < FpeSimulation::systemLimit &&
            std::none_of(systems.begin(), systems.end(), [&](const auto& system) { return system.id == id; });
        if (added) {
            if (!bridge.previousSimulationSystems)
                bridge.previousSimulationSystems = systems;
            systems.push_back({std::string(id), period, std::make_shared<Callback>(bridge, l, id, 3)});
        }
        lua_pushboolean(l, added);
        return 1;
    }

    static int removeSimulationSystem(lua_State* l)
    {
        simulationArguments(l, 1);
        const auto id = simulationSystemId(l);
        auto& bridge = host(l);
        auto& systems = bridge.simulationSystems;
        const auto it = std::find_if(systems.begin(), systems.end(), [&](const auto& system) { return system.id == id; });
        const bool removed = it != systems.end();
        if (removed) {
            if (!bridge.previousSimulationSystems)
                bridge.previousSimulationSystems = systems;
            systems.erase(it);
        }
        lua_pushboolean(l, removed);
        return 1;
    }

    void dispatchSimulation()
    {
        if (!simulation.requested() && simulationSystems.empty())
            return;
        if (networkRole() != NetworkRole::Standalone) {
            simulation.leave();
            return;
        }
        simulation.commit(grid);
        const auto& status = simulation.status();
        std::array<std::shared_ptr<Callback>, FpeSimulation::systemLimit> due;
        size_t size = 0;
        for (const auto& system : simulationSystems) {
            if (status.tick % system.period == 0)
                due[size++] = system.callback;
        }
        lua_State* l = state.get();
        for (size_t i = 0; i < size; ++i) {
            const auto& callback = due[i];
            begin();
            lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
            lua_pushinteger(l, status.tick);
            lua_pushinteger(l, status.world);
            lua_pushstring(l, FpeSimulation::backend);
            const bool ok = lua_pcall(l, 3, 0, 0) == LUA_OK;
            finish(ok, callback->label.c_str(), false, &callback->status);
            if (!ok)
                lua_pop(l, 1);
            simulation.recordCallback();
        }
    }

    void dispatch(Event event, int parameter = 0)
    {
        const auto found = events.find(eventNames[event]);
        if (found == events.end())
            return;
        const auto registered = found->second;
        dispatchTo(event, *registered, callbacksRevision, parameter, nullptr);
    }

    void dispatchBootstrapWorldInit()
    {
        const auto found = events.find(eventNames[InitWorld]);
        if (found == events.end())
            return;
        const auto depths = std::find_if(plan.begin(), plan.end(), [](const auto& source) {
            return source.phase == LuaPhase::Server && source.module == "FadedDepths/Server";
        });
        if (depths == plan.end() ||
            std::find(activeMods.begin(), activeMods.end(), "FadedDepths") == activeMods.end()) {
            dispatch(InitWorld);
            return;
        }
        // This original callback seeds its persistent Java registry from the current save.
        // Other callbacks still contribute to the startup loot parser.
        const auto worldScript = depths->path.u8string();
        Listeners bootstrap;
        for (const auto& callback : *found->second) {
            if (callback->source == worldScript)
                deferredWorldInit.push_back(callback);
            else
                bootstrap.push_back(callback);
        }
        dispatchTo(InitWorld, bootstrap, callbacksRevision, 0, nullptr);
    }

    void dispatchResolutionChange()
    {
        const auto size = gameWindowSize();
        if (size.width <= 0 || size.height <= 0 ||
            (size.width == uiWindowSize.width && size.height == uiWindowSize.height))
            return;
        const ResolutionSizes change{std::exchange(uiWindowSize, size), size};
        if (change.previous.width == 0)
            return;
        const auto found = events.find(eventNames[ResolutionChange]);
        if (found == events.end())
            return;
        const auto registered = found->second;
        dispatchTo(ResolutionChange, *registered, callbacksRevision, 0, &change);
    }

    static void invokeMapObject(lua_State* l, const char* label)
    {
        auto& bridge = host(l);
        auto& status = bridge.mapObjectStatus.try_emplace(label).first->second;
        if (lua_gethook(l)) {
            // Tile placement can invoke MapObjects inside an existing mod callback.
            if (lua_pcall(l, 1, 0, 0) != LUA_OK) {
                const char* failure = lua_tostring(l, -1);
                if (!failure)
                    failure = "Lua error without a message";
                if (status.firstFailure(failure)) {
                    log(label, failure);
                    noteLoad("lua", label, false, failure);
                }
                lua_pop(l, 1);
            }
            return;
        }
        bridge.begin();
        const bool ok = lua_pcall(l, 1, 0, 0) == LUA_OK;
        bridge.finish(ok, label, false, &status);
        if (!ok)
            lua_pop(l, 1);
    }

    // ---- Stock events derived from what the bridge observes ----
    // The fork runs the game natively, so nothing calls LuaEventManager.triggerEvent for these. Each one is fired
    // where the bridge sees its cause, with the stock argument list (zombie/Lua triggers, read from
    // projectzomboid.jar): hand item ids for the equip events, zombie health and ids between ticks for zombie
    // create, hit and death, the player's position for OnPlayerMove, and the UI frame for the render events.
    // A swing is seen only when it lands: OnWeaponSwing and OnWeaponSwingHitPoint fire with the hit, not on a miss.
    using EventArguments = std::function<int(lua_State*)>;

    bool listening(std::string_view name) const
    {
        const auto found = events.find(name);
        return found != events.end() && !found->second->empty();
    }

    void fire(std::string_view name, const EventArguments& arguments)
    {
        const auto found = events.find(name);
        if (found == events.end() || found->second->empty())
            return;
        const auto registered = found->second;
        const auto revision = callbacksRevision;
        lua_State* l = state.get();
        for (const auto& callback : *registered) {
            if (revision != callbacksRevision && !hasCallback(name, callback))
                continue;
            const LuaCallbackTimingScope timing(name, callback->source, callback->line);
            begin();
            lua_pushcfunction(l, invokeDerived);
            lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
            lua_pushlightuserdata(l, const_cast<EventArguments*>(&arguments));
            const bool ok = lua_pcall(l, 2, 0, 0) == LUA_OK;
            finish(ok, callback->label.c_str(), false, &callback->status);
            if (!ok)
                lua_pop(l, 1);
        }
    }

    static int invokeDerived(lua_State* l)
    {
        const auto* arguments = static_cast<const EventArguments*>(lua_touserdata(l, 2));
        lua_settop(l, 1);
        lua_call(l, arguments ? (*arguments)(l) : 0, 0);
        return 0;
    }

    struct ZombieMemo {
        ZombieState last{};
        bool dead = false;
        uint64_t pass = 0;
    };
    std::unordered_map<uint32_t, ZombieMemo> zombieMemos;
    bool zombieMemosPrimed = false;
    uint64_t zombieMemoPass = 0;
    std::optional<uint32_t> derivedHands[2];
    std::optional<size_t> containerRowsSeen;
    std::deque<LuaInventory::FilledContainer> pendingFilledContainers;
    std::deque<ZombieState> pendingCreatedZombies;
    double derivedSeconds = 0;
    double lastDerivedSwing = -1;
    double lastPlayerAttack = -1;

    void resetDerivedEvents()
    {
        zombieMemos.clear();
        zombieMemosPrimed = false;
        derivedHands[0].reset();
        derivedHands[1].reset();
        lastDerivedSwing = -1;
        lastPlayerAttack = -1;
        containerRowsSeen.reset();
        pendingFilledContainers.clear();
        pendingCreatedZombies.clear();
    }

    static int pushPlayerOnly(lua_State* l)
    {
        playerInstance(l);
        return 1;
    }

    void fireDerivedTickEvents(const std::optional<PlayerState>& previous)
    {
        derivedSeconds += worldFrameSeconds;
        const auto ticks = worldTicks;
        fire("OnTickEvenPaused", [ticks](lua_State* l) {
            lua_pushnumber(l, static_cast<lua_Number>(ticks));
            return 1;
        });
        if (previous && player && (previous->x != player->x || previous->y != player->y || previous->z != player->z))
            fire("OnPlayerMove", pushPlayerOnly);
        for (const bool secondary : {false, true}) {
            const uint32_t id = inventory.playerHandId(secondary);
            auto& last = derivedHands[secondary ? 1 : 0];
            if (last && *last != id) {
                fire(secondary ? "OnEquipSecondary" : "OnEquipPrimary", [this, secondary](lua_State* l) {
                    playerInstance(l);
                    inventory.pushPlayerHand(l, secondary);
                    return 2;
                });
            }
            last = id;
        }
        // ItemPickerJava.fillContainerInternal: (room name or "all", container type, container).
        // Pace large world-entry / chunk-load bursts across frames (6 ms budget, min 4/frame)
        // so mods like GaelGunStoreShootFix don't stall frame 1 for 300+ ms.
        for (auto& container : inventory.takeFilledContainers(containerRowsSeen))
            pendingFilledContainers.push_back(std::move(container));
        if (!pendingFilledContainers.empty()) {
            LARGE_INTEGER freq{}, start{}, now{};
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&start);
            const int64_t budgetTicks = (freq.QuadPart * 6) / 1000;
            size_t processed = 0;
            while (!pendingFilledContainers.empty()) {
                const auto container = std::move(pendingFilledContainers.front());
                pendingFilledContainers.pop_front();
                std::string room = grid.roomNameAt(container.x, container.y, container.z);
                if (room.empty())
                    room = "all";
                fire("OnFillContainer", [this, &room, &container](lua_State* l) {
                    lua_pushlstring(l, room.data(), room.size());
                    lua_pushlstring(l, container.type.data(), container.type.size());
                    inventory.pushFilledContainer(l, container.id);
                    return 3;
                });
                if (++processed >= 4 && budgetTicks > 0) {
                    QueryPerformanceCounter(&now);
                    if (now.QuadPart - start.QuadPart >= budgetTicks)
                        break;
                }
            }
        }
        fireDerivedZombieEvents();
    }

    void fireDerivedZombieEvents()
    {
        // A-Life can change nearby zombie health while the local player is
        // completely idle. Only attribute a change to a recent player action.
        // Keep a short interval for hits observed just after the animation.
        if (player && (player->actorStatus & (actorStatusBit(ActorStatusFlag::Attacking) |
                actorStatusBit(ActorStatusFlag::AttackStarted))))
            lastPlayerAttack = derivedSeconds;
        constexpr std::string_view watched[] = {"OnZombieCreate", "OnZombieDead", "OnCharacterDeath", "OnHitZombie",
            "OnWeaponHitCharacter", "OnWeaponSwing", "OnWeaponSwingHitPoint"};
        if (!player || std::none_of(std::begin(watched), std::end(watched), [this](std::string_view name) {
                return listening(name);
            })) {
            clearWorkshopRetirements();
            zombieMemos.clear();
            zombieMemosPrimed = false;
            return;
        }
        struct Hit {
            ZombieState zombie;
            float damage;
        };
        std::vector<ZombieState> created, died;
        std::vector<Hit> hits;
        const auto within = [this](const ZombieState& zombie, float tiles) {
            const float dx = zombie.x - player->x, dy = zombie.y - player->y;
            return dx * dx + dy * dy <= tiles * tiles;
        };
        ++zombieMemoPass;
        for (const auto& zombie : grid.zombieSnapshot()) {
            const bool dead = zombie.dead || zombie.health <= 0.f;
            const auto [found, inserted] = zombieMemos.try_emplace(zombie.id);
            auto& memo = found->second;
            if (inserted) {
                if (zombieMemosPrimed && !dead)
                    created.push_back(zombie);
            } else if (!memo.dead) {
                if (zombie.health < memo.last.health - 1e-4f && within(zombie, 20.f))
                    hits.push_back({zombie, memo.last.health - std::max(zombie.health, 0.f)});
                if (dead)
                    died.push_back(zombie);
            }
            memo.dead = memo.dead || dead;
            memo.last = zombie;
            memo.pass = zombieMemoPass;
        }
        for (auto it = zombieMemos.begin(); it != zombieMemos.end();) {
            // Zombies do not unload next to the player: one that vanishes there was killed and became a corpse.
            if (it->second.pass != zombieMemoPass) {
                if (zombieMemosPrimed && !it->second.dead && !workshopZombieRetired(it->first) && within(it->second.last, 8.f)) {
                    hits.push_back({it->second.last, std::max(it->second.last.health, 0.f)});
                    died.push_back(it->second.last);
                }
                it = zombieMemos.erase(it);
            } else {
                ++it;
            }
        }
        clearWorkshopRetirements();
        zombieMemosPrimed = true;

        for (auto& zombie : created)
            pendingCreatedZombies.push_back(std::move(zombie));
        if (!pendingCreatedZombies.empty()) {
            LARGE_INTEGER freq{}, start{}, now{};
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&start);
            const int64_t budgetTicks = (freq.QuadPart * 6) / 1000;
            size_t processed = 0;
            while (!pendingCreatedZombies.empty()) {
                const auto zombie = pendingCreatedZombies.front();
                pendingCreatedZombies.pop_front();
                fire("OnZombieCreate", [this, &zombie](lua_State* l) {
                    grid.pushZombie(l, zombie);
                    return 1;
                });
                if (++processed >= 4 && budgetTicks > 0) {
                    QueryPerformanceCounter(&now);
                    if (now.QuadPart - start.QuadPart >= budgetTicks)
                        break;
                }
            }
        }
        const EventArguments playerAndWeapon = [this](lua_State* l) {
            playerInstance(l);
            inventory.pushPlayerHand(l, false);
            return 2;
        };
        for (const auto& hit : hits) {
            if (eightELayout() && (lastPlayerAttack < 0 || derivedSeconds - lastPlayerAttack > 0.4))
                continue;
            const auto hasHandItem = [this]() { return !eightELayout() || inventory.playerHandId(false) != 0; };
            if (hasHandItem() && derivedSeconds - lastDerivedSwing > 0.4) {
                lastDerivedSwing = derivedSeconds;
                fire("OnWeaponSwing", playerAndWeapon);
                // An earlier callback can clear the slot before the next event.
                if (hasHandItem())
                    fire("OnWeaponSwingHitPoint", playerAndWeapon);
            }
            if (hasHandItem()) {
                fire("OnWeaponHitCharacter", [this, &hit](lua_State* l) {
                    playerInstance(l);
                    grid.pushZombie(l, hit.zombie);
                    inventory.pushPlayerHand(l, false);
                    lua_pushnumber(l, hit.damage);
                    return 4;
                });
            }
            fire("OnHitZombie", [this, &hit](lua_State* l) {
                grid.pushZombie(l, hit.zombie);
                playerInstance(l);
                if (lua_getglobal(l, "BodyPartType") == LUA_TTABLE) {
                    lua_getfield(l, -1, "Torso_Upper");
                    lua_remove(l, -2);
                } else {
                    lua_pop(l, 1);
                    lua_pushnil(l);
                }
                inventory.pushPlayerHand(l, false);
                return 4;
            });
        }
        for (const auto& zombie : died) {
            const EventArguments pushZombie = [this, &zombie](lua_State* l) {
                grid.pushZombie(l, zombie);
                return 1;
            };
            fire("OnZombieDead", pushZombie);
            fire("OnCharacterDeath", pushZombie);
        }
    }

    void dispatchZombieUpdates(const std::vector<ZombieUpdateBatch>& batches)
    {
        const auto found = events.find(eventNames[ZombieUpdate]);
        if (found == events.end() || found->second->empty())
            return;
        lua_State* l = state.get();
        const std::string_view name = eventNames[ZombieUpdate];
        auto registered = found->second;
        auto revision = callbacksRevision;
        // Install the instruction hook once for the whole zombie update batch
        // instead of toggling lua_sethook twice per zombie per listener.
        struct HookGuard {
            lua_State* state;
            ~HookGuard() { setInstructionHook(state, nullptr, 0); }
        } hookGuard{l};
        setInstructionHook(l, instructionLimit, 10000);
        for (const auto& batch : batches) {
            for (const auto id : batch.ids) {
                if (revision != callbacksRevision) {
                    const auto listeners = events.find(name);
                    if (listeners == events.end() || listeners->second->empty())
                        return;
                    registered = listeners->second;
                    revision = callbacksRevision;
                }
                const auto* zombie = grid.findUpdatedZombie(id, batch.collection);
                if (!zombie)
                    continue;
                // A listener may add/remove actors and invalidate the roster before the next listener.
                const auto snapshot = *zombie;
                // Push the zombie handle ONCE per zombie and reuse it across all listeners.
                lua_pushcfunction(l, pushZombieValue);
                lua_pushlightuserdata(l, const_cast<ZombieState*>(&snapshot));
                budget = 20000;
                if (lua_pcall(l, 1, 1, 0) != LUA_OK) {
                    lua_pop(l, 1);
                    continue;
                }
                const int zombieSlot = lua_gettop(l);
                for (const auto& callback : *registered) {
                    if (revision != callbacksRevision && !hasCallback(name, callback))
                        continue;
                    const LuaCallbackTimingScope timing(name, callback->source, callback->line);
                    budget = 20000;
                    commandsAtStart = commands.size();
                    lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
                    lua_pushvalue(l, zombieSlot);
                    const bool ok = lua_pcall(l, 1, 0, 0) == LUA_OK;
                    finish(ok, callback->label.c_str(), false, &callback->status, false);
                    if (!ok)
                        lua_pop(l, 1);
                }
                lua_pop(l, 1);
            }
        }
    }

    void dispatchTo(Event event, const Listeners& registered, uint64_t revision, int parameter,
        const void* eventData, bool nativeWorldReady = false)
    {
        lua_State* l = state.get();
        const std::string_view name = eventNames[event];
        // ZombieUpdate always carries its snapshot, so its one argument can be
        // pushed directly like Tick's scalar instead of routing through invoke.
        const bool zombieUpdate = event == ZombieUpdate && eventData;
        const int callArguments = event == Tick || zombieUpdate ? 1 : 3;
        for (const auto& callback : registered) {
            if (revision != callbacksRevision && !hasCallback(name, callback))
                continue;
            const LuaCallbackTimingScope timing(name, callback->source, callback->line);
            begin();
            // Tick needs only a scalar. Keep the protected call and rollback
            // boundary but avoid a second Lua call per listener per frame.
            bool pushed = true;
            if (event == Tick) {
                lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
                lua_pushinteger(l, worldTicks);
            } else if (zombieUpdate) {
                lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
                // Creating the first handle for a zombie allocates, so keep
                // that push inside a protected call: a failure must reach
                // finish() below instead of escaping the transaction.
                lua_pushcfunction(l, pushZombieValue);
                lua_pushlightuserdata(l, const_cast<ZombieState*>(static_cast<const ZombieState*>(eventData)));
                pushed = lua_pcall(l, 1, 1, 0) == LUA_OK;
                if (!pushed)
                    lua_remove(l, -2);
            } else {
                lua_pushcfunction(l, invoke);
                lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
                lua_pushinteger(l, event);
                if (eventData)
                    lua_pushlightuserdata(l, const_cast<void*>(eventData));
                else
                    lua_pushinteger(l, parameter);
            }
            const bool ok = pushed && lua_pcall(l, callArguments, 0, 0) == LUA_OK;
            finish(ok, callback->label.c_str(), event <= InitWorld && !nativeWorldReady,
                event > Load ? &callback->status : nullptr);
            if (!ok)
                lua_pop(l, 1);
        }
    }

    static int pushZombieValue(lua_State* l)
    {
        host(l).grid.pushZombie(l, *static_cast<const ZombieState*>(lua_touserdata(l, 1)));
        return 1;
    }

    static int invoke(lua_State* l)
    {
        const auto event = static_cast<Event>(lua_tointeger(l, 2));
        const auto parameter = lua_tointeger(l, 3);
        const void* eventData = lua_touserdata(l, 3);
        lua_settop(l, 1);
        int arguments = 0;
        switch (event) {
            case InitGlobalModData:
                lua_pushboolean(l, host(l).newWorld);
                arguments = 1;
                break;
            case NewGame: {
                playerInstance(l);
                auto& bridge = host(l);
                bridge.grid.pushSquare(l, bridge.player->x, bridge.player->y, bridge.player->z);
                arguments = 2;
                break;
            }
            case CreatePlayer:
                lua_pushinteger(l, 0);
                playerInstance(l);
                arguments = 2;
                break;
            case PlayerUpdate:
            case PlayerDeath:
                playerInstance(l);
                arguments = 1;
                break;
            case PlayerStateChange:
                playerInstance(l);
                pushPlayerState(l, parameter & 0xff);
                pushPlayerState(l, (parameter >> 8) & 0xff);
                arguments = 3;
                break;
            case ZombieUpdate:
                host(l).grid.pushZombie(l, *static_cast<const ZombieState*>(eventData));
                arguments = 1;
                break;
            case ResolutionChange: {
                const auto& size = *static_cast<const ResolutionSizes*>(eventData);
                lua_pushinteger(l, size.previous.width);
                lua_pushinteger(l, size.previous.height);
                lua_pushinteger(l, size.current.width);
                lua_pushinteger(l, size.current.height);
                arguments = 4;
                break;
            }
            case KeyStarted:
            case KeyHeld:
            case KeyReleased:
                lua_pushinteger(l, parameter);
                arguments = 1;
                break;
            default:
                break;
        }
        lua_call(l, arguments, 0);
        return 0;
    }

    static int activePlayerCount(lua_State* l)
    {
        lua_pushinteger(l, !nativeWorldLifecycle() || host(l).player ? 1 : 0);
        return 1;
    }

    static int localPlayers(lua_State* l)
    {
        pushArrayList(l);
        if (host(l).player) {
            playerInstance(l);
            appendArrayList(l, -2, -1);
            lua_pop(l, 1);
        }
        return 1;
    }

    static int instanceOf(lua_State* l)
    {
        const std::string_view expected(luaL_checkstring(l, 2));
        const bool table = lua_istable(l, 1);
        if ((!table && !lua_isuserdata(l, 1)) || luaL_getmetafield(l, 1, "__metatable") != LUA_TSTRING) {
            lua_pushboolean(l, false);
            return 1;
        }
        const std::string_view actual(lua_tostring(l, -1));
        if (table) {
            const bool moodles = actual == "MoodlesUI" && (expected == "MoodlesUI" || expected == "UIElement");
            const bool timedAction = actual == "LuaTimedActionNew" &&
                (expected == "LuaTimedActionNew" || expected == "BaseAction");
            lua_pushboolean(l, moodles || timedAction);
            return 1;
        }
        const bool playerBase = actual == "IsoPlayer" && (expected == "IsoGameCharacter" ||
            expected == "IsoLivingCharacter" || expected == "IsoMovingObject" || expected == "IsoObject");
        const bool zombieBase = actual == "IsoZombie" && (expected == "IsoGameCharacter" ||
            expected == "IsoMovingObject" || expected == "IsoObject");
        const bool portal = actual == "IsoObject" && host(l).grid.isWindowObjectType(l, 1, expected);
        const bool containerItem = actual == "InventoryItem" && expected == "InventoryContainer" &&
            host(l).inventory.isContainerItem(l, 1);
        bool itemSubclass = false;
        if (actual == "InventoryItem") {
            const auto kind = luaL_testudata(l, 1, detachedItemClass)
                ? host(l).items.itemType(detachedItemType(l)) : host(l).inventory.itemKind(l, 1);
            if (expected == "HandWeapon")
                itemSubclass = kind == "base:weapon";
            else if (expected == "WeaponPart")
                itemSubclass = kind == "base:weaponpart";
            else if (expected == "Food")
                itemSubclass = kind == "base:food";
            else if (expected == "Clothing")
                itemSubclass = kind == "base:clothing" || kind == "base:alarmclockclothing";
            else if (expected == "DrainableComboItem")
                itemSubclass = kind == "base:drainable";
            else if (expected == "Literature")
                itemSubclass = kind == "base:literature" || kind == "base:map";
            else if (expected == "MapItem")
                itemSubclass = kind == "base:map";
            else if (expected == "Key")
                itemSubclass = kind == "base:key" || kind == "base:key_ring";
            else if (expected == "Radio")
                itemSubclass = kind == "base:radio";
            else if (expected == "Moveable")
                itemSubclass = kind == "base:moveable";
            else if (expected == "AlarmClock")
                itemSubclass = kind == "base:alarmclock";
            else if (expected == "AlarmClockClothing")
                itemSubclass = kind == "base:alarmclockclothing";
        }
        const bool worldItem = actual == "IsoWorldInventoryObject" && expected == "IsoObject";
        const bool corpseBase = actual == "IsoDeadBody" && (expected == "IsoMovingObject" || expected == "IsoObject");
        const bool vehicleBase = actual == "BaseVehicle" && (expected == "IsoMovingObject" || expected == "IsoObject");
        const bool animalBase = actual == "IsoAnimal" && (expected == "IsoGameCharacter" ||
            expected == "IsoMovingObject" || expected == "IsoObject");
        const bool setBase = actual == "HashSet" && (expected == "Set" || expected == "Collection");
        const bool listBase = actual == "ArrayList" && (expected == "List" || expected == "Collection");
        lua_pushboolean(l, actual == expected || playerBase || zombieBase || portal || containerItem || worldItem || corpseBase ||
            vehicleBase || animalBase || setBase || listBase || itemSubclass);
        return 1;
    }

    static int playerInstance(lua_State* l)
    {
        auto& bridge = host(l);
        if (!bridge.player) {
            lua_pushnil(l);
        } else if (bridge.playerRef != LUA_NOREF) {
            lua_rawgeti(l, LUA_REGISTRYINDEX, bridge.playerRef);
        } else {
            const int userValues = f95Layout() ? 5 : deb8Layout() ? 4 : 3;
            auto* generation = static_cast<lua_Integer*>(lua_newuserdatauv(l, sizeof(lua_Integer), userValues));
            *generation = bridge.playerGeneration;
            luaL_setmetatable(l, "pzre.Player");
            lua_pushvalue(l, -1);
            bridge.playerRef = luaL_ref(l, LUA_REGISTRYINDEX);
        }
        return 1;
    }

    static int specificPlayer(lua_State* l)
    {
        if (luaL_checkinteger(l, 1) == 0)
            return playerInstance(l);
        lua_pushnil(l);
        return 1;
    }

    static int playerByOnlineId(lua_State* l)
    {
        if (luaL_checkinteger(l, 1) == 1 && networkRole() == NetworkRole::Standalone)
            return playerInstance(l);
        lua_pushnil(l);
        return 1;
    }

    static const PlayerState& checkedPlayer(lua_State* l, int argument = 1)
    {
        const auto generation = *static_cast<const lua_Integer*>(luaL_checkudata(l, argument, "pzre.Player"));
        const auto& bridge = host(l);
        if (!bridge.player || generation != bridge.playerGeneration)
            luaL_error(l, "Player is no longer active in the world");
        return *bridge.player;
    }

    struct PlayerSpeech {
        std::string text;
        SpeechLayout layout;
        std::chrono::steady_clock::time_point until{};
        bool visible() const noexcept
        {
            return !layout.lines.empty() && std::chrono::steady_clock::now() < until;
        }
    };

    // Single-player visual speech only. The mod's talk handler owns delivery,
    // range, noise and replies. Do not dispatch a second chat event here.
    static int playerSay(lua_State* l)
    {
        checkedPlayer(l);
        size_t length = 0;
        const auto* line = luaL_checklstring(l, 2, &length);
        auto& current = host(l).speech;
        current.text.assign(line, std::min<size_t>(length, 4096));
        current.layout = layoutModSpeech(current.text);
        const auto lines = static_cast<int>(current.layout.lines.size());
        current.until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2100 + 800 * lines);
        return 0;
    }

    void drawPlayerSpeech(std::vector<ModDraw>& draws) const
    {
        double x{}, y{};
        if (!projectWorldPoint(player->x, player->y, player->z + 0.70, x, y)) return;
        const auto size = gameWindowSize();
        if (x < 0 || x >= size.width || y < 0 || y >= size.height) return;
        const auto& layout = speech.layout;
        const int width = layout.width + 24;
        const int height = layout.lineHeight * static_cast<int>(layout.lines.size()) + 12;
        const int left = std::clamp(static_cast<int>(std::round(x)) - width / 2, 0, std::max(0, size.width - width));
        const int bottom = std::max(height, static_cast<int>(std::round(y)) - 8);
        auto box = [&](int px, int py, int w, int h) {
            ModDraw draw;
            draw.kind = "rect";
            draw.x = px; draw.y = py; draw.w = w; draw.h = h;
            draw.r = 0.07f; draw.g = 0.10f; draw.b = 0.12f; draw.a = 0.90f;
            draws.push_back(std::move(draw));
        };
        box(left, bottom - height, width, height);
        for (int i = 0; i < 5; ++i)
            box(static_cast<int>(x) - 5 + i, bottom + i, 10 - 2 * i, 1);
        int top = bottom - height + 6;
        for (const auto& text : layout.lines) {
            ModDraw draw;
            draw.kind = "text";
            draw.text = text;
            draw.align = "centre";
            draw.x = left + width / 2;
            draw.y = top;
            draws.push_back(std::move(draw));
            top += layout.lineHeight;
        }
    }

    static int playerSoundEmitter(lua_State* l)
    {
        checkedPlayer(l);
        if (lua_getiuservalue(l, 1, 5) == LUA_TUSERDATA)
            return 1;
        lua_pop(l, 1);
        pushLuaPlayerEmitter(l, checkedPlayer);
        lua_pushvalue(l, -1);
        lua_setiuservalue(l, 1, 5);
        return 1;
    }

    static int playerX(lua_State* l) { lua_pushnumber(l, checkedPlayer(l).x); return 1; }
    static int playerY(lua_State* l) { lua_pushnumber(l, checkedPlayer(l).y); return 1; }
    static int playerZ(lua_State* l) { lua_pushnumber(l, checkedPlayer(l).z); return 1; }

    void applyPlayerPose(const Ef4PlayerPose& pose)
    {
        player->x = pose.x;
        player->y = pose.y;
        player->z = pose.z;
        grid.refreshPlayerTile();
    }

    template<Ef4PlayerCoordinate axis, bool returnsCoordinate = true>
    static int playerSetCoordinate(lua_State* l)
    {
        const auto& player = checkedPlayer(l);
        const auto value = luaL_checknumber(l, 2);
        luaL_argcheck(l, std::isfinite(value), 2, "expected a finite coordinate");
        if (const auto pose = setEf4PlayerCoordinate(worldSaveState().revision, axis, value))
            host(l).applyPlayerPose(*pose);
        if constexpr (returnsCoordinate) {
            lua_pushnumber(l, axis == Ef4PlayerCoordinate::X ? player.x :
                axis == Ef4PlayerCoordinate::Y ? player.y : player.z);
            return 1;
        } else {
            return 0;
        }
    }

    static int playerLastZ(lua_State* l)
    {
        const auto& player = checkedPlayer(l);
        lua_pushnumber(l, ef4PlayerLastZ(worldSaveState().revision, player.z));
        return 1;
    }

    static int playerSetLastZ(lua_State* l)
    {
        const auto& player = checkedPlayer(l);
        const auto z = static_cast<float>(luaL_checknumber(l, 2));
        luaL_argcheck(l, std::isfinite(z), 2, "expected a finite height");
        const auto world = worldSaveState().revision;
        setEf4PlayerLastZ(world, z);
        lua_pushnumber(l, ef4PlayerLastZ(world, player.z));
        return 1;
    }

    static int playerRefreshSquare(lua_State* l)
    {
        checkedPlayer(l);
        if (const auto pose = ef4LocalPlayerPose(worldSaveState().revision))
            host(l).applyPlayerPose(*pose);
        return 0;
    }

    static int playerDistanceSquared(lua_State* l)
    {
        const auto& player = checkedPlayer(l);
        const float x = static_cast<float>(luaL_checknumber(l, 2)) - player.x;
        const float y = static_cast<float>(luaL_checknumber(l, 3)) - player.y;
        lua_pushnumber(l, x * x + y * y);
        return 1;
    }

    static int playerNumber(lua_State* l)
    {
        checkedPlayer(l);
        lua_pushinteger(l, 0);
        return 1;
    }

    static int playerOnlineId(lua_State* l)
    {
        checkedPlayer(l);
        // The bridge exposes the local player. Build 42 initializes its standalone ID to 1.
        lua_pushinteger(l, networkRole() == NetworkRole::Standalone ? 1 : -1);
        return 1;
    }

    static int playerIsLocal(lua_State* l)
    {
        checkedPlayer(l);
        lua_pushboolean(l, 1);
        return 1;
    }

    static int playerIsDead(lua_State* l)
    {
        lua_pushboolean(l, checkedPlayer(l).dead);
        return 1;
    }

    static int playerIsAsleep(lua_State* l)
    {
        lua_pushboolean(l, checkedPlayer(l).asleep);
        return 1;
    }

    template<ActorStatusFlag flag>
    static int playerHasStatus(lua_State* l)
    {
        lua_pushboolean(l, (checkedPlayer(l).actorStatus & actorStatusBit(flag)) != 0);
        return 1;
    }

    static int playerHasTimedActions(lua_State* l)
    {
        const auto& position = checkedPlayer(l);
        lua_pushboolean(l, position.actionCount || host(l).luaActionCount);
        return 1;
    }

    static int playerIsMovingWithGait(lua_State* l)
    {
        constexpr auto gait = actorStatusBit(ActorStatusFlag::Moving) |
            actorStatusBit(ActorStatusFlag::Running) | actorStatusBit(ActorStatusFlag::Sprinting);
        lua_pushboolean(l, (checkedPlayer(l).actorStatus & gait) != 0);
        return 1;
    }

    static int playerIsDraggingCorpse(lua_State* l)
    {
        checkedPlayer(l);
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        lua_pushboolean(l, nativePlayerDraggingBody(image));
        return 1;
    }

    static int playerIsTurning(lua_State* l)
    {
        checkedPlayer(l);
        const auto value = readLocalAnimationVariable(worldSaveState().revision, "isturning",
            host(l).inventory.gameContext());
        const auto* turning = std::get_if<bool>(&value);
        lua_pushboolean(l, turning && *turning);
        return 1;
    }

    static int playerTimedActionTimeModifier(lua_State* l)
    {
        checkedPlayer(l);
        lua_pushnumber(l, host(l).bodyDamage.timedActionTimeModifier());
        return 1;
    }

    // Both December layouts share the status fields read by fork_world.cpp.
    // Update the current snapshot as well so a second action sees the change
    // within the same tick. These two controls are independent in the engine.
    template<size_t Offset>
    static int setPlayerMovementLock(lua_State* l)
    {
        static_assert(Offset == ef4IgnoreMovementOffset || Offset == ef4BlockMovementOffset);
        checkedPlayer(l);
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        auto* actor = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr)) + familyPlayerRva.current();
        actor[Offset - 8] = lua_toboolean(l, 2) != 0;
        host(l).player->actorStatus = readNativeActorStatus<8>(actor);
        return 0;
    }

    template<Ef4PlayerMovement flag>
    static int playerSetMovement(lua_State* l)
    {
        checkedPlayer(l);
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        const auto status = setEf4PlayerMovement(worldSaveState().revision, flag, lua_toboolean(l, 2) != 0);
        if (status)
            host(l).player->actorStatus = *status;
        return 0;
    }

    template<bool elapsed>
    static int playerFallMeasure(lua_State* l)
    {
        checkedPlayer(l);
        const auto speed = ef4PlayerFallSpeed(worldSaveState().revision);
        if (speed)
            lua_pushnumber(l, elapsed ? *speed / fallAcceleration : *speed);
        else
            lua_pushnil(l);
        return 1;
    }

    template<bool elapsed>
    static int playerSetFallMeasure(lua_State* l)
    {
        checkedPlayer(l);
        const float value = static_cast<float>(luaL_checknumber(l, 2));
        const float speed = elapsed ? value * fallAcceleration : value;
        luaL_argcheck(l, std::isfinite(speed) && speed >= 0.f, 2, "expected a finite nonnegative fall measure");
        setEf4PlayerFallSpeed(worldSaveState().revision, speed);
        return 0;
    }

    static int playerIsClimbingRope(lua_State* l)
    {
        const auto state = checkedPlayer(l).animationState;
        lua_pushboolean(l, state == 17 || state == 18);
        return 1;
    }

    static int playerIsClimbing(lua_State* l)
    {
        checkedPlayer(l);
        const auto world = worldSaveState().revision;
        lua_pushboolean(l, ef4PlayerControl(world, Ef4PlayerControl::Climbing) || ef4PlayerClimbingRope(world));
        return 1;
    }

    template<Ef4PlayerControl control>
    static int playerControl(lua_State* l)
    {
        checkedPlayer(l);
        lua_pushboolean(l, ef4PlayerControl(worldSaveState().revision, control));
        return 1;
    }

    template<Ef4PlayerControl control>
    static int playerSetControl(lua_State* l)
    {
        checkedPlayer(l);
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        const bool value = lua_toboolean(l, 2) != 0;
        const bool applied = setEf4PlayerControl(worldSaveState().revision, control, value);
        if constexpr (control == Ef4PlayerControl::Climbing) {
            if (applied && value)
                host(l).player->actorStatus &= ~actorStatusBit(ActorStatusFlag::Falling);
        }
        return 0;
    }

    static int playerStopActions(lua_State* l)
    {
        checkedPlayer(l);
        if (const auto status = cancelEf4PlayerActions(worldSaveState().revision)) {
            auto& player = *host(l).player;
            player.actorStatus = *status;
            player.actionCount = 0;
        }
        return 0;
    }

    static int playerClimbFence(lua_State* l)
    {
        checkedPlayer(l);
        const auto [dx, dy] = checkLuaCardinal(l, 2);
        queueEf4PlayerFence(worldSaveState().revision, dx, dy);
        return 0;
    }

    template<bool frame>
    static int playerClimbWindow(lua_State* l)
    {
        checkedPlayer(l);
        host(l).grid.queuePlayerWindow(l, 2, worldSaveState().revision, frame);
        return 0;
    }

    static std::string_view animationKey(lua_State* l, int index)
    {
        size_t size = 0;
        const auto* value = luaL_checklstring(l, index, &size);
        return {value, size};
    }

    static AnimationValue animationInput(lua_State* l, int index)
    {
        switch (lua_type(l, index)) {
        case LUA_TBOOLEAN: return lua_toboolean(l, index) != 0;
        case LUA_TNUMBER: return static_cast<float>(lua_tonumber(l, index));
        case LUA_TSTRING: return std::string(animationKey(l, index));
        case LUA_TNIL: return {};
        default: luaL_argerror(l, index, "expected boolean, number, string, or nil"); return {};
        }
    }

    template<int kind>
    static int pushAnimationValue(lua_State* l, const AnimationValue& value, int fallback)
    {
        const auto* flag = std::get_if<bool>(&value);
        const auto* number = std::get_if<float>(&value);
        const auto* text = std::get_if<std::string>(&value);
        if constexpr (kind == 0) {
            lua_pushboolean(l, value.index() != 0);
        } else if constexpr (kind == 1) {
            lua_pushboolean(l, flag ? *flag : number ? *number != 0 : text ? _stricmp(text->c_str(), "true") == 0 :
                (fallback && lua_toboolean(l, fallback)));
        } else if constexpr (kind == 2) {
            if (number) lua_pushnumber(l, *number);
            else if (flag) lua_pushnumber(l, *flag ? 1 : 0);
            else if (text) {
                char* end = nullptr;
                const float parsed = std::strtof(text->c_str(), &end);
                lua_pushnumber(l, end == text->c_str() + text->size() && std::isfinite(parsed) ? parsed : 0);
            } else lua_pushnumber(l, fallback ? luaL_optnumber(l, fallback, 0) : 0);
        } else {
            if (text) lua_pushlstring(l, text->data(), text->size());
            else if (flag) lua_pushstring(l, *flag ? "true" : "false");
            else if (number) {
                lua_pushnumber(l, *number);
                lua_tolstring(l, -1, nullptr);
            } else lua_pushliteral(l, "");
        }
        return 1;
    }

    static void pushAnimationSlot(lua_State* l, std::string_view key)
    {
        const auto normalized = animationVariableKey(key);
        if (lua_getiuservalue(l, 1, 3) != LUA_TTABLE) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            lua_setiuservalue(l, 1, 3);
        }
        const int cache = lua_gettop(l);
        lua_pushlstring(l, normalized.data(), normalized.size());
        lua_rawget(l, cache);
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            auto* generation = static_cast<lua_Integer*>(lua_newuserdatauv(l, sizeof(lua_Integer), 1));
            *generation = host(l).playerGeneration;
            luaL_setmetatable(l, "pzre.AnimationVariableSlot");
            lua_pushlstring(l, normalized.data(), normalized.size());
            lua_setiuservalue(l, -2, 1);
            lua_pushlstring(l, normalized.data(), normalized.size());
            lua_pushvalue(l, -2);
            lua_rawset(l, cache);
        }
        lua_remove(l, cache);
    }

    // December builds have no mapped player animation slots. Preserve mod-authored
    // values for this player session without writing unknown animator addresses.
    std::unordered_map<std::string, AnimationValue> scriptVariables;

    AnimationValue readPlayerVariable(std::string_view key)
    {
        if (!eightELayout())
            return readLocalAnimationVariable(worldSaveState().revision, key, inventory.gameContext());
        const auto it = scriptVariables.find(animationVariableKey(key));
        return it == scriptVariables.end() ? AnimationValue{} : it->second;
    }

    bool writePlayerVariable(std::string_view key, AnimationValue value)
    {
        if (!eightELayout())
            return writeLocalAnimationVariable(worldSaveState().revision, key, value, inventory.gameContext());
        auto name = animationVariableKey(key);
        if (name.empty()) return false;
        if (std::holds_alternative<std::monostate>(value)) scriptVariables.erase(name);
        else scriptVariables.insert_or_assign(std::move(name), std::move(value));
        return true;
    }

    static int playerVariableSlot(lua_State* l)
    {
        checkedPlayer(l);
        const auto key = animationKey(l, 2);
        if (host(l).readPlayerVariable(key).index() == 0)
            lua_pushnil(l);
        else
            pushAnimationSlot(l, key);
        return 1;
    }

    template<int kind>
    static int playerVariable(lua_State* l)
    {
        checkedPlayer(l);
        return pushAnimationValue<kind>(l, host(l).readPlayerVariable(animationKey(l, 2)), 3);
    }

    static int playerSetVariable(lua_State* l)
    {
        checkedPlayer(l);
        const auto key = animationKey(l, 2);
        if (host(l).writePlayerVariable(key, animationInput(l, 3)))
            pushAnimationSlot(l, key);
        else
            lua_pushnil(l);
        return 1;
    }

    static int playerClearVariable(lua_State* l)
    {
        checkedPlayer(l);
        host(l).writePlayerVariable(animationKey(l, 2), {});
        return 0;
    }

    static int slotKey(lua_State* l)
    {
        const auto generation = *static_cast<const lua_Integer*>(luaL_checkudata(l, 1, "pzre.AnimationVariableSlot"));
        const auto& bridge = host(l);
        if (!bridge.player || generation != bridge.playerGeneration)
            return luaL_error(l, "Animation variable belongs to an inactive player");
        lua_getiuservalue(l, 1, 1);
        return 1;
    }

    template<int kind>
    static int slotVariable(lua_State* l)
    {
        slotKey(l);
        return pushAnimationValue<kind>(l, host(l).readPlayerVariable(animationKey(l, -1)), 0);
    }

    static int slotSetVariable(lua_State* l)
    {
        luaL_checkany(l, 2);
        slotKey(l);
        host(l).writePlayerVariable(animationKey(l, -1), animationInput(l, 2));
        return 0;
    }

    static int slotClearVariable(lua_State* l)
    {
        slotKey(l);
        host(l).writePlayerVariable(animationKey(l, -1), {});
        return 0;
    }

    static int playerInventory(lua_State* l)
    {
        checkedPlayer(l);
        host(l).inventory.pushPlayerInventory(l);
        return 1;
    }

    template<bool Secondary>
    static int playerHandItem(lua_State* l)
    {
        checkedPlayer(l);
        host(l).inventory.pushPlayerHand(l, Secondary);
        return 1;
    }

    static int playerAttachedItem(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).inventory.pushPlayerAttachment(l);
    }

    static int playerRemoveHeldItem(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).inventory.removePlayerHeldItem(l);
    }

    static int playerHasTrait(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).traits.pushPlayerHasTrait(l);
    }

    static int playerCarryLimit(lua_State* l)
    {
        checkedPlayer(l);
        host(l).inventory.pushPlayerInventory(l);
        lua_getfield(l, -1, "getCapacity");
        lua_pushvalue(l, -2);
        lua_call(l, 1, 1);
        return 1;
    }

    static int playerBodyDamage(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).bodyDamage.pushPlayerBodyDamage(l);
    }

    static int playerMoodles(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).vitals.pushMoodles(l);
    }

    static int playerStats(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).vitals.pushStats(l);
    }

    static int playerNutrition(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).vitals.pushNutrition(l);
    }

    static int playerVehicle(lua_State* l)
    {
        checkedPlayer(l);
        host(l).grid.pushPlayerVehicle(l);
        return 1;
    }

    static int playerPerkLevel(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).skills.pushLevel(l);
    }

    static int playerTraits(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).traits.pushPlayerTraits(l);
    }

    static int playerXp(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).skills.pushXp(l);
    }

    static int playerSquare(lua_State* l)
    {
        const auto& player = checkedPlayer(l);
        if (f95Layout() || eightELayout()) {
            host(l).grid.pushSquare(l, player.x, player.y, player.z);
            return 1;
        }
        if (townFrameLayout()) {
            host(l).grid.pushKnownSquare(l, player.x, player.y, player.z);
            return 1;
        }
        if (!nativeLayout()) {
            int x = 0;
            int y = 0;
            int z = 0;
            if (!forkClick(x, y, z)) {
                lua_pushnil(l);
                return 1;
            }
            host(l).grid.pushKnownSquare(l, x, y, z);
            return 1;
        }
        host(l).grid.pushSquare(l, player.x, player.y, player.z);
        return 1;
    }

    static int playerCell(lua_State* l)
    {
        checkedPlayer(l);
        host(l).grid.pushCell(l);
        return 1;
    }

    static int stateInstance(lua_State* l)
    {
        lua_pushvalue(l, lua_upvalueindex(1));
        return 1;
    }

    static void exposeAnimationStates(lua_State* l)
    {
        // These are the character action groups returned by the native animation dispatcher.
        constexpr std::pair<int, const char*> supported[] = {
            {1, "ClimbOverFenceState"}, {2, "ClimbOverWallState"}, {3, "ClimbThroughWindowState"},
            {4, "OpenWindowState"}, {5, "CloseWindowState"},
            {8, "PlayerFallingState"}, {9, "PlayerFallDownState"}, {10, "PlayerOnGroundState"},
            {11, "PlayerGetUpState"}, {14, "PlayerSitOnGroundState"}, {16, "SmashWindowState"},
            {17, "ClimbState"}, {18, "ClimbDownState"},
            {256, "ForceOpenState"}
        };
        const auto add = [l](int id, const char* name) {
            lua_newtable(l);
            lua_newtable(l);
            lua_pushstring(l, name);
            lua_setfield(l, -2, "name");
            lua_pushvalue(l, -1);
            lua_setfield(l, -4, name);
            if (id >= 0) {
                lua_pushvalue(l, -1);
                lua_rawseti(l, -4, id);
            }
            lua_pushcclosure(l, stateInstance, 1);
            lua_setfield(l, -2, "instance");
            lua_setglobal(l, name);
        };
        lua_newtable(l);
        for (const auto& state : supported)
            add(state.first, state.second);
        if (ef4Layout()) {
            lua_getglobal(l, "ClimbState");
            lua_setglobal(l, "ClimbSheetRopeState");
            lua_getglobal(l, "ClimbDownState");
            lua_setglobal(l, "ClimbDownSheetRopeState");
            lua_getglobal(l, "ClimbOverFenceState");
            for (size_t i = 0; i < std::size(fenceParameters); ++i) {
                lua_pushlightuserdata(l, &fenceTokens[i]);
                lua_setfield(l, -2, fenceParameters[i]);
            }
            lua_pop(l, 1);
            lua_getglobal(l, "PlayerFallingState");
            lua_pushlightuserdata(l, &fallingClimbToken);
            lua_setfield(l, -2, "CLIMBING");
            lua_pop(l, 1);
        }
        if (ef4Layout() || eightELayout()) {
            for (const char* name : {"ZombieIdleState", "WalkTowardState", "PathFindState", "LungeState",
                "AttackState"})
                add(-1, name);
        }
        lua_rawsetp(l, LUA_REGISTRYINDEX, &animationStateKey);
    }

    static void pushPlayerState(lua_State* l, lua_Integer state)
    {
        lua_rawgetp(l, LUA_REGISTRYINDEX, &animationStateKey);
        lua_rawgeti(l, -1, state);
        lua_remove(l, -2);
    }

    static int playerAnimationState(lua_State* l)
    {
        pushPlayerState(l, checkedPlayer(l).animationState);
        return 1;
    }

    static int playerIsCurrentState(lua_State* l)
    {
        luaL_checkany(l, 2);
        playerAnimationState(l);
        lua_pushboolean(l, !lua_isnil(l, -1) && lua_rawequal(l, 2, -1));
        return 1;
    }

    static int playerActionStateName(lua_State* l)
    {
        checkedPlayer(l);
        const auto action = animationVariableKey(readPlayerAnimationAction(worldSaveState().revision,
            host(l).inventory.gameContext()));
        lua_pushlstring(l, action.data(), action.size());
        return 1;
    }

    static int playerFinishFence(lua_State* l)
    {
        checkedPlayer(l);
        if (const auto status = finishEf4PlayerFence(worldSaveState().revision)) {
            auto& player = *host(l).player;
            player.animationState = 0;
            player.actorStatus = *status;
        }
        return 0;
    }

    static int playerSetFallOnFront(lua_State* l)
    {
        checkedPlayer(l);
        luaL_checktype(l, 2, LUA_TBOOLEAN);
        writeAnimationVariable(worldSaveState().revision, 0, "FallOnFront", lua_toboolean(l, 2) != 0);
        return 0;
    }

    static int playerReportAnimationEvent(lua_State* l)
    {
        checkedPlayer(l);
        const char* event = luaL_checkstring(l, 2);
        if (!reportLocalAnimationEvent(worldSaveState().revision, event, host(l).inventory.gameContext())) {
            static std::unordered_set<std::string> reported;
            if (reported.insert(event).second)
                noteLoad("translate", event, false, "no active native player animation event binding");
        }
        return 0;
    }

    template<int axis>
    static int playerFacing(lua_State* l)
    {
        checkedPlayer(l);
        std::optional<Ef4ActorFacing> facing;
        if (eightELayout()) {
            const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
            Ef4ActorFacing direction{};
            std::memcpy(&direction, image + familyPlayerRva.current() + 0x1674, sizeof direction);
            if (std::isfinite(direction.x) && std::isfinite(direction.y))
                facing = direction;
        } else {
            facing = ef4PlayerFacing(worldSaveState().revision);
        }
        if (!facing) {
            lua_pushnil(l);
        } else if constexpr (axis == 0) {
            lua_getglobal(l, "Vector2");
            lua_getfield(l, -1, "new");
            lua_pushnumber(l, facing->x);
            lua_pushnumber(l, facing->y);
            lua_call(l, 2, 1);
        } else {
            lua_pushnumber(l, axis < 0 ? facing->x : facing->y);
        }
        return 1;
    }

    static int playerSetFacing(lua_State* l)
    {
        checkedPlayer(l);
        const auto x = static_cast<float>(luaL_checknumber(l, 2));
        const auto y = static_cast<float>(luaL_checknumber(l, 3));
        setNativeActorFacing(worldSaveState().revision, 0, x, y);
        return 0;
    }

    static int playerStateParameter(lua_State* l)
    {
        checkedPlayer(l);
        luaL_checktype(l, 2, LUA_TLIGHTUSERDATA);
        const void* token = lua_touserdata(l, 2);
        const auto world = worldSaveState().revision;
        if (token == &fallingClimbToken) {
            lua_pushboolean(l, ef4PlayerControl(world, Ef4PlayerControl::FallingClimbParameter));
            return 1;
        }
        const auto climb = activeEf4PlayerFence(world);
        if (climb) {
            const lua_Integer coordinates[]{climb->startX, climb->startY, climb->z, climb->endX, climb->endY};
            for (size_t i = 0; i < std::size(coordinates); ++i) {
                if (token == &fenceTokens[i]) {
                    lua_pushinteger(l, coordinates[i]);
                    return 1;
                }
            }
            if (token == &fenceTokens[std::size(coordinates)]) {
                lua_pushboolean(l, false); // A rope crossing is a distinct native Player_State.
                return 1;
            }
        }
        lua_pushnil(l);
        return 1;
    }

    static int playerSetStateParameter(lua_State* l)
    {
        checkedPlayer(l);
        luaL_argcheck(l, lua_touserdata(l, 2) == &fallingClimbToken, 2, "expected a writable player state parameter");
        luaL_checktype(l, 3, LUA_TBOOLEAN);
        setEf4PlayerControl(worldSaveState().revision, Ef4PlayerControl::FallingClimbParameter, lua_toboolean(l, 3) != 0);
        return 0;
    }

    static int wornSize(lua_State* l)
    {
        lua_pushinteger(l, static_cast<lua_Integer>(lua_rawlen(l, 1)));
        return 1;
    }

    template<bool record>
    static int wornItem(lua_State* l)
    {
        const auto index = luaL_checkinteger(l, 2);
        if (index < 0 || index >= static_cast<lua_Integer>(lua_rawlen(l, 1)))
            lua_pushnil(l);
        else if (lua_rawgeti(l, 1, index + 1) != LUA_TNIL && record) {
            lua_createtable(l, 1, 0);
            lua_pushvalue(l, -2);
            lua_rawseti(l, -2, 1);
            luaL_setmetatable(l, "pzre.WornItem");
        }
        return 1;
    }

    static int wornLocation(lua_State* l)
    {
        lua_rawgeti(l, 1, 1);
        lua_getfield(l, -1, "getBodyLocation");
        lua_pushvalue(l, -2);
        lua_call(l, 1, 1);
        return 1;
    }

    static int wornBandageOrWound(lua_State* l)
    {
        wornLocation(l);
        const int location = lua_gettop(l);
        bool result = false;
        if (!lua_isnil(l, location) && lua_getglobal(l, "ItemBodyLocation") == LUA_TTABLE) {
            for (const char* field : {"BANDAGE", "WOUND"}) {
                lua_getfield(l, -1, field);
                result |= lua_rawequal(l, location, -1) != 0;
                lua_pop(l, 1);
            }
        }
        lua_pushboolean(l, result);
        return 1;
    }

    static int playerWornItems(lua_State* l)
    {
        checkedPlayer(l);
        lua_newtable(l);
        if (f95Layout() || eightELayout())
            host(l).inventory.pushPlayerWorn(l);
        lua_pushcfunction(l, wornSize);
        lua_setfield(l, -2, "size");
        method(l, "contains", [](lua_State* current) {
            luaL_checktype(current, 1, LUA_TTABLE);
            luaL_checkany(current, 2);
            bool found = false;
            const auto count = static_cast<lua_Integer>(lua_rawlen(current, 1));
            for (lua_Integer i = 1; i <= count && !found; ++i) {
                lua_rawgeti(current, 1, i);
                found = lua_rawequal(current, -1, 2) != 0;
                lua_pop(current, 1);
            }
            lua_pushboolean(current, found);
            return 1;
        });
        lua_pushcfunction(l, [](lua_State* state) {
            lua_pushboolean(state,lua_rawlen(state,1)==0);
            return 1;
        });
        lua_setfield(l, -2, "isEmpty");
        lua_pushcfunction(l, wornItem<false>);
        lua_setfield(l, -2, "getItemByIndex");
        lua_pushcfunction(l, eightELayout() ? wornItem<true> : wornItem<false>);
        lua_setfield(l, -2, "get");
        method(l, "getBodyLocationGroup", [](lua_State* current) {
            lua_getglobal(current, "BodyLocations");
            lua_getfield(current, -1, "getGroup");
            lua_pushliteral(current, "Human");
            lua_call(current, 1, 1);
            return 1;
        });
        return 1;
    }

    template<PlayerEquipment slot>
    static int playerEquip(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).inventory.changePlayerEquipment(l, slot);
    }

    template<bool remove>
    static int playerAttachment(lua_State* l)
    {
        checkedPlayer(l);
        return host(l).inventory.changePlayerAttachment(l, remove);
    }

    static int playerIsHandItem(lua_State* l)
    {
        checkedPlayer(l);
        for (const bool secondary : {false, true}) {
            host(l).inventory.pushPlayerHand(l, secondary);
            if (!lua_isnil(l, -1) && lua_rawequal(l, 2, -1)) {
                lua_pushboolean(l, 1);
                return 1;
            }
            lua_pop(l, 1);
        }
        lua_pushboolean(l, 0);
        return 1;
    }

    static int playerModData(lua_State* l)
    {
        checkedPlayer(l);
        pushObjectModData(l, localPlayerModData);
        return 1;
    }

    static int playerJoypadBind(lua_State* l)
    {
        checkedPlayer(l);
        lua_Integer id = -1;
        lua_rawgeti(l, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
        lua_pushliteral(l, "JoypadState");
        if (lua_rawget(l, -2) == LUA_TTABLE && lua_getfield(l, -1, "players") == LUA_TTABLE &&
            lua_rawgeti(l, -1, 1) == LUA_TTABLE && lua_getfield(l, -1, "id") == LUA_TNUMBER) {
            id = lua_tointeger(l, -1);
        }
        lua_pushinteger(l, id);
        return 1;
    }

    static int unwantedModDataString(lua_State* l)
    {
        if (lua_isnoneornil(l, 1)) {
            lua_pushnil(l);
        } else {
            const auto key = itemUnwantedKey(luaL_checkstring(l, 1));
            lua_pushlstring(l, key.data(), key.size());
        }
        return 1;
    }

    template<bool Set>
    static int playerUnwanted(lua_State* l)
    {
        checkedPlayer(l);
        const std::string_view name = luaL_checkstring(l, 2);
        if constexpr (Set) {
            luaL_checktype(l, 3, LUA_TBOOLEAN);
            setPlayerItemUnwanted(l, name, lua_toboolean(l, 3) != 0);
            return 0;
        }
        lua_pushboolean(l, playerItemUnwanted(l, name));
        return 1;
    }

    static int playerActions(lua_State* l)
    {
        checkedPlayer(l);
        lua_getiuservalue(l, 1, 1);
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            auto* generation = static_cast<lua_Integer*>(lua_newuserdatauv(l, sizeof(lua_Integer), 0));
            *generation = host(l).playerGeneration;
            luaL_setmetatable(l, "pzre.CharacterActions");
            lua_pushvalue(l, -1);
            lua_setiuservalue(l, 1, 1);
        }
        return 1;
    }

    static const LuaHost& checkCharacterActions(lua_State* l)
    {
        const auto& bridge = host(l);
        const auto generation = *static_cast<const lua_Integer*>(luaL_checkudata(l, 1, "pzre.CharacterActions"));
        if (!bridge.player || bridge.playerGeneration != generation)
            luaL_error(l, "Character actions are no longer active in this world");
        return bridge;
    }

    template <bool Empty>
    static int characterActionCount(lua_State* l)
    {
        const auto& bridge = checkCharacterActions(l);
        const auto count = bridge.player->actionCount + bridge.luaActionCount;
        if (Empty)
            lua_pushboolean(l, count == 0);
        else
            lua_pushinteger(l, count);
        return 1;
    }

    static int gameTime(lua_State* l)
    {
        lua_rawgetp(l, LUA_REGISTRYINDEX, &clockKey);
        return 1;
    }

    static int gameTimeModData(lua_State* l)
    {
        pushObjectModData(l, "game-time");
        return 1;
    }

    static int gameTimeMultiplier(lua_State* l)
    {
        lua_pushnumber(l, host(l).player ? nativeGameSpeedMultiplier() : 1.f);
        return 1;
    }

    static int getGameSpeed(lua_State* l)
    {
        lua_pushinteger(l, host(l).player ? nativeGameSpeed() : 1);
        return 1;
    }

    static int applyGameSpeed(lua_State* l, int argument)
    {
        const auto speed = luaL_checkinteger(l, argument);
        luaL_argcheck(l, speed >= 0 && speed <= 5, argument, "unrecognized game speed");
        const auto& bridge = host(l);
        if (bridge.player)
            setNativeGameSpeed(bridge.inventory.gameContext(), static_cast<uint8_t>(speed));
        return 0;
    }

    static int setGameSpeed(lua_State* l) { return applyGameSpeed(l, 1); }
    static int setSpeedControlsGameSpeed(lua_State* l) { return applyGameSpeed(l, 2); }

    static int speedControlsClicked(lua_State* l)
    {
        constexpr std::string_view buttons[] = {"Pause", "Play", "Fast Forward x 1", "Fast Forward x 2", "Wait"};
        const std::string_view selected(luaL_checkstring(l, 2));
        const auto button = std::find(std::begin(buttons), std::end(buttons), selected);
        const auto& bridge = host(l);
        if (bridge.player && button != std::end(buttons)) {
            const auto speed = selected == "Pause" && nativeGameSpeed() == 0 ? 5 : button - std::begin(buttons);
            setNativeGameSpeed(bridge.inventory.gameContext(), static_cast<uint8_t>(speed));
        }
        return 0;
    }

    struct SpeedControlsView {
        double x = 0;
        double y = 0;
        bool visible = true;
    };

    static constexpr char speedControlsClass[] = "pzre.SpeedControls";

    template <double SpeedControlsView::*Axis, bool Set>
    static int speedControlsPosition(lua_State* l)
    {
        auto& view = *static_cast<SpeedControlsView*>(luaL_checkudata(l, 1, speedControlsClass));
        if constexpr (Set) {
            view.*Axis = luaL_checknumber(l, 2);
            return 0;
        } else {
            lua_pushnumber(l, view.*Axis);
            return 1;
        }
    }

    template <bool Set>
    static int speedControlsVisibility(lua_State* l)
    {
        auto& view = *static_cast<SpeedControlsView*>(luaL_checkudata(l, 1, speedControlsClass));
        if constexpr (Set) {
            view.visible = lua_toboolean(l, 2) != 0;
            return 0;
        } else {
            lua_pushboolean(l, view.visible);
            return 1;
        }
    }

    static int getSpeedControls(lua_State* l)
    {
        if (host(l).player)
            lua_pushvalue(l, lua_upvalueindex(1));
        else
            lua_pushnil(l);
        return 1;
    }

    static void installSpeedControls(lua_State* l)
    {
        luaL_newmetatable(l, speedControlsClass);
        lua_pushliteral(l, "SpeedControls");
        lua_setfield(l, -2, "__metatable");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        method(l, "getX", speedControlsPosition<&SpeedControlsView::x, false>);
        method(l, "getY", speedControlsPosition<&SpeedControlsView::y, false>);
        method(l, "setX", speedControlsPosition<&SpeedControlsView::x, true>);
        method(l, "setY", speedControlsPosition<&SpeedControlsView::y, true>);
        method(l, "isVisible", speedControlsVisibility<false>);
        method(l, "setVisible", speedControlsVisibility<true>);
        method(l, "getCurrentGameSpeed", getGameSpeed);
        method(l, "SetCurrentGameSpeed", setSpeedControlsGameSpeed);
        method(l, "ButtonClicked", speedControlsClicked);
        lua_pop(l, 1);

        lua_getglobal(l, "UIManager");
        new (lua_newuserdatauv(l, sizeof(SpeedControlsView), 0)) SpeedControlsView{};
        luaL_setmetatable(l, speedControlsClass);
        lua_pushcclosure(l, getSpeedControls, 1);
        lua_setfield(l, -2, "getSpeedControls");
        lua_pop(l, 1);
        for (const luaL_Reg entry : {luaL_Reg{"getGameSpeed", getGameSpeed}, luaL_Reg{"setGameSpeed", setGameSpeed}}) {
            lua_pushcfunction(l, entry.func);
            lua_setglobal(l, entry.name);
        }
    }

    static const GameClock& checkedClock(lua_State* l)
    {
        const auto& player = host(l).player;
        if (!player || !player->clock)
            luaL_error(l, "The game clock is unavailable before the world loads");
        return *player->clock;
    }

    static int minuteOfHour(const GameClock& clock)
    {
        return static_cast<int>((clock.timeOfDay - std::floor(clock.timeOfDay)) * 60.0f);
    }

    static lua_Integer minutesStamp(const GameClock& clock)
    {
        return static_cast<lua_Integer>(clock.hours) * 60 + minuteOfHour(clock);
    }

    static int getTimeOfDay(lua_State* l) { lua_pushnumber(l, checkedClock(l).timeOfDay); return 1; }
    static int getWorldAgeHours(lua_State* l) { lua_pushnumber(l, checkedClock(l).hours); return 1; }
    static int getWorldAgeDays(lua_State* l) { lua_pushnumber(l, checkedClock(l).hours / 24.0); return 1; }
    // Real minutes per game day, from the sandbox DayLength the native clock was initialized with.
    static int getMinutesPerDay(lua_State* l)
    {
        lua_pushnumber(l, sandboxDayLengthMinutes(sandboxRecord(l)));
        return 1;
    }
    static int getStartTimeOfDay(lua_State* l)
    {
        lua_pushnumber(l, sandboxStartHour(sandboxRecord(l)));
        return 1;
    }
    static int getNight(lua_State* l)
    {
        lua_pushnumber(l, climateNightStrength());
        return 1;
    }
    static int getHelicopterDay(lua_State* l)
    {
        lua_pushinteger(l, host(l).helicopterDay);
        return 1;
    }
    static int setHelicopterDay(lua_State* l)
    {
        host(l).helicopterDay = std::max<lua_Integer>(0, luaL_checkinteger(l, 2));
        return 0;
    }
    static int helicopterHour(lua_State* l)
    {
        lua_pushinteger(l, 0);
        return 1;
    }
    static int getHoursSurvived(lua_State* l)
    {
        checkedPlayer(l);
        const auto& player = host(l).player;
        lua_pushnumber(l, player && player->clock ? player->clock->hours : 0);
        return 1;
    }
    static int modifyTraitXPBoost(lua_State* l)
    {
        checkedPlayer(l);
        luaL_checkany(l, 2);
        return 0;
    }
    static int getHour(lua_State* l) { lua_pushinteger(l, static_cast<int>(checkedClock(l).timeOfDay)); return 1; }
    template<int part>
    static int calendar(lua_State* l)
    {
        // climate_start_date uses the sandbox's one-based month and day in 1993.
        // Kahlua's GameTime exposes zero-based calendar fields.
        const auto& clock = checkedClock(l);
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        const auto* sandbox = image + FamilyRva{0x2f59548, 0x2c77e08, 0x1241eb8, 0x2f22318, 0x2fab8a8}.current();
        SYSTEMTIME date{};
        date.wYear = 1993;
        date.wMonth = sandbox[0x15] >= 1 && sandbox[0x15] <= 12 ? sandbox[0x15] : 7;
        date.wDay = 1;
        FILETIME file{};
        if (clock.day > 9000000 || !SystemTimeToFileTime(&date, &file))
            return luaL_error(l, "Invalid world calendar");
        ULARGE_INTEGER stamp{};
        stamp.LowPart = file.dwLowDateTime;
        stamp.HighPart = file.dwHighDateTime;
        stamp.QuadPart += (clock.day + (sandbox[0x16] ? sandbox[0x16] : 9) - 1) * 864000000000ULL;
        file = {stamp.LowPart, stamp.HighPart};
        if (!FileTimeToSystemTime(&file, &date))
            return luaL_error(l, "World date is outside the supported calendar");
        lua_pushinteger(l, part == 0 ? date.wYear : part == 1 ? date.wMonth - 1 :
            part == 2 ? date.wDay - 1 : date.wDay);
        return 1;
    }
    static int getMinutes(lua_State* l) { lua_pushinteger(l, minuteOfHour(checkedClock(l))); return 1; }
    static int getNightsSurvived(lua_State* l)
    {
        lua_pushinteger(l, static_cast<lua_Integer>(std::floor(checkedClock(l).hours / 24.0)));
        return 1;
    }
    static int getMinutesStamp(lua_State* l) { lua_pushinteger(l, minutesStamp(checkedClock(l))); return 1; }
    static int getWorldFrameSeconds(lua_State* l) { lua_pushnumber(l, host(l).worldFrameSeconds); return 1; }

    // Stock UI and mod callbacks release and recreate many small tables.
    // Keep exact-size blocks local to this VM. Count even the idle ones
    // against the heap limit and give them back before failing an allocation.
    struct LuaHeap {
        struct Bin { void* blocks[128]; size_t count; };
        Bin bins[65]{};
        size_t used = 0;
        size_t idle = 0;
        Bin* bin(size_t bytes) noexcept {
            return bytes && bytes <= 512 && bytes % 8 == 0 ? &bins[bytes / 8] : nullptr;
        }
        void trim() noexcept {
            for (auto& bin : bins)
                while (bin.count) std::free(bin.blocks[--bin.count]);
            used -= idle;
            idle = 0;
        }
        ~LuaHeap() { trim(); }
    };

    static void* allocate(void* opaque, void* block, size_t before, size_t after) noexcept
    {
        auto& heap = *static_cast<LuaHeap*>(opaque);
        auto& used = heap.used;
        if (!block)
            before = 0;
        if (after == 0) {
            if (auto* bin = heap.bin(before); bin && bin->count < std::size(bin->blocks) &&
                heap.idle + before <= 1024 * 1024) {
                bin->blocks[bin->count++] = block;
                heap.idle += before;
                return nullptr;
            }
            std::free(block);
            used -= before;
            return nullptr;
        }
        // The shared VM carries stock Lua and all selected mods through world streaming.
        constexpr size_t capacity = 384 * 1024 * 1024;
        if (!block) {
            if (auto* bin = heap.bin(after); bin && bin->count) {
                heap.idle -= after;
                return bin->blocks[--bin->count];
            }
        }
        if (after > before && after - before > capacity - used) {
            heap.trim();
            if (after - before > capacity - used) return nullptr;
        }
        void* next = std::realloc(block, after);
        if (!next && heap.idle) {
            heap.trim();
            next = std::realloc(block, after);
        }
        if (next)
            used = used - before + after;
        return next;
    }

    static LuaHost& host(lua_State* l)
    {
        return **static_cast<LuaHost**>(lua_getextraspace(l));
    }

    static void method(lua_State* l, const char* name, lua_CFunction callback)
    {
        lua_pushcfunction(l, callback);
        lua_setfield(l, -2, name);
    }

    static int isClient(lua_State* l)
    {
        lua_pushboolean(l, networkRole() == NetworkRole::Client);
        return 1;
    }

    static int isServer(lua_State* l)
    {
        lua_pushboolean(l, networkRole() == NetworkRole::Server);
        return 1;
    }

    static int isMultiplayer(lua_State* l)
    {
        lua_pushboolean(l, networkRole() != NetworkRole::Standalone);
        return 1;
    }

    static int serverSoftReset(lua_State* l)
    {
        lua_pushboolean(l, 0);
        return 1;
    }

    static void copyCommandTable(lua_State* l, int source, unsigned depth, unsigned& entries)
    {
        if (depth > 32 || !lua_checkstack(l, 6))
            luaL_error(l, "Client command data is nested too deeply");
        source = lua_absindex(l, source);
        lua_newtable(l);
        const int result = lua_absindex(l, -1);
        lua_pushnil(l);
        while (lua_next(l, source)) {
            if (++entries > 8192)
                luaL_error(l, "Client command data is too large");
            const int key = lua_type(l, -2);
            const int value = lua_type(l, -1);
            if ((key == LUA_TSTRING || key == LUA_TNUMBER) &&
                (value == LUA_TSTRING || value == LUA_TNUMBER || value == LUA_TBOOLEAN || value == LUA_TTABLE)) {
                lua_pushvalue(l, -2);
                if (value == LUA_TTABLE)
                    copyCommandTable(l, -2, depth + 1, entries);
                else
                    lua_pushvalue(l, -2);
                lua_rawset(l, result);
            }
            lua_pop(l, 1);
        }
    }

    static int queueClientCommand(lua_State* l)
    {
        auto& bridge = host(l);
        if (networkRole() != NetworkRole::Standalone)
            return luaL_error(l, "Lua mod commands require the multiplayer transport binding in this session");
        const bool explicitPlayer = lua_type(l, 1) != LUA_TSTRING;
        if (explicitPlayer && lua_isnil(l, 1))
            return 0;
        if (explicitPlayer)
            checkedPlayer(l);
        const int module = explicitPlayer ? 2 : 1;
        const int arguments = module + 2;
        luaL_checktype(l, module, LUA_TSTRING);
        luaL_checktype(l, module + 1, LUA_TSTRING);
        if (!lua_isnoneornil(l, arguments))
            luaL_checktype(l, arguments, LUA_TTABLE);
        if (!bridge.player)
            return 0;
        if (bridge.commands.size() >= 1024)
            return luaL_error(l, "The local command queue is full");
        bool hasArguments = false;
        if (lua_istable(l, arguments)) {
            lua_pushnil(l);
            if (lua_next(l, arguments)) {
                hasArguments = true;
                lua_pop(l, 2);
            }
        }
        lua_createtable(l, 3, 0);
        for (int i = 0; i < 2; ++i) {
            lua_pushvalue(l, module + i);
            lua_rawseti(l, -2, i + 1);
        }
        if (hasArguments) {
            unsigned entries = 0;
            copyCommandTable(l, arguments, 0, entries);
            lua_rawseti(l, -2, 3);
        }
        bridge.commands.push_back(LUA_NOREF);
        bridge.commands.back() = luaL_ref(l, LUA_REGISTRYINDEX);
        return 0;
    }

    static int sendServerCommand(lua_State* l)
    {
        if (networkRole() == NetworkRole::Server)
            return luaL_error(l, "Lua mod commands require the multiplayer transport binding in this session");
        return 0;
    }

    void clearCommands(size_t keep = 0)
    {
        while (commands.size() > keep) {
            luaL_unref(state.get(), LUA_REGISTRYINDEX, commands.back());
            commands.pop_back();
        }
    }

    static int invokeClientCommand(lua_State* l)
    {
        lua_pushcfunction(l, triggerEvent);
        lua_pushliteral(l, "OnClientCommand");
        lua_rawgeti(l, 1, 1);
        lua_rawgeti(l, 1, 2);
        playerInstance(l);
        lua_rawgeti(l, 1, 3);
        lua_call(l, 5, 0);
        return 0;
    }

    void deliverClientCommands()
    {
        if (networkRole() != NetworkRole::Standalone) {
            clearCommands();
            return;
        }
        std::vector<int> inbox;
        inbox.swap(commands);
        lua_State* l = state.get();
        for (int command : inbox) {
            begin();
            lua_pushcfunction(l, invokeClientCommand);
            lua_rawgeti(l, LUA_REGISTRYINDEX, command);
            luaL_unref(l, LUA_REGISTRYINDEX, command);
            const bool ok = lua_pcall(l, 1, 0, 0) == LUA_OK;
            finish(ok, "OnClientCommand", false, &clientCommandStatus);
            if (!ok)
                lua_pop(l, 1);
        }
    }

    static int timestamp(lua_State* l)
    {
        using namespace std::chrono;
        lua_pushinteger(l, duration_cast<seconds>(system_clock::now().time_since_epoch()).count());
        return 1;
    }

    static int timestampMs(lua_State* l)
    {
        using namespace std::chrono;
        lua_pushinteger(l, duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
        return 1;
    }

    static int scriptManager(lua_State* l)
    {
        lua_newtable(l);
        method(l, "FindItem", findItem);
        method(l, "getItem", getItem);
        method(l, "getAllItems", allItems);
        method(l, "getModelScript", getModelScript);
        method(l, "getItemsTag", itemsByTag);
        // nativeVehicleScriptNames reads 8e26fe268's vehicle definitions as well.
        if (fiveAcLayout() || eightELayout()) {
            method(l, "getAllVehicleScripts", allVehicleScripts);
            method(l, "getVehicle", [](lua_State* state) {
                if (!lua_isstring(state, 2)) { lua_pushnil(state); return 1; }
                const std::string_view wanted = lua_tostring(state, 2);
                const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
                for (const auto& [definition, name] : nativeVehicleScriptNames(image)) {
                    const std::string full = name.find('.') == std::string_view::npos
                        ? "Base." + std::string(name) : std::string(name);
                    if (name == wanted || full == wanted) {
                        lua_createtable(state, 0, 8);
                        LuaGrid::addVehicleExtents(state, image, definition);
                        lua_pushlstring(state, full.data(), full.size());
                        lua_pushcclosure(state, [](lua_State* c) { lua_pushvalue(c, lua_upvalueindex(1)); return 1; }, 1);
                        lua_setfield(state, -2, "getFullName");
                        lua_pushcfunction(state, [](lua_State* c) { lua_pushnil(c); return 1; });
                        lua_setfield(state, -2, "getPartById");
                        lua_pushcfunction(state, [](lua_State* c) { lua_pushinteger(c, 0); return 1; });
                        lua_setfield(state, -2, "getModelCount");
                        lua_pushcfunction(state, [](lua_State* c) { lua_pushinteger(c, 0); return 1; });
                        lua_setfield(state, -2, "getWheelCount");
                        lua_pushcfunction(state, [](lua_State* c) { lua_newtable(c); return 1; });
                        lua_setfield(state, -2, "getAttachmentById");
                        return 1;
                    }
                }
                lua_pushnil(state);
                return 1;
            });
            method(l, "getVehicleTemplate", [](lua_State* state) { lua_pushnil(state); return 1; });
            method(l, "getAllGameEntities", [](lua_State* state) { pushArrayList(state); return 1; });
        }
        if (ef4Layout() || fiveAcLayout() || eightELayout())
            addCraftRecipeLookup(l);
        // On 8e26fe268 no fluid definitions are mapped, so every lookup answers nil, as stock does for a
        // name it does not know.
        if (deb8Layout() || fiveAcLayout() || eightELayout())
            addGameEntityScriptLookup(l);
        return 1;
    }

    static int allVehicleScripts(lua_State* l)
    {
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        pushArrayList(l);
        const int result = lua_gettop(l);
        for (const auto& [definition, name] : nativeVehicleScriptNames(image)) {
            lua_createtable(l, 0, 1);
            LuaGrid::addVehicleExtents(l, image, definition);
            if (name.find('.') == std::string_view::npos) {
                lua_pushliteral(l, "Base.");
                lua_pushlstring(l, name.data(), name.size());
                lua_concat(l, 2);
            } else {
                lua_pushlstring(l, name.data(), name.size());
            }
            lua_pushcclosure(l, [](lua_State* current) {
                lua_pushvalue(current, lua_upvalueindex(1));
                return 1;
            }, 1);
            lua_setfield(l, -2, "getFullName");
            lua_pushcfunction(l, [](lua_State* current) { lua_pushnil(current); return 1; });
            lua_setfield(l, -2, "getPartById");
            lua_pushcfunction(l, [](lua_State* current) { lua_pushinteger(current, 0); return 1; });
            lua_setfield(l, -2, "getModelCount");
            lua_pushcfunction(l, [](lua_State* current) { lua_pushinteger(current, 0); return 1; });
            lua_setfield(l, -2, "getWheelCount");
            lua_pushcfunction(l, [](lua_State* current) { lua_newtable(current); return 1; });
            lua_setfield(l, -2, "getAttachmentById");
            appendArrayList(l, result, -1);
            lua_pop(l, 1);
        }
        return 1;
    }

    static int lookupItem(lua_State* l, bool baseFallback)
    {
        size_t size = 0;
        const char* text = luaL_checklstring(l, 2, &size);
        const std::string_view id(text, size);
        const auto name = (baseFallback || id.find('.') != std::string_view::npos)
            ? host(l).items.name(id) : std::nullopt;
        if (name)
            pushScriptItem(l, *name);
        else
            lua_pushnil(l);
        return 1;
    }

    static constexpr char detachedItemClass[] = "pzre.DetachedInventoryItem";

    static std::string_view detachedItemType(lua_State* l)
    {
        luaL_checkudata(l, 1, detachedItemClass);
        lua_getiuservalue(l, 1, 1);
        // Visual instances store the script object. Older layouts store its name.
        const auto type = checkItemFactoryArgument(l, -1);
        lua_pop(l, 1);
        return type;
    }

    static int instanceScriptItem(lua_State* l)
    {
        const auto id = itemId(l);
        lua_pushlstring(l, id.data(), id.size());
        lua_replace(l, 1);
        return nativeZombieAppearanceAvailable() ? instanceVisualItem(l) : makeDetachedItem(l);
    }

    static int makeDetachedItem(lua_State* l)
    {
        const auto name = host(l).items.name(checkItemFactoryArgument(l, 1));
        if (!name) {
            lua_pushnil(l);
            return 1;
        }
        LuaInventory::newDetachedItem(l);
        lua_pushlstring(l, name->data(), name->size());
        lua_setiuservalue(l, -2, 1);
        lua_newtable(l);
        lua_setiuservalue(l, -2, 3);
        return 1;
    }

    static int detachedItemName(lua_State* l)
    {
        host(l).inventory.pushScriptItemDisplayName(l, detachedItemType(l));
        return 1;
    }

    static void exposeDetachedItems(lua_State* l)
    {
        luaL_newmetatable(l, detachedItemClass);
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_pushliteral(l, "InventoryItem");
        lua_setfield(l, -2, "__metatable");
        method(l, "getName", detachedItemName);
        method(l, "getDisplayName", detachedItemName);
        method(l, "getType", [](lua_State* current) {
            const auto type = host(current).items.typeName(detachedItemType(current));
            lua_pushlstring(current, type.data(), type.size());
            return 1;
        });
        method(l, "getFullType", [](lua_State* current) {
            const auto name = detachedItemType(current);
            const auto& items = host(current).items;
            std::string full(items.moduleName(name));
            full += '.';
            full += items.typeName(name);
            lua_pushlstring(current, full.data(), full.size());
            return 1;
        });
        method(l, "getTex", [](lua_State* current) {
            return host(current).uiAssets.pushItemIcon(current, detachedItemType(current));
        });
        method(l, "getAttachedSlot", [](lua_State* current) {
            luaL_checkudata(current, 1, detachedItemClass);
            lua_pushinteger(current, -1);
            return 1;
        });
        method(l, "getDisplayCategory", [](lua_State* current) {
            const auto value = host(current).items.displayCategory(detachedItemType(current));
            if (value.empty()) lua_pushnil(current);
            else lua_pushlstring(current, value.data(), value.size());
            return 1;
        });
        if (fiveAcLayout()) {
            method(l, "getBodyLocation", [](lua_State* current) {
                const auto overrideLocation = host(current).items.scriptProperty(detachedItemType(current), "bodylocation");
                if (!overrideLocation.empty())
                    lua_pushlstring(current, overrideLocation.data(), overrideLocation.size());
                else
                    pushWardrobeBodyLocation(current, host(current).items.clothingName(detachedItemType(current)));
                return 1;
            });
            method(l, "getRunSpeedModifier", [](lua_State* current) {
                const auto value = host(current).items.scriptNumber(detachedItemType(current), ItemNumberField::RunSpeedModifier);
                if (value) lua_pushnumber(current, *value);
                else lua_pushnil(current);
                return 1;
            });
            method(l, "getCombatSpeedModifier", [](lua_State* current) {
                luaL_checkudata(current, 1, detachedItemClass);
                lua_pushnil(current);
                return 1;
            });
            method(l, "getWeightEmpty", [](lua_State* current) {
                const auto value = host(current).items.scriptProperty(detachedItemType(current), "weightempty");
                lua_pushnumber(current, value.empty() ? 0 : std::strtod(value.c_str(), nullptr));
                return 1;
            });
            method(l, "getWeightWet", [](lua_State* current) {
                const auto value = host(current).items.scriptProperty(detachedItemType(current), "weightwet");
                lua_pushnumber(current, value.empty() ? 0 : std::strtod(value.c_str(), nullptr));
                return 1;
            });
            method(l, "getDiscomfortModifier", [](lua_State* current) {
                const auto value = host(current).items.scriptProperty(detachedItemType(current), "discomfortmodifier");
                lua_pushnumber(current, value.empty() ? 0 : std::strtod(value.c_str(), nullptr));
                return 1;
            });
            method(l, "getReplaceOnDeplete", [](lua_State* current) {
                const auto value = host(current).items.scriptProperty(detachedItemType(current), "replaceondeplete");
                if (value.empty()) lua_pushnil(current);
                else lua_pushlstring(current, value.data(), value.size());
                return 1;
            });
            method(l, "getAttachmentType", [](lua_State* current) {
                const auto value = host(current).items.scriptProperty(detachedItemType(current), "attachmenttype");
                if (value.empty()) lua_pushnil(current);
                else lua_pushlstring(current, value.data(), value.size());
                return 1;
            });
            method(l, "canBeEquipped", [](lua_State* current) {
                const auto value = host(current).items.scriptProperty(detachedItemType(current), "canbeequipped");
                if (value.empty()) lua_pushnil(current);
                else lua_pushlstring(current, value.data(), value.size());
                return 1;
            });
            method(l, "getAttachmentsProvided", [](lua_State* current) { pushArrayList(current); return 1; });
            method(l, "getNormalTexture", [](lua_State* current) { lua_pushnil(current); return 1; });
        }
        method(l, "getItemType", [](lua_State* current) {
            pushItemType(current, host(current).items.itemType(detachedItemType(current)));
            return 1;
        });
        method(l, "isItemType", [](lua_State* current) {
            const auto type = host(current).items.itemType(detachedItemType(current));
            lua_pushboolean(current, !lua_isnoneornil(current, 2) && type == checkItemType(current, 2));
            return 1;
        });
        method(l, "getScriptItem", [](lua_State* current) {
            pushScriptItem(current, detachedItemType(current));
            return 1;
        });
        method(l, "getModData", [](lua_State* current) {
            luaL_checkudata(current, 1, detachedItemClass);
            lua_getiuservalue(current, 1, 3);
            return 1;
        });
        lua_pop(l, 1);
        lua_pushcfunction(l, makeDetachedItem);
        lua_setglobal(l, "instanceItem");
        lua_newtable(l);
        method(l, "CreateItem", makeDetachedItem);
        lua_setglobal(l, "InventoryItemFactory");
    }

    static int getItem(lua_State* l) { return lookupItem(l, true); }

    static int findItem(lua_State* l)
    {
        return lookupItem(l, lua_isnoneornil(l, 3) || lua_toboolean(l, 3));
    }

    static std::string_view itemId(lua_State* l)
    {
        luaL_checkudata(l, 1, "pzre.Item");
        lua_getiuservalue(l, 1, 1);
        size_t size = 0;
        const char* id = luaL_checklstring(l, -1, &size);
        return {id, size};
    }

    static int getName(lua_State* l)
    {
        const auto type = host(l).items.typeName(itemId(l));
        lua_pushlstring(l, type.data(), type.size());
        return 1;
    }

    static int getItemDisplayName(lua_State* l)
    {
        host(l).inventory.pushScriptItemDisplayName(l, itemId(l));
        return 1;
    }

    static int getItemDisplayCategory(lua_State* l)
    {
        const auto category = host(l).items.displayCategory(checkScriptItemName(l, 1));
        if (category.empty()) lua_pushnil(l);
        else lua_pushlstring(l, category.data(), category.size());
        return 1;
    }

    static int getModuleName(lua_State* l)
    {
        const auto module = host(l).items.moduleName(itemId(l));
        lua_pushlstring(l, module.data(), module.size());
        return 1;
    }

    static std::string scriptItemFullName(lua_State* l)
    {
        const auto name = itemId(l);
        const auto module = host(l).items.moduleName(name);
        std::string fullName(module);
        fullName += '.';
        fullName += host(l).items.typeName(name);
        lua_pop(l, 1);
        return fullName;
    }

    static int getFullName(lua_State* l)
    {
        const auto fullName = scriptItemFullName(l);
        lua_pushlstring(l, fullName.data(), fullName.size());
        return 1;
    }

    template<int Mode>
    static int scriptItemUnwanted(lua_State* l)
    {
        checkedPlayer(l, 2);
        const auto name = scriptItemFullName(l);
        if constexpr (Mode == 0) {
            lua_pushboolean(l, playerItemUnwanted(l, name));
            return 1;
        }
        if constexpr (Mode == 1) {
            if (!lua_isnone(l, 3))
                luaL_checktype(l, 3, LUA_TBOOLEAN);
        }
        setPlayerItemUnwanted(l, name, Mode == 1 && (lua_isnone(l, 3) || lua_toboolean(l, 3)));
        return 0;
    }

    static int getItemClothing(lua_State* l)
    {
        const auto name = host(l).items.clothingName(itemId(l));
        if (name.empty())
            lua_pushnil(l);
        else
            lua_pushlstring(l, name.data(), name.size());
        return 1;
    }

    static int scriptHasTag(lua_State* l)
    {
        const auto name = itemId(l);
        const auto tag = checkItemTag(l, 2);
        lua_pushboolean(l, host(l).items.hasTag(name, tag));
        return 1;
    }

    static int addScriptTag(lua_State* l)
    {
        size_t length = 0;
        const char* id = lua_tolstring(l, lua_upvalueindex(1), &length);
        const auto tag = checkItemTag(l, 2);
        if (!id || !host(l).items.addTag({id, length}, tag))
            return luaL_error(l, "cannot add an item tag");
        lua_pushvalue(l, 2);
        lua_rawseti(l, 1, static_cast<lua_Integer>(lua_rawlen(l, 1) + 1));
        return 0;
    }

    static int getTags(lua_State* l)
    {
        const std::string id(itemId(l));
        const auto tags = host(l).items.tags(id);
        lua_newtable(l);
        for (size_t index = 0; index < tags.size(); ++index) {
            pushItemTag(l, tags[index]);
            lua_rawseti(l, -2, static_cast<lua_Integer>(index + 1));
        }
        lua_newtable(l);
        lua_pushlstring(l, id.data(), id.size());
        lua_pushcclosure(l, addScriptTag, 1);
        lua_setfield(l, -2, "add");
        lua_pushvalue(l, -1);
        lua_setfield(l, -2, "__index");
        lua_setmetatable(l, -2);
        return 1;
    }

    static int getModelScript(lua_State* l)
    {
        luaL_checkstring(l, 2);
        if (lua_getfield(l, LUA_REGISTRYINDEX, "pzre.modelScript") == LUA_TFUNCTION) {
            lua_pushvalue(l, 2);
            lua_call(l, 1, 1);
        }
        return 1;
    }

    static int scriptItemType(lua_State* l)
    {
        pushItemType(l, host(l).items.itemType(checkScriptItemName(l, 1)));
        return 1;
    }

    static int scriptIsItemType(lua_State* l)
    {
        const auto type = host(l).items.itemType(checkScriptItemName(l, 1));
        lua_pushboolean(l, !lua_isnoneornil(l, 2) && type == checkItemType(l, 2));
        return 1;
    }

    static int itemsByTag(lua_State* l)
    {
        const auto tag = checkItemTag(l, 2);
        const auto& items = host(l).items;
        pushArrayList(l);
        const int result = lua_gettop(l);
        for (const auto& name : items.names()) {
            if (!items.hasTag(name, tag))
                continue;
            pushScriptItem(l, name);
            appendArrayList(l, result, -1);
            lua_pop(l, 1);
        }
        return 1;
    }

    static void newList(lua_State* l, size_t size)
    {
        lua_newuserdatauv(l, 0, 1);
        luaL_setmetatable(l, "pzre.List");
        lua_createtable(l, static_cast<int>(size), 0);
    }

    // These two read-only catalogs have the lifetime of this Lua state. Keep
    // the ordered array and a separate membership index for repeated UI queries.
    template<class Names, class Push>
    static int catalogList(lua_State* l, const Names& names, Push push)
    {
        static char cacheKey;
        if (lua_rawgetp(l, LUA_REGISTRYINDEX, &cacheKey) == LUA_TUSERDATA)
            return 1;
        lua_pop(l, 1);
        lua_newuserdatauv(l, 0, 2);
        luaL_setmetatable(l, "pzre.List");
        lua_createtable(l, static_cast<int>(names.size()), 0);
        lua_createtable(l, 0, static_cast<int>(names.size()));
        lua_Integer index = 1;
        for (const auto& name : names) {
            push(l, name);
            lua_pushvalue(l, -1);
            lua_rawseti(l, -4, index++);
            lua_pushboolean(l, 1);
            lua_rawset(l, -3);
        }
        lua_setiuservalue(l, -3, 2);
        lua_setiuservalue(l, -2, 1);
        lua_pushvalue(l, -1);
        lua_rawsetp(l, LUA_REGISTRYINDEX, &cacheKey);
        return 1;
    }

    static int allItems(lua_State* l)
    {
        return catalogList(l, host(l).items.names(), pushScriptItem);
    }

    static int activatedMods(lua_State* l)
    {
        return catalogList(l, host(l).activeMods, [](lua_State* l, const std::string& id) {
            lua_pushlstring(l, id.data(), id.size());
        });
    }

    static int modDataNames(lua_State* l)
    {
        lua_settop(l, 0);
        pushModData(l);
        newList(l, 0);
        lua_Integer index = 1;
        lua_pushnil(l);
        while (lua_next(l, 1)) {
            lua_pop(l, 1);
            lua_pushvalue(l, -1);
            lua_rawseti(l, 3, index++);
        }
        lua_setiuservalue(l, 2, 1);
        return 1;
    }

    static int onlinePlayers(lua_State* l)
    {
        if (networkRole() != NetworkRole::Standalone)
            return luaL_error(l, "The multiplayer player list has no native binding");
        newList(l, 0);
        lua_setiuservalue(l, -2, 1);
        return 1;
    }

    static size_t list(lua_State* l)
    {
        luaL_checkudata(l, 1, "pzre.List");
        lua_getiuservalue(l, 1, 1);
        return lua_rawlen(l, -1);
    }

    static int listSize(lua_State* l)
    {
        lua_pushinteger(l, static_cast<lua_Integer>(list(l)));
        return 1;
    }

    static int listEmpty(lua_State* l)
    {
        lua_pushboolean(l, list(l) == 0);
        return 1;
    }

    static int listGet(lua_State* l)
    {
        const auto index = luaL_checkinteger(l, 2);
        const size_t size = list(l);
        if (index < 0 || static_cast<size_t>(index) >= size)
            return luaL_argerror(l, 2, "list index out of bounds");
        lua_rawgeti(l, -1, index + 1);
        return 1;
    }

    static int listContains(lua_State* l)
    {
        luaL_checkany(l, 2);
        const auto size = static_cast<lua_Integer>(list(l));
        if (lua_getiuservalue(l, 1, 2) == LUA_TTABLE) {
            lua_pushvalue(l, 2);
            lua_pushboolean(l, lua_rawget(l, -2) != LUA_TNIL);
            return 1;
        }
        lua_pop(l, 1);
        bool found = false;
        for (lua_Integer index = 1; index <= size && !found; ++index) {
            lua_rawgeti(l, -1, index);
            found = lua_rawequal(l, 2, -1);
            lua_pop(l, 1);
        }
        lua_pushboolean(l, found);
        return 1;
    }

    static int getWeight(lua_State* l)
    {
        const auto weight = host(l).items.get(itemId(l));
        if (!weight)
            return luaL_error(l, "unknown native item");
        lua_pushnumber(l, *weight);
        return 1;
    }

    static int updateWeight(lua_State* l, lua_Number weight)
    {
        const auto id = itemId(l);
        try {
            if (host(l).items.set(id, weight))
                return 0;
        }
        catch (const std::exception&) { }
        return luaL_error(l, "unknown item or invalid weight");
    }

    static int setWeight(lua_State* l)
    {
        return updateWeight(l, luaL_checknumber(l, 2));
    }

    static std::string_view trim(std::string_view value)
    {
        const auto first = value.find_first_not_of(" \t");
        return first == std::string_view::npos ? std::string_view() :
            value.substr(first, value.find_last_not_of(" \t") - first + 1);
    }

    template<ItemTextField Field> static int getScriptText(lua_State* l)
    {
        const auto value = host(l).items.scriptText(itemId(l), Field);
        if (value.empty())
            lua_pushnil(l);
        else
            lua_pushlstring(l, value.data(), value.size());
        return 1;
    }

    static int setScriptText(lua_State* l, ItemTextField field, std::string_view value)
    {
        const auto id = itemId(l);
        try {
            if (host(l).items.setScriptText(id, field, value))
                return 0;
        }
        catch (const std::exception&) { }
        return luaL_error(l, "cannot set script item text");
    }

    static int setDoubleClickRecipe(lua_State* l)
    {
        size_t length = 0;
        const auto value = luaL_optlstring(l, 2, "", &length);
        return setScriptText(l, ItemTextField::DoubleClickRecipe, {value, length});
    }

    template<ItemNumberField Field> static int getScriptNumber(lua_State* l)
    {
        const auto value = host(l).items.scriptNumber(itemId(l), Field);
        if (value)
            lua_pushnumber(l, *value);
        else
            lua_pushnil(l);
        return 1;
    }

    // Fields the fork's item definition carries (pz_item.odin's Item_Def; the 8e26fe268 record keeps the
    // pinned 5ac21e1a8 offsets for these). DoParam and Load write them there so the engine uses the value.
    // Returns false when the parameter is not one of them. Like stock Item.DoParam, a malformed value raises
    // an error, while a field the item's kind has no use for (Capacity on a non-bag) is accepted unchanged.
    static bool setNativeItemField(lua_State* l, std::string_view parameter, int valueIndex)
    {
        if (!fiveAcLayout() && !eightELayout())
            return false;
        const auto matches = [parameter](std::string_view key) {
            return parameter.size() == key.size() && std::equal(parameter.begin(), parameter.end(), key.begin(),
                [](unsigned char a, char b) { return std::tolower(a) == b; });
        };
        constexpr std::pair<std::string_view, ItemTextField> textFields[] = {
            {"doubleclickrecipe", ItemTextField::DoubleClickRecipe}, {"tooltip", ItemTextField::Tooltip},
            {"mounton", ItemTextField::MountOn}, {"parttype", ItemTextField::PartType},
            {"magazinetype", ItemTextField::MagazineType}, {"ammotype", ItemTextField::AmmoType},
            {"ammobox", ItemTextField::AmmoBox}, {"maxammo", ItemTextField::MaxAmmo},
            {"ranged", ItemTextField::Ranged},
        };
        for (const auto& [key, field] : textFields) {
            if (!matches(key)) continue;
            size_t length = 0;
            const auto value = luaL_checklstring(l, valueIndex, &length);
            setScriptText(l, field, trim({value, length}));
            return true;
        }
        constexpr std::pair<std::string_view, ItemNumberField> fields[] = {
            {"capacity", ItemNumberField::Capacity}, {"weightreduction", ItemNumberField::WeightReduction},
            {"runspeedmodifier", ItemNumberField::RunSpeedModifier}, {"conditionmax", ItemNumberField::ConditionMax},
            {"conditionlowerchanceonein", ItemNumberField::ConditionLowerChanceOneIn},
            {"lightstrength", ItemNumberField::LightStrength}, {"lightdistance", ItemNumberField::LightDistance},
            {"combatspeedmodifier", ItemNumberField::CombatSpeedModifier},
        };
        for (const auto& [key, field] : fields) {
            if (!matches(key))
                continue;
            // The light fields live in a 5ac21e1a8 item extension with no mapped 8e26fe268 address. There they
            // fall to the not-applicable case below: accepted like stock DoParam, with no effect on the engine.
            const double value = luaL_checknumber(l, valueIndex);
            auto& items = host(l).items;
            const auto id = itemId(l);
            try {
                if (items.setScriptNumber(id, field, value) || (std::isfinite(value) && !items.scriptNumber(id, field)))
                    return true;
            }
            catch (const std::exception&) { }
            luaL_error(l, "item cannot use this %s value", key.data());
            return true;
        }
        return false;
    }

    static const char* storeScriptParameter(lua_State* l, std::string_view parameter, std::string_view value)
    {
        auto& items = host(l).items;
        if (eightELayout() && parameter == "ModelWeaponPart") {
            const auto id = itemId(l);
            auto parts = items.scriptProperty(id, "modelweaponpart");
            const auto entry = trim(value);
            if (entry.empty() || entry.find_first_of(";\r\n") != entry.npos) return "rejected";
            if ((";" + parts + ";").find(";" + std::string(entry) + ";") != std::string::npos) return nullptr;
            if (!parts.empty()) parts += ';';
            parts.append(entry);
            return items.setScriptProperty(id, parameter, parts) ? nullptr : "rejected";
        }
        if (eightELayout() && parameter.size() == 4 && std::equal(parameter.begin(), parameter.end(), "tags",
                [](unsigned char a, char b) { return std::tolower(a) == b; })) {
            while (!value.empty()) {
                const auto end = value.find(';');
                std::string tag(trim(value.substr(0, end)));
                if (!tag.empty()) {
                    std::transform(tag.begin(), tag.end(), tag.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (tag.find(':') == std::string::npos) tag.insert(0, "base:");
                    if (!items.addTag(itemId(l), tag)) return "rejected";
                }
                if (end == value.npos) break;
                value.remove_prefix(end + 1);
            }
            return nullptr;
        }
        if (eightELayout() && !items.acceptsScriptProperty(parameter))
            return items.setModDefault(itemId(l), parameter, trim(value)) ? nullptr : "outside";
        if ((!fiveAcLayout() && !eightELayout()) || !items.acceptsScriptProperty(parameter))
            return "outside";
        return items.setScriptProperty(std::string(itemId(l)), parameter, trim(value)) ? nullptr : "rejected";
    }

    static int readScriptNumberProperty(lua_State* l)
    {
        const char* key = lua_tostring(l, lua_upvalueindex(1));
        const auto text = host(l).items.scriptProperty(itemId(l), key ? key : "");
        double number = 0;
        if (!text.empty()) {
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
            if (parsed.ec != std::errc{} || !std::isfinite(number))
                number = 0;
        }
        lua_pushnumber(l, number);
        return 1;
    }

    static int writeScriptNumberProperty(lua_State* l)
    {
        const char* key = lua_tostring(l, lua_upvalueindex(1));
        const double value = luaL_checknumber(l, 2);
        char formatted[64];
        const auto text = std::to_chars(formatted, formatted + sizeof formatted, value, std::chars_format::general);
        if (!key || text.ec != std::errc{} ||
            !host(l).items.setScriptProperty(std::string(itemId(l)), key, {formatted, static_cast<size_t>(text.ptr - formatted)}))
            return luaL_error(l, "item cannot use this value");
        return 0;
    }

    static int setKeepOnDeplete(lua_State* l)
    {
        luaL_checkany(l, 2);
        const char* value = lua_toboolean(l, 2) ? "true" : "false";
        if (!host(l).items.setScriptProperty(std::string(itemId(l)), "keepondeplete", value))
            return luaL_error(l, "cannot set KeepOnDeplete");
        return 0;
    }

    static int isKeepOnDeplete(lua_State* l)
    {
        const auto flag = host(l).items.scriptProperty(itemId(l), "disappearonuse");
        lua_pushboolean(l, flag == "false");
        return 1;
    }

    static int pushScriptTextProperty(lua_State* l, std::string_view key)
    {
        const auto value = host(l).items.scriptProperty(itemId(l), key);
        if (value.empty())
            lua_pushnil(l);
        else
            lua_pushlstring(l, value.data(), value.size());
        return 1;
    }

    static int getStaticModel(lua_State* l) { return pushScriptTextProperty(l, "staticmodel"); }

    static int getAttachmentType(lua_State* l) { return pushScriptTextProperty(l, "attachmenttype"); }

    static int setBodyLocation(lua_State* l)
    {
        luaL_checkany(l, 2);
        size_t size = 0;
        const char* text = luaL_tolstring(l, 2, &size);
        if (!text || !host(l).items.setScriptProperty(std::string(itemId(l)), "bodylocation", {text, size}))
            return luaL_error(l, "cannot set item body location");
        return 0;
    }

    static int loadScriptItem(lua_State* l)
    {
        size_t length = 0;
        const int bodyIndex = lua_gettop(l) >= 3 ? 3 : 2;
        const char* source = luaL_checklstring(l, bodyIndex, &length);
        std::string_view body(source, length);
        const auto open = body.find('{');
        const auto close = body.rfind('}');
        if (open == std::string_view::npos || close == std::string_view::npos || close < open)
            return luaL_error(l, "item Load body is not a script block");
        body = trim(body.substr(open + 1, close - open - 1));
        while (!body.empty()) {
            const auto comma = body.find(',');
            const auto piece = trim(body.substr(0, comma));
            body = comma == std::string_view::npos ? std::string_view{} : trim(body.substr(comma + 1));
            if (piece.empty())
                continue;
            const auto equals = piece.find('=');
            if (equals == std::string_view::npos)
                return luaL_error(l, "expected item parameter in Name = Value form");
            const auto parameter = trim(piece.substr(0, equals));
            const auto value = trim(piece.substr(equals + 1));
            const auto matches = [parameter](std::string_view key) {
                return parameter.size() == key.size() && std::equal(parameter.begin(), parameter.end(), key.begin(),
                    [](unsigned char a, char b) { return std::tolower(a) == b; });
            };
            if (matches("weight")) {
                double number = 0;
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite(number) ||
                    !host(l).items.set(std::string(itemId(l)), std::max(0.0, number)))
                    return luaL_error(l, "unknown item or invalid weight");
                continue;
            }
            lua_pushlstring(l, value.data(), value.size());
            const bool native = setNativeItemField(l, parameter, lua_gettop(l));
            lua_pop(l, 1);
            if (native)
                continue;
            if (const char* stored = storeScriptParameter(l, parameter, value)) {
                if (std::string_view(stored) == "rejected")
                    return luaL_error(l, "item cannot use this %s value", std::string(parameter).c_str());
                // Non-fatal: accept valid vanilla B42 item parameters that the fork doesn't map yet
                // instead of aborting the mod's init script.
                static std::unordered_set<std::string> notedOutside;
                const std::string keyName(parameter);
                if (notedOutside.insert(keyName).second) {
                    const std::string tag = "Item:Load(" + keyName + ")";
                    noteLoad("api-fallback", tag.c_str(), true, "ignored");
                }
            }
        }
        return 0;
    }

    static int doParam(lua_State* l)
    {
        std::string_view parameter = trim(luaL_checkstring(l, 2));
        int valueIndex = 3;
        if (lua_gettop(l) < 3) {
            const auto equals = parameter.find('=');
            if (parameter.empty())
                return 0;
            if (equals == std::string_view::npos)
                return luaL_error(l, "expected item parameter in Name = Value form");
            const auto value = trim(parameter.substr(equals + 1));
            lua_pushlstring(l, value.data(), value.size());
            parameter = trim(parameter.substr(0, equals));
        }
        const auto matches = [parameter](std::string_view key) {
            return parameter.size() == key.size() && std::equal(parameter.begin(), parameter.end(), key.begin(),
                [](unsigned char a, char b) { return std::tolower(a) == b; });
        };
        if (matches("weight")) {
            const double value = luaL_checknumber(l, valueIndex);
            return updateWeight(l, std::isfinite(value) ? std::max(0.0, value) : value);
        }
        if (matches("displaycategory")) {
            size_t size = 0;
            const char* value = luaL_checklstring(l, valueIndex, &size);
            const auto id = checkScriptItemName(l, 1);
            try {
                if (host(l).items.setDisplayCategory(id, trim({value, size})))
                    return 0;
            }
            catch (const std::exception&) { }
            return luaL_error(l, "cannot set item DisplayCategory");
        }
        if (setNativeItemField(l, parameter, valueIndex))
            return 0;
        size_t valueSize = 0;
        const char* valueText = luaL_checklstring(l, valueIndex, &valueSize);
        if (const char* stored = storeScriptParameter(l, parameter, {valueText, valueSize})) {
            if (std::string_view(stored) != "rejected") {
                static std::unordered_set<std::string> notedOutside;
                const std::string keyName(parameter);
                if (notedOutside.insert(keyName).second) {
                    const std::string tag = "Item:DoParam(" + keyName + ")";
                    noteLoad("api-fallback", tag.c_str(), true, "ignored");
                }
                return 0;
            }
            return luaL_error(l, "item cannot use this %s value", std::string(parameter).c_str());
        }
        return 0;
    }

    static int addEvent(lua_State* l)
    {
        // Stock calls some initializers immediately and passes the result to Add.
        if (!lua_isfunction(l, 1))
            return 0;
        auto& bridge = host(l);
        if (bridge.closing)
            return 0;
        try {
            const auto event = bridge.events.find(lua_tostring(l, lua_upvalueindex(1)));
            if (event == bridge.events.end())
                return luaL_error(l, "Lua event is no longer registered");
            bridge.editCallbacks(*event, false).push_back(std::make_shared<Callback>(bridge, l, event->first));
            return 0;
        }
        catch (const std::exception&) { }
        return luaL_error(l, "cannot register Lua event callback");
    }

    static int removeEvent(lua_State* l)
    {
        luaL_checktype(l, 1, LUA_TFUNCTION);
        auto& bridge = host(l);
        const auto event = bridge.events.find(lua_tostring(l, lua_upvalueindex(1)));
        if (event == bridge.events.end())
            return 0;
        const auto& callbacks = *event->second;
        const auto match = std::find_if(callbacks.begin(), callbacks.end(), [l](const auto& callback) {
            lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
            const bool equal = lua_rawequal(l, 1, -1);
            lua_pop(l, 1);
            return equal;
        });
        if (match != callbacks.end()) {
            const auto index = match - callbacks.begin();
            auto& edited = bridge.editCallbacks(*event, true);
            edited.erase(edited.begin() + index);
        }
        return 0;
    }

    void createEvent(lua_State* l, const char* name, bool scriptCreated = false)
    {
        const auto [position, inserted] = events.try_emplace(name);
        if (inserted) {
            position->second = std::make_shared<Listeners>();
            // LuaEventManager.AddEvent and Events[name] both create events.
            if (scriptCreated)
                previousCallbacks.try_emplace(position->first, std::nullopt);
        }
        lua_rawgeti(l, LUA_REGISTRYINDEX, eventsRef);
        if (inserted) {
            lua_newtable(l);
            for (const auto& method : {luaL_Reg{"Add", addEvent}, luaL_Reg{"Remove", removeEvent}}) {
                lua_pushstring(l, name);
                lua_pushcclosure(l, method.func, 1);
                lua_setfield(l, -2, method.name);
            }
            lua_pushstring(l, name);
            lua_pushvalue(l, -2);
            lua_rawset(l, -4);
        } else {
            lua_pushstring(l, name);
            lua_rawget(l, -2);
        }
        lua_remove(l, -2);
    }

    static int addEventType(lua_State* l)
    {
        const char* name = luaL_checkstring(l, 1);
        if (!name[0])
            return luaL_argerror(l, 1, "expected an event name");
        auto& bridge = host(l);
        if (bridge.closing)
            return 0;
        try {
            bridge.createEvent(l, name, true);
            return 1;
        }
        catch (const std::exception&) { }
        return luaL_error(l, "cannot declare Lua event");
    }

    bool hasCallback(std::string_view name, const std::shared_ptr<Callback>& callback) const
    {
        const auto event = events.find(name);
        return event != events.end() &&
            std::find(event->second->begin(), event->second->end(), callback) != event->second->end();
    }

    static void ensureMainScreenInstance(lua_State* l)
    {
        lua_getglobal(l, "MainScreen");
        if (lua_istable(l, -1)) {
            lua_getfield(l, -1, "instance");
            if (!lua_istable(l, -1)) {
                lua_pop(l, 1);
                lua_newtable(l);
                lua_pushboolean(l, 1);
                lua_setfield(l, -2, "inGame");
                lua_pushcfunction(l, [](lua_State* current) -> int {
                    lua_pushboolean(current, host(current).stockUiScene == UiScene::MainMenu ||
                        host(current).stockUiScene == UiScene::Pause);
                    return 1;
                });
                lua_pushvalue(l, -1);
                lua_setfield(l, -3, "isVisible");
                lua_setfield(l, -2, "getIsVisible");
                lua_setfield(l, -2, "instance");
            } else {
                lua_pop(l, 1);
            }
        }
        lua_pop(l, 1);
    }

    static int triggerEvent(lua_State* l)
    {
        const int arguments = lua_gettop(l) - 1;
        const char* name = luaL_checkstring(l, 1);
        auto& bridge = host(l);
        if (bridge.closing)
            return 0;
        if (!lua_checkstack(l, arguments + 1))
            return luaL_error(l, "Lua event has too many arguments");
        try {
            if (!eightELayout() || !nativeUiHooksAvailable())
                ensureMainScreenInstance(l);
            auto event = bridge.events.find(name);
            if (event == bridge.events.end()) {
                addEventType(l);
                lua_pop(l, 1);
                return 0;
            }
            const auto registered = event->second;
            const auto revision = bridge.callbacksRevision;
            for (const auto& callback : *registered) {
                if (revision != bridge.callbacksRevision && !bridge.hasCallback(name, callback))
                    continue;
                const LuaCallbackTimingScope timing(name, callback->source, callback->line);
                lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
                for (int i = 0; i < arguments; ++i)
                    lua_pushvalue(l, i + 2);
                if (lua_pcall(l, arguments, 0, 0) != LUA_OK) {
                    const char* reason = lua_tostring(l, -1);
                    if (reason && callback->status.firstFailure(reason))
                        log(callback->label.c_str(), reason);
                    lua_pop(l, 1);
                }
            }
            return 0;
        }
        catch (const std::exception&) { }
        return luaL_error(l, "cannot dispatch Lua event");
    }

    static int stringContains(lua_State* l)
    {
        size_t hayLength = 0;
        size_t needleLength = 0;
        const char* haystack = luaL_checklstring(l, 1, &hayLength);
        const char* needle = luaL_checklstring(l, 2, &needleLength);
        const bool found = std::string_view(haystack, hayLength).find(std::string_view(needle, needleLength)) !=
            std::string_view::npos;
        lua_pushboolean(l, found);
        return 1;
    }

    void installScriptHelpers(lua_State* l)
    {
        // Stock Kahlua exposes date functions without host process or file APIs.
        luaopen_os(l);
        lua_createtable(l, 0, 3);
        for (const char* name : {"date", "difftime", "time"}) {
            lua_getfield(l, -2, name);
            lua_setfield(l, -2, name);
        }
        lua_setglobal(l, "os");
        lua_pop(l, 1);
        static constexpr char tableHelpers[] = R"lua(
local function clone(source, target, active)
  if source == nil then return target end
  active[source] = target
  for key, value in next, source do
    if type(value) == "table" then value = active[value] or clone(value, {}, active) end
    rawset(target, key, value)
  end
  active[source] = nil
  return target
end
function copyTable(target, ...)
  local source = ...
  if select("#", ...) == 0 then source, target = target, nil end
  if target == nil then target = {} end
  for key in next, target do rawset(target, key, nil) end
  return clone(source, target, {})
end
)lua";
        if (luaL_loadbufferx(l, tableHelpers, sizeof(tableHelpers) - 1, "@stock-table-helpers", "t") != LUA_OK ||
            lua_pcall(l, 0, 0, 0) != LUA_OK) {
            log("Stock table helpers unavailable", lua_tostring(l, -1));
            lua_pop(l, 1);
        }
        lua_getglobal(l, "string");
        lua_pushcfunction(l, stringContains);
        lua_setfield(l, -2, "contains");
        lua_pop(l, 1);
        exposeLuaTextFiles(l, luaCacheRoot, userLuaRoot);
        exposeGamepad(l);
    }

    static void ensureHotbarTable(lua_State* l)
    {
        lua_getglobal(l, "ISHotbarAttachDefinition");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            lua_setglobal(l, "ISHotbarAttachDefinition");
        }
    }

    static int hotbarAddSlot(lua_State* l)
    {
        const char* type = luaL_checkstring(l, 1);
        const char* name = luaL_optstring(l, 2, type);
        const char* animset = luaL_optstring(l, 3, "back");
        luaL_checktype(l, 4, LUA_TTABLE);
        ensureHotbarTable(l);
        lua_newtable(l);
        lua_pushstring(l, type);
        lua_setfield(l, -2, "type");
        lua_pushstring(l, name);
        lua_setfield(l, -2, "name");
        lua_pushstring(l, animset);
        lua_setfield(l, -2, "animset");
        lua_pushvalue(l, 4);
        lua_setfield(l, -2, "attachments");
        lua_rawseti(l, -2, static_cast<lua_Integer>(lua_rawlen(l, -2) + 1));
        lua_pop(l, 1);
        host(l).captureHotbar();
        return 0;
    }

    static int hotbarAddReplacement(lua_State* l)
    {
        const char* type = luaL_checkstring(l, 1);
        luaL_checktype(l, 2, LUA_TTABLE);
        ensureHotbarTable(l);
        lua_getfield(l, -1, "replacements");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            lua_setfield(l, -3, "replacements");
        }
        lua_newtable(l);
        lua_pushstring(l, type);
        lua_setfield(l, -2, "type");
        lua_pushvalue(l, 2);
        lua_setfield(l, -2, "replacement");
        lua_rawseti(l, -2, static_cast<lua_Integer>(lua_rawlen(l, -2) + 1));
        lua_pop(l, 2);
        host(l).captureHotbar();
        return 0;
    }

    static int hotbarAddLocation(lua_State* l)
    {
        const char* name = luaL_checkstring(l, 1);
        const char* id = luaL_checkstring(l, 2);
        lua_getfield(l, LUA_REGISTRYINDEX, "pzre.hotbar.locations");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            lua_setfield(l, LUA_REGISTRYINDEX, "pzre.hotbar.locations");
        }
        lua_pushstring(l, id);
        lua_setfield(l, -2, name);
        lua_pop(l, 1);
        host(l).captureHotbar();
        return 0;
    }

    void installHotbarApi(lua_State* l)
    {
        lua_getglobal(l, "pzre");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushvalue(l, -1);
            lua_setglobal(l, "pzre");
        }
        lua_newtable(l);
        lua_pushcfunction(l, hotbarAddSlot);
        lua_setfield(l, -2, "addSlot");
        lua_pushcfunction(l, hotbarAddReplacement);
        lua_setfield(l, -2, "addReplacement");
        lua_pushcfunction(l, hotbarAddLocation);
        lua_setfield(l, -2, "addLocation");
        lua_setfield(l, -2, "hotbar");
        lua_pop(l, 1);
        lua_getglobal(l, "pzre");
        lua_newtable(l);
        lua_pushcfunction(l, forkDetect);
        lua_setfield(l, -2, "detect");
        lua_pushcfunction(l, forkStop);
        lua_setfield(l, -2, "stop");
        lua_setfield(l, -2, "fork");
        lua_pop(l, 1);
        lua_getglobal(l, "pzre");
        lua_pushcfunction(l, claimArea);
        lua_setfield(l, -2, "claim");
        lua_pop(l, 1);
    }

    static int forkDetect(lua_State* l)
    {
        lua_newtable(l);
        const char* names[] = {"hotbar", "context-menu"};
        for (const char* name : names) {
            lua_pushboolean(l, forkMethodDetected(name));
            lua_setfield(l, -2, name);
        }
        return 1;
    }

    static int forkStop(lua_State* l)
    {
        lua_pushboolean(l, forkMethodStop(luaL_checkstring(l, 1)));
        return 1;
    }

    static int claimArea(lua_State* l)
    {
        size_t areaLength = 0;
        size_t fileLength = 0;
        const char* area = luaL_checklstring(l, 1, &areaLength);
        const char* file = luaL_checklstring(l, 2, &fileLength);
        claimForkArea(std::string(area, areaLength), std::string(file, fileLength));
        return 0;
    }

    static int playerData(lua_State* l)
    {
        lua_getfield(l, LUA_REGISTRYINDEX, "pzre.playerData");
        if (lua_istable(l, -1))
            return 1;
        lua_pop(l, 1);
        lua_newtable(l);
        lua_pushvalue(l, -1);
        lua_setfield(l, LUA_REGISTRYINDEX, "pzre.playerData");
        return 1;
    }

    static int playerHotbar(lua_State* l)
    {
        lua_getfield(l, LUA_REGISTRYINDEX, "pzre.playerData");
        if (!lua_istable(l, -1)) {
            lua_pushnil(l);
            return 1;
        }
        lua_getfield(l, -1, "playerHotbar");
        lua_remove(l, -2);
        return 1;
    }

    void ensureStockHotbar()
    {
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        lua_getglobal(l, "pzre");
        lua_getfield(l, -1, "ensureStockHotbar");
        if (lua_isfunction(l, -1) && lua_pcall(l, 0, 0, 0) != LUA_OK)
            noteLoad("ui", "stock player hotbar", false, lua_tostring(l, -1));
        lua_settop(l, top);
    }

    void installUiSurface(lua_State* l)
    {
        lua_getglobal(l, "UIManager");
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            for (const auto* name : {"AddUI", "RemoveElement", "setPlayerInventory", "setPlayerInventoryTooltip"}) {
                lua_pushcfunction(l, [](lua_State*) -> int { return 0; });
                lua_setfield(l, -2, name);
            }
            lua_pushcfunction(l, [](lua_State* current) -> int { lua_pushnil(current); return 1; });
            lua_setfield(l, -2, "getSpeedControls");
            lua_setglobal(l, "UIManager");
        }
        else
            lua_pop(l, 1);
        static const std::string uiSurface = std::string(R"lua(
if getSoundManager == nil then
  -- Builds without the bridge's sound binding: UI sounds are silent and the volumes are only kept.
  local volumes = { music = 1, sound = 1, ambient = 1 }
  local function volume(name)
    return function() return volumes[name] end, function(_, value) volumes[name] = tonumber(value) or volumes[name] end
  end
  local manager = { playUISound = function() end, stopUISound = function() end,
    isPlayingUISound = function() return false end }
  manager.getMusicVolume, manager.setMusicVolume = volume("music")
  manager.getSoundVolume, manager.setSoundVolume = volume("sound")
  manager.getAmbientVolume, manager.setAmbientVolume = volume("ambient")
  function getSoundManager() return manager end
end
if isTable == nil then function isTable(object) return type(object) == "table" end end
if isFunction == nil then function isFunction(object) return type(object) == "function" end end
if isNil == nil then function isNil(object) return type(object) == "nil" end end
if ItemPicker == nil then
  ItemPicker = {
    updateOverlaySprite = function() end,
    fillContainer = function() end,
    doRollItem = function() end,
  }
end
if ItemBindingHandler == nil then
  ItemBindingHandler = { toggleLight = function() end }
end
if CCampfireSystem == nil then
  CCampfireSystem = {
    instance = {
      getLuaObjectOnSquare = function() return nil end,
      getLuaObjectAt = function() return nil end,
      isValidIsoObject = function() return false end,
    }
  }
end
if debugScenarios == nil then
  debugScenarios = {}
end
do
  local function makeColor(r, g, b, a)
    return {
      r = r, g = g, b = b, a = a or 1.0,
      getR = function() return r end,
      getG = function() return g end,
      getB = function() return b end,
      getA = function() return a or 1.0 end,
      getRedFloat = function() return r end,
      getGreenFloat = function() return g end,
      getBlueFloat = function() return b end,
      getAlphaFloat = function() return a or 1.0 end,
    }
  end
  local defaultXuiSkin = {
    color = function(_, name)
      if name == "C_ValidGreen" then return makeColor(0.2, 0.85, 0.3, 1.0) end
      if name == "C_UsedInputYellow" then return makeColor(0.9, 0.8, 0.2, 1.0) end
      if name == "C_InvalidRed" then return makeColor(0.9, 0.25, 0.25, 1.0) end
      return makeColor(1.0, 1.0, 1.0, 1.0)
    end,
    getName = function() return "default" end,
    getEntityUiStyle = function() return nil end,
    getComponentUiStyle = function() return nil end,
    getStyle = function() return nil end,
    getDefaultStyle = function() return nil end,
  }
  if XuiManager == nil then XuiManager = {} end
  XuiManager.GetDefaultSkin = function() return defaultXuiSkin end
  XuiManager.GetSkin = function() return defaultXuiSkin end
  local function patchCraftInventoryPanel()
    if type(ISCraftInventoryPanel) == "table" and type(ISCraftInventoryPanel.createChildren) == "function" and not ISCraftInventoryPanel._pzreSkinPatched then
      local orig = ISCraftInventoryPanel.createChildren
      ISCraftInventoryPanel.createChildren = function(self, ...)
        if self and self.xuiSkin == nil then
          self.xuiSkin = (XuiManager and XuiManager.GetDefaultSkin and XuiManager.GetDefaultSkin()) or defaultXuiSkin
        end
        return orig(self, ...)
      end
      ISCraftInventoryPanel._pzreSkinPatched = true
    end
  end
  if Events and Events.OnGameStart and Events.OnGameStart.Add then
    Events.OnGameStart.Add(patchCraftInventoryPanel)
  end
  patchCraftInventoryPanel()
end
if WorldMapSettings == nil then
  local _wms = {
    _d = {}, _b = {},
    getFileVersion = function() return 0 end,
    getDouble = function(self, k, def) local v = self._d[k]; if v == nil then return def or 0.0 end return v end,
    setDouble = function(self, k, v) self._d[k] = v end,
    getBoolean = function(self, k, def) local v = self._b[k]; if v == nil then return def or false end return v end,
    setBoolean = function(self, k, v) self._b[k] = v end,
    getOptionCount = function() return 0 end,
    getOptionByIndex = function() return nil end,
    getOptionByName = function() return nil end,
    save = function() end,
    load = function() end,
  }
  WorldMapSettings = { getInstance = function() return _wms end }
end
if MapUtils == nil then
  local _noop = function() end
  MapUtils = setmetatable({
    initDefaultMapData = _noop,
    initDefaultStreetData = _noop,
    initDirectoryMapData = _noop,
    initDefaultStyleV1 = _noop,
    initDefaultStyleV2 = _noop,
    initDefaultStyleV3 = _noop,
    initDefaultTextLayersV3 = _noop,
    overlayPaper = _noop,
    renderDarkModeOverlay = _noop,
    revealKnownArea = function(mapUI)
      local api = mapUI and mapUI.javaObject and mapUI.javaObject.getAPIv1 and mapUI.javaObject:getAPIv1()
      if not api or not WorldMapVisited then return end
      WorldMapVisited.getInstance():setKnownInSquares(api:getMinXInSquares(), api:getMinYInSquares(), api:getMaxXInSquares(), api:getMaxYInSquares())
    end,
  }, { __index = function() return _noop end })
end
  if MapSpawnSelect == nil then
  local _noop = function() end
  MapSpawnSelect = setmetatable({
    instance = setmetatable({
      fillList = _noop,
      useDefaultSpawnRegion = _noop,
      hasChoices = function() return false end,
      getSpawnRegions = function() return {} end,
      getFixedSpawnRegion = function() return nil end,
    }, { __index = function() return _noop end }),
  }, { __index = function() return _noop end })
end
)lua" R"lua(
do
  local function makeRecipeData(recipe)
    local d = { _recipe = recipe, _inputs = ArrayList.new(), _outputs = ArrayList.new() }
    function d:getRecipe() return self._recipe end
    function d:setRecipe(r) self._recipe = r end
    function d:getAllInputItems() return self._inputs end
    function d:getAllConsumedItems() return self._inputs end
    function d:getAllKeepInputItems() return ArrayList.new() end
    function d:getAllCreatedItems() return self._outputs end
    function d:canPerform() return self._recipe ~= nil end
    function d:isCanPerform() return self._recipe ~= nil end
    function d:perform() return true end
    return d
  end
  local function makeRecipeCollection(list)
    local nodes = ArrayList.new()
    if list and type(list.size) == "function" then
      for i = 0, list:size() - 1 do
        local r = list:get(i)
        if r then
          local node = {
            _recipe = r,
            getRecipe = function(self) return self._recipe end,
            getChildren = function() return ArrayList.new() end,
            getTitle = function(self) return (self._recipe.getTranslationName and self._recipe:getTranslationName()) or (self._recipe.getName and self._recipe:getName()) or "" end,
            getType = function() return nil end,
            getExpandedState = function() return 0 end,
            setExpandedState = function() end,
          }
          nodes:add(node)
        end
      end
    end
    return {
      getNodes = function() return nodes end,
      getAllRecipes = function() return list or ArrayList.new() end,
      isEmpty = function() return nodes:size() == 0 end,
    }
  end
  local function makeCraftLogic(player, craftBench, isoObject)
    local allRecipes = (ScriptManager and ScriptManager.instance and ScriptManager.instance.getAllCraftRecipes and ScriptManager.instance:getAllCraftRecipes()) or ArrayList.new()
    local logic = {
      _player = player,
      _craftBench = craftBench,
      _isoObject = isoObject,
      _containers = ArrayList.new(),
      _recipes = allRecipes,
      _recipe = nil,
      _recipeData = makeRecipeData(nil),
      _sortMode = "RecipeName",
      _style = "list",
      _listeners = {},
      _showAll = false,
      _filter = "",
      _category = nil,
    }
    function logic:getPlayer() return self._player end
    function logic:getCraftBench() return self._craftBench end
    function logic:getIsoObject() return self._isoObject end
    function logic:setContainers(c) self._containers = c or ArrayList.new() end
    function logic:getContainers() return self._containers end
    function logic:setRecipes(r) self._recipes = r or ArrayList.new() end
    function logic:getRecipes() return self._recipes end
    function logic:getAllRecipes() return self._recipes end
    function logic:setRecipe(r) self._recipe = r; self._recipeData = makeRecipeData(r) end
    function logic:getRecipe() return self._recipe end
    function logic:getRecipeData() return self._recipeData end
    function logic:setRecipeFromContextClick(r, item) self:setRecipe(r); if item and self._recipeData and self._recipeData._inputs then self._recipeData._inputs:add(item) end end
    function logic:getFilteredRecipeList() return makeRecipeCollection(self._recipes) end
    function logic:getCategoryList() return ArrayList.new() end
    function logic:filterRecipeList(filter, category) self._filter = filter or ""; self._category = category end
    function logic:sortRecipeList() end
    function logic:setRecipeSortMode(m) self._sortMode = m or "RecipeName" end
    function logic:getRecipeSortMode() return self._sortMode end
    function logic:setSelectedRecipeStyle(s) self._style = s or "list" end
    function logic:getSelectedRecipeStyle() return self._style end
    function logic:setShowManualSelectInputs() end
    function logic:isShowManualSelectInputs() return false end
    function logic:canPerformCurrentRecipe() return self._recipe ~= nil end
    function logic:cachedCanPerformCurrentRecipe() return self._recipe ~= nil end
    function logic:getPossibleCraftCount() return self._recipe and 1 or 0 end
    function logic:isCraftActionInProgress() return false end
    function logic:addEventListener(name, fn, target)
      self._listeners[name] = self._listeners[name] or {}
      table.insert(self._listeners[name], { fn = fn, target = target })
    end
    function logic:triggerEvent(name, ...)
      local list = self._listeners[name]
      if not list then return end
      for _, h in ipairs(list) do
        if type(h.fn) == "function" then
          if h.target ~= nil then pcall(h.fn, h.target, ...) else pcall(h.fn, ...) end
        end
      end
    end
    function logic:shouldShowAll() return self._showAll end
    function logic:setShowAll(v) self._showAll = not not v end
    function logic:isManualSelectInputs() return self._manualInputs == true end
    function logic:setManualSelectInputs(v) self._manualInputs = not not v end
    function logic:shouldShowManualSelectInputs() return self._showManualInputs == true end
    function logic:setShowManualSelectInputs(v) self._showManualInputs = not not v end
    function logic:setLastManualInputMode(v) self._manualInputs = not not v end
    function logic:setManualSelectInputScriptFilter(f) self._manualFilter = f end
    function logic:getManualSelectInputScriptFilter() return self._manualFilter end
    function logic:getManualSelectItemSlot() return nil end
    function logic:clearManualInputsFor() end
    function logic:updateManualInputAllowedItemTypes() end
    function logic:populateInputs() end
    function logic:autoPopulateInputs() end
    function logic:updateFloorContainer() end
    function logic:refresh() end
    function logic:setIsoObject(o) self._isoObject = o end
    function logic:getEntity() return self._isoObject end
    function logic:getEntityIcon() return nil end
    function logic:getCraftLogic() return self end
    function logic:getRecipeList() return self:getFilteredRecipeList() end
    function logic:getAllBuildableRecipes() return self._recipes end
    function logic:getLastSelectedRecipe() return self._recipe end
    function logic:checkValidRecipeSelected() return self._recipe ~= nil end
    function logic:getResultTexture()
      if self._recipe and self._recipe.getIconTexture then return self._recipe:getIconTexture() end
      return nil
    end
    function logic:getCachedRecipeInfo()
      return {
        isValid = function() return self._recipe ~= nil end,
        isCanPerform = function() return self._recipe ~= nil end,
        isCanPerformIgnoreInputs = function() return self._recipe ~= nil end,
        getRecipe = function() return self._recipe end,
      }
    end
    function logic:cachedCanStart() return self._recipe ~= nil end
    function logic:areAllInputItemsSatisfied() return self._recipe ~= nil end
    function logic:isInputSatisfied() return true end
    function logic:getInputCount() return 0 end
    function logic:getInputUses() return 0 end
    function logic:getInputItemNodes() return ArrayList.new() end
    function logic:getInputItemNodesForInput() return ArrayList.new() end
    function logic:getResourceItemNodes() return ArrayList.new() end
    function logic:getSatisfiedInputItems() return ArrayList.new() end
    function logic:getSatisfiedInputFluids() return ArrayList.new() end
    function logic:getInventoryItemsToTransfer() return ArrayList.new() end
    function logic:getItemsInProgress() return ArrayList.new() end
    function logic:getOutputItems() return ArrayList.new() end
    function logic:getStatusIconsForItemInProgress() return ArrayList.new() end
    function logic:getResidualFluidFromInput() return nil end
    function logic:getVariableInputRatio() return 1.0 end
    function logic:getSelectedBuildObject() return nil end
    function logic:getWallCoveringParams() return nil end
    function logic:getUsingRecipeAtHandItem() return nil end
    function logic:isUsingRecipeAtHandBenefit() return false end
    function logic:hasRequiredWorkstation() return true end
    function logic:isCharacterInRangeOfWorkbench() return true end
    function logic:findCraftSurface() return nil end
    function logic:getCraftActionTable() return nil end
    function logic:startCraftAction() end
    function logic:stopCraftAction() end
    function logic:offerInputItem() return false end
    function logic:removeInputItem() return false end
    function logic:onResourceSlotContentsChanged() end
    function logic:doPreviewSlotTooltip() end
    function logic:doProgressSlotTooltip() end
    function logic:getCraftTestData() return self._recipeData end
    function logic:getMulticraftConsumedItems() return ArrayList.new() end
    function logic:getMulticraftConsumedResources() return ArrayList.new() end
    function logic:getAllPutBackInputItems() return ArrayList.new() end
    return logic
  end
  if CDDA == nil then CDDA = {} end
  if isForceDropHeavyItem == nil then
    function isForceDropHeavyItem(item)
      if not item then return false end
      if item.isHeavyItem and item:isHeavyItem() then return true end
      return false
    end
  end
  if CraftRecipeListNodeType == nil then
    CraftRecipeListNodeType = {
      GROUP = "GROUP",
      RECIPE = "RECIPE",
      HEADER = "HEADER",
      Expanded = "GROUP",
    }
  end
  if HandcraftLogic == nil then
    HandcraftLogic = { new = function(player, craftBench, isoObject) return makeCraftLogic(player, craftBench, isoObject) end }
  end
  if BuildLogic == nil then
    BuildLogic = { new = function(player, craftBench, isoObject) return makeCraftLogic(player, craftBench, isoObject) end }
  end
  local function patchEntityWindows()
    if type(ISEntityUI) == "table" and not ISEntityUI._pzreWindowSizePatched then
      for _, fnName in ipairs({"OpenHandcraftWindow", "OpenBuildWindow"}) do
        local orig = ISEntityUI[fnName]
        if type(orig) == "function" then
          ISEntityUI[fnName] = function(...)
            local res = orig(...)
            local core = getCore and getCore()
            local sw = core and core:getScreenWidth() or 1280
            local sh = core and core:getScreenHeight() or 720
            local targetW = math.min(960, math.max(640, sw - 80))
            local targetH = math.min(640, math.max(460, sh - 100))
            if type(ISEntityUI.players) == "table" then
              for _, pdata in pairs(ISEntityUI.players) do
                if type(pdata) == "table" and type(pdata.windows) == "table" then
                  for _, win in pairs(pdata.windows) do
                    local inst = win and win.instance
                    if inst and type(inst.getWidth) == "function" and (inst:getWidth() < 200 or inst:getHeight() < 150) then
                      if inst.setWidth then inst:setWidth(targetW) end
                      if inst.setHeight then inst:setHeight(targetH) end
                      if inst.setX then inst:setX(math.floor((sw - targetW) / 2)) end
                      if inst.setY then inst:setY(math.floor((sh - targetH) / 2)) end
                      if inst.calculateLayout then pcall(inst.calculateLayout, inst, targetW, targetH) end
                      if inst.setVisible then inst:setVisible(true) end
                      if inst.bringToTop then inst:bringToTop() end
                    end
                  end
                end
              end
            end
            return res
          end
        end
      end
      ISEntityUI._pzreWindowSizePatched = true
    end
  end
  if Events and Events.OnGameStart and Events.OnGameStart.Add then
    Events.OnGameStart.Add(patchEntityWindows)
  end
  patchEntityWindows()
end
if isBoolean == nil then function isBoolean(object) return type(object) == "boolean" end end
if isNumber == nil then function isNumber(object) return type(object) == "number" end end
if isString == nil then function isString(object) return type(object) == "string" end end
UITransition = UITransition or {}
function UITransition.new()
  local fade = { duration = 100, elapsed = 0, value = 0, fadeOut = false, ignoreTime = false }
  function fade:init(duration, fadeOut)
    self.duration = math.max(1, duration)
    local fraction = self.value >= 1 and 0 or (self.fadeOut == fadeOut and self.value or 1 - self.value)
    self.elapsed, self.fadeOut = self.duration * fraction, fadeOut
  end
  function fade:setFadeIn(enabled)
    if enabled == self.fadeOut then self:init(enabled and 100 or 200, not enabled) end
  end
  function fade:getFadeIn() return not self.fadeOut end
  function fade:reset() self.elapsed = 0 end
  function fade:getElapsed() return self.elapsed end
  function fade:setElapsed(elapsed) self.elapsed = elapsed end
  function fade:setIgnoreUpdateTime(enabled) self.ignoreTime = not not enabled end
  function fade:update()
    local now = getTimestampMs()
    local elapsed = self.updatedAt and math.max(0, now - self.updatedAt) or 0
    if not self.ignoreTime and elapsed > self.duration then self.elapsed = self.duration end
    local frame = UIManager.getMillisSinceLastRender and UIManager.getMillisSinceLastRender() or elapsed
    self.updatedAt = now
    self.value = self.elapsed / self.duration
    self.elapsed = math.min(self.duration, self.elapsed + frame)
  end
  function fade:fraction() return self.fadeOut and 1 - self.value or self.value end
  return fade
end
local function bridgeHook()
  local listeners = {}
  local hook = {}
  function hook:Add(fn)
    if type(fn) == "function" then listeners[#listeners + 1] = fn end
  end
  function hook:Remove(fn)
    for index = #listeners, 1, -1 do
      if listeners[index] == fn then table.remove(listeners, index) end
    end
  end
  function hook:fire(...)
    for index = 1, #listeners do listeners[index](...) end
  end
  return hook
end
)lua" R"lua(
-- Builds without the bridge's animal layer have no animals and so no animal designation zones. Stock
-- ISPlayerDataObject:new lists them while building the player's UI (ISDesignationZonePanel:populateList);
-- without this the whole player UI (inventory, hotbar, radial menu) is left unregistered.
if DesignationZoneAnimal == nil then
  local function none() return ArrayList.new() end
  DesignationZoneAnimal = {
    ZONE_TYPE = "AnimalZone",
    getAllZones = none,
    getAllDZones = none,
    getZone = function() return nil end,
    getZoneByName = function() return nil end,
    removeZone = function() end,
    removeItemFromGround = function() end,
    addNewRoof = function() end,
  }
end
)lua" R"lua(
-- Stock Java statics with no fork counterpart yet, each defined only when missing and behaving as stock
-- does in a single-player game where the feature is idle.
if isIngameState == nil then
  function isIngameState() return getSpecificPlayer ~= nil and getSpecificPlayer(0) ~= nil end
end
if isDemo == nil then function isDemo() return false end end
if getGameSpeed == nil then function getGameSpeed() return 1 end end
if Capability == nil then
  -- A Java enum mods pass around as an opaque value: each constant is its own name.
  Capability = setmetatable({}, { __index = function(enum, key)
    if type(key) ~= "string" then return nil end
    rawset(enum, key, key)
    return key
  end })
end
if ItemPickerJava == nil then
  -- Stock reparses the Lua distributions here; the bridge reads them as each Lua file finishes.
  ItemPickerJava = { Parse = function() end }
end
if getSearchMode == nil then
  -- Foraging's screen overlay. The fork draws no search-mode effect, so its targets are only kept.
  local function parameter()
    return { a = 0, b = 0, setTargets = function(self, a, b) self.a, self.b = a, b end,
      getTargets = function(self) return self.a, self.b end }
  end
  local modes, enabled, override = {}, {}, {}
  local searchMode = {}
  function searchMode:getSearchModeForPlayer(player)
    local key = type(player) == "number" and player or (player and player.getPlayerNum and player:getPlayerNum()) or 0
    if not modes[key] then
      local mode = { blur = parameter(), darkness = parameter(), desat = parameter(), gradient = parameter(),
        radius = parameter() }
      function mode:getBlur() return self.blur end
      function mode:getDarkness() return self.darkness end
      function mode:getDesat() return self.desat end
      function mode:getGradientWidth() return self.gradient end
      function mode:getRadius() return self.radius end
      modes[key] = mode
    end
    return modes[key]
  end
  function searchMode:isEnabled(index) return enabled[index or 0] == true end
  function searchMode:setEnabled(index, value) enabled[index or 0] = value == true end
  function searchMode:isOverride(index) return override[index or 0] == true end
  function searchMode:setOverride(index, value) override[index or 0] = value == true end
  function getSearchMode() return searchMode end
end
if IsoCamera ~= nil and IsoCamera.getOffX == nil then
  -- Approximation: the fork's camera follows the player, centred in the player's screen at zoom 1.
  local function offset(index, vertical)
    local player = getSpecificPlayer(index or 0)
    if not player then return 0 end
    local x, y, z = player:getX(), player:getY(), player:getZ()
    if vertical then return (x + y) * 16 - z * 96 - IsoCamera.getScreenHeight(index or 0) / 2 end
    return (x - y) * 32 - IsoCamera.getScreenWidth(index or 0) / 2
  end
  function IsoCamera.getOffX(index) return offset(index, false) end
  function IsoCamera.getOffY(index) return offset(index, true) end
end
if Hook == nil then
  Hook = setmetatable({}, { __index = function(table, name)
    local created = bridgeHook()
    rawset(table, name, created)
    return created
  end })
end
local nativeModelPreview, stockWidgets, replaceNativeUi, textureUsesLinearSampling, setTextInputActive, movableHotbar, classicVanillaUi = ...
pzre = pzre or {}
pzre.drawList = pzre.drawList or {}
local function numberOrZero(value) return tonumber(value) or 0 end
local function textureName(value)
  if type(value) ~= "userdata" or type(value.getName) ~= "function" then return nil end
  local ok, name = pcall(value.getName, value)
  if ok and type(name) == "string" then return name end
end
local function appendDraw(command)
  command.clip = pzre.drawClip
  local list = pzre.drawList
  list[#list + 1] = command
end
local function recordDraw(key, ...)
  local list = pzre.drawList
  if type(list) ~= "table" or #list >= 2000 then return end
  local originX = tonumber(pzre.drawOriginX) or 0
  local originY = tonumber(pzre.drawOriginY) or 0
  local n, tex, add = numberOrZero, textureName, appendDraw
  if key == "DrawLine" then
    local x, y, endX, endY, r, g, b, a = ...
    add({k = "line", x = n(x) + originX, y = n(y) + originY, w = n(endX) - n(x), h = n(endY) - n(y),
      r = n(r), g = n(g), b = n(b), a = n(a)})
    return
  end
  if key == "DrawTextureScaledColor" or key == "DrawTextureScaled" or key == "DrawTextureScaledAspect"
      or key == "DrawTextureScaledAspect2" or key == "DrawTextureScaledAspect3" or key == "DrawTextureTiled" then
    local texture, x, y, w, h, p, q, s, t = ...
    local path = tex(texture)
    local tiled = key == "DrawTextureTiled"
    if tiled and not path then return end
    local red, green, blue, alpha = 1, 1, 1, n(p)
    if key ~= "DrawTextureScaled" then red, green, blue, alpha = n(p), n(q), n(s), n(t) end
    local command = { k = path and "tex" or "rect", path = path, texture = path and texture, tiled = tiled,
      x = n(x) + originX, y = n(y) + originY, w = n(w), h = n(h), r = red, g = green, b = blue, a = alpha }
    command.linearSampling = path and not tiled and textureUsesLinearSampling(texture, command.w, command.h)
    add(command)
    return
  end
  if key == "DrawText" or key == "DrawTextCentre" or key == "DrawTextRight" then
    local font, str, x, y, p, q, s, t, u = ...
    if type(str) ~= "string" then return end
    local red, green, blue, alpha = n(p), n(q), n(s), n(t)
    if type(u) == "number" then red, green, blue, alpha = n(q), n(s), n(t), n(u) end
    local align = "left"
    if key == "DrawTextCentre" then align = "centre"
    elseif key == "DrawTextRight" then align = "right" end
    x, y = n(x) + originX, n(y) + originY
    if not str:find("\n", 1, true) then
      add({ k = "text", text = str, x = x, y = y, r = red, g = green, b = blue, a = alpha, align = align })
      return
    end
    local height = getTextManager():getFontHeight(font or UIFont.Small)
    for text in (str .. "\n"):gmatch("(.-)\r?\n") do
      if text ~= "" then
        add({ k = "text", text = text, x = x, y = y, r = red, g = green, b = blue, a = alpha, align = align })
      end
      if #list >= 2000 then break end
      y = y + height
    end
  end
end
function pzre.useForkHotbar()
  local data = getPlayerData(0)
  if type(data) ~= "table" or not ISHotbar or not getSpecificPlayer then return nil end
  if type(data.playerHotbar) == "table" and type(data.playerHotbar.render) == "function" then
    return data.playerHotbar
  end
  local player = getSpecificPlayer(0)
  if not player then return nil end
  local ok, created = pcall(function() return ISHotbar:new(player) end)
  if not ok or type(created) ~= "table" then
    created = {
      availableSlot = {}, attachedItems = {}, chr = player, character = player, playerNum = 0,
      background = false, backgroundColor = { r = 0, g = 0, b = 0, a = 0 },
      borderColor = { r = 0, g = 0, b = 0, a = 0 }
    }
    setmetatable(created, { __index = ISHotbar })
    if ISHotbar.getSlotDef then
      local def = ISHotbar.getSlotDef(created, "Back")
      if type(def) == "table" then
        created.availableSlot[1] = { slotType = def.type, name = def.name, def = def }
      end
    end
    if type(created.instantiate) == "function" then pcall(created.instantiate, created) end
  end
  if type(created.addToUIManager) == "function" then pcall(created.addToUIManager, created) end
  data.playerHotbar = created
  return created
end
local function installHotbarGrip(hotbar)
  if hotbar.pzreGrip or not ISPanel then return end
  local grip = ISPanel:new(0, -12, 72, 12)
  grip.background = true
  grip.backgroundColor = {r = 0.10, g = 0.08, b = 0.16, a = 0.92}
  grip.borderColor = {r = 0.55, g = 0.45, b = 0.70, a = 0.82}
  grip:initialise()
  local data = hotbar.chr:getModData()
  local function place(x, y)
    local core = getCore()
    local height = core:getScreenHeight()
    local maxX = math.max(0, core:getScreenWidth() - hotbar:getWidth())
    local maxY = math.max(12, height - hotbar:getHeight())
    local anchor = type(data.PzreHotbarAnchor) == "table" and data.PzreHotbarAnchor or nil
    x = math.floor(math.max(0, math.min(maxX, x or (anchor and tonumber(anchor.x)) or maxX / 2)))
    y = math.floor(math.max(12, math.min(maxY, y or (anchor and tonumber(anchor.y)) or maxY - height * 0.13)))
    if hotbar:getX() ~= x then hotbar:setX(x) end
    if hotbar:getY() ~= y then hotbar:setY(y) end
    local width = math.max(12, math.min(72, hotbar:getWidth()))
    local gripX = math.floor(math.max(0, (hotbar:getWidth() - width) / 2))
    if grip:getWidth() ~= width then grip:setWidth(width) end
    if grip:getX() ~= gripX then grip:setX(gripX) end
    return x, y
  end
  function grip:onMouseDown()
    self.dragging = true
    self:setCapture(true)
    return true
  end
  function grip:onMouseMove(dx, dy)
    if not self.dragging then return false end
    local x, y = place(hotbar:getX() + dx, hotbar:getY() + dy)
    if type(data.PzreHotbarAnchor) ~= "table" then data.PzreHotbarAnchor = {} end
    data.PzreHotbarAnchor.x, data.PzreHotbarAnchor.y = x, y
    return true
  end
  grip.onMouseMoveOutside = grip.onMouseMove
  function grip:onMouseUp()
    self.dragging = false
    self:setCapture(false)
    return true
  end
  grip.onMouseUpOutside = grip.onMouseUp
  local resize = rawget(hotbar, "setSizeAndPosition")
  function hotbar:setSizeAndPosition(...)
    local configure = resize or ISHotbar.setSizeAndPosition
    if configure then configure(self, ...) end
    place()
  end
  local prerender = rawget(hotbar, "prerender")
  function hotbar:prerender(...)
    local draw = prerender or ISHotbar.prerender
    if draw then draw(self, ...) end
    place()
  end
  hotbar:addChild(grip)
  hotbar.pzreGrip = grip
  hotbar:setSizeAndPosition()
end
function pzre.ensureStockHotbar()
  local player = getSpecificPlayer(0)
  local data = getPlayerData(0)
  if not player or type(data) ~= "table" or not ISHotbar
      or getCore():isTutorial() or player:getJoypadBind() ~= -1 then return end
  if not data.playerHotbar then
    -- Inventory and loot extensions can fail before stock player data creates its hotbar.
    local hotbar = ISHotbar:new(player)
    hotbar:initialise()
    hotbar:addToUIManager()
    hotbar:setVisible(true)
    data.playerHotbar = hotbar
  end
  if replaceNativeUi and UIManager.setSceneReplacement then
    UIManager.setSceneReplacement(data.playerHotbar, true)
    if movableHotbar then installHotbarGrip(data.playerHotbar) end
    if classicVanillaUi then
      if data.playerInventory then UIManager.setSceneReplacement(data.playerInventory, true) end
      if data.lootInventory then UIManager.setSceneReplacement(data.lootInventory, true) end
      if data.equipped then UIManager.setSceneReplacement(data.equipped, true) end
      if data.characterInfo then UIManager.setSceneReplacement(data.characterInfo, true) end
      if ISClock and ISClock.instance then UIManager.setSceneReplacement(ISClock.instance, true) end
    end
  end
end
UIElement = UIElement or {}
function UIElement.new(widget)
  local java = {
    table = widget, x = 0, y = 0, width = 0, height = 0, visible = true
  }
  if type(widget) == "table" then
    java.x = tonumber(widget.x) or 0
    java.y = tonumber(widget.y) or 0
    java.width = tonumber(widget.width) or 0
    java.height = tonumber(widget.height) or 0
  end
  function java:setX(value) self.x = tonumber(value) or 0 end
  function java:setY(value) self.y = tonumber(value) or 0 end
  function java:setWidth(value) self.width = tonumber(value) or 0 end
  function java:setHeight(value) self.height = tonumber(value) or 0 end
  function java:getX() return tonumber(self.x) or 0 end
  function java:getY() return tonumber(self.y) or 0 end
  function java:getWidth() return tonumber(self.width) or 0 end
  function java:getHeight() return tonumber(self.height) or 0 end
  function java:getScrollWidth() return 0 end
  function java:getScrollHeight() return 0 end
  function java:getXScroll() return 0 end
  function java:getYScroll() return 0 end
  function java:setVisible(value) self.visible = value and true or false end
  function java:setTable(value) self.table = value end
  function java:isVisible() return self.visible and true or false end
  function java:isReallyVisible() return self:isVisible() end
  function java:isEnabled() return true end
  function java:AddChild() end
  function java:RemoveChild() end
  function java:ClearChildren() end
  java.lines = {}
  local fonts = {
    Small = true, Medium = true, Large = true, Massive = true, NewSmall = true,
    NewMedium = true, NewLarge = true, Code = true, MainMenu1 = true, MainMenu2 = true
  }
  return setmetatable(java, { __index = function(self, key)
    if type(key) ~= "string" then return nil end
    local method
    if key:sub(1, 4) == "Draw" then
      method = function(_, ...)
        recordDraw(key, ...)
        if stockWidgets then return end
        local chosen = nil
        for index = 1, select("#", ...) do
          local value = select(index, ...)
          if type(value) == "string" and value ~= "" and not fonts[value] then chosen = value end
        end
        if chosen then
          self.lines[#self.lines + 1] = chosen
          if #self.lines > 8 then table.remove(self.lines, 1) end
        end
      end
    elseif key:sub(1, 3) == "get" or key:sub(1, 2) == "is" then
      method = function() return 0 end
    else
      method = function() end
    end
    -- UI code calls these thousands of times a frame; build each element's method once, not per call.
    rawset(self, key, method)
    return method
  end })
end
)lua") + R"lua(
local modelPreviews = setmetatable({}, { __mode = "k" })
local function drawModel(model, x, y, w, h, clip)
  if not nativeModelPreview or not rawget(model, "previewId") or not rawget(model, "character")
      or model.animSetName ~= "player" then return end
  local width = math.floor(math.min(w, h * 0.5))
  local height = width * 2
  pzre.drawList[#pzre.drawList + 1] = {
    k = "model", model = model, x = x + math.floor((w - width) * 0.5),
    y = y + math.floor((h - height) * 0.5), w = width, h = height, clip = clip
  }
end
if nativeModelPreview then
  local nextPreviewId = 0
  UI3DModel = UI3DModel or {}
  IsoDirectionSet = IsoDirectionSet or {}
  IsoDirectionSet.rotate = IsoDirectionSet.rotate or function(direction, steps)
    return IsoDirections.fromIndex(direction:ordinal() + steps)
  end
  function UI3DModel.new(widget)
    local model = UIElement.new(widget)
    nextPreviewId = nextPreviewId + 1
    model.previewId = nextPreviewId
    model.animate = true
    model.animSetName = "player"
    model.direction = IsoDirections.S
    model.yaw = 0
    model.variables = {}
    function model:setCharacter(character) self.character = character end
    function model:getCharacter() return rawget(self, "character") end
    function model:setSurvivorDesc(desc)
      if desc and type(desc.getInstance) == "function" then self.character = desc:getInstance() end
    end
    function model:setAnimate(animate) self.animate = animate and true or false end
    function model:setAnimSetName(name) self.animSetName = name end
    function model:setState(state) self.state = state end
    function model:getState() return rawget(self, "state") or "idle" end
    function model:setDirection(direction)
      if type(direction) ~= "table" or type(direction.ordinal) ~= "function" then return end
      self.direction = direction
      self.yaw = (direction:ordinal() - IsoDirections.S:ordinal()) * math.pi / 4
    end
    function model:getDirection() return self.direction end
    function model:setVariable(name, value)
      if type(name) == "string" then self.variables[name:lower()] = value end
    end
    function model:getVariable(name) return self.variables[name:lower()] end
    function model:clearVariable(name) self.variables[name:lower()] = nil end
    function model:clearVariables() self.variables = {} end
    modelPreviews[model] = true
    return model
  end
end
UIManager = UIManager or {}
local liveUi = {}
function pzre.hasModelPreviews()
  if #liveUi == 0 then return false end
  for model in pairs(modelPreviews) do
    if model:isVisible() and rawget(model, "character") and model.animSetName == "player" then return true end
  end
  return false
end
function UIManager.AddUI(java)
  if type(java) ~= "table" then return end
  for index = 1, #liveUi do
    if liveUi[index] == java then return end
  end
  liveUi[#liveUi + 1] = java
end
function UIManager.RemoveElement(java)
  for index = #liveUi, 1, -1 do
    if liveUi[index] == java then table.remove(liveUi, index) end
  end
end
function pzre.prepareMods()
  if CSR_UtilityHud and type(CSR_UtilityHud.focus) == "function" then
    pcall(CSR_UtilityHud.focus, 0)
  end
end
function pzre.renderMods()
  pzre.drawList = {}
  pzre.hitUi = {}
  pzre.drawOriginX = 0
  pzre.drawOriginY = 0
  local painted = 0
  local function paint(widget, java, parentX, parentY)
    if painted >= 32 or type(widget) ~= "table" or type(java) ~= "table" or type(java.getX) ~= "function" then return end
    if type(java.isVisible) == "function" and not java:isVisible() then return end
    local function placed(field, getter)
      local value = tonumber(widget[field])
      if value ~= nil then return value end
      if type(java[getter]) == "function" then return tonumber(java[getter](java)) or 0 end
      return 0
    end
    local x = parentX + placed("x", "getX")
    local y = parentY + placed("y", "getY")
    local w = placed("width", "getWidth")
    local h = placed("height", "getHeight")
    if w >= 8 and h >= 8 and w <= 900 and h <= 700 then
      painted = painted + 1
      local mark = #pzre.drawList
      local previousX, previousY = pzre.drawOriginX, pzre.drawOriginY
      pzre.drawOriginX, pzre.drawOriginY = x, y
      if type(widget.prerender) == "function" then pcall(widget.prerender, widget) end
      if type(widget.render) == "function" then pcall(widget.render, widget) end
      drawModel(java, x, y, w, h)
      pzre.drawOriginX, pzre.drawOriginY = previousX, previousY
      local left, top, right, bottom = x, y, x + w, y + h
      for index = mark + 1, #pzre.drawList do
        local command = pzre.drawList[index]
        local cw = tonumber(command.w) or 12
        local ch = tonumber(command.h) or 14
        if command.k == "text" then cw = math.max(cw, 8 * #(command.text or "")) end
        left = math.min(left, command.x or left)
        top = math.min(top, command.y or top)
        right = math.max(right, (command.x or left) + cw)
        bottom = math.max(bottom, (command.y or top) + ch)
      end
      pzre.hitUi[#pzre.hitUi + 1] = { x = left, y = top, w = right - left, h = bottom - top, widget = widget }
    end
    local children = widget.childrenInOrder
    if type(children) == "table" then
      for index = 1, #children do
        local child = children[index]
        if type(child) == "table" then paint(child, child.javaObject, x, y) end
      end
    end
  end
  for index = 1, #liveUi do
    local java = liveUi[index]
    if type(java) == "table" then paint(java.table, java, 0, 0) end
  end
end
local function deepestControl(widget, localX, localY)
  local children = type(widget) == "table" and widget.childrenInOrder or nil
  if type(children) == "table" then
    for index = #children, 1, -1 do
      local child = children[index]
      if type(child) == "table" then
        local cx = tonumber(child.x) or 0
        local cy = tonumber(child.y) or 0
        local cw = tonumber(child.width) or 0
        local ch = tonumber(child.height) or 0
        if cw >= 4 and ch >= 4 and localX >= cx and localY >= cy and localX < cx + cw and localY < cy + ch then
          return deepestControl(child, localX - cx, localY - cy)
        end
      end
    end
  end
  return widget, localX, localY
end
function pzre.clickUi(x, y, phase)
  local hits = pzre.hitUi
  if phase == "move" then
    local pointer = pzre.pointer
    if type(pointer) ~= "table" or type(pointer.widget) ~= "table" then return false end
    local dx = x - (pointer.x or x)
    local dy = y - (pointer.y or y)
    pointer.x, pointer.y = x, y
    local method = pointer.widget.onMouseMove
    if type(method) ~= "function" then return true end
    local ok, err = pcall(method, pointer.widget, dx, dy)
    pzre.lastClick = "drag " .. (ok and "ok" or tostring(err))
    return ok
  end
  if type(hits) ~= "table" then return false end
  local chosen = nil
  local chosenArea = nil
  for index = 1, #hits do
    local hit = hits[index]
    local widget = type(hit) == "table" and hit.widget or nil
    if type(hit) == "table" and type(widget) == "table" and x >= hit.x and y >= hit.y and x < hit.x + hit.w and y < hit.y + hit.h then
      local area = hit.w * hit.h
      if not chosen or area < chosenArea then
        chosen = hit
        chosenArea = area
      end
    end
  end
  if not chosen and phase ~= "up" then return false end
  local widget, localX, localY = nil, 0, 0
  if chosen then
    widget, localX, localY = deepestControl(chosen.widget, x - chosen.x, y - chosen.y)
  elseif type(pzre.pointer) == "table" then
    widget = pzre.pointer.widget
    localX, localY = pzre.pointer.localX or 0, pzre.pointer.localY or 0
  end
  if type(widget) ~= "table" then return false end
  if phase == "down" then
    pzre.pointer = { widget = widget, x = x, y = y, localX = localX, localY = localY }
    widget.pressed = true
  end
  local name = widget.title or widget.internal or widget.name or widget.Type or "panel"
  local method = phase == "down" and widget.onMouseDown or phase == "up" and widget.onMouseUp or widget.onMouseMove
  local ok, err = true, nil
  if type(method) == "function" then
    ok, err = pcall(method, widget, localX, localY)
  end
  if phase == "up" then
    pzre.pointer = nil
    widget.pressed = false
  end
  pzre.lastClick = tostring(name) .. (ok and " ok" or (" " .. tostring(err)))
  return ok
end
local function uiLabel(widget)
  if type(widget) ~= "table" then return "" end
  local name = widget.title or widget.name or widget.text
  if type(name) ~= "string" then return "" end
  return name
end
function pzreCollectUi()
  local out = {}
  local function add(widget, java, originX, originY)
    if type(java) ~= "table" or type(java.getX) ~= "function" then return end
    local x = originX + (tonumber(java:getX()) or 0)
    local y = originY + (tonumber(java:getY()) or 0)
    local w = tonumber(java:getWidth()) or 0
    local h = tonumber(java:getHeight()) or 0
    local visible = java:isVisible() and true or false
    if visible and w >= 16 and h >= 16 and w <= 900 and h <= 700 then
      java.lines = {}
      if type(widget) == "table" then
        if type(widget.prerender) == "function" then pcall(widget.prerender, widget) end
        if type(widget.render) == "function" then pcall(widget.render, widget) end
      end
      local title = uiLabel(widget)
      if type(java.lines) == "table" and #java.lines > 0 then
        title = table.concat(java.lines, "\n")
      end
      out[#out + 1] = { x = x, y = y, w = w, h = h, title = title }
    end
    if #out >= 24 then return end
    local children = type(widget) == "table" and widget.childrenInOrder or nil
    if type(children) == "table" then
      for index = 1, #children do
        local child = children[index]
        if type(child) == "table" then add(child, child.javaObject, x, y) end
      end
    end
  end
  for index = 1, #liveUi do
    local java = liveUi[index]
    add(type(java) == "table" and java.table or nil, java, 0, 0)
  end
  return out
end
)lua" + stockWidgetElements + stockTextEntry + stockWidgetUi + stockWidgetRendering;
        int uiStatus = luaL_loadbufferx(l, uiSurface.data(), uiSurface.size(), "@bridge-ui", "t");
        if (uiStatus == LUA_OK) {
            lua_pushboolean(l, modelPreviewsSupported());
            lua_pushboolean(l, nativeUiHooksAvailable());
            lua_pushboolean(l, replaceNativeUi);
            lua_pushcfunction(l, uiTextureUsesLinearSampling);
            lua_pushcfunction(l, [](lua_State* current) {
                host(current).keyboard.setTextInputActive(lua_toboolean(current, 1) != 0);
                return 0;
            });
            lua_pushboolean(l, eightELayout());
            lua_pushboolean(l, classicVanillaUi);
            uiStatus = lua_pcall(l, 7, 0, 0);
        }
        lua_getglobal(l, "pzre");
        if (lua_istable(l, -1)) {
            lua_pushcfunction(l, [](lua_State* state) {
                const char* tag = lua_tostring(state, 1);
                const char* detail = lua_tostring(state, 2);
                if (devDebugEnabled()) {
                    luaL_traceback(state, state, detail ? detail : "error", 1);
                    const char* tb = lua_tostring(state, -1);
                    devDebugLog("UI-ERR", tag ? tag : "ui", tb ? tb : (detail ? detail : "error"));
                    lua_pop(state, 1);
                }
                noteLoad("ui-err", tag ? tag : "ui", false, detail ? detail : "error");
                return 0;
            });
            lua_setfield(l, -2, "noteUiError");
        }
        lua_pop(l, 1);
        if (uiStatus != LUA_OK) {
            const char* failure = lua_tostring(l, -1);
            log("UI surface unavailable", failure ? failure : "cannot install UITransition");
            lua_pop(l, 1);
        }
        lua_getglobal(l, "getPlayerData");
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            lua_pushcfunction(l, playerData);
            lua_setglobal(l, "getPlayerData");
        }
        else
            lua_pop(l, 1);
        lua_getglobal(l, "getPlayerHotbar");
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            lua_pushcfunction(l, playerHotbar);
            lua_setglobal(l, "getPlayerHotbar");
        }
        else
            lua_pop(l, 1);
    }

    static int require(lua_State* l)
    {
        size_t length = 0;
        const char* name = luaL_checklstring(l, 1, &length);
        bool ok = false;
        try {
            auto& bridge = host(l);
            std::string module(name, length);
            std::replace(module.begin(), module.end(), '\\', '/');
            if (module.size() >= 4 && moduleKey(module.substr(module.size() - 4)) == ".lua")
                module.resize(module.size() - 4);
            const bool safe = !module.empty() && module.front() != '/' && module.back() != '/' &&
                module.find('\0') == module.npos && module.find(':') == module.npos &&
                module.find("..") == module.npos && module.front() != '.' && module.back() != '.';
            const LuaSource* source = safe ? bridge.moduleSource(module) : nullptr;
            if (!source && safe && module.find('/') == module.npos && module.find('.') != module.npos) {
                std::replace(module.begin(), module.end(), '.', '/');
                source = bridge.moduleSource(module);
            }
            const auto key = moduleKey(module);
            if (!source && safe) {
                for (const auto& [prefix, phase] : {std::pair{"shared/", LuaPhase::Shared},
                        std::pair{"client/", LuaPhase::Client}, std::pair{"server/", LuaPhase::Server}}) {
                    if (key.rfind(prefix, 0) != 0)
                        continue;
                    const auto* candidate = bridge.moduleSource(module.substr(std::strlen(prefix)));
                    if (candidate && candidate->phase == phase)
                        source = candidate;
                    break;
                }
            }
            if (!source && safe && key.rfind("timedaction/", 0) == 0)
                source = bridge.moduleSource("TimedActions/" + module.substr(12));
            if (!source && key == "isui/isvehiclemenu")
                source = bridge.moduleSource("Vehicles/ISUI/ISVehicleMenu");
            if (!source && key == "timedactions/iswalktotimedaction")
                source = bridge.moduleSource("TimedActions/WalkToTimedAction");
            if (!source && key == "bodylocations")
                source = bridge.moduleSource("NPCs/BodyLocations");
            if (!source && safe && key == "recipecode") {
                lua_getglobal(l, "RecipeCodeOnCreate");
                if (lua_isnil(l, -1)) {
                    lua_pop(l, 1);
                    lua_newtable(l);
                }
                return 1;
            }
            if (!source && safe) {
                // Some packages require "Name" or "TimedActions/Name" from a deeper
                // directory. Resolve only a unique suffix, then use the original
                // path, phase and load cache so the script runs at most once.
                const auto match = bridge.moduleSuffixes.find(key);
                if (match != bridge.moduleSuffixes.end() && !match->second.empty())
                    source = bridge.moduleSource(match->second);
            }
            if (bridge.loot && safe) {
                if (const auto table = stockLootModule(source ? moduleKey(source->module) : key)) {
                    lua_getglobal(l, table);
                    return 1;
                }
            }
            if (!source && safe && module.rfind("FadedFarmFish/", 0) == 0) {
                lua_pushboolean(l, 1);
                return 1;
            }
            if (source && source->phase > bridge.activePhase && bridge.activePhase != LuaPhase::All) {
                lua_pushnil(l);
                return 1;
            }
            if (source)
                ok = bridge.load(l, *source, source->path.u8string());
            else if (safe && (module.compare(0, 5, "ISUI/") == 0 ||
                key == "serversettingsscreen" || key == "debuguis/isdebugmenu" ||
                key == "optionscreens/bootstrapconnectpopup" || key == "optionscreens/creditsscreen" ||
                key == "optionscreens/connecttoserver" || key == "isui/isscoreboard")) {
                pushEngineStub(l);
                const auto slash = module.rfind('/');
                const std::string globalName = slash == std::string::npos ? module : module.substr(slash + 1);
                lua_getglobal(l, globalName.c_str());
                if (lua_isnil(l, -1)) {
                    lua_pop(l, 1);
                    lua_pushvalue(l, -1);
                    lua_setglobal(l, globalName.c_str());
                }
                else
                    lua_pop(l, 1);
                ok = true;
            }
            else
                lua_pushfstring(l, "missing Lua module: %s", name);
        }
        catch (const std::exception& error) {
            lua_pushstring(l, error.what());
        }
        return ok ? 1 : lua_error(l);
    }

    static int translatedPlayerCall(lua_State* l)
    {
        const char* name = lua_tostring(l, lua_upvalueindex(1));
        if (!name || !name[0])
            name = "player";
        static std::unordered_set<std::string> reported;
        if (reported.insert(name).second)
            noteLoad("translate", name, false, "no fork binding");
        lua_pushnil(l);
        return 1;
    }

    static int playerLookup(lua_State* l)
    {
        lua_pushvalue(l, 2);
        lua_rawget(l, lua_upvalueindex(1));
        if (!lua_isnil(l, -1))
            return 1;
        lua_pop(l, 1);
        lua_pushvalue(l, 2);
        lua_pushcclosure(l, translatedPlayerCall, 1);
        return 1;
    }

    static int missingEvent(lua_State* l)
    {
        if (lua_type(l, 2) != LUA_TSTRING)
            return 0;
        const char* name = lua_tostring(l, 2);
        if (!name || !name[0])
            return 0;
        // RotatorsLib probes Events[name] before AddEvent. Creating the event here
        // makes that probe report the event as already registered.
        if (std::string_view(name).rfind("PFC_RLib.", 0) == 0)
            return 0;
        auto& bridge = host(l);
        if (bridge.closing)
            return 0;
        try {
            bridge.createEvent(l, name, true);
            return 1;
        }
        catch (const std::exception&) { }
        return 0;
    }

    static const char* engineStubId(lua_State* l, int index)
    {
        lua_getfield(l, index, "__bridge_id");
        const char* id = lua_tostring(l, -1);
        lua_pop(l, 1);
        return id;
    }

    static void pushEngineStub(lua_State* l)
    {
        lua_newtable(l);
        if (luaL_newmetatable(l, "pzre.EngineStub")) {
            lua_pushcfunction(l, engineStubIndex);
            lua_setfield(l, -2, "__index");
            lua_pushcfunction(l, engineStubCall);
            lua_setfield(l, -2, "__call");
            lua_pushcfunction(l, engineStubString);
            lua_setfield(l, -2, "__tostring");
        }
        lua_setmetatable(l, -2);
    }

    static int engineStubIndex(lua_State* l)
    {
        pushEngineStub(l);
        if (lua_type(l, 2) == LUA_TSTRING) {
            lua_pushvalue(l, 2);
            lua_setfield(l, -2, "__bridge_id");
        }
        lua_pushvalue(l, 1);
        lua_setfield(l, -2, "__bridge_owner");
        return 1;
    }

    static int engineStubString(lua_State* l)
    {
        const char* id = engineStubId(l, 1);
        lua_pushstring(l, id ? id : "");
        return 1;
    }

    static int engineStubCall(lua_State* l)
    {
        const char* id = engineStubId(l, 1);
        const std::string_view method(id ? id : "");
        if (method == "indexOf" || method == "indexOfLayer" || method.find("InSquares") != std::string_view::npos) {
            lua_pushinteger(l, 0);
            return 1;
        }
        if (method == "get" || method == "getByName" || method == "tryGet") {
            lua_pushnil(l);
            return 1;
        }
        if (method == "getId" || method == "toString") {
            lua_getfield(l, 1, "__bridge_owner");
            const char* owner = lua_istable(l, -1) ? engineStubId(l, -1) : nullptr;
            lua_pop(l, 1);
            lua_pushstring(l, owner ? owner : "");
            return 1;
        }
        if (method == "new" || method == "derive" || method == "getInstance" || method == "getGroup" ||
            method == "getOrCreateLocation" || method == "of" || method == "instance" || method == "copy") {
            const int arguments = lua_gettop(l);
            pushEngineStub(l);
            for (int arg = 2; arg <= arguments; ++arg) {
                if (lua_isstring(l, arg)) {
                    lua_pushvalue(l, arg);
                    lua_setfield(l, -2, "__bridge_id");
                    break;
                }
            }
            return 1;
        }
        lua_getfield(l, 1, "__bridge_owner");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            lua_pushvalue(l, 1);
        }
        return 1;
    }

    static int stockClass(lua_State* l)
    {
        if (lua_type(l, 2) != LUA_TSTRING)
            return 0;
        size_t nameLength = 0;
        const char* text = lua_tolstring(l, 2, &nameLength);
        const std::string_view name(text, nameLength);
        constexpr std::pair<std::string_view, const char*> classes[] = {
            {"VehicleUtils", "Vehicles/Vehicles"}, {"Vehicles", "Vehicles/Vehicles"},
            {"ISInventoryPage", "ISUI/ISInventoryPage"}, {"ISInventoryPane", "ISUI/ISInventoryPane"},
            {"ISPlayerDataObject", "ISUI/PlayerData/ISPlayerDataObject"},
            {"ISCollapsableWindow", "ISUI/ISCollapsableWindow"}, {"ISCollapsableWindowJoypad", "ISUI/ISCollapsableWindowJoypad"},
            {"ISTabPanel", "ISUI/ISTabPanel"}, {"ISScrollingListBox", "ISUI/ISScrollingListBox"},
            {"ISBodyPartPanel", "ISUI/BodyParts/ISBodyPartPanel"},
            {"ISContextMenu", "ISUI/ISContextMenu"}, {"ISTableLayout", "Entity/ISUI/Controls/ISTableLayout"},
            {"CharacterCreationMain", "OptionScreens/CharacterCreationMain"},
            {"CharacterCreationMainCharacterPanel", "OptionScreens/CharacterCreationMain"},
            {"launchEquippedItem", "ISUI/ISEquippedItem"}, {"getJoypadData", "ISUI/Gamepad/JoyPadSetup"},
            {"Joypad", "ISUI/Gamepad/JoyPadSetup"}, {"JoypadState", "ISUI/Gamepad/JoyPadSetup"}
        };
        const auto found = std::find_if(std::begin(classes), std::end(classes),
            [name](const auto& entry) { return entry.first == name; });
        if (found != std::end(classes)) {
            lua_pushcfunction(l, require);
            lua_pushstring(l, found->second);
        }
        else {
            if (!nativeUiHooksAvailable() || name.size() <= 2 || name.substr(0, 2) != "IS")
                return 0;
            const auto& modules = host(l).getStockUiModules();
            const auto module = modules.find(std::string(name));
            if (module == modules.end() || module->second.empty())
                return 0;
            lua_pushcfunction(l, require);
            lua_pushlstring(l, module->second.data(), module->second.size());
        }
        lua_call(l, 1, 0);
        lua_pushvalue(l, 2);
        lua_rawget(l, 1);
        return 1;
    }

    // Leaves a global the UI chunk already defined with a fuller stand-in.
    static void setGlobalIfMissing(lua_State* l, const char* name)
    {
        if (lua_getglobal(l, name) != LUA_TNIL) {
            lua_pop(l, 2);
            return;
        }
        lua_pop(l, 1);
        lua_setglobal(l, name);
    }

    // Kahlua's Java class metatables: __classmetatables[ItemContainer.class].__index.isItemAllowed = ...
    // Runs after the engine stubs and the catalog, so it adds .class to their globals instead of replacing them.
    // The bridge's objects of a class share one metatable, so a patched method reaches all of them.
    static constexpr char classMetatables[] = R"lua(
local bridgeClasses = {
  ItemContainer = "pzre.ItemContainer", InventoryItem = "pzre.InventoryItem", Item = "pzre.Item",
  IsoPlayer = "pzre.Player", IsoGameCharacter = "pzre.Player", IsoLivingCharacter = "pzre.Player",
  IsoGridSquare = "pzre.IsoGridSquare", IsoObject = "pzre.IsoObject", IsoZombie = "pzre.IsoZombie",
  BaseVehicle = "pzre.BaseVehicle", VehiclePart = "pzre.VehiclePart",
}
local classes = rawget(_G, "__classmetatables")
if classes == nil then
  classes = {}
  rawset(_G, "__classmetatables", classes)
end
if type(classes) ~= "table" or getmetatable(classes) ~= nil then return end
for javaName in pairs(bridgeClasses) do
  local holder = _G[javaName]
  if holder == nil then
    rawset(_G, javaName, { class = javaName })
  elseif type(holder) == "table" and rawget(holder, "class") == nil then
    rawset(holder, "class", javaName)
  end
end
-- Kahlua class metatables keep their methods in an __index table. Where a bridge class dispatches through an
-- __index function instead, mods get a stand-in whose __index table reads the class's methods and takes
-- replacements, which the class's lookup then answers first.
local facades = {}
local function patchable(bridgeName)
  local metatable = pzreBridgeMetatable(bridgeName)
  if type(metatable) ~= "table" or type(rawget(metatable, "__index")) ~= "function" then return metatable end
  if facades[bridgeName] then return facades[bridgeName] end
  local original, replaced = rawget(metatable, "__index"), {}
  rawset(metatable, "__index", function(self, key)
    local method = replaced[key]
    if method ~= nil then return method end
    return original(self, key)
  end)
  local methods = setmetatable({}, {
    __index = function(_, key)
      return function(self, ...)
        local method = original(self, key)
        if method == nil then return nil end
        return method(self, ...)
      end
    end,
    __newindex = function(_, key, value) replaced[key] = value end,
  })
  facades[bridgeName] = setmetatable({ __index = methods }, { __index = metatable })
  return facades[bridgeName]
end
setmetatable(classes, { __index = function(_, class)
  local name = class
  if type(class) == "table" then name = rawget(class, "javaClassName") or rawget(class, "__bridge_id") end
  if type(name) ~= "string" then name = tostring(class):match("([%w_]+)$") end
  local bridgeName = name and bridgeClasses[name]
  return bridgeName and patchable(bridgeName) or nil
end })
)lua";

    void exposeBridgeCatalog(lua_State* l)
    {
        lua_newtable(l);
        setGlobalIfMissing(l, "__classmetatables");
        lua_newtable(l);
        lua_pushliteral(l, "IsoGameCharacter");
        lua_setfield(l, -2, "class");
        setGlobalIfMissing(l, "IsoGameCharacter");
        lua_pushcfunction(l, [](lua_State* state) {
            const auto& player = host(state).player;
            lua_pushboolean(state, player.has_value());
            return 1;
        });
        setGlobalIfMissing(l, "isIngameState");
        lua_pushcfunction(l, [](lua_State* state) {
            lua_newtable(state);
            lua_pushcfunction(state, [](lua_State* current) {
                lua_newtable(current);
                lua_pushcfunction(current, [](lua_State* channel) {
                    lua_newtable(channel);
                    lua_pushcfunction(channel, [](lua_State*) { return 0; });
                    lua_setfield(channel, -2, "setTargets");
                    return 1;
                });
                for (const char* name : {"getBlur", "getDesat", "getRadius", "getDarkness", "getGradientWidth"}) {
                    lua_pushvalue(current, -1);
                    lua_setfield(current, -3, name);
                }
                lua_pop(current, 1);
                return 1;
            });
            lua_setfield(state, -2, "getSearchModeForPlayer");
            lua_pushcfunction(state, [](lua_State* current) { lua_pushboolean(current, 0); return 1; });
            lua_setfield(state, -2, "isOverrideSearchManager");
            lua_pushcfunction(state, [](lua_State*) { return 0; });
            lua_setfield(state, -2, "setEnabled");
            return 1;
        });
        setGlobalIfMissing(l, "getSearchMode");
        lua_getglobal(l, "XuiManager");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            lua_newtable(l);
            lua_pushcfunction(l, [](lua_State* state) { lua_pushnil(state); return 1; });
            lua_setfield(l, -2, "GetDefaultSkin");
            lua_setglobal(l, "XuiManager");
        } else {
            lua_pop(l, 1);
        }
        lua_pushcfunction(l, [](lua_State* state) { pushArrayList(state); return 1; });
        lua_setglobal(l, "getLotDirectories");
        lua_newtable(l);
        lua_pushcfunction(l, [](lua_State*) { return 0; });
        lua_setfield(l, -2, "Parse");
        setGlobalIfMissing(l, "ItemPickerJava");
        lua_newtable(l);
        constexpr const char* capabilities[] = {
            "None", "LoginOnServer", "PriorityLogin", "CantBeKickedIfTooLaggy", "ToggleGodModHimself",
            "ToggleInvisibleHimself", "ToggleInvincibleHimself", "ToggleNoclipHimself", "SeePlayersConnected",
            "TeleportToPlayer", "TeleportToCoordinates", "SeePublicServerOptions", "CanOpenLockedDoors",
            "CanGoInsideSafehouses", "CanAlwaysJoinServer", "SeesInvisiblePlayers", "CanSeeMessageForAdmin",
            "PVPLogTool", "CanSeePlayersStats", "CantBeKickedByAnticheat", "CantBeKickedByUser",
            "CantBeBannedByAnticheat", "CantBeBannedByUser", "SeeWorldMap", "CanMedicalCheat",
            "UIManagerProcessCommands", "UseDebugContextMenu", "ToggleGodModEveryone", "ToggleInvisibleEveryone",
            "ToggleNoclipEveryone", "TeleportPlayerToAnotherPlayer", "MakeEventsAlarmGunshot", "StartStopRain",
            "AddItem", "AddXP", "SeeNetworkUsers", "UseLootZed", "UseLootLog", "CreateHorde", "CreateStory",
            "KickUser", "DisplayServerMessage", "CanModifyPlayerStatsInThePlayerStatsUI", "CanModifyBodyStats",
            "AdminChat", "HideFromSteamUserList", "ToggleWriteRoleNameAbove", "BanUnbanUser", "EditMapSymbols",
            "ManipulateWhitelist", "ChangeAccessLevel", "CanSetupSafehouses", "CanSetupNonPVPZone", "FactionCheat",
            "AnswerTickets", "RolesRead", "ToggleUnlimitedEndurance", "ToggleKnowAllRecipes", "ToggleUnlimitedAmmo",
            "ToggleUnlimitedCarry", "UseMovablesCheat", "UseFastMoveCheat", "UseBuildCheat", "UseFarmingCheat",
            "UseFishingCheat", "UseHealthCheat", "UseMechanicsCheat", "UseTimedActionInstantCheat",
            "UseZombieDontAttackCheat", "GeneralCheats", "ModifyNetworkUsers", "EditItem", "GetSteamScoreboard",
            "GetStatistic", "SandboxOptions", "ReadUserLog", "AddUserlog", "WorkWithUserlog", "ClimateManager",
            "InspectPlayerInventory", "AnimalCheats", "DebugConsole", "PopmanManage", "ManipulateVehicle",
            "ManipulateMods", "ManipulateZombie", "CanSeeAll", "CanHearAll", "UseBrushToolManager",
            "IgnoreChatSlowMode", "EmptyLinesInChat", "SaveWorld", "QuitWorld", "ChangeAndReloadServerOptions",
            "ReloadLuaFiles", "BypassLuaChecksum", "RolesWrite", "ConnectWithDebug"
        };
        if (luaL_newmetatable(l, "pzre.Capability")) {
            lua_pushvalue(l, -1);
            lua_setfield(l, -2, "__index");
            lua_pushcfunction(l, [](lua_State* state) {
                lua_getfield(state, 1, "id");
                return 1;
            });
            lua_setfield(l, -2, "name");
        }
        lua_pop(l, 1);
        for (const char* name : capabilities) {
            lua_newtable(l);
            luaL_setmetatable(l, "pzre.Capability");
            lua_pushstring(l, name);
            lua_setfield(l, -2, "id");
            lua_setfield(l, -2, name);
        }
        setGlobalIfMissing(l, "Capability");
        lua_newtable(l);
        lua_pushcfunction(l, [](lua_State* state) {
            lua_newtable(state);
            lua_newtable(state);
            lua_setfield(state, -2, "options");
            if (luaL_newmetatable(state, "pzre.ServerOptions")) {
                lua_pushvalue(state, -1);
                lua_setfield(state, -2, "__index");
                lua_pushcfunction(state, [](lua_State* current) {
                    const char* name = luaL_checkstring(current, 2);
                    lua_getfield(current, 1, "options");
                    lua_getfield(current, -1, name);
                    if (lua_isnil(current, -1)) {
                        lua_pop(current, 1);
                        lua_newtable(current);
                        luaL_setmetatable(current, "pzre.ServerOption");
                        lua_pushstring(current, name);
                        lua_setfield(current, -2, "name");
                        lua_pushvalue(current, -1);
                        lua_setfield(current, -3, name);
                    }
                    return 1;
                });
                lua_setfield(state, -2, "getOptionByName");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushinteger(current, 0); return 1; });
                lua_setfield(state, -2, "getNumOptions");
            }
            lua_setmetatable(state, -2);
            if (luaL_newmetatable(state, "pzre.ServerOption")) {
                lua_pushvalue(state, -1);
                lua_setfield(state, -2, "__index");
                lua_pushcfunction(state, [](lua_State* current) { lua_getfield(current, 1, "name"); return 1; });
                lua_setfield(state, -2, "getName");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushliteral(current, "string"); return 1; });
                lua_setfield(state, -2, "getType");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushliteral(current, ""); return 1; });
                lua_setfield(state, -2, "getTooltip");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushliteral(current, ""); return 1; });
                lua_setfield(state, -2, "getValueAsString");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushliteral(current, ""); return 1; });
                lua_setfield(state, -2, "getDefaultValue");
                lua_pushcfunction(state, [](lua_State* current) { lua_pushvalue(current, 1); return 1; });
                lua_setfield(state, -2, "asConfigOption");
            }
            lua_pop(state, 1);
            return 1;
        });
        lua_setfield(l, -2, "new");
        lua_setglobal(l, "ServerOptions");
        lua_newtable(l);
        for (const char* name : {"curtainN", "curtainS", "curtainW", "curtainE"}) {
            lua_pushstring(l, name);
            lua_setfield(l, -2, name);
        }
        lua_setglobal(l, "IsoObjectType");
    }

    void installEngineStubs(lua_State* l)
    {
        for (const char* name : {"IsoGridSquare", "Vector3f", "KeybindId", "CharacterProfession", "CharacterTrait",
                "AmmoType", "AttachedLocations", "ISTabPanel", "ISUI3DModel",
                "ISScrollingListBox", "ISCollapsableWindowJoypad", "UIWorldMap", "MapItem", "HaloTextHelper", "SyncXp"}) {
            const std::string_view type(name);
            if ((bridgeLayout() || eightELayout()) && (type == "ISTabPanel" || type == "ISScrollingListBox" || type == "ISCollapsableWindowJoypad"))
                continue;
            lua_getglobal(l, name);
            const bool exists = !lua_isnil(l, -1);
            lua_pop(l, 1);
            if (exists)
                continue;
            pushEngineStub(l);
            lua_pushstring(l, name);
            lua_setfield(l, -2, "__bridge_id");
            lua_setglobal(l, name);
        }
    }

    static constexpr const char* menuScript = R"lua(
local function newMenu(parent)
  local menu = { options = {}, numOptions = 1, instanceMap = {}, parent = parent }
  function menu:addOption(name, target, onSelect, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10)
    local option = {
      name = name, target = target, onSelect = onSelect,
      param1 = p1, param2 = p2, param3 = p3, param4 = p4, param5 = p5,
      param6 = p6, param7 = p7, param8 = p8, param9 = p9, param10 = p10
    }
    self.options[self.numOptions] = option
    self.numOptions = self.numOptions + 1
    return option
  end
  function menu:addOptionOnTop(...)
    local option = self:addOption(...)
    local last = self.numOptions - 1
    for index = last, 2, -1 do self.options[index] = self.options[index - 1] end
    self.options[1] = option
    return option
  end
  function menu:addSubMenu(option, sub)
    self.instanceMap[#self.instanceMap + 1] = sub
    option.subOption = #self.instanceMap
    if type(sub) == "table" then sub.parent = self end
  end
  function menu:getSubMenu(num)
    if type(num) == "table" then return num end
    return self.instanceMap[num]
  end
  function menu:getNew(parentContext) return newMenu(parentContext or self) end
  function menu:getOptionFromName(name)
    for index = 1, #self.options do
      if self.options[index].name == name then return self.options[index] end
    end
  end
  function menu:setOptionChecked(option, checked)
    if type(option) ~= "table" then option = self:getOptionFromName(option) end
    if option then option.checkMark = checked and true or false end
  end
  function menu:clear()
    self.options = {}
    self.numOptions = 1
    self.instanceMap = {}
  end
  function menu:setVisible() end
  function menu:calcHeight() end
  function menu:calcWidth() return 1 end
  function menu:setWidth() end
  function menu:setX() end
  function menu:setY() end
  function menu:setFontFromOption() end
  function menu:initialise() end
  function menu:instantiate() end
  function menu:addToUIManager() end
  function menu:setForceCursorVisible() end
  return menu
end
ISContextMenu = {
  getNew = function(self, parentContext) return newMenu(parentContext or self) end,
  new = function() return newMenu(nil) end
}
return newMenu
)lua";

    void installMenu(lua_State* l)
    {
        if (luaL_loadbufferx(l, menuScript, std::char_traits<char>::length(menuScript), "@bridge-menu", "t") != LUA_OK ||
            lua_pcall(l, 0, 1, 0) != LUA_OK) {
            const char* failure = lua_tostring(l, -1);
            log("Mod menu unavailable", failure ? failure : "cannot install the context menu");
            lua_pop(l, 1);
            return;
        }
        menuFactory = luaL_ref(l, LUA_REGISTRYINDEX);
    }

    void releaseMenuRefs()
    {
        lua_State* l = state.get();
        for (const int reference : menuRefs)
            luaL_unref(l, LUA_REGISTRYINDEX, reference);
        menuRefs.clear();
    }

    void ensureUnmappedPlayer()
    {
        if (player)
            return;
        PlayerState standin{};
        standin.clock = GameClock{0, 12.f, 0};
        player = standin;
    }

    static std::wstring optionLabel(lua_State* l, int option)
    {
        lua_getfield(l, option, "name");
        size_t length = 0;
        const char* text = luaL_tolstring(l, -1, &length);
        std::wstring label = menuLabel(std::string_view(text ? text : "", text ? length : 0));
        lua_pop(l, 2);
        lua_getfield(l, option, "checkMark");
        const bool checked = lua_toboolean(l, -1) != 0;
        lua_pop(l, 1);
        if (!checked) {
            lua_getfield(l, option, "tickBox");
            if (lua_toboolean(l, -1))
                label.insert(0, L"[x] ");
            lua_pop(l, 1);
        }
        else
            label.insert(0, L"[x] ");
        return label;
    }

    void appendMenu(lua_State* l, int menuIndex, std::vector<MenuEntry>& destination, int depth)
    {
        if (depth > 4)
            return;
        lua_getfield(l, menuIndex, "options");
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            return;
        }
        const int options = lua_gettop(l);
        const int count = static_cast<int>(lua_rawlen(l, options));
        for (int index = 1; index <= count; ++index) {
            lua_rawgeti(l, options, index);
            if (!lua_istable(l, -1)) {
                lua_pop(l, 1);
                continue;
            }
            const int option = lua_gettop(l);
            MenuEntry entry;
            entry.label = optionLabel(l, option);
            lua_getfield(l, option, "notAvailable");
            entry.enabled = lua_toboolean(l, -1) == 0;
            lua_pop(l, 1);
            lua_getfield(l, option, "subOption");
            if (!lua_isnil(l, -1)) {
                const int sub = lua_gettop(l);
                lua_getfield(l, menuIndex, "getSubMenu");
                if (lua_isfunction(l, -1)) {
                    lua_pushvalue(l, menuIndex);
                    lua_pushvalue(l, sub);
                    if (lua_pcall(l, 2, 1, 0) == LUA_OK && lua_istable(l, -1))
                        appendMenu(l, lua_gettop(l), entry.children, depth + 1);
                    else if (!lua_isnil(l, -1))
                        lua_pop(l, 1);
                    if (lua_gettop(l) >= sub && lua_istable(l, -1))
                        lua_pop(l, 1);
                }
                else
                    lua_pop(l, 1);
            }
            lua_settop(l, option);
            lua_getfield(l, option, "onSelect");
            if (entry.enabled && lua_isfunction(l, -1)) {
                lua_pop(l, 1);
                lua_pushvalue(l, option);
                entry.action = luaL_ref(l, LUA_REGISTRYINDEX);
                menuRefs.push_back(entry.action);
            }
            else
                lua_pop(l, 1);
            if (!entry.label.empty() || !entry.children.empty())
                destination.push_back(std::move(entry));
            lua_settop(l, options);
        }
        lua_pop(l, 1);
    }

    void runMenuListeners(const char* name, int menuIndex, int arguments)
    {
        lua_State* l = state.get();
        const auto found = events.find(name);
        if (found == events.end())
            return;
        const auto registered = found->second;
        const auto revision = callbacksRevision;
        for (const auto& callback : *registered) {
            if (revision != callbacksRevision && !hasCallback(name, callback))
                continue;
            lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
            lua_pushinteger(l, 0);
            lua_pushvalue(l, menuIndex);
            lua_newtable(l);
            int clickX = 0;
            int clickY = 0;
            int clickZ = 0;
            if (forkClick(clickX, clickY, clickZ)) {
                grid.pushKnownSquare(l, clickX, clickY, clickZ);
                if (!lua_isnil(l, -1))
                    lua_rawseti(l, -2, 1);
                else
                    lua_pop(l, 1);
            }
            if (arguments == 4)
                lua_pushboolean(l, 0);
            budget = 400;
            setInstructionHook(l, instructionLimit, 10000);
            const int status = lua_pcall(l, arguments, 0, 0);
            setInstructionHook(l, nullptr, 0);
            if (status != LUA_OK) {
                const char* failure = lua_tostring(l, -1);
                const std::string message = failure ? failure : "context menu callback failed";
                if (callback->status.firstFailure(message)) {
                    log(name, message.c_str());
                }
                lua_pop(l, 1);
            }
        }
    }

    std::vector<MenuEntry> collectMenu()
    {
        releaseMenuRefs();
        lua_State* l = state.get();
        if (menuFactory == LUA_NOREF)
            return {};
        size_t listeners = 0;
        for (const char* name : {"OnPreFillWorldObjectContextMenu", "OnFillWorldObjectContextMenu",
                "OnPreFillInventoryObjectContextMenu", "OnFillInventoryObjectContextMenu"}) {
            const auto found = events.find(name);
            if (found != events.end())
                listeners += found->second->size();
        }
        if (listeners == 0)
            return {};
        lua_rawgeti(l, LUA_REGISTRYINDEX, menuFactory);
        if (lua_pcall(l, 0, 1, 0) != LUA_OK || !lua_istable(l, -1)) {
            const char* failure = lua_tostring(l, -1);
            log("Mod menu unavailable", failure ? failure : "cannot create a context menu");
            lua_pop(l, 1);
            return {};
        }
        const int menuIndex = lua_gettop(l);
        runMenuListeners("OnPreFillWorldObjectContextMenu", menuIndex, 4);
        runMenuListeners("OnFillWorldObjectContextMenu", menuIndex, 4);
        runMenuListeners("OnPreFillInventoryObjectContextMenu", menuIndex, 3);
        runMenuListeners("OnFillInventoryObjectContextMenu", menuIndex, 3);
        std::vector<MenuEntry> entries;
        appendMenu(l, menuIndex, entries, 1);
        lua_settop(l, menuIndex - 1);
        if (entries.empty()) {
            MenuEntry idle;
            idle.label = L"Mod menus are live. Nothing on this click.";
            idle.enabled = false;
            entries.push_back(std::move(idle));
        }
        return entries;
    }

    std::string activateMenu(int reference)
    {
        struct Guard {
            LuaHost* host;
            ~Guard() { host->releaseMenuRefs(); }
        } guard{this};
        lua_State* l = state.get();
        lua_rawgeti(l, LUA_REGISTRYINDEX, reference);
        if (!lua_istable(l, -1)) {
            lua_pop(l, 1);
            return "That action is no longer available.";
        }
        const int option = lua_gettop(l);
        lua_getfield(l, option, "onSelect");
        if (!lua_isfunction(l, -1)) {
            lua_settop(l, option - 1);
            return "That action has no handler.";
        }
        lua_getfield(l, option, "target");
        for (int index = 1; index <= 10; ++index) {
            const std::string key = "param" + std::to_string(index);
            lua_getfield(l, option, key.c_str());
        }
        budget = 400;
        setInstructionHook(l, instructionLimit, 10000);
        const int status = lua_pcall(l, 11, 0, 0);
        setInstructionHook(l, nullptr, 0);
        std::string error;
        if (status != LUA_OK) {
            const char* failure = lua_tostring(l, -1);
            error = failure ? failure : "the selected action failed";
            log("Mod menu action failed", error.c_str());
            lua_pop(l, 1);
        }
        lua_settop(l, option - 1);
        return error;
    }

    void serviceMenu()
    {
        serviceModMenu([this] { return collectMenu(); }, [this](int action) {
            const std::string error = activateMenu(action);
            if (error.empty())
                return;
            std::string brief = error;
            const auto split = error.rfind(": ");
            if (split != std::string::npos && split + 2 < error.size())
                brief = error.substr(split + 2);
            if (brief.size() > 90)
                brief = "That action could not run.";
            showModResult(menuLabel(brief));
        }, [this] { releaseMenuRefs(); });
    }

    struct HotbarRecord {
        std::string type;
        std::string name;
        std::string animset;
        bool replacement = false;
        std::vector<std::pair<std::string, std::string>> attachments;
    };

    struct HotbarSnapshot {
        std::vector<HotbarRecord> slots;
        std::vector<std::pair<std::string, std::string>> locations;
    };

    inline static HotbarSnapshot hotbarSlots;

public:
    void refreshHotbar() { captureHotbar(); }
    static const HotbarSnapshot& storedHotbar() { return hotbarSlots; }

private:
    static std::string luaText(lua_State* l, int index)
    {
        if (!lua_isstring(l, index))
            return {};
        size_t length = 0;
        const char* text = lua_tolstring(l, index, &length);
        return text ? std::string(text, length) : std::string();
    }

    static void readPairs(lua_State* l, int index, std::vector<std::pair<std::string, std::string>>& destination)
    {
        if (!lua_istable(l, index))
            return;
        lua_pushnil(l);
        while (lua_next(l, index) != 0) {
            const std::string key = luaText(l, -2);
            const std::string value = luaText(l, -1);
            if (!key.empty() && !value.empty())
                destination.emplace_back(key, value);
            lua_pop(l, 1);
        }
    }

    static void readSlotArray(lua_State* l, int index, bool replacement, std::vector<HotbarRecord>& destination)
    {
        if (!lua_istable(l, index))
            return;
        const int count = static_cast<int>(lua_rawlen(l, index));
        for (int slot = 1; slot <= count; ++slot) {
            lua_rawgeti(l, index, slot);
            if (lua_istable(l, -1)) {
                HotbarRecord record;
                record.replacement = replacement;
                lua_getfield(l, -1, "type");
                record.type = luaText(l, -1);
                lua_pop(l, 1);
                lua_getfield(l, -1, "name");
                record.name = luaText(l, -1);
                lua_pop(l, 1);
                lua_getfield(l, -1, "animset");
                record.animset = luaText(l, -1);
                lua_pop(l, 1);
                lua_getfield(l, -1, replacement ? "replacement" : "attachments");
                readPairs(l, lua_gettop(l), record.attachments);
                lua_pop(l, 1);
                if (!record.type.empty())
                    destination.push_back(std::move(record));
            }
            lua_pop(l, 1);
        }
    }

    void flushHotbarRegistrations()
    {
        const auto found = events.find("OnGameStart");
        if (found == events.end())
            return;
        lua_State* l = state.get();
        const auto registered = found->second;
        for (const auto& callback : *registered) {
            std::string source = callback->source;
            for (char& ch : source)
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (source.find("attachdefinition") == std::string::npos)
                continue;
            lua_rawgeti(l, LUA_REGISTRYINDEX, callback->reference);
            if (lua_pcall(l, 0, 0, 0) != LUA_OK) {
                const char* failure = lua_tostring(l, -1);
                log("Hotbar registration failed", failure ? failure : "attach definition did not run");
                lua_pop(l, 1);
            }
        }
    }

    void captureHotbar()
    {
        lua_State* l = state.get();
        const int top = lua_gettop(l);
        HotbarSnapshot next;
        lua_getglobal(l, "ISHotbarAttachDefinition");
        if (lua_istable(l, -1)) {
            readSlotArray(l, lua_gettop(l), false, next.slots);
            lua_getfield(l, -1, "replacements");
            readSlotArray(l, lua_gettop(l), true, next.slots);
            lua_pop(l, 1);
        }
        lua_getfield(l, LUA_REGISTRYINDEX, "pzre.hotbar.locations");
        readPairs(l, lua_gettop(l), next.locations);
        lua_settop(l, top);
        hotbarSlots = std::move(next);
    }

    static std::string moduleKey(std::string name)
    {
        for (auto& ch : name)
            if (ch >= 'A' && ch <= 'Z')
                ch = static_cast<char>(ch + ('a' - 'A'));
        return name;
    }

    void indexModule(const std::string& module, bool selected)
    {
        const auto key = moduleKey(module);
        const auto add = [&](auto& index, const std::string& name) {
            auto [entry, added] = index.try_emplace(name, module);
            if (!added && entry->second != module)
                entry->second.clear();
        };
        if (selected)
            add(moduleNames, key);
        for (auto slash = key.find('/'); slash != key.npos; slash = key.find('/', slash + 1))
            add(moduleSuffixes, key.substr(slash + 1));
    }

    const LuaSource* moduleSource(const std::string& module)
    {
        auto selected = sources.find(module);
        if (selected == sources.end()) {
            const auto alias = moduleNames.find(moduleKey(module));
            if (alias != moduleNames.end() && !alias->second.empty())
                selected = sources.find(alias->second);
        }
        const auto* found = selected != sources.end() ? selected->second : nullptr;
        if (const auto* stock = stockSource(module); stock && (!found || stock->phase < found->phase))
            found = stock;
        return found;
    }

    const LuaSource* stockSource(const std::string& module)
    {
        if (stockLuaRoot.empty() || module.empty() || module.back() == '/' ||
            module.find(':') != std::string::npos || module.find('\0') != std::string::npos)
            return nullptr;
        // Index filenames once. A mod-only require used to probe all three stock
        // directories, and a short name triggered parsing every stock Lua file.
        if (!stockIndexed) {
            stockIndexed = true;
            for (const auto& [directory, phase] : {std::pair{L"shared", LuaPhase::Shared},
                    std::pair{L"client", LuaPhase::Client}, std::pair{L"server", LuaPhase::Server}}) {
                const auto root = stockLuaRoot / directory;
                std::error_code error;
                for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end;
                        !error && it != end; it.increment(error)) {
                    const auto& path = it->path();
                    if (path.extension() != L".lua" || !it->is_regular_file(error))
                        continue;
                    const auto name = path.lexically_relative(root).replace_extension().generic_u8string();
                    indexModule(name, false);
                    stockSources.try_emplace(moduleKey(name), LuaSource{name, path, phase});
                }
            }
        }
        auto entry = stockSources.find(moduleKey(module));
        if (entry == stockSources.end())
            return nullptr;
        auto& source = entry->second;
        if (validatedStock.insert(&source).second) {
            std::error_code error;
            auto path = fs::canonical(source.path, error);
            const auto within = path.lexically_relative(stockLuaRoot);
            if (error || within.empty() || within.is_absolute() || *within.begin() == L"..")
                source.path.clear();
            else
                source.path = std::move(path);
        }
        return source.path.empty() ? nullptr : &source;
    }

    const std::unordered_map<std::string, std::string>& getStockUiModules()
    {
        if (stockUiModules)
            return *stockUiModules;
        // Several stock class names differ from their module filenames.
        static const std::regex declaredClass(R"regex(^(IS[A-Za-z0-9_]+)[ \t]*=[ \t]*[A-Za-z_][A-Za-z0-9_.]*:derive[ \t]*\([ \t]*["']\1["'])regex");
        auto& modules = stockUiModules.emplace();
        std::unordered_map<std::string, std::string> declarations;
        const auto index = [](auto& symbols, const std::string& name, const std::string& module) {
            const auto [entry, inserted] = symbols.try_emplace(name, module);
            if (!inserted && entry->second != module)
                entry->second.clear();
        };
        if (stockLuaRoot.empty())
            return modules;
        for (const auto* phase : {L"shared", L"client", L"server"}) {
            const auto root = stockLuaRoot / phase;
            std::error_code error;
            for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end;
                !error && it != end; it.increment(error)) {
                const auto& path = it->path();
                if (path.extension() != L".lua" || !it->is_regular_file(error))
                    continue;
                auto relative = path.lexically_relative(root);
                relative.replace_extension();
                const auto module = relative.generic_u8string();
                const auto name = path.stem().u8string();
                if (name.size() > 2 && name.compare(0, 2, "IS") == 0)
                    index(modules, name, module);
                std::ifstream source(path);
                std::string line;
                std::smatch match;
                while (std::getline(source, line)) {
                    if (line.compare(0, 2, "IS") == 0 && std::regex_search(line, match, declaredClass))
                        index(declarations, match[1].str(), module);
                }
            }
        }
        for (const auto& [name, module] : declarations)
            modules.insert_or_assign(name, module);
        return modules;
    }

    static const char* stockLootModule(std::string_view name)
    {
        if (name == "items/distributions") return "Distributions";
        if (name == "items/suburbsdistributions") return "SuburbsDistributions";
        if (name == "items/proceduraldistributions") return "ProceduralDistributions";
        if (name == "vehicles/vehicledistributions") return "VehicleDistributions";
        return nullptr;
    }

    static void instructionLimit(lua_State* l, lua_Debug*)
    {
        if (--host(l).budget <= 0)
            luaL_error(l, "Lua startup instruction budget exceeded");
    }

    void begin()
    {
        budget = 80000;
        commandsAtStart = commands.size();
        setInstructionHook(state.get(), instructionLimit, 10000);
    }

    // Dispatch holds a shared snapshot. Append-only edits can be undone by
    // truncating one list. A removal also needs its old ordering and references.
    Listeners& editCallbacks(Events::value_type& event, bool removing)
    {
        ++callbacksRevision;
        auto& list = event.second;
        auto& undo = previousCallbacks.try_emplace(event.first, ListenerUndo{list->size(), {}}).first->second;
        if (removing && undo && !undo->beforeRemoval)
            undo->beforeRemoval = list;
        if (list.use_count() > 1)
            list = std::make_shared<Listeners>(*list);
        return *list;
    }

    bool finish(bool ok, const char* name, bool startup = true, CallbackStatus* repeated = nullptr, bool clearHook = true)
    {
        lua_State* l = state.get();
        if (clearHook)
            setInstructionHook(l, nullptr, 0);
        const bool changedLoot = loot && loot->changed(l);
        const bool accepted = ok && (!changedLoot || loot->capture(l, items, startup));
        if (startup) {
            if (auto* recipes = activeCraftRecipes())
                recipes->finishEdits(accepted);
        }
        if (accepted) {
            items.commit(true, liveGameContext);
            if (!repeated || !repeated->reportedSuccess) {
                log("Lua executed", name);
                noteLoad("lua", name, true);
                if (repeated)
                    repeated->reportedSuccess = true;
            }
        }
        else {
            items.discard();
            clearCommands(commandsAtStart);
            const char* failure = !ok ? lua_tostring(l, -1) : loot->error().c_str();
            if (!failure)
                failure = "Lua error without a message";
            if (!repeated || repeated->firstFailure(failure)) {
                log(name, failure);
                noteLoad("lua", name, false, failure);
            }
            if (changedLoot)
                loot->restore(l);
            if (!previousCallbacks.empty()) {
                lua_rawgeti(l, LUA_REGISTRYINDEX, eventsRef);
                for (auto& [key, undo] : previousCallbacks) {
                    if (!undo) {
                        lua_pushlstring(l, key.data(), key.size());
                        lua_pushnil(l);
                        lua_rawset(l, -3);
                        events.erase(key);
                    } else {
                        auto& list = events.at(key);
                        if (undo->beforeRemoval)
                            list = std::move(undo->beforeRemoval);
                        if (list->size() != undo->originalSize)
                            list->resize(undo->originalSize);
                    }
                }
                lua_pop(l, 1);
            }
            if (previousSimulationSystems)
                simulationSystems = std::move(*previousSimulationSystems);
            for (const auto& module : loadedThisCall) {
                const auto entry = loaded.find(module);
                luaL_unref(l, LUA_REGISTRYINDEX, entry->second);
                loaded.erase(entry);
            }
        }
        previousCallbacks.clear();
        previousSimulationSystems.reset();
        loadedThisCall.clear();
        return accepted;
    }

    LuaCraftCallbackRunner recipeCallbackRunner()
    {
        return [this](lua_State* l, int arguments, int results, const char* source) {
            if (l != state.get() || lua_gethook(l)) {
                lua_pop(l, arguments + 1);
                lua_pushliteral(l, "Recipe callback would reenter an active Lua transaction");
                return LUA_ERRRUN;
            }
            auto& repeated = recipeCallbackStatus.try_emplace(source).first->second;
            begin();
            const auto status = lua_pcall(l, arguments, results, 0);
            const auto accepted = finish(status == LUA_OK, source, false, &repeated);
            if (status != LUA_OK || accepted)
                return status;
            lua_pop(l, results);
            lua_pushliteral(l, "Recipe callback changes were rolled back");
            return LUA_ERRRUN;
        };
    }

    void dispatchRecipeCallbacks()
    {
        auto* l = state.get();
        auto run = recipeCallbackRunner();
        dispatchDryingRecipeCallbacks(l, inventory, run);
        playerInstance(l);
        dispatchHandcraftRecipeCallbacks(l, inventory, -1, run);
        lua_pop(l, 1);
    }

    static int forwardStockCraftAction(lua_State* l)
    {
        const auto arguments = lua_gettop(l);
        lua_pushvalue(l, lua_upvalueindex(1));
        lua_insert(l, 1);
        lua_call(l, arguments, LUA_MULTRET);
        return lua_gettop(l);
    }

    static int stockInventoryCraft(lua_State* l)
    {
        const bool contextual = lua_toboolean(l, lua_upvalueindex(2));
        int validPlayer = 0;
        lua_Integer player = -1;
        if (contextual && lua_istable(l, 1)) {
            lua_getfield(l, 1, "player");
            player = lua_tointegerx(l, -1, &validPlayer);
            lua_pop(l, 1);
        } else if (!contextual) {
            player = lua_tointegerx(l, 3, &validPlayer);
        }
        if (!validPlayer || player != 0)
            return forwardStockCraftAction(l);

        auto& bridge = host(l);
        const auto id = bridge.inventory.liveItemId(l, contextual ? 2 : 1);
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        const auto item = id ? nativeInventoryItem(image, *id) : std::nullopt;
        if (!item)
            return forwardStockCraftAction(l);
        const auto name = bridge.items.scriptText(item->type, ItemTextField::DoubleClickRecipe);
        if (name.empty())
            return forwardStockCraftAction(l);

        if (contextual) {
            const auto enabled = [&](ItemTextField field) {
                const auto value = bridge.items.scriptText(item->type, field);
                return value.size() == 4 && std::equal(value.begin(), value.end(), "true",
                    [](unsigned char left, char right) { return std::tolower(left) == right; });
            };
            // Normal items with an explicit recipe reach this action after the stock
            // equip, drink, bandage, map, reading, and activation cases.
            if (bridge.items.itemType(item->type) != "base:normal" || bridge.items.hasFluidContainer(item->type) ||
                enabled(ItemTextField::CanBandage) || enabled(ItemTextField::CanBeActivated))
                return forwardStockCraftAction(l);
        } else {
            if (lua_toboolean(l, 4) || !lua_isnoneornil(l, 5) || !luaL_testudata(l, 2, "pzre.CraftRecipe"))
                return forwardStockCraftAction(l);
            lua_getiuservalue(l, 2, 1);
            size_t length = 0;
            const auto* selected = lua_tolstring(l, -1, &length);
            const bool matches = selected && std::string_view(selected, length) == localCraftRecipeName(name);
            lua_pop(l, 1);
            if (!matches)
                return forwardStockCraftAction(l);
        }

        const bool queued = NativeCraftActionFrame::queueCraftForItem(worldSaveState().revision, name, *id);
        noteLoad("recipe", std::string(name).c_str(), queued, queued ? "queued from inventory with the selected item" :
            "the selected inventory item could not be queued");
        return 0;
    }

    static void bindStockCraftAction(lua_State* l, std::string_view module)
    {
        const bool contextual = module == "ISUI/ISInventoryPane";
        if (!fiveAcLayout() || (!contextual && module != "ISUI/ISInventoryPaneContextMenu"))
            return;
        lua_getglobal(l, contextual ? "ISInventoryPane" : "ISInventoryPaneContextMenu");
        if (lua_istable(l, -1)) {
            const char* field = contextual ? "doContextualDblClick" : "OnNewCraft";
            lua_getfield(l, -1, field);
            if (lua_isfunction(l, -1)) {
                lua_pushboolean(l, contextual);
                lua_pushcclosure(l, stockInventoryCraft, 2);
                lua_setfield(l, -2, field);
            } else {
                lua_pop(l, 1);
            }
        }
        lua_pop(l, 1);
    }

    static int stockHotbarEquip(lua_State* l)
    {
        const int arguments = lua_gettop(l);
        const auto& inventory = host(l).inventory;
        if (f95Layout()) {
            if (const auto item = inventory.liveItemId(l, 2)) {
                const auto flag = [&](const char* method) {
                    lua_getfield(l, 2, method);
                    lua_pushvalue(l, 2);
                    lua_call(l, 1, 1);
                    const bool result = lua_toboolean(l, -1) != 0;
                    lua_pop(l, 1);
                    return result;
                };
                const bool twoHands = flag("isTwoHandWeapon");
                const bool primary = twoHands || flag("IsWeapon");
                const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
                const bool primaryFree = !nativePlayerHand(image, false) && nativePlayerHand(image, true);
                if (queueNativeHotbarEquipment(image, inventory.gameContext(), *item, primary || primaryFree, twoHands))
                    return 0;
            }
        }
        lua_pushvalue(l, lua_upvalueindex(1));
        lua_insert(l, 1);
        lua_call(l, arguments, LUA_MULTRET);
        return lua_gettop(l);
    }

    static int stockInventoryTransfer(lua_State* l)
    {
        const int arguments = lua_gettop(l);
        if (luaL_testudata(l, 2, "pzre.Player")) {
            checkedPlayer(l, 2);
            if (host(l).inventory.transferStockItem(l))
                return 1;
        }
        lua_pushvalue(l, lua_upvalueindex(1));
        lua_insert(l, 1);
        lua_call(l, arguments, LUA_MULTRET);
        return lua_gettop(l);
    }

    // One published script computes a numeric multiplier and later indexes it as a
    // table. Restrict this repair to that exact revision, even across line endings.
    // Other files with the same module name exist and use different expressions.
    static void normalizeDistributionSource(std::string& body, const std::string& key)
    {
        uint64_t fingerprint = 14695981039346656037ULL;
        for (unsigned char c : body)
            if (c != '\r')
                fingerprint = (fingerprint ^ c) * 1099511628211ULL;
        if (fingerprint != 0xf0cc5e13ca4f3a60ULL)
            return;
        auto repair = [&](std::string_view from, std::string_view to) {
            size_t pos = 0;
            while ((pos = body.find(from, pos)) != std::string::npos) {
                body.replace(pos, from.size(), to);
                pos += to.size();
            }
        };
        repair("EuroArmsBoosted.Rate", "EuroArmsBoosted");
        repair("Base.Base.", "Base.");
        log("Applied Zevon legacy loot compatibility in memory (numeric rates and item IDs)", key.c_str());
    }

    bool load(lua_State* l, const LuaSource& source, const std::string& key)
    {
        const auto already = loaded.find(key);
        if (already != loaded.end()) {
            lua_rawgeti(l, LUA_REGISTRYINDEX, already->second);
            return true;
        }
        if (current.find(key) != current.end()) {
            lua_pushnil(l);
            return true;
        }
        const LuaCallbackTimingScope timing("Load", key);
        std::ifstream file(source.path, std::ios::binary | std::ios::ate);
        if (!file) {
            lua_pushfstring(l, "cannot open selected Lua module: %s", source.module.c_str());
            return false;
        }
        const auto size = static_cast<std::streamoff>(file.tellg());
        if (size < 0 || !file.seekg(0)) {
            lua_pushfstring(l, "cannot measure selected Lua module: %s", source.module.c_str());
            return false;
        }
        std::string body(static_cast<size_t>(size), '\0');
        if (!file.read(body.data(), size)) {
            lua_pushfstring(l, "cannot read selected Lua module: %s", source.module.c_str());
            return false;
        }
        if (body.compare(0, 3, "\xef\xbb\xbf") == 0)
            body.erase(0, 3);
        if (source.module == "Items/Distributions_Antiques")
            normalizeDistributionSource(body, key);
        const std::string label = "@" + key;
        if (loadStockLua(l, body, label.c_str()) != LUA_OK)
            return false;
        current.insert(key);
        const int status = javaLua ? loadThroughJava(l, key) : lua_pcall(l, 0, 1, 0);
        current.erase(key);
        if (status != LUA_OK)
            return false;
        if (source.module == "FadedJavaLoaderBridge/FJLBridge_Shared")
            notifyFjlBridge(l);
        if ((f95Layout() || eightELayout()) && source.module == "ISUI/ISLayoutManager") {
            // Mods can load the stock layout manager before registering a window.
            // Initialize its saved layouts even if a native-world save happens first.
            if (lua_getglobal(l, "ISLayoutManager") == LUA_TTABLE) {
                lua_getfield(l, -1, "ReadIni");
                lua_remove(l, -2);
                if (lua_isfunction(l, -1)) {
                    if (lua_pcall(l, 0, 0, 0) != LUA_OK) {
                        lua_remove(l, -2);
                        return false;
                    }
                } else {
                    lua_pop(l, 1);
                }
            } else {
                lua_pop(l, 1);
            }
        }
        bindStockCraftAction(l, source.module);
        if ((f95Layout() || eightELayout()) && source.module == "TimedActions/ISTransferAction" &&
            source.path == stockLuaRoot / "shared" / "TimedActions" / "ISTransferAction.lua") {
            if (lua_getglobal(l, "ISTransferAction") == LUA_TTABLE) {
                lua_getfield(l, -1, "transferItem");
                if (lua_isfunction(l, -1)) {
                    lua_pushcclosure(l, stockInventoryTransfer, 1);
                    lua_setfield(l, -2, "transferItem");
                } else {
                    lua_pop(l, 1);
                }
            }
            lua_pop(l, 1);
        }
        if (f95Layout() && source.module == "Hotbar/ISHotbar" &&
            source.path == stockLuaRoot / "client" / "Hotbar" / "ISHotbar.lua") {
            if (lua_getglobal(l, "ISHotbar") == LUA_TTABLE) {
                lua_getfield(l, -1, "equipItem");
                if (lua_isfunction(l, -1)) {
                    lua_pushcclosure(l, stockHotbarEquip, 1);
                    lua_setfield(l, -2, "equipItem");
                } else
                    lua_pop(l, 1);
            }
            lua_pop(l, 1);
        }
        if (lua_isnil(l, -1)) {
            lua_pop(l, 1);
            lua_pushboolean(l, 1);
        }
        lua_pushvalue(l, -1);
        loaded.emplace(key, luaL_ref(l, LUA_REGISTRYINDEX));
        loadedThisCall.push_back(key);
        return true;
    }

    LuaHeap heap;
    std::unique_ptr<lua_State, decltype(&lua_close)> state;
    std::shared_ptr<ItemEdits> itemOwner;
    ItemEdits& items;
    std::shared_ptr<LootEdits> loot;
    std::vector<std::string> activeMods;
    Listeners deferredWorldInit;
    std::vector<LuaSource> plan;
    fs::path stockLuaRoot;
    fs::path wardrobeFile;
    fs::path luaCacheRoot;
    UiText uiText;
    LuaUiAssets uiAssets;
    AnimationLookup animationLookup;
    LuaKeyboard keyboard;
    LuaGrid grid;
    LuaMapObjects mapObjects;
    std::unordered_map<std::string, CallbackStatus> mapObjectStatus;
    std::unordered_map<std::string, CallbackStatus> recipeCallbackStatus;
    FpeSimulation simulation;
    SimulationSystems simulationSystems;
    std::optional<SimulationSystems> previousSimulationSystems;
    float worldFrameSeconds = 0;
    PlayerSpeech speech;
    void* liveGameContext = nullptr;
    LuaAnimals animals;
    LuaGlobalObjects globalObjects;
    LuaSkills skills;
    LuaTraits traits;
    LuaBodyDamage bodyDamage;
    LuaVitals vitals;
    LuaInventory inventory;
    std::unordered_map<std::string, const LuaSource*> sources;
    bool stockIndexed = false;
    std::unordered_map<std::string, LuaSource> stockSources;
    std::unordered_set<const LuaSource*> validatedStock;
    std::unordered_map<std::string, std::string> moduleNames;
    std::optional<std::unordered_map<std::string, std::string>> stockUiModules;
    std::unordered_map<std::string, std::string> moduleSuffixes;
    std::unordered_map<std::string, int> loaded;
    std::vector<std::string> loadedThisCall;
    std::unordered_set<std::string> current;
    Events events;
    uint64_t callbacksRevision = 0;
    // A null entry means the event itself was declared during this call.
    std::map<std::string, std::optional<ListenerUndo>, std::less<>> previousCallbacks;
    int eventsRef = LUA_NOREF;
    int menuFactory = LUA_NOREF;
    std::vector<int> menuRefs;
    std::vector<int> commands;
    size_t commandsAtStart = 0;
    CallbackStatus clientCommandStatus;
    CallbackStatus timedActionsStatus;
    int timedActionsStep = LUA_NOREF;
    int timedActionsClear = LUA_NOREF;
    lua_Integer luaActionCount = 0;
    std::optional<PlayerState> player;
    std::optional<uint64_t> boundWorld;
    bool openedWorld = false;
    bool recipeCallbacksReady = false;
    bool newWorld = true;
    bool mainMenuEntered = false;
    UiScene stockUiScene = UiScene::World;
    WindowSize uiWindowSize;
    bool unmappedEntered = false;
    bool modNoticeShown = false;
    bool modSurfaceShown = false;
    int lastUiMouseX = 0;
    int lastUiMouseY = 0;
    bool replaceNativeUi = false;
    bool classicVanillaUi = false;
    volatile char* nightVision = nullptr;
    bool ownsNightVision = false;
    bool refreshClothes = false;
    bool refreshingClothes = false;
    fs::path userLuaRoot;
    inline static char clockKey;
    int playerRef = LUA_NOREF;
    lua_Integer playerGeneration = 0;
    lua_Integer worldTicks = 0;
    int budget = 0;
    // GameTime's helicopter day. The fork has no stock helicopter event, which reads as one parked on a day no
    // world reaches; setHelicopterDay (how stock and mods park or move it) changes only this value.
    lua_Integer helicopterDay = 2147483647;
    bool closing = false;
    bool seeDesignationZone = false;
    std::optional<uint64_t> cleanInventory;
    bool sittingOnFurniture = false;
    bool playerKillDone = false;
    bool javaLua = false;
    LuaPhase activePhase = LuaPhase::Registry;
};

class LuaSessionMutex {
public:
    void lock()
    {
        mutex.lock();
        heldByCaller = true;
    }

    bool try_lock() noexcept
    {
        // Native simulation can request a Lua recipe test from a callback on this same thread.
        if (heldByCaller || !mutex.try_lock())
            return false;
        heldByCaller = true;
        return true;
    }

    void unlock() noexcept
    {
        heldByCaller = false;
        mutex.unlock();
    }

private:
    std::mutex mutex;
    inline static thread_local bool heldByCaller = false;
};

LuaSessionMutex sessionLock;
std::unique_ptr<LuaHost> session;
// closeLua() ends the session while the game is still up. A process that exits without it reaches the CRT's
// static destructors after the game has destroyed its JVM, and ~LuaHost would call through that JVM
// (JavaVM::GetEnv on a cleared function table). Declared after session, this runs first and leaves the
// session to the OS, which frees the process's memory anyway.
struct ReleaseSessionAtExit {
    ~ReleaseSessionAtExit() { (void)session.release(); }
} releaseSessionAtExit;

struct LuaSessionInputs {
    const Config& config;
    std::shared_ptr<ItemEdits> items;
    std::shared_ptr<LootEdits> loot;
    fs::path wardrobe;
    std::shared_ptr<const SandboxView> sandbox;

    std::unique_ptr<LuaHost> create() const
    {
        return std::make_unique<LuaHost>(config, items, loot, wardrobe, sandbox.get());
    }
};

std::optional<LuaSessionInputs> sessionInputs;

// LegacyBoot.startLua runs on the JVM worker. FJL and ZombieBuddy continue
// writing exports to that same state after the callback returns. Keep it
// private until LegacyBoot.run returns, including the Java exception path.
struct StartingLuaSession {
    std::optional<LuaSessionInputs> inputs;
    std::unique_ptr<LuaHost> host;
};
thread_local StartingLuaSession* startingLua = nullptr;

void reloadLuaForWorld(bool playerReady, bool playing, UiScene scene, void* context)
{
    if ((!fiveAcLayout() && !f95Layout() && !eightELayout()) || !session ||
            !session->needsWorldReload(playerReady, playing, scene))
        return;
    runFjlWorldFrame(false, false);
    profileWorldEntry();
    session->retireWorldUi();
    session.reset();
    clearForkClick();
    clearAnimationVariables();
    clearDryingCraftCompletions();
    clearHandcraftCompletions();

    auto& inputs = *sessionInputs;
    inputs.items->resetLuaEdits(context);
    if (inputs.loot)
        inputs.loot->resetLuaRegistration();
    auto ready = inputs.create();
    if (auto* recipes = activeCraftRecipes())
        recipes->reloadLuaRegistration([&] { ready->boot(true); });
    else
        ready->boot(true);
    // A direct world load can bypass the native menu frame. Stock Lua still
    // registers its menu options before entering the next world.
    ready->menuFrame(false, 0.f);
    session = std::move(ready);
    log("Reloaded the shared Lua environment for a world transition");
    noteLoad("runtime", "Lua world transition", true, "selected scripts and embedded FJL rebound");
}

bool testNativeDryingRecipe(const DryingCraftTest& selected, const unsigned char* image, void* context)
{
    const std::unique_lock guard(sessionLock, std::try_to_lock);
    return guard.owns_lock() && session && session->testDryingRecipe(selected, image, context);
}
}

void pushLocalLuaPlayer(lua_State* l)
{
    LuaHost::pushLocalPlayer(l);
}

std::optional<uint32_t> liveLuaItemId(lua_State* l, int index) noexcept
{
    return LuaHost::liveItemId(l, index);
}

bool pushLiveLuaItem(lua_State* l, uint32_t id)
{
    return LuaHost::pushItemById(l, id);
}

std::optional<uint32_t> liveLuaZombieId(lua_State* l, int index)
{
    return LuaHost::liveZombieId(l, index);
}

bool pushLiveLuaZombie(lua_State* l, uint32_t id)
{
    return LuaHost::pushZombieById(l, id);
}

bool pushLiveLuaSquare(lua_State* l, int x, int y, int z)
{
    return LuaHost::pushSquareByCoordinates(l, x, y, z);
}

void pushLuaActorState(lua_State* l, const char* name)
{
    if (!name) {
        lua_pushnil(l);
        return;
    }
    lua_rawgetp(l, LUA_REGISTRYINDEX, &animationStateKey);
    lua_getfield(l, -1, name);
    lua_remove(l, -2);
}

std::pair<int, int> checkLuaCardinal(lua_State* l, int argument)
{
    argument = lua_absindex(l, argument);
    luaL_checktype(l, argument, LUA_TTABLE);
    lua_getfield(l, argument, "x");
    lua_getfield(l, argument, "y");
    int xIsInteger = 0;
    int yIsInteger = 0;
    const auto dx = lua_tointegerx(l, -2, &xIsInteger);
    const auto dy = lua_tointegerx(l, -1, &yIsInteger);
    lua_pop(l, 2);
    luaL_argcheck(l, xIsInteger && yIsInteger && dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1 &&
        (dx == 0) != (dy == 0), argument, "expected a cardinal IsoDirections value");
    return {static_cast<int>(dx), static_cast<int>(dy)};
}

void runLua(const Config& config, std::shared_ptr<ItemEdits> items, std::shared_ptr<LootEdits> loot,
    const fs::path& wardrobe, std::shared_ptr<const SandboxView> sandbox)
{
    if (!config.lua.empty() || config.classicVanillaUi || ((f95Layout() || eightELayout()) && config.legacyJava) ||
        (townWorldLayout() && !config.stockLuaRoot.empty()) ||
        (sandbox && !sandbox->defaults.empty())) {
        const std::lock_guard guard(sessionLock);
        LuaSessionInputs inputs{config, std::move(items), std::move(loot), wardrobe, std::move(sandbox)};
        const ModLuaBoot boot;
        auto ready = inputs.create();
        ready->boot();
        if (startingLua) {
            startingLua->inputs.emplace(std::move(inputs));
            startingLua->host = std::move(ready);
        } else {
            sessionInputs.emplace(std::move(inputs));
            session = std::move(ready);
        }
        if (fiveAcLayout()) {
            clearDryingCraftCompletions();
            clearHandcraftCompletions();
            setNativeDryingRecipeTest(testNativeDryingRecipe);
        }
    }
}

void closeLua()
{
    const std::lock_guard guard(sessionLock);
    if (fiveAcLayout()) {
        setNativeDryingRecipeTest(nullptr);
        clearDryingCraftCompletions();
        clearHandcraftCompletions();
    }
    if (session) {
        session.reset();
        finishLuaApiTrace();
        log("Lua session closed after the final save");
    }
    sessionInputs.reset();
}

void addLuaWardrobeRules(std::optional<std::string>& asset)
{
    const std::lock_guard guard(sessionLock);
    if (session) {
        try {
            session->mergeWardrobe(asset);
        }
        catch (const std::exception& error) {
            log("Lua wardrobe rules unavailable", error.what());
        }
    }
}

void runLuaWorldFrame(std::optional<PlayerState> player, bool playing, const unsigned char* image, void* context,
    bool renderModUi, float seconds, const std::vector<ZombieUpdateBatch>* zombieUpdates, UiScene uiScene)
{
    if (devDebugEnabled()) {
        const float px = player ? player->x : 0.0f;
        const float py = player ? player->y : 0.0f;
        const float pz = player ? player->z : 0.0f;
        devDebugHeartbeat(px, py, pz, playing, static_cast<int>(uiScene));
    }
    // A first frame can acknowledge thousands of listeners. Keep failures
    // immediate, but write successes together instead of reopening loaded.tsv.
    const LuaLoadBatch reportBatch;
    const std::lock_guard guard(sessionLock);
    reloadLuaForWorld(player.has_value(), playing, uiScene, context);
    if (session)
        session->worldFrame(player, playing, image, context, renderModUi, seconds, true, zombieUpdates, uiScene);
    else if ((ef4Layout() || deb8Layout() || f95Layout() || eightELayout()) && image && player && playing)
        runFjlWorldFrame(true, true);
}

bool wantsLuaZombieUpdates() noexcept
{
    const std::unique_lock guard(sessionLock, std::try_to_lock);
    return guard.owns_lock() && session && session->hasZombieUpdateListeners();
}

void runLuaJavaWorldCallback(const unsigned char* image, void* context, const PlayerState* position,
    void (*callback)(void*), void* argument)
{
    const std::lock_guard guard(sessionLock);
    if (position)
        reloadLuaForWorld(true, true, UiScene::None, context);
    if (session)
        session->javaWorldCallback(image, context, position, callback, argument);
    else
        callback(argument);
}

jbyteArray runLegacyJavaBoot(JNIEnv* env, jclass type, jmethodID method, jstring path)
{
    StartingLuaSession pending;
    startingLua = &pending;
    // No session lock across the Java call. The startup callback takes it and
    // the game can continue pumping window events without touching this state.
    const auto result = static_cast<jbyteArray>(env->CallStaticObjectMethod(type, method, path));
    startingLua = nullptr;
    if (pending.host) {
        const std::lock_guard guard(sessionLock);
        sessionInputs.emplace(std::move(*pending.inputs));
        session = std::move(pending.host);
        log("Lua session published after legacy Java startup");
    }
    return result;
}

void runJavaModBoot(JNIEnv* env, jclass type, jmethodID method, const jvalue* arguments)
{
    const std::lock_guard guard(sessionLock);
    if (session)
        session->javaModBoot(env, type, method, arguments);
    else
        env->CallStaticVoidMethodA(type, method, arguments);
}

void readAnimalVisuals(std::vector<AnimalVisual>& visuals)
{
    const std::unique_lock guard(sessionLock, std::try_to_lock);
    if (guard.owns_lock() && session)
        session->getAnimalVisuals(visuals);
}

void runLuaMainMenuFrame(bool renderModUi, float seconds)
{
    const std::lock_guard guard(sessionLock);
    if (session)
        session->menuFrame(renderModUi, seconds);
}

void clearLuaBrandMenu()
{
    const std::unique_lock guard(sessionLock, std::try_to_lock);
    if (guard.owns_lock() && session)
        session->clearBrandMenu();
}

void runLuaUnmappedFrame()
{
    const std::lock_guard guard(sessionLock);
    if (session)
        session->unmappedFrame();
}

std::string captureLuaWorldSave(const unsigned char* image, void* context, std::string& populationCheckpoint)
{
    const std::lock_guard guard(sessionLock);
    return session ? session->captureSave(image, context, populationCheckpoint) : std::string{};
}

namespace {
std::string hotbarField(std::string text)
{
    for (char& ch : text) {
        if (ch == '|' || ch == ',' || ch == '=' || ch == '\n' || ch == '\r' || ch == '\t')
            ch = ' ';
    }
    return text;
}

std::vector<std::string> hotbarSplit(std::string_view text, char separator)
{
    std::vector<std::string> parts;
    std::string part;
    for (const char ch : text) {
        if (ch == separator) {
            parts.push_back(part);
            part.clear();
        }
        else
            part.push_back(ch);
    }
    parts.push_back(part);
    return parts;
}

std::string hotbarLocationId(const std::string& name)
{
    std::string id;
    id.reserve(name.size());
    for (const unsigned char ch : name) {
        if (ch == ' ')
            id.push_back('_');
        else
            id.push_back(static_cast<char>(std::tolower(ch)));
    }
    return id;
}
}

std::string mergedHotbar(std::string forkText)
{
    std::unique_lock lock(sessionLock, std::try_to_lock);
    if (lock.owns_lock() && session)
        session->refreshHotbar();
    struct Slot {
        std::string type;
        std::string name;
        std::string animset;
        bool replacement = false;
        std::vector<std::pair<std::string, std::string>> attachments;
    };
    std::vector<Slot> slots;
    std::vector<std::pair<std::string, std::string>> locations;
    std::string line;
    for (size_t index = 0; index <= forkText.size(); ++index) {
        if (index == forkText.size() || forkText[index] == '\n') {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            const auto kind = line.substr(0, line.find(' '));
            const auto body = kind.size() < line.size() ? line.substr(kind.size() + 1) : std::string();
            const auto fields = hotbarSplit(body, '|');
            if (kind == "slot" && fields.size() >= 3) {
                Slot slot;
                slot.type = fields[0];
                slot.name = fields[1];
                slot.animset = fields[2];
                if (fields.size() >= 4) {
                    for (const auto& pair : hotbarSplit(fields[3], ',')) {
                        const auto equal = pair.find('=');
                        if (equal != std::string::npos && equal > 0)
                            slot.attachments.emplace_back(pair.substr(0, equal), pair.substr(equal + 1));
                    }
                }
                slots.push_back(std::move(slot));
            }
            else if (kind == "replace" && !fields.empty()) {
                Slot slot;
                slot.replacement = true;
                slot.type = fields[0];
                if (fields.size() >= 2) {
                    for (const auto& pair : hotbarSplit(fields[1], ',')) {
                        const auto equal = pair.find('=');
                        if (equal != std::string::npos && equal > 0)
                            slot.attachments.emplace_back(pair.substr(0, equal), pair.substr(equal + 1));
                    }
                }
                slots.push_back(std::move(slot));
            }
            else if (kind == "loc" && fields.size() >= 2)
                locations.emplace_back(fields[0], fields[1]);
            line.clear();
        }
        else
            line.push_back(forkText[index]);
    }
    auto findSlot = [&](const std::string& type, bool replacement) -> Slot* {
        for (auto& slot : slots) {
            if (slot.replacement == replacement && slot.type == type)
                return &slot;
        }
        return nullptr;
    };
    for (const auto& mod : LuaHost::storedHotbar().slots) {
        Slot* slot = findSlot(mod.type, mod.replacement);
        if (!slot) {
            slots.push_back({});
            slot = &slots.back();
            slot->type = mod.type;
            slot->replacement = mod.replacement;
        }
        if (!mod.name.empty())
            slot->name = mod.name;
        if (!mod.animset.empty())
            slot->animset = mod.animset;
        for (const auto& attachment : mod.attachments) {
            const auto found = std::find_if(slot->attachments.begin(), slot->attachments.end(),
                [&](const auto& pair) { return pair.first == attachment.first; });
            if (found == slot->attachments.end())
                slot->attachments.push_back(attachment);
            else
                found->second = attachment.second;
        }
    }
    for (const auto& location : LuaHost::storedHotbar().locations) {
        const auto found = std::find_if(locations.begin(), locations.end(),
            [&](const auto& pair) { return pair.first == location.first; });
        if (found == locations.end())
            locations.push_back(location);
        else
            found->second = location.second;
    }
    for (const auto& slot : slots) {
        for (const auto& attachment : slot.attachments) {
            if (attachment.second == "null" || attachment.second.empty())
                continue;
            const auto found = std::find_if(locations.begin(), locations.end(),
                [&](const auto& pair) { return pair.first == attachment.second; });
            if (found == locations.end())
                locations.emplace_back(attachment.second, hotbarLocationId(attachment.second));
        }
    }
    std::string text = "# Workshop Bridge hotbar. Mod attachments override the fork.\n";
    auto writeAttachments = [](const std::vector<std::pair<std::string, std::string>>& attachments) {
        std::string body;
        for (const auto& attachment : attachments) {
            if (!body.empty())
                body.push_back(',');
            body += hotbarField(attachment.first);
            body.push_back('=');
            body += hotbarField(attachment.second);
        }
        return body;
    };
    for (const auto& slot : slots) {
        if (slot.replacement)
            continue;
        text += "slot ";
        text += hotbarField(slot.type);
        text.push_back('|');
        text += hotbarField(slot.name.empty() ? slot.type : slot.name);
        text.push_back('|');
        text += hotbarField(slot.animset.empty() ? "back" : slot.animset);
        text.push_back('|');
        text += writeAttachments(slot.attachments);
        text.push_back('\n');
    }
    for (const auto& slot : slots) {
        if (!slot.replacement)
            continue;
        text += "replace ";
        text += hotbarField(slot.type);
        text.push_back('|');
        text += writeAttachments(slot.attachments);
        text.push_back('\n');
    }
    for (const auto& location : locations) {
        text += "loc ";
        text += hotbarField(location.first);
        text.push_back('|');
        text += hotbarField(location.second);
        text.push_back('\n');
    }
    return text;
}
}
