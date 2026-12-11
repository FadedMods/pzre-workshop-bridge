#include "craft_recipes.hpp"
#include "actor_status.hpp"
#include "craft_outcomes.hpp"
#include "craft_recipe_rules.hpp"
#include "fork_world.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>

namespace pzre {
namespace {
// The pinned loader appends to this array in 0x52f50 and finalizes rule slices in 0x849f0.
constexpr size_t stride = 0x158;
constexpr size_t categoryOffset = 0x10;
constexpr size_t timeOffset = 0x20;
constexpr size_t skillsOffset = 0x48;
constexpr size_t allowMovingOffset = 0xc1;
constexpr size_t inputCountOffset = 0x120;
constexpr size_t outputCountOffset = 0x130;
constexpr int64_t countLimit = int64_t{1} << 16;
constexpr uint8_t includeNearby = 1;
constexpr std::array<std::string_view, 2> assetNames{
    "data/crafting/recipes.txt", "data/crafting/entities.txt",
};
std::unique_ptr<CraftRecipes> active;
thread_local void* nativeContext = nullptr;
thread_local CraftRecipes* luaRegistration = nullptr;

NativeCraftActions craftActions(const unsigned char* image, void* context) noexcept
{
    if (!image || !context || (!ef4Layout() && !fiveAcLayout()) || networkRole() != NetworkRole::Standalone)
        return {};
    // The native recipe UI checks availability and submits a request through craft_plan.
    const bool fiveAc = fiveAcLayout();
    const uintptr_t availableRva = fiveAc ? 0x1d5220 : 0x627d0;
    const uintptr_t planRva = fiveAc ? 0x1d5740 : 0x639d0;
    const uintptr_t maximumRva = fiveAc ? 0x1d5500 : 0x63790;
    const uintptr_t sourcesRva = fiveAc ? 0x1cfca0 : 0x5dfa0;
    const uintptr_t matchRva = fiveAc ? 0x1d3060 : 0x61360;
    auto* const requests = fiveAc ? nullptr : reinterpret_cast<const NativeCraftRequestQueue*>(image + 0x290bb40);
    return {const_cast<unsigned char*>(image + (fiveAc ? fiveAcPlayerRva : ef4PlayerRva)), context,
        reinterpret_cast<NativeCraftActions::Available>(image + availableRva),
        reinterpret_cast<NativeCraftActions::Plan>(image + planRva),
        reinterpret_cast<NativeCraftActions::Maximum>(image + maximumRva),
        reinterpret_cast<NativeCraftActions::Sources>(image + sourcesRva),
        reinterpret_cast<NativeCraftActions::Match>(image + matchRva),
        requests};
}

static_assert(sizeof(NativeCraftSources) == 16 && sizeof(NativeCraftMatches) == 16);
static_assert(sizeof(NativeCraftInput) == 0x30 && offsetof(NativeCraftInput, count) == 8);

struct Table {
    unsigned char* rows;
    int64_t count;
};

struct OdinString {
    const char* text;
    int64_t bytes;
};

struct SkillSlice {
    const CraftSkillRequirement* data;
    int64_t count;
};
static_assert(sizeof(CraftSkillRequirement) == 8 && offsetof(CraftSkillRequirement, level) == 4);

template<class T> T load(const unsigned char* address)
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

std::string_view nativeString(const unsigned char* address)
{
    const auto value = load<OdinString>(address);
    if (!value.text || value.bytes <= 0 || !readable(value.text, static_cast<size_t>(value.bytes)))
        return {};
    return {value.text, static_cast<size_t>(value.bytes)};
}

int recipeTime(float value)
{
    if (!std::isfinite(value) || value <= 0)
        return 0;
    return static_cast<double>(value) >= std::numeric_limits<int>::max() ?
        std::numeric_limits<int>::max() : static_cast<int>(value);
}

int ruleCount(const unsigned char* address)
{
    const auto count = load<int64_t>(address);
    return count >= 0 && count <= std::numeric_limits<int>::max() ? static_cast<int>(count) : 0;
}

std::string_view trim(std::string_view text)
{
    const auto start = text.find_first_not_of(" \t\r\n");
    return start == text.npos ? std::string_view{} : text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}

std::string_view nextField(std::string_view& row)
{
    const auto end = row.find('|');
    const auto field = row.substr(0, end);
    row = end == row.npos ? std::string_view{} : row.substr(end + 1);
    return field;
}

std::string_view nextLine(std::string_view& body)
{
    const auto end = body.find('\n');
    const auto line = body.substr(0, end == body.npos ? body.size() : end + 1);
    body.remove_prefix(line.size());
    return line;
}

void writeTime(unsigned char* row, int time)
{
    const auto value = static_cast<float>(time);
    std::memcpy(row + timeOffset, &value, sizeof value);
}

std::optional<std::vector<CraftSkillRequirement>> readNativeSkills(const unsigned char* row)
{
    // craft_amounts fills the slice. craft_item_recipes checks each skill byte
    // and threshold float against the player before considering the ingredients.
    const auto values = load<SkillSlice>(row + skillsOffset);
    if (values.count == 0)
        return std::vector<CraftSkillRequirement>{};
    if (values.count < 0 || values.count > countLimit || !values.data ||
        !readable(values.data, static_cast<size_t>(values.count) * sizeof(CraftSkillRequirement)))
        return {};
    std::vector<CraftSkillRequirement> list(static_cast<size_t>(values.count));
    std::memcpy(list.data(), values.data, list.size() * sizeof(CraftSkillRequirement));
    return list;
}
}

CraftRecipes::CraftRecipes(const unsigned char* tableAddress, const std::filesystem::path& recipes,
        const std::filesystem::path& entities, CraftItemResolver items, CraftRecipeMemory allocator,
        CraftItemRegistry registry)
    : table(tableAddress), itemName(std::move(items)), memory(std::move(allocator)), itemRegistry(std::move(registry))
{
    loadFile(recipes, 0);
    loadFile(entities, 1);
}

CraftRecipes::CraftRecipes(const CraftRecipes& source)
    : table(nullptr), itemName(source.itemName), assets(source.assets), declared(source.declared),
      declaredOrder(source.declaredOrder)
{
}

void CraftRecipes::loadFile(const std::filesystem::path& path, size_t asset)
{
    std::ifstream source(path, std::ios::binary);
    auto& text = assets[asset];
    text.assign(std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>());
    CraftRecipeInfo* current = nullptr;
    std::string_view remaining = text;
    while (!remaining.empty()) {
        const auto line = nextLine(remaining);
        const auto row = trim(line);
        if (row.compare(0, 7, "recipe ") == 0) {
            current = nullptr;
            auto fields = row.substr(7);
            if (std::count(fields.begin(), fields.end(), '|') < 15)
                continue;
            const auto name = nextField(fields);
            const auto category = nextField(fields);
            const auto time = trim(nextField(fields));
            nextField(fields); // Timed action
            nextField(fields); // Recipe tags
            nextField(fields); // XP award
            auto required = parseCraftSkillRequirements(nextField(fields));
            for (size_t index = 7; index < 10; ++index)
                nextField(fields);
            const auto onCreate = trim(nextField(fields));
            const auto onTest = trim(nextField(fields));
            if (name.empty())
                continue;
            float value = 0;
            if (!time.empty()) {
                const auto result = std::from_chars(time.data(), time.data() + time.size(), value);
                if (result.ec != std::errc{})
                    value = 0;
            }
            auto [entry, inserted] = declared.insert_or_assign(std::string(name),
                DeclaredRecipe{{std::string(name), category == "-" ? "Miscellaneous" : std::string(category),
                    recipeTime(value)}, asset, static_cast<size_t>(line.data() - text.data()),
                    std::move(required).value_or(std::vector<CraftSkillRequirement>{}),
                    {onCreate == "-" ? std::string{} : std::string(onCreate),
                     onTest == "-" ? std::string{} : std::string(onTest)}});
            if (inserted)
                declaredOrder.push_back(entry->first);
            current = &entry->second.info;
        } else if (row.compare(0, 7, "entity ") == 0) {
            current = nullptr;
        } else if (current) {
            const auto side = bakedCraftRuleSide(row);
            if (side == CraftRecipeSide::Inputs)
                ++current->inputCount;
            else if (side == CraftRecipeSide::Outputs)
                ++current->outputCount;
        }
    }
}

void CraftRecipes::updateIndex()
{
    Table current{};
    if (table && readable(table, sizeof current))
        current = load<Table>(table);
    if (current.rows == indexedRows && current.count == indexedCount)
        return;
    indexedRows = nullptr;
    indexedCount = 0;
    nativeIndices.clear();
    nativeOrder.clear();
    if (!current.rows || current.count <= 0 || current.count > countLimit ||
        !readable(current.rows, stride * static_cast<size_t>(current.count)))
        return;
    for (size_t index = 0; index < static_cast<size_t>(current.count); ++index) {
        const auto name = nativeString(current.rows + stride * index);
        if (!name.empty()) {
            auto [entry, inserted] = nativeIndices.insert_or_assign(std::string(name), index);
            if (inserted)
                nativeOrder.push_back(entry->first);
        }
    }
    indexedRows = current.rows;
    indexedCount = current.count;
}

unsigned char* CraftRecipes::nativeRow(std::string_view name) const
{
    const auto entry = nativeIndices.find(name);
    if (entry == nativeIndices.end())
        return nullptr;
    auto* row = indexedRows + stride * entry->second;
    return readable(row, stride) && nativeString(row) == name ? row : nullptr;
}

std::optional<CraftRecipeInfo> CraftRecipes::find(std::string_view name)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    name = localCraftRecipeName(name);
    CraftRecipeInfo result;
    if (indexedRows) {
        const auto* row = nativeRow(name);
        if (!row)
            return {};
        result = {std::string(name), std::string(nativeString(row + categoryOffset)),
            recipeTime(load<float>(row + timeOffset)), ruleCount(row + inputCountOffset), ruleCount(row + outputCountOffset)};
    } else {
        const auto entry = declared.find(name);
        if (entry == declared.end())
            return {};
        result = entry->second.info;
    }
    if (const auto* edits = findEdits(name)) {
        if (edits->time)
            result.time = *edits->time;
        if (!indexedRows) {
            const auto& [inputs, outputs] = edits->rules;
            const auto count = [](const RuleEdits& rules, int initial) {
                return rules.pendingClear ? 0 : (rules.cleared ? 0 : initial) + static_cast<int>(rules.appended.size());
            };
            result.inputCount = count(inputs, result.inputCount);
            result.outputCount = count(outputs, result.outputCount);
        }
    }
    return result;
}

