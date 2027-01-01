#pragma once
struct lua_State;

#include <filesystem>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pzre {
namespace fs = std::filesystem;
struct ItemIdentity {
    std::string module;
    std::string type;
};
using ItemModules = std::map<std::string, ItemIdentity, std::less<>>;
using ItemTags = std::map<std::string, std::vector<std::string>, std::less<>>;
using UnbakedItemNames = std::set<std::string, std::less<>>;
enum class ItemTextField { DoubleClickRecipe, Tooltip, CanBandage, CanBeActivated,
    AmmoType, MaxAmmo, AmmoBox, MagazineType, Ranged, PartType, MountOn };
enum class ItemNumberField { Capacity, WeightReduction, RunSpeedModifier, ConditionMax, ConditionLowerChanceOneIn,
    LightStrength, LightDistance, CombatSpeedModifier };
using ItemTextFields = std::map<ItemTextField, std::string>;
using ItemTexts = std::map<std::string, ItemTextFields, std::less<>>;
using ScriptProperties = std::map<std::string, std::string, std::less<>>;
using ItemProperties = std::map<std::string, ScriptProperties, std::less<>>;

enum class LuaPhase { Registry, Shared, Client, Server, All };

struct LuaSource {
    std::string module;
    fs::path path;
    LuaPhase phase = LuaPhase::All;
};

struct Config {
    fs::path profilePath;
    fs::path javaHome;
    std::string javaMath;
    std::filesystem::path zombieBuddyApi;
    fs::path stockLuaRoot;
    fs::path translations;
    std::string language = "EN";
    // Project Zomboid's own Zomboid\Lua folder: read-only fallback for GameFile (layout.ini, keys, mod options).
    fs::path userLuaRoot;
    std::string stockVersion;
    std::vector<std::string> activeMods;
    std::map<fs::path, std::string> modRoots;
    std::map<std::string, std::string> modVersions;
    std::multimap<std::string, std::string, std::less<>> modStorageAliases;
    std::vector<fs::path> mediaRoots;
    std::map<std::string, std::string> sandboxOverrides;
    std::map<std::string, int> outfitTemplates;
    std::map<std::string, int> bumpEvents;
    std::vector<LuaSource> lua;
    std::vector<LuaSource> characterPreview;
    std::vector<fs::path> jars;
    std::vector<std::pair<std::string, std::string>> javaSkips;
    std::unordered_map<std::string, std::string> bakedAssets;
    ItemModules itemModules;
    ItemTags itemTags;
    ItemTexts itemTexts;
    ItemProperties itemProperties;
    std::map<std::string, std::string, std::less<>> modelScripts;
    UnbakedItemNames unbakedItems;
    bool legacyJava = false;
    bool viewpoint = false;
    bool replaceNativeUi = false;
    bool classicVanillaUi = false;
};

