#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pzre {
inline constexpr uintptr_t ef4CraftRecipesRva = 0x28f8f60;
inline constexpr uintptr_t fiveAcCraftRecipesRva = 0xbffc30;

struct CraftRecipeInfo {
    std::string name;
    std::string category;
    int time = 0;
    int inputCount = 0;
    int outputCount = 0;
};

enum class CraftRecipeSide { Inputs, Outputs };
using CraftItemResolver = std::function<std::optional<std::string_view>(std::string_view)>;

struct CraftItemRegistry {
    CraftItemRegistry(const unsigned char* itemTable = nullptr, const unsigned char* tagTable = nullptr)
        : items(itemTable), tags(tagTable) {}
    const unsigned char* items;
    const unsigned char* tags;
    const std::vector<uint16_t>* itemsTagged(uint16_t tag);

private:
    const unsigned char* indexedItems = nullptr;
    int64_t indexedCount = 0;
    std::map<uint16_t, std::vector<uint16_t>> taggedItems;
};

struct CraftRecipeRule {
    float amount = 0;
    float maximum = 0;
    bool itemCount = false;
    bool keep = false;
    bool destroy = false;
    bool tool = false;
    bool fluid = false;
    bool mapped = false;
    bool acceptsAnyItem = false;
    std::vector<std::string> items;
};

struct CraftSkillRequirement {
    uint8_t skill;
    uint8_t padding[3]{};
    float level;
};

struct CraftRecipeMemory {
    std::function<void*(void* context, size_t size, size_t alignment)> allocate;
    std::function<void(void* context, void* block)> release;
};

struct CraftRecipePatch {
    std::optional<int> time;
    std::optional<std::vector<CraftSkillRequirement>> skills;
    std::array<std::optional<std::vector<std::string>>, 2> rules;
};

struct CraftRecipeOverlay {
    std::string_view asset;
    std::string text;
};

struct CraftRecipeAction {
    int64_t index;
    bool canMove;
    int inputCount;
};

struct CraftRecipeCallbacks {
    std::string onCreate;
    std::string onTest;
};

class CraftRecipes {
public:
    CraftRecipes(const unsigned char* table, const std::filesystem::path& recipes,
        const std::filesystem::path& entities, CraftItemResolver items, CraftRecipeMemory memory,
        CraftItemRegistry registry);
    std::optional<CraftRecipeInfo> find(std::string_view name);
    std::optional<CraftRecipeAction> nativeAction(std::string_view name);
    std::string nativeName(uint32_t index);
    CraftRecipeCallbacks callbacks(std::string_view name);
    std::vector<std::string> names();
    const char* loadPatch(std::string_view name, std::string_view source, bool* hasUnsupportedAmounts = nullptr);
    bool clearRules(std::string_view name, CraftRecipeSide side);
    std::optional<CraftRecipeRule> rule(std::string_view name, CraftRecipeSide side, size_t index, bool withItems);
    std::optional<std::vector<std::string>> mapperInputs(std::string_view name, size_t index, std::string_view result);
    std::vector<CraftSkillRequirement> skills(std::string_view name);
    bool addSkill(std::string_view name, uint8_t id, int level);
    void finishEdits(bool accepted);
    std::vector<CraftRecipeOverlay> startupOverlays();
    void applyPendingEdits();
    void reloadLuaRegistration(const std::function<void()>& load);

private:
    struct DeclaredRecipe {
        CraftRecipeInfo info;
        size_t asset;
        size_t header;
        std::vector<CraftSkillRequirement> skills;
        CraftRecipeCallbacks callbacks;
    };

    struct RuleEdits {
        std::vector<std::string> appended;
        bool cleared = false;
        bool pendingClear = false;

        void acceptClear();
    };

    struct Edits {
        std::optional<int> time;
        std::array<RuleEdits, 2> rules;
        std::optional<std::vector<CraftSkillRequirement>> replacementSkills;
        std::vector<CraftSkillRequirement> addedSkills;

        bool hasSkillEdits() const { return replacementSkills || !addedSkills.empty(); }
        void applySkillEdits(std::vector<CraftSkillRequirement>& list) const;
    };

    explicit CraftRecipes(const CraftRecipes& source);
    void loadFile(const std::filesystem::path& path, size_t asset);
    void updateIndex();
    unsigned char* nativeRow(std::string_view name) const;
    const Edits* findEdits(std::string_view name) const;
    std::string_view recipeBlock(const DeclaredRecipe& recipe) const;
    std::string_view bakedRule(const DeclaredRecipe& recipe, const Edits* edits, CraftRecipeSide side,
        size_t index, std::string_view block) const;
    std::string overlayText(size_t asset) const;
    bool writeNativeSkills(std::string_view name, unsigned char* row, const std::vector<CraftSkillRequirement>& list);