std::vector<std::string> CraftRecipes::names()
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    return indexedRows ? nativeOrder : declaredOrder;
}

std::optional<CraftRecipeAction> CraftRecipes::nativeAction(std::string_view name)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    const auto* row = nativeRow(localCraftRecipeName(name));
    if (!row)
        return {};
    const auto index = (row - indexedRows) / static_cast<ptrdiff_t>(stride);
    return CraftRecipeAction{index, row[allowMovingOffset] != 0, ruleCount(row + inputCountOffset)};
}

std::string CraftRecipes::nativeName(uint32_t index)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    if (static_cast<int64_t>(index) >= indexedCount)
        return {};
    return std::string(nativeString(indexedRows + static_cast<size_t>(index) * stride));
}

CraftRecipeCallbacks CraftRecipes::callbacks(std::string_view name)
{
    const std::lock_guard<std::mutex> guard(mutex);
    const auto entry = declared.find(localCraftRecipeName(name));
    return entry == declared.end() ? CraftRecipeCallbacks{} : entry->second.callbacks;
}

thread_local const NativeCraftActionFrame* NativeCraftActionFrame::current = nullptr;

NativeCraftActionFrame::NativeCraftActionFrame(const unsigned char* image, void* context) noexcept
    : NativeCraftActionFrame(craftActions(image, context)) {}