class ItemEdits {
public:
    explicit ItemEdits(const unsigned char* image, const ItemModules& modules = {}, void* context = nullptr);
    bool available() const noexcept { return !items.empty(); }
    const std::vector<std::string_view>& names() const noexcept { return itemNames; }
    std::optional<std::string_view> name(std::string_view id) const noexcept;
    std::optional<uint16_t> nativeIndex(std::string_view id) const noexcept;
    std::string_view nativeName(uint16_t index) const noexcept
    {
        return index < nativeItemNames.size() ? nativeItemNames[index] : std::string_view{};
    }
    bool hasFluidContainer(std::string_view id) const noexcept;
    bool isUnbaked(std::string_view id) const noexcept;
    std::optional<std::string_view> displayName(std::string_view id) const noexcept;
    std::string_view category(std::string_view id) const noexcept;
    std::string_view displayCategory(std::string_view id) const noexcept;
    std::string_view itemType(std::string_view id) const noexcept;
    std::optional<uint8_t> kind(std::string_view id) const noexcept;
    void readCatalog(const fs::path& file, const ItemTags& declared, const UnbakedItemNames& unbaked = {},
        const ItemTexts& texts = {}, const ItemProperties& properties = {});
    bool hasTag(std::string_view id, std::string_view tag) const noexcept;
    std::vector<std::string> tags(std::string_view id) const;
    bool addTag(std::string_view id, std::string_view tag);
    std::string_view clothingName(std::string_view id) const noexcept;
    std::string_view itemForClothing(std::string_view clothing) const noexcept;
    std::string_view moduleName(std::string_view name) const noexcept;
    std::string_view typeName(std::string_view name) const noexcept;
    std::optional<float> get(std::string_view id) const noexcept;
    bool set(std::string_view id, double weight);
    bool setDisplayCategory(std::string_view id, std::string_view category);
    std::string_view scriptText(std::string_view id, ItemTextField field) const noexcept;
    bool setScriptText(std::string_view id, ItemTextField field, std::string_view value);
    std::optional<double> scriptNumber(std::string_view id, ItemNumberField field) const noexcept;
    bool setScriptNumber(std::string_view id, ItemNumberField field, double value);
    bool acceptsScriptProperty(std::string_view key) const;
    std::string scriptProperty(std::string_view id, std::string_view key) const;
    bool setScriptProperty(std::string_view id, std::string_view key, std::string_view value);
    bool setModDefault(std::string_view id, std::string_view key, std::string_view value);
    void applyModDefaults(lua_State* l, std::string_view id) const;
    void commit(bool fromLua = false, void* context = nullptr);
    void discard() noexcept;
    void resetLuaEdits(void* context = nullptr);

private:
    using NumericEdits = std::map<std::pair<uint16_t, ItemNumberField>, double>;
    float* find(std::string_view id) const noexcept;
    void applyScriptNumbers(const NumericEdits& changes, void* context);
    const unsigned char* itemImage = nullptr;
    const unsigned char* itemRecords = nullptr;
    std::unordered_map<std::string_view, float*> items;
    ItemModules modules;
    std::map<std::string, std::string, std::less<>> qualifiedNames;
    std::vector<std::string_view> itemNames;
    std::vector<std::string_view> nativeItemNames;
    UnbakedItemNames unbakedNames;
    ItemTags tagNames;
    ItemTags extraTags;
    std::map<std::string, std::string_view, std::less<>> categoryNames;
    std::map<std::string, std::string, std::less<>> displayCategories;
    std::map<std::string, std::string, std::less<>> pendingDisplayCategories;
    ItemTexts declaredText;
    ItemTexts scriptTextOverrides;
    ItemTexts pendingScriptText;
    NumericEdits pendingScriptNumbers;
    ItemProperties bakedScriptProperties;
    std::map<std::string, ScriptProperties, std::less<>> scriptProperties;
    std::map<std::string, ScriptProperties, std::less<>> pendingScriptProperties;
    NumericEdits luaNumberBaseline;
    std::map<std::string, std::string, std::less<>> itemTypes;
    std::map<std::string, std::string, std::less<>> clothingNames;
    std::map<std::string, std::string, std::less<>> clothingItems;
    std::unordered_map<float*, float> pending;
    std::unordered_map<float*, float> luaWeightBaseline;
    std::map<std::string, std::optional<std::string>, std::less<>> luaCategoryBaseline;
};

class LootEdits;
struct GameClock {
    double hours;
    float timeOfDay;
    int64_t day;
};

struct PlayerState {
    float x;
    float y;
    float z;
    bool dead;
    std::optional<GameClock> clock;
    unsigned char animationState;
    unsigned char actionCount;
    bool asleep = false;
    uint32_t actorStatus = 0;
    bool ghost = false;
};

enum class AnimalPose : unsigned char { Idle, Walk, Run, Dead };

struct AnimalVisual {
    float x;
    float y;
    float z;
    float size;
    float facing;
    float animationSeconds;
    AnimalPose pose;
    std::string model;
    std::string texture;
    std::string animset;
};
void readAnimalVisuals(std::vector<AnimalVisual>& visuals);
fs::path stockMediaRoot();
const std::vector<fs::path>& modMediaRoots();
fs::path configuredAssetPath(std::string_view name);

enum class NetworkRole : unsigned char { Standalone, Server, Client };
NetworkRole networkRole() noexcept;

void prepareCharacterPreview(const std::vector<LuaSource>& sources);
void prepareCharacterOutfits(const std::vector<LuaSource>& sources);
bool characterRotationAvailable() noexcept;
std::optional<double> characterRotation(double angle);
struct SandboxView;
void runLua(const Config& config, std::shared_ptr<ItemEdits> items, std::shared_ptr<LootEdits> loot,
    const fs::path& wardrobe, std::shared_ptr<const SandboxView> sandbox);