    const unsigned char* table;
    unsigned char* indexedRows = nullptr;
    int64_t indexedCount = 0;
    CraftItemResolver itemName;
    CraftRecipeMemory memory;
    CraftItemRegistry itemRegistry;
    std::array<std::string, 2> assets;
    std::map<std::string, DeclaredRecipe, std::less<>> declared;
    std::vector<std::string> declaredOrder;
    std::map<std::string, size_t, std::less<>> nativeIndices;
    std::vector<std::string> nativeOrder;
    std::map<std::string, Edits, std::less<>> staged;
    std::map<std::string, Edits, std::less<>> committed;
    std::map<std::string, const CraftSkillRequirement*, std::less<>> installedSkillLists;
    std::map<std::string, float, std::less<>> worldTimeBaseline;
    bool rulesSealed = false;
    std::mutex mutex;
};

struct NativeCraftSources {
    const uint32_t* containers = nullptr;
    int64_t count = 0;
};

struct NativeCraftInput {
    const uint32_t* items = nullptr;
    int64_t count = 0;
    // Capacity, allocator, and the quantity needed from the final item.
    unsigned char trailing[0x20]{};
};

struct NativeCraftMatches {
    const NativeCraftInput* inputs = nullptr;
    int64_t count = 0;
};

using CraftInputSelection = std::vector<std::vector<uint32_t>>;
std::optional<CraftInputSelection> copyCraftInputSelection(const NativeCraftMatches& matches);

struct NativeCraftRequestQueue {
    const unsigned char* data = nullptr;
    int64_t count = 0;
};

struct NativeCraftActions {
    using Available = uint8_t (*)(const unsigned char* actor, int64_t recipe, uint8_t nearby, void* context);
    using Plan = int64_t (*)(unsigned char* actor, int64_t recipe, int64_t count, uint32_t item, void* context);
    using Maximum = int64_t (*)(const unsigned char* actor, int64_t recipe, void* context);
    using Sources = void (*)(NativeCraftSources* out, const unsigned char* actor, uint8_t nearby, void* context);
    using Match = uint8_t (*)(const unsigned char* actor, int64_t recipe, const NativeCraftSources* sources,
        void* reservedItems, uint32_t preferredItem, NativeCraftMatches* out, void* context);

    unsigned char* actor = nullptr;
    void* context = nullptr;
    Available available = nullptr;
    Plan plan = nullptr;
    Maximum maximum = nullptr;
    Sources sources = nullptr;
    Match match = nullptr;
    const NativeCraftRequestQueue* requests = nullptr;
};

class NativeCraftActionFrame {
public:
    NativeCraftActionFrame(const unsigned char* image, void* context) noexcept;
    explicit NativeCraftActionFrame(NativeCraftActions actions) noexcept;
    ~NativeCraftActionFrame();
    NativeCraftActionFrame(const NativeCraftActionFrame&) = delete;
    NativeCraftActionFrame& operator=(const NativeCraftActionFrame&) = delete;

    static constexpr int batchLimit = 99;
    static bool request(uint64_t world, std::string_view recipe, bool queue);
    static int maxCrafts(uint64_t world, std::string_view recipe);
    static int queueCrafts(uint64_t world, std::string_view recipe, int count);
    static bool queueCraftForItem(uint64_t world, std::string_view recipe, uint32_t item);
    static bool canReach(uint64_t world, int fromX, int fromY, int toX, int toY, int z) noexcept;
    static std::vector<uint32_t> queueTrackedCrafts(uint64_t world, std::string_view recipe, int count);
    static std::optional<CraftInputSelection> previewInputs(uint64_t world, std::string_view recipe);

private:
    static std::optional<CraftRecipeAction> findRecipe(uint64_t world, std::string_view name);
    bool available(const CraftRecipeAction& recipe) const;
    int maximum(const CraftRecipeAction& recipe) const;
    int queueCount(const CraftRecipeAction& recipe, int count) const;
    std::optional<CraftInputSelection> selectInputs(const CraftRecipeAction& recipe, uint32_t item) const;
    static thread_local const NativeCraftActionFrame* current;
    const NativeCraftActionFrame* previous;
    NativeCraftActions actions;
    uint64_t revision;
};

void initializeCraftRecipes(const unsigned char* table, const std::filesystem::path& recipes,
    const std::filesystem::path& entities, CraftItemResolver items = {}, CraftRecipeMemory memory = {},
    CraftItemRegistry registry = {});
CraftRecipes* activeCraftRecipes() noexcept;
void* setCraftRecipeContext(void* context) noexcept;
std::string_view localCraftRecipeName(std::string_view name) noexcept;
std::optional<CraftRecipePatch> parseCraftRecipePatch(std::string_view patch, const CraftItemResolver& items,
    bool* hasUnsupportedAmounts = nullptr);
std::optional<std::vector<CraftSkillRequirement>> parseCraftSkillRequirements(std::string_view text);
}