NativeCraftActionFrame::NativeCraftActionFrame(NativeCraftActions nativeActions) noexcept
    : previous(current), actions(nativeActions), revision(worldSaveState().revision)
{
    current = this;
    refreshTrackedCrafts(revision, actions.actor, actions.requests);
}

NativeCraftActionFrame::~NativeCraftActionFrame() { current = previous; }

std::optional<CraftRecipeAction> NativeCraftActionFrame::findRecipe(uint64_t world, std::string_view name)
{
    const auto* frame = current;
    if (!frame || frame->revision != world || worldSaveState().revision != world)
        return {};
    const auto* actor = frame->actions.actor;
    const auto asleepOffset = fiveAcLayout() ? deb8PlayerAsleepOffset : ef4PlayerAsleepOffset;
    if (!actor || !frame->actions.context || actor[ef4PlayerDeadOffset] || actor[asleepOffset])
        return {};
    auto* recipes = activeCraftRecipes();
    const auto recipe = recipes ? recipes->nativeAction(name) : std::nullopt;
    if (!recipe || (!recipe->canMove && actor[ef4PlayerMovingOffset]))
        return {};
    return recipe;
}

bool NativeCraftActionFrame::available(const CraftRecipeAction& recipe) const
{
    return actions.available && actions.available(actions.actor, recipe.index, includeNearby, actions.context) != 0;
}