void closeLua();
void addLuaWardrobeRules(std::optional<std::string>& asset);
struct ZombieUpdateBatch;
enum class UiScene : unsigned char { None, World, Pause, MainMenu };
void runLuaWorldFrame(std::optional<PlayerState> player, bool playing, const unsigned char* image, void* context,
    bool renderModUi = false, float seconds = 0.f, const std::vector<ZombieUpdateBatch>* zombieUpdates = nullptr,
    UiScene uiScene = UiScene::None);
void runLuaJavaWorldCallback(const unsigned char* image, void* context, const PlayerState* position,
    void (*callback)(void*), void* argument);
void runLuaMainMenuFrame(bool renderModUi = false, float seconds = 0.f);
void clearLuaBrandMenu();
void runLuaUnmappedFrame();
std::string mergedHotbar(std::string forkText);
void claimForkArea(const std::string& area, const std::string& file);
std::optional<std::wstring> claimedForkFile(const std::wstring& loweredPath);
void watchForkContextMenu() noexcept;
void noteForkContextMenu() noexcept;
bool consumeForkContextMenu() noexcept;
void watchForkHotbar() noexcept;
bool forkHotbarSeen() noexcept;
bool forkInWorld() noexcept;
bool forkMethodDetected(const char* name) noexcept;
bool forkMethodStop(const char* name) noexcept;
bool forkHotbarStopped() noexcept;
void setNativeUiSuppressed(UiScene scene) noexcept;
std::optional<std::wstring> findMediaFile(const std::wstring& relative);
bool forkClick(int& x, int& y, int& z) noexcept;
void clearForkClick() noexcept;
bool nativeLayout() noexcept;
bool de755WorldLayout() noexcept;
bool ef4Layout() noexcept;
bool deb8Layout() noexcept;
bool fiveAcLayout() noexcept;
bool f95Layout() noexcept;
// The 8e family shares object layouts and runtime capabilities. Each image has its own RVAs.
bool eightELayout() noexcept;
bool d4Layout() noexcept;
bool b1Layout() noexcept;
bool c7Layout() noexcept;
bool a56Layout() noexcept;
// 1b6561cfb's launch image widens town chunk keys from 13 to 15 bits, so mega-maps can use
// 32,768 chunks / 262,144 tiles on each axis. Older layouts stay at the original 8,192 / 65,536.
inline int worldChunkAxis() noexcept { return b1Layout() ? 32768 : 8192; }
inline int worldTileLimit() noexcept { return worldChunkAxis() * 8; }

struct FamilyRva {
    uintptr_t eightE;
    uintptr_t d4;
    uintptr_t a56;
    uintptr_t b1;
    uintptr_t c7;
    uintptr_t current() const noexcept { return c7Layout() ? c7 : b1Layout() ? b1 : a56Layout() ? a56 : d4Layout() ? d4 : eightE; }
};
bool bridgeLayout() noexcept;
bool townWorldLayout() noexcept;
bool townFrameLayout() noexcept;
bool nativeWorldLifecycle() noexcept;
bool de755InPlay() noexcept;
bool readable(const void* memory, size_t size, bool writable = false) noexcept;

// Inside one bridge call, readable() reuses the committed regions it has already queried. Outside a scope,
// heap memory is queried live on every check, because the game may free it between calls.
class ReadableScope {
public:
    ReadableScope() noexcept;
    ~ReadableScope();
    ReadableScope(const ReadableScope&) = delete;
    ReadableScope& operator=(const ReadableScope&) = delete;
};
std::optional<std::string> runJava(const fs::path& runtime, const Config& config, ItemEdits& items,
    const std::function<void()>& startLua, const std::shared_ptr<const SandboxView>& sandbox);
void log(const char* message, const char* detail = nullptr) noexcept;
void beginLoadReport() noexcept;
struct LuaLoadBatch {
    LuaLoadBatch() noexcept;
    ~LuaLoadBatch() noexcept;
    LuaLoadBatch(const LuaLoadBatch&) = delete;
    LuaLoadBatch& operator=(const LuaLoadBatch&) = delete;
};
void noteLoad(const char* kind, const char* name, bool ok, const char* detail = nullptr) noexcept;
void finishLoadReport() noexcept;
}