int NativeCraftActionFrame::maximum(const CraftRecipeAction& recipe) const
{
    // craft_max runs the availability check and reserves inputs as it simulates each craft.
    const auto count = actions.maximum ? actions.maximum(actions.actor, recipe.index, actions.context) : 0;
    return count > 0 && count <= batchLimit ? static_cast<int>(count) : 0;
}

bool NativeCraftActionFrame::request(uint64_t world, std::string_view name, bool queue)
{
    if (queue)
        return queueCrafts(world, name, 1) == 1;
    const auto recipe = findRecipe(world, name);
    return recipe && current->available(*recipe);
}

int NativeCraftActionFrame::maxCrafts(uint64_t world, std::string_view name)
{
    const auto recipe = findRecipe(world, name);
    return recipe ? current->maximum(*recipe) : 0;
}

int NativeCraftActionFrame::queueCount(const CraftRecipeAction& recipe, int count) const
{
    if (count < 1 || count > batchLimit || !actions.plan)
        return 0;
    const int allowed = count == 1 ? static_cast<int>(available(recipe)) : maximum(recipe);
    return std::min(count, allowed);
}

int NativeCraftActionFrame::queueCrafts(uint64_t world, std::string_view name, int count)
{
    const auto recipe = findRecipe(world, name);
    if (!recipe)
        return 0;
    count = current->queueCount(*recipe, count);
    if (!count)
        return 0;
    // A zero preferred item leaves the accessible sources and native picks in control.
    const auto& actions = current->actions;
    const auto queued = actions.plan(actions.actor, recipe->index, count, 0, actions.context);
    return queued > 0 && queued <= count ? static_cast<int>(queued) : 0;
}

bool NativeCraftActionFrame::queueCraftForItem(uint64_t world, std::string_view name, uint32_t item)
{
    const auto recipe = findRecipe(world, name);
    if (!recipe || !item || !current->actions.plan)
        return false;
    const auto selection = current->selectInputs(*recipe, item);
    if (!selection || std::none_of(selection->begin(), selection->end(), [item](const auto& input) {
        return std::find(input.begin(), input.end(), item) != input.end();
    }))
        return false;
    const auto& actions = current->actions;
    if (fiveAcLayout())
        return submitSelectedHandcraft(*recipe, actions, item);
    return actions.plan(actions.actor, recipe->index, 1, item, actions.context) == 1;
}

bool NativeCraftActionFrame::canReach(uint64_t world, int fromX, int fromY, int toX, int toY, int z) noexcept
{
    if (!current || !current->actions.context || current->revision != world || worldSaveState().revision != world ||
        std::abs(static_cast<int64_t>(fromX) - toX) > 1 || std::abs(static_cast<int64_t>(fromY) - toY) > 1)
        return false;
    if (fromX == toX && fromY == toY)
        return true;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return !townBlockedBetween(image, current->actions.context, fromX, fromY, toX, toY, z);
}

std::vector<uint32_t> NativeCraftActionFrame::queueTrackedCrafts(uint64_t world, std::string_view name, int count)
{
    const auto recipe = findRecipe(world, name);
    if (!recipe || !current->actions.requests)
        return {};
    count = current->queueCount(*recipe, count);
    return count ? submitTrackedCrafts(world, *recipe, current->actions, count) : std::vector<uint32_t>{};
}

std::optional<CraftInputSelection> NativeCraftActionFrame::previewInputs(uint64_t world, std::string_view name)
{
    const auto recipe = findRecipe(world, name);
    return recipe ? current->selectInputs(*recipe, 0) : std::nullopt;
}

std::optional<CraftInputSelection> NativeCraftActionFrame::selectInputs(const CraftRecipeAction& recipe,
    uint32_t item) const
{
    if (recipe.inputCount > countLimit || !actions.sources || !actions.match || !available(recipe))
        return {};

    NativeCraftSources sources{};
    NativeCraftMatches matches{};
    actions.sources(&sources, actions.actor, includeNearby, actions.context);
    if (!actions.match(actions.actor, recipe.index, &sources, nullptr, item, &matches, actions.context) ||
        matches.count != recipe.inputCount)
        return {};
    return copyCraftInputSelection(matches);
}

std::optional<CraftInputSelection> copyCraftInputSelection(const NativeCraftMatches& matches)
{
    CraftInputSelection selection;
    if (matches.count == 0)
        return selection;
    if (matches.count < 0 || matches.count > countLimit ||
        !readable(matches.inputs, static_cast<size_t>(matches.count) * sizeof(NativeCraftInput)))
        return {};

    // The matcher returns scratch memory. Copy IDs before callbacks or the next simulation step.
    selection.reserve(static_cast<size_t>(matches.count));
    size_t total = 0;
    for (int64_t index = 0; index < matches.count; ++index) {
        const auto& row = matches.inputs[index];
        if (row.count < 0 || row.count > countLimit || total + static_cast<size_t>(row.count) > countLimit)
            return {};
        if (row.count == 0) {
            selection.emplace_back();
            continue;
        }
        if (!readable(row.items, static_cast<size_t>(row.count) * sizeof(uint32_t)) ||
            std::find(row.items, row.items + row.count, uint32_t{}) != row.items + row.count)
            return {};
        selection.emplace_back(row.items, row.items + row.count);
        total += static_cast<size_t>(row.count);
    }
    return selection;
}

const CraftRecipes::Edits* CraftRecipes::findEdits(std::string_view name) const
{
    const auto pending = staged.find(name);
    if (pending != staged.end())
        return &pending->second;
    const auto applied = committed.find(name);
    return applied != committed.end() ? &applied->second : nullptr;
}

std::string_view CraftRecipes::recipeBlock(const DeclaredRecipe& recipe) const
{
    auto remaining = std::string_view(assets[recipe.asset]).substr(recipe.header);
    nextLine(remaining);
    const auto block = remaining;
    while (!remaining.empty()) {
        const auto line = nextLine(remaining);
        const auto row = trim(line);
        if (row.substr(0, 7) == "recipe " || row.substr(0, 7) == "entity ")
            return block.substr(0, static_cast<size_t>(line.data() - block.data()));
    }
    return block;
}

std::string_view CraftRecipes::bakedRule(const DeclaredRecipe& recipe, const Edits* edits, CraftRecipeSide side,
    size_t index, std::string_view block) const
{
    const auto* changes = edits ? &edits->rules[static_cast<size_t>(side)] : nullptr;
    if (changes && changes->pendingClear)
        return {};
    const size_t original = changes && changes->cleared ? 0 :
        static_cast<size_t>(side == CraftRecipeSide::Inputs ? recipe.info.inputCount : recipe.info.outputCount);
    if (index >= original) {
        const size_t added = index - original;
        return changes && added < changes->appended.size() ? changes->appended[added] : std::string_view{};
    }
    while (!block.empty()) {
        const auto row = trim(nextLine(block));
        if (bakedCraftRuleSide(row) == side) {
            if (index == 0)
                return row;
            --index;
        }
    }
    return {};
}

std::optional<CraftRecipeRule> CraftRecipes::rule(std::string_view name, CraftRecipeSide side, size_t index, bool withItems)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    name = localCraftRecipeName(name);
    if (indexedRows) {
        const auto* row = nativeRow(name);
        return row ? readNativeCraftRule(row, side, index, itemRegistry, withItems) : std::nullopt;
    }
    const auto entry = declared.find(name);
    if (entry == declared.end())
        return {};
    const auto block = recipeBlock(entry->second);
    const auto row = bakedRule(entry->second, findEdits(name), side, index, block);
    return readBakedCraftRule(row, block, itemName, itemRegistry, withItems);
}

std::optional<std::vector<std::string>> CraftRecipes::mapperInputs(std::string_view name, size_t index, std::string_view result)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    name = localCraftRecipeName(name);
    if (indexedRows) {
        const auto* row = nativeRow(name);
        return row ? nativeCraftMapperInputs(row, index, itemRegistry, result) : std::nullopt;
    }
    const auto entry = declared.find(name);
    if (entry == declared.end())
        return {};
    const auto block = recipeBlock(entry->second);
    const auto row = bakedRule(entry->second, findEdits(name), CraftRecipeSide::Outputs, index, block);
    return bakedCraftMapperInputs(row, block, itemName, result);
}

void CraftRecipes::Edits::applySkillEdits(std::vector<CraftSkillRequirement>& list) const
{
    if (replacementSkills)
        list = *replacementSkills;
    list.insert(list.end(), addedSkills.begin(), addedSkills.end());
}

std::vector<CraftSkillRequirement> CraftRecipes::skills(std::string_view name)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    name = localCraftRecipeName(name);
    std::vector<CraftSkillRequirement> result;
    if (indexedRows) {
        const auto* row = nativeRow(name);
        if (!row)
            return {};
        auto list = readNativeSkills(row);
        if (!list)
            return {};
        result = std::move(*list);
    } else {
        const auto entry = declared.find(name);
        if (entry == declared.end())
            return {};
        result = entry->second.skills;
    }
    if (const auto* edits = findEdits(name))
        edits->applySkillEdits(result);
    return result;
}

bool CraftRecipes::writeNativeSkills(std::string_view name, unsigned char* row,
    const std::vector<CraftSkillRequirement>& list)
{
    auto* slot = row + skillsOffset;
    if (!nativeContext || !readable(slot, sizeof(SkillSlice), true) || list.size() > static_cast<size_t>(countLimit))
        return false;
    auto& installed = installedSkillLists.try_emplace(std::string(name), nullptr).first->second;
    const auto previous = load<SkillSlice>(slot);
    CraftSkillRequirement* block = nullptr;
    if (!list.empty()) {
        if (!memory.allocate || !memory.release)
            return false;
        const auto bytes = list.size() * sizeof(CraftSkillRequirement);
        block = static_cast<CraftSkillRequirement*>(memory.allocate(nativeContext, bytes, alignof(CraftSkillRequirement)));
        if (!block)
            return false;
        if (!readable(block, bytes, true)) {
            memory.release(nativeContext, block);
            return false;
        }
        std::memcpy(block, list.data(), bytes);
    }
    const SkillSlice next{block, static_cast<int64_t>(list.size())};
    std::memcpy(slot, &next, sizeof next);
    if (installed && installed == previous.data)
        memory.release(nativeContext, const_cast<CraftSkillRequirement*>(installed));
    installed = block;
    return true;
}

bool CraftRecipes::addSkill(std::string_view name, uint8_t id, int level)
{
    if (id == 0 || level < 0)
        return false;
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    name = localCraftRecipeName(name);
    const CraftSkillRequirement skill{id, {}, static_cast<float>(level)};
    const auto* edits = findEdits(name);
    if (indexedRows) {
        auto* row = nativeRow(name);
        if (!row)
            return false;
        auto current = readNativeSkills(row);
        if (!current)
            return false;
        if (edits)
            edits->applySkillEdits(*current);
        current->push_back(skill);
        if (!writeNativeSkills(name, row, *current))
            return false;
        const auto applied = committed.find(name);
        if (applied != committed.end()) {
            applied->second.replacementSkills.reset();
            applied->second.addedSkills.clear();
        }
        return true;
    }
    if (declared.find(name) == declared.end())
        return false;
    auto updated = edits ? *edits : Edits{};
    updated.addedSkills.push_back(skill);
    staged.insert_or_assign(std::string(name), std::move(updated));
    return true;
}

const char* CraftRecipes::loadPatch(std::string_view name, std::string_view source, bool* hasUnsupportedAmounts)
{
    bool unsupported = false;
    const auto patch = parseCraftRecipePatch(source, itemName, &unsupported);
    if (hasUnsupportedAmounts)
        *hasUnsupportedAmounts = unsupported;
    const std::lock_guard<std::mutex> guard(mutex);
    name = localCraftRecipeName(name);
    if (!patch) {
        const auto pending = staged.find(name);
        if (pending != staged.end()) {
            for (auto& rules : pending->second.rules)
                rules.pendingClear = false;
        }
        return unsupported ? "Native recipe rules cannot represent different quantities for alternative items" :
            "Invalid craft recipe patch or unsupported rule";
    }
    updateIndex();
    const auto& [inputs, outputs] = patch->rules;
    if (indexedRows && !nativeRow(name)) {
        // A mod recipe that the native registry does not own. The Lua script still loaded.
        return nullptr;
    }
    if ((inputs || outputs) && (rulesSealed || indexedRows))
        return nullptr;
    if (indexedRows) {
        auto* row = nativeRow(name);
        if (!row)
            return "Craft recipe is unavailable";
        if (patch->time && !readable(row + timeOffset, sizeof(float), true))
            return "Could not apply the native craft recipe time";
        if (patch->skills && !writeNativeSkills(name, row, *patch->skills))
            return "Could not apply the native craft recipe skill requirements";
        if (patch->time) {
            if (fiveAcLayout())
                worldTimeBaseline.try_emplace(std::string(name), load<float>(row + timeOffset));
            writeTime(row, *patch->time);
        }
        const auto applied = committed.find(name);
        if (applied != committed.end()) {
            if (patch->time)
                applied->second.time.reset();
            if (patch->skills) {
                applied->second.replacementSkills.reset();
                applied->second.addedSkills.clear();
            }
        }
        return nullptr;
    }
    if (declared.find(name) == declared.end())
        return "Craft recipe is unavailable";
    const auto* edits = findEdits(name);
    auto updated = edits ? *edits : Edits{};
    if (patch->time)
        updated.time = patch->time;
    if (patch->skills) {
        updated.replacementSkills = patch->skills;
        updated.addedSkills.clear();
    }
    for (size_t side = 0; side < patch->rules.size(); ++side) {
        if (const auto& rows = patch->rules[side]) {
            auto& rules = updated.rules[side];
            rules.acceptClear();
            rules.appended.insert(rules.appended.end(), rows->begin(), rows->end());
        }
    }
    staged.insert_or_assign(std::string(name), std::move(updated));
    return nullptr;
}

bool CraftRecipes::clearRules(std::string_view name, CraftRecipeSide side)
{
    const std::lock_guard<std::mutex> guard(mutex);
    updateIndex();
    name = localCraftRecipeName(name);
    if (rulesSealed || indexedRows || declared.find(name) == declared.end())
        return false;
    const auto* edits = findEdits(name);
    auto updated = edits ? *edits : Edits{};
    updated.rules[static_cast<size_t>(side)].pendingClear = true;
    staged.insert_or_assign(std::string(name), std::move(updated));
    return true;
}

void CraftRecipes::RuleEdits::acceptClear()
{
    if (pendingClear) {
        appended.clear();
        cleared = true;
        pendingClear = false;
    }
}

void CraftRecipes::finishEdits(bool accepted)
{
    const std::lock_guard<std::mutex> guard(mutex);
    if (accepted) {
        while (!staged.empty()) {
            auto entry = staged.extract(staged.begin());
            for (auto& rules : entry.mapped().rules)
                rules.acceptClear();
            committed.erase(entry.key());
            committed.insert(std::move(entry));
        }
    } else {
        staged.clear();
    }
}

std::string CraftRecipes::overlayText(size_t asset) const
{
    const auto& text = assets[asset];
    std::string output;
    output.reserve(text.size());
    const Edits* current = nullptr;
    bool appended = false;
    const auto flushRules = [&] {
        if (!current || appended)
            return;
        for (const auto& rules : current->rules) {
            for (const auto& line : rules.appended) {
                if (!output.empty() && output.back() != '\n')
                    output += '\n';
                output += line;
                output += '\n';
            }
        }
        appended = true;
    };
    std::string_view remaining = text;
    while (!remaining.empty()) {
        const auto line = nextLine(remaining);
        const auto row = trim(line);
        if (row.compare(0, 7, "recipe ") == 0 || row.compare(0, 7, "entity ") == 0) {
            flushRules();
            current = nullptr;
            appended = false;
            if (row[0] == 'r') {
                auto fields = row.substr(7);
                const auto name = nextField(fields);
                const auto definition = declared.find(name);
                const auto edit = committed.find(name);
                if (definition != declared.end() && edit != committed.end() && definition->second.asset == asset &&
                    definition->second.header == static_cast<size_t>(line.data() - text.data()))
                    current = &edit->second;
            }
        } else if (current) {
            const auto& [inputs, outputs] = current->rules;
            if ((inputs.cleared && row.compare(0, 3, "in ") == 0) ||
                (outputs.cleared && row.compare(0, 4, "out ") == 0))
                continue;
            if (row.compare(0, 4, "map ") == 0)
                flushRules();
        }
        output += line;
    }
    flushRules();
    return output;
}

std::vector<CraftRecipeOverlay> CraftRecipes::startupOverlays()
{
    const std::lock_guard<std::mutex> guard(mutex);
    rulesSealed = true;
    std::array<bool, 2> edited{};
    for (const auto& [name, edits] : committed) {
        const auto& [inputs, outputs] = edits.rules;
        if (inputs.cleared || outputs.cleared || !inputs.appended.empty() || !outputs.appended.empty())
            edited[declared.at(name).asset] = true;
    }
    std::vector<CraftRecipeOverlay> result;
    for (size_t asset = 0; asset < assets.size(); ++asset) {
        if (edited[asset])
            result.push_back({assetNames[asset], overlayText(asset)});
    }
    return result;
}

void CraftRecipes::applyPendingEdits()
{
    const std::lock_guard<std::mutex> guard(mutex);
    if (committed.empty())
        return;
    updateIndex();
    if (!indexedRows)
        return;
    for (auto& [name, edits] : committed) {
        if (!edits.time && !edits.hasSkillEdits())
            continue;
        auto* row = nativeRow(name);
        bool applied = row && (!edits.time || readable(row + timeOffset, sizeof(float), true));
        if (applied && edits.hasSkillEdits()) {
            auto list = readNativeSkills(row);
            if (list) {
                edits.applySkillEdits(*list);
                applied = writeNativeSkills(name, row, *list);
            } else {
                applied = false;
            }
        }
        if (applied && edits.time)
            writeTime(row, *edits.time);
        if (!applied)
            noteLoad("recipe", name.c_str(), false, "startup edits could not reach the native recipe");
        edits.time.reset();
        edits.replacementSkills.reset();
        edits.addedSkills.clear();
    }
}

void CraftRecipes::reloadLuaRegistration(const std::function<void()>& loadScripts)
{
    CraftRecipes registration(*this);
    {
        // The native recipe table was built once from these declarations. Lua sees
        // the same pre-installation script API when it registers in the new VM.
        struct RegistrationScope {
            CraftRecipes* previous;
            explicit RegistrationScope(CraftRecipes& recipes) : previous(std::exchange(luaRegistration, &recipes)) {}
            ~RegistrationScope() { luaRegistration = previous; }
        } scope(registration);
        loadScripts();
    }

    const std::lock_guard<std::mutex> guard(mutex);
    for (size_t asset = 0; asset < assets.size(); ++asset) {
        if (overlayText(asset) != registration.overlayText(asset))
            noteLoad("recipe", "world Lua reload", false, "re-registered rules differ from the installed native recipe table");
    }
    updateIndex();
    for (const auto& [name, time] : worldTimeBaseline) {
        auto* row = nativeRow(name);
        if (row && readable(row + timeOffset, sizeof time, true))
            std::memcpy(row + timeOffset, &time, sizeof time);
    }
    worldTimeBaseline.clear();
    for (const auto& [name, edits] : registration.committed) {
        if (!edits.time)
            continue;
        auto* row = nativeRow(name);
        if (row && readable(row + timeOffset, sizeof(float), true))
            writeTime(row, *edits.time);
    }
}

void initializeCraftRecipes(const unsigned char* table, const std::filesystem::path& recipes,
    const std::filesystem::path& entities, CraftItemResolver items, CraftRecipeMemory memory, CraftItemRegistry registry)
{
    active = std::make_unique<CraftRecipes>(table, recipes, entities, std::move(items), std::move(memory), std::move(registry));
}

CraftRecipes* activeCraftRecipes() noexcept
{
    return luaRegistration ? luaRegistration : active.get();
}

void* setCraftRecipeContext(void* context) noexcept
{
    return std::exchange(nativeContext, context);
}

std::string_view localCraftRecipeName(std::string_view name) noexcept
{
    return name.compare(0, 5, "Base.") == 0 ? name.substr(5) : name;
}
}
