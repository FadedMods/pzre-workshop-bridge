#include "craft_outcomes.hpp"
#include "actor_status.hpp"
#include "craft_recipe_rules.hpp"
#include "lua_inventory.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <utility>

namespace pzre {
namespace {
constexpr uint8_t craftAction = 45;
constexpr size_t requestSize = 32;
constexpr size_t recipeOffset = 24; // Item_Request.vehicle holds the craft recipe ordinal.
constexpr size_t ticketOffset = 1;
constexpr size_t markerOffset = 17;
constexpr std::array<unsigned char, 3> ticketMarker{'P', 'Z', 'T'};
constexpr uint32_t lastTicketValue = 0xffffffu;
constexpr size_t itemActionsOffset = 0xd4;
constexpr size_t itemActionSize = 84;
constexpr size_t historyCapacity = 256;
static_assert(itemActionsOffset + itemActionSize * nativeItemActionCapacity == ef4PlayerItemActionCountOffset);

// pz_drying.odin auto-completion calls drying_remove_craft only after elapsed reaches recipe time.
constexpr uintptr_t fiveAcDryingRemove = 0x4886b0;
constexpr uintptr_t fiveAcDryingSelect = 0x47ce70;
constexpr size_t dryingInputOffset = 0x14;
constexpr size_t dryingOutputOffset = 0x18;
constexpr size_t dryingCraftsOffset = 0x1c;
constexpr size_t dryingCraftSize = 0x10;
constexpr size_t dryingCraftLimit = 20;
constexpr size_t dryingCraftCount = 0x15c;
constexpr size_t dryingHeldOffset = 0x0c;

// The 5ac handcraft dispatcher passes Item_Action.vehicle as the recipe ordinal.
// craft_finish rematches all inputs, then passes the finished output slot slice
// to the native recipe postprocessor before returning ingredient containers.
constexpr uintptr_t fiveAcHandcraftAppend = 0x32cdd0;
constexpr uintptr_t fiveAcHandcraftQueue = 0xc13378;
constexpr uintptr_t fiveAcHandcraftStart = 0x1d9050;
constexpr uintptr_t fiveAcHandcraftFinish = 0x1da290;
constexpr uintptr_t fiveAcHandcraftMatch = 0x1d3060;
constexpr uintptr_t fiveAcHandcraftPostprocess = 0x1d7940;
constexpr uintptr_t fiveAcItemIdFromSlot = 0x5b1f30;
constexpr uintptr_t fiveAcItemSlotCount = 0xc13148;
constexpr size_t fiveAcRecipeStride = 0x158;
constexpr size_t fiveAcRecipeOnCreateOffset = 0xa0;
constexpr size_t handcraftInputCountOffset = 0x120;
constexpr int64_t handcraftSliceLimit = 1 << 16;
// For craft requests both position words are zero. The pinned append and
// craft-action setup preserve these words and use neither in craft handling.
constexpr size_t selectedItemMarkerOffset = 0x10;
constexpr uint32_t selectedItemMarker = 0x53425a50;
constexpr size_t selectedItemOffset = 0x14;

// These aliases have concrete handlers in craft_finish (0x1da290), its
// postprocessor (0x1d7940), or the called food postprocessor (0x64a070).
constexpr std::string_view fiveAcNativeOnCreate[] = {
    "addGasFilter", "applyLidCondition", "cutChicken", "cutFish", "cutSmallAnimal", "fixFishingRope",
    "genericBetterFixing", "genericEvenBetterFixing", "genericFixing", "inheritFoodDisplayName",
    "inheritFoodNameBowl", "makeCoffee", "makeJar", "makeOmelette", "minorCondition", "openCan",
    "purifyWater", "refillHurricaneLantern", "removeGasFilter", "ripClothing", "setEcruColor",
    "sharpenBlade", "sharpenBladeGrindstone", "smeltIronOrSteelIngot", "smeltIronOrSteelLarge",
    "smeltIronOrSteelMedium", "smeltIronOrSteelMediumPlus", "smeltIronOrSteelSmall", "torchBatteryInsert",
};

struct HandcraftProducts {
    const int64_t* slots;
    int64_t count;
};

struct HandcraftObservation {
    uint64_t world;
    const unsigned char* actor;
    const unsigned char* row;
    uint32_t recipe;
    int64_t inputCount;
    HandcraftCompletion completion;
    bool capturedInputs = false;
    bool capturedProducts = false;
};

struct HandcraftHistory {
    uint64_t revision = 0;
    std::vector<HandcraftCompletion> pending;
};

struct DryingObservation {
    uint64_t world;
    uint32_t output;
    uint8_t expectedCount;
    std::vector<uint32_t> priorOutput;
    DryingCraftCompletion completion;
};

struct DryingHistory {
    uint64_t revision = 0;
    std::vector<DryingCraftCompletion> pending;
};

struct Entry {
    uint64_t sequence;
    uint32_t recipe;
    CraftOutcomeStatus status;
    uint32_t ticket;
    std::optional<CraftOutcomeItems> items;
};

struct RequestIdentity {
    uint32_t recipe;
    uint32_t ticket;
};

struct PendingRequest {
    RequestIdentity identity;
    bool found = false;
};

struct History {
    uint64_t revision = 0;
    uint64_t latest = 0;
    std::array<Entry, historyCapacity> rows{};
    std::vector<PendingRequest> pending;
};

struct FinishObservation {
    const unsigned char* actor;
    RequestIdentity request;
    std::optional<bool> matched;
    std::optional<CraftOutcomeItems> items;
};

struct Submission {
    uint64_t world;
    const NativeCraftRequestQueue* queue;
    uint32_t recipe;
    size_t remaining;
    std::vector<uint32_t> tickets;
    Submission* parent;
};

struct CraftSelection {
    uint64_t world;
    const unsigned char* actor;
    int64_t recipe;
    uint32_t item;
};

// The pinned item-action dispatcher and the mod world callbacks run on the simulation thread.
thread_local History history;
thread_local FinishObservation* observing = nullptr;
thread_local HandcraftObservation* observingHandcraft = nullptr;
thread_local Submission* submitting = nullptr;
thread_local const CraftSelection* selectedHandcraft = nullptr;
thread_local uint32_t lastTicket = 0;
std::mutex dryingHistoryLock;
DryingHistory dryingHistory;
std::mutex handcraftHistoryLock;
HandcraftHistory handcraftHistory;
std::atomic<NativeDryingRecipeTest> dryingRecipeTest{nullptr};

struct SubmissionScope {
    explicit SubmissionScope(Submission& value) noexcept : previous(std::exchange(submitting, &value)) {}
    ~SubmissionScope() { submitting = previous; }
    Submission* previous;
};

struct CraftSelectionScope {
    explicit CraftSelectionScope(const CraftSelection* value) noexcept
        : previous(std::exchange(selectedHandcraft, value)) {}
    ~CraftSelectionScope() { selectedHandcraft = previous; }
    const CraftSelection* previous;
};

uint32_t recipeIndex(const unsigned char* action) noexcept
{
    uint32_t recipe = 0;
    std::memcpy(&recipe, action + recipeOffset, sizeof recipe);
    return recipe;
}

RequestIdentity requestIdentity(const unsigned char* request) noexcept
{
    uint32_t ticket = 0;
    if (std::memcmp(request + markerOffset, ticketMarker.data(), ticketMarker.size()) == 0) {
        ticket = static_cast<uint32_t>(request[ticketOffset]) |
            static_cast<uint32_t>(request[ticketOffset + 1]) << 8 |
            static_cast<uint32_t>(request[ticketOffset + 2]) << 16;
    }
    return {recipeIndex(request), ticket};
}

void setRequestTicket(unsigned char* request, uint32_t ticket) noexcept
{
    // The append, input pump, and action setup copy both padding spans verbatim.
    request[ticketOffset] = static_cast<unsigned char>(ticket);
    request[ticketOffset + 1] = static_cast<unsigned char>(ticket >> 8);
    request[ticketOffset + 2] = static_cast<unsigned char>(ticket >> 16);
    std::memcpy(request + markerOffset, ticketMarker.data(), ticketMarker.size());
}

bool localCraft(const unsigned char* local, const unsigned char* actor, const unsigned char* action) noexcept
{
    return local && actor == local && action && action[0] == craftAction;
}

void useWorld(uint64_t world) noexcept
{
    if (history.revision != world) {
        for (auto& row : history.rows)
            row.items.reset();
        history.pending.clear();
        history.revision = world;
        history.latest = 0;
    }
}

auto findPending(RequestIdentity identity) noexcept
{
    auto& pending = history.pending;
    if (!identity.ticket)
        return pending.end();
    const auto entry = std::lower_bound(pending.begin(), pending.end(), identity.ticket,
        [](const PendingRequest& request, uint32_t ticket) { return request.identity.ticket < ticket; });
    return entry != pending.end() && entry->identity.ticket == identity.ticket && entry->identity.recipe == identity.recipe ?
        entry : pending.end();
}

void publish(RequestIdentity request, CraftOutcomeStatus status,
    std::optional<CraftOutcomeItems> items = std::nullopt) noexcept
{
    const auto sequence = ++history.latest;
    history.rows[(sequence - 1) % historyCapacity] = {sequence, request.recipe, status, request.ticket, std::move(items)};
}

void record(uint64_t world, RequestIdentity request, CraftOutcomeStatus status,
    std::optional<CraftOutcomeItems> items = std::nullopt) noexcept
{
    if (world != worldSaveState().revision)
        return;
    useWorld(world);
    const auto pending = findPending(request);
    if (pending != history.pending.end())
        history.pending.erase(pending);
    else
        request.ticket = 0;
    publish(request, status, std::move(items));
}

const unsigned char* gameImage() noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return image;
}

const unsigned char* localPlayer() noexcept
{
    return ef4Layout() && networkRole() == NetworkRole::Standalone ? gameImage() + ef4PlayerRva : nullptr;
}

std::optional<CraftSelection> selectedItemFor(const unsigned char* image, const unsigned char* actor,
    const unsigned char* request) noexcept
{
    if (actor != image + fiveAcPlayerRva || networkRole() != NetworkRole::Standalone ||
        !readable(request, requestSize) || request[0] != craftAction)
        return std::nullopt;
    uint32_t marker = 0;
    uint32_t item = 0;
    std::memcpy(&marker, request + selectedItemMarkerOffset, sizeof marker);
    std::memcpy(&item, request + selectedItemOffset, sizeof item);
    if (marker != selectedItemMarker || !item)
        return std::nullopt;
    return CraftSelection{worldSaveState().revision, actor, recipeIndex(request), item};
}

bool runsNativeHandcraftCallback(const unsigned char* row) noexcept
{
    struct CallbackName { const char* text; int64_t size; } name{};
    std::memcpy(&name, row + fiveAcRecipeOnCreateOffset, sizeof name);
    if (name.size <= 0 || name.size > handcraftSliceLimit || !readable(name.text, static_cast<size_t>(name.size)))
        return false;
    const std::string_view alias(name.text, static_cast<size_t>(name.size));
    return std::find(std::begin(fiveAcNativeOnCreate), std::end(fiveAcNativeOnCreate), alias) !=
        std::end(fiveAcNativeOnCreate);
}

std::optional<HandcraftObservation> beginHandcraft(const unsigned char* image, const unsigned char* actor,
    const unsigned char* action, void* context)
{
    if (!fiveAcLayout() || actor != image + fiveAcPlayerRva || !context ||
        networkRole() != NetworkRole::Standalone || !readable(action, recipeOffset + sizeof(uint32_t)))
        return std::nullopt;
    const auto world = worldSaveState().revision;
    auto* recipes = activeCraftRecipes();
    if (!world || !recipes)
        return std::nullopt;

    const auto recipe = recipeIndex(action);
    auto name = recipes->nativeName(recipe);
    auto callback = recipes->callbacks(name).onCreate;
    if (name.empty() || callback.empty())
        return std::nullopt;

    struct RecipeTable { const unsigned char* rows; int64_t count; } table{};
    std::memcpy(&table, image + fiveAcCraftRecipesRva, sizeof table);
    if (!table.rows || recipe >= table.count)
        return std::nullopt;
    const auto* row = table.rows + static_cast<size_t>(recipe) * fiveAcRecipeStride;
    if (!readable(row, fiveAcRecipeStride) || runsNativeHandcraftCallback(row))
        return std::nullopt;
    int64_t inputCount = 0;
    std::memcpy(&inputCount, row + handcraftInputCountOffset, sizeof inputCount);
    if (inputCount < 0 || inputCount > handcraftSliceLimit)
        return std::nullopt;
    return HandcraftObservation{world, actor, row, recipe, inputCount,
        {std::move(name), std::move(callback), {}, {}}};
}

bool captureHandcraftInputs(const unsigned char* image, HandcraftObservation& observed,
    const NativeCraftMatches* matches, void* context)
{
    if (!readable(matches, sizeof *matches) || matches->count != observed.inputCount)
        return false;
    const auto selected = copyCraftInputSelection(*matches);
    if (!selected)
        return false;

    CraftItemRegistry registry{};
    for (size_t index = 0; index < selected->size(); ++index) {
        const auto rule = readNativeCraftRule(observed.row, CraftRecipeSide::Inputs, index, registry, false);
        if (!rule)
            return false;
        // Vanilla getAllConsumedItems includes applied item input rows, excluding Keep and liquid resources.
        if (rule->keep || rule->fluid)
            continue;
        for (const auto id : (*selected)[index]) {
            auto snapshot = captureNativeInventoryItem(image, context, id);
            if (!snapshot)
                return false;
            observed.completion.consumed.push_back(std::move(*snapshot));
        }
    }
    return true;
}

bool captureHandcraftProducts(const unsigned char* image, HandcraftObservation& observed,
    const HandcraftProducts* products, void* context)
{
    if (!readable(products, sizeof *products) || products->count < 0 || products->count > handcraftSliceLimit)
        return false;
    if (!products->count)
        return true;
    if (!readable(products->slots, static_cast<size_t>(products->count) * sizeof(int64_t)))
        return false;

    int64_t slotCount = 0;
    std::memcpy(&slotCount, image + fiveAcItemSlotCount, sizeof slotCount);
    using ItemIdFromSlot = uint32_t (*)(int64_t slot, void* context);
    const auto itemId = reinterpret_cast<ItemIdFromSlot>(image + fiveAcItemIdFromSlot);
    auto& created = observed.completion.created;
    created.reserve(static_cast<size_t>(products->count));
    for (int64_t i = 0; i < products->count; ++i) {
        const auto slot = products->slots[i];
        if (slot < 0 || slot >= slotCount)
            return false;
        const auto id = itemId(slot, context);
        if (!id || !nativeInventoryItem(image, id))
            return false;
        created.push_back(id);
    }
    return true;
}

void publishHandcraft(const unsigned char* image, HandcraftObservation& observed)
{
    if (!observed.capturedInputs || !observed.capturedProducts || worldSaveState().revision != observed.world)
        return;
    for (const auto id : observed.completion.created) {
        const auto item = nativeInventoryItem(image, id);
        if (!item || !item->owner) {
            noteLoad("recipe", observed.completion.recipe.c_str(), false,
                "native handcraft product no longer belongs to a container");
            return;
        }
    }
    const std::lock_guard<std::mutex> guard(handcraftHistoryLock);
    if (handcraftHistory.revision > observed.world)
        return;
    if (handcraftHistory.revision != observed.world) {
        handcraftHistory.pending.clear();
        handcraftHistory.revision = observed.world;
    }
    handcraftHistory.pending.push_back(std::move(observed.completion));
}

bool testDryingSelection(const unsigned char* image, const unsigned char* rack, int64_t recipeIndex,
    int64_t count, void* context)
{
    auto* recipes = activeCraftRecipes();
    if (!recipes || recipeIndex < 0 || recipeIndex > UINT32_MAX)
        return true;
    auto name = recipes->nativeName(static_cast<uint32_t>(recipeIndex));
    auto callback = recipes->callbacks(name).onTest;
    if (callback.empty())
        return true;

    const auto test = dryingRecipeTest.load(std::memory_order_acquire);
    if (!test || !context || count <= 0 || !readable(rack, dryingInputOffset + sizeof(uint32_t))) {
        noteLoad("recipe", name.c_str(), false, "native drying OnTest could not obtain its live inputs");
        return false;
    }
    uint32_t container;
    std::memcpy(&container, rack + dryingInputOffset, sizeof container);
    const auto input = nativeInventoryItems(image, container);
    if (!container || !input || static_cast<uint64_t>(count) > input->size())
        return false;
    const auto first = nativeInventoryItem(image, input->front());
    if (!first || first->owner != container)
        return false;
    DryingCraftTest selected{std::move(name), std::move(callback), {}};
    selected.inputs.reserve(static_cast<size_t>(count));
    for (const auto id : *input) {
        const auto item = nativeInventoryItem(image, id);
        if (item && item->owner == container && item->definition == first->definition) {
            selected.inputs.push_back(id);
            if (selected.inputs.size() == static_cast<size_t>(count))
                break;
        }
    }
    if (selected.inputs.size() != static_cast<size_t>(count)) {
        noteLoad("recipe", selected.recipe.c_str(), false, "native drying OnTest could not resolve the selected item ids");
        return false;
    }
    const auto world = worldSaveState().revision;
    if (!test(selected, image, context) || worldSaveState().revision != world ||
        !readable(rack, dryingInputOffset + sizeof(uint32_t)))
        return false;
    uint32_t currentContainer;
    std::memcpy(&currentContainer, rack + dryingInputOffset, sizeof currentContainer);
    if (currentContainer == container && nativeInventoryItems(image, container) == input)
        return true;
    noteLoad("recipe", selected.recipe.c_str(), false, "drying input changed during its Lua OnTest callback");
    return false;
}

std::optional<DryingObservation> captureDrying(const unsigned char* image, const unsigned char* rack,
    const int32_t* square, int64_t slot, void* context)
{
    auto* recipes = activeCraftRecipes();
    if (!recipes || !dryingRecipeTest.load(std::memory_order_acquire) || !context ||
        networkRole() != NetworkRole::Standalone || slot < 0 ||
        static_cast<uint64_t>(slot) >= dryingCraftLimit || !readable(rack, dryingCraftCount + 1) ||
        slot >= rack[dryingCraftCount] || !readable(square, sizeof(int32_t) * 3))
        return std::nullopt;

    const auto* craft = rack + dryingCraftsOffset + static_cast<size_t>(slot) * dryingCraftSize;
    uint16_t encodedRecipe = 0;
    uint32_t held = 0;
    uint32_t output = 0;
    std::memcpy(&encodedRecipe, craft, sizeof encodedRecipe);
    std::memcpy(&held, craft + dryingHeldOffset, sizeof held);
    std::memcpy(&output, rack + dryingOutputOffset, sizeof output);
    if (!encodedRecipe || !held || !output || held == output || !craft[2])
        return std::nullopt;

    auto name = recipes->nativeName(static_cast<uint32_t>(encodedRecipe - 1));
    auto callback = recipes->callbacks(name).onCreate;
    if (name.empty() || callback.empty())
        return std::nullopt;
    auto priorOutput = nativeInventoryItems(image, output);
    const auto inputs = nativeInventoryItems(image, held);
    if (!priorOutput || !inputs || inputs->empty())
        return std::nullopt;

    DryingObservation observed{worldSaveState().revision, output, craft[2], std::move(*priorOutput),
        {std::move(name), std::move(callback), {square[0], square[1], square[2]}, held, {}, {}}};
    auto& captured = observed.completion.consumed;
    captured.reserve(inputs->size());
    for (const auto id : *inputs) {
        const auto item = nativeInventoryItem(image, id);
        auto snapshot = item && item->owner == held ? captureNativeInventoryItem(image, context, id) : std::nullopt;
        if (!snapshot)
            return std::nullopt;
        captured.push_back(std::move(*snapshot));
    }
    return observed;
}

void publishDrying(const unsigned char* image, DryingObservation& observed)
{
    if (worldSaveState().revision != observed.world)
        return;
    const auto output = nativeInventoryItems(image, observed.output);
    if (!output)
        return;
    auto& result = observed.completion;
    for (const auto id : *output) {
        if (std::find(observed.priorOutput.begin(), observed.priorOutput.end(), id) != observed.priorOutput.end())
            continue;
        const auto item = nativeInventoryItem(image, id);
        if (!item || item->owner != observed.output)
            return;
        result.created.push_back(id);
    }
    if (result.created.size() != observed.expectedCount ||
        std::any_of(result.consumed.begin(), result.consumed.end(), [image](const auto& item) {
            return nativeInventoryItem(image, item.id).has_value();
        }))
        return;
    const std::lock_guard<std::mutex> guard(dryingHistoryLock);
    if (dryingHistory.revision > observed.world)
        return;
    if (dryingHistory.revision != observed.world) {
        dryingHistory.pending.clear();
        dryingHistory.revision = observed.world;
    }
    dryingHistory.pending.push_back(std::move(result));
}
}

const char* craftOutcomeStatusName(CraftOutcomeStatus status) noexcept
{
    switch (status) {
    case CraftOutcomeStatus::Completed: return "completed";
    case CraftOutcomeStatus::InputsUnavailable: return "inputs-unavailable";
    case CraftOutcomeStatus::Refused: return "refused";
    case CraftOutcomeStatus::Interrupted: return "interrupted";
    }
    return "unknown";
}

void setNativeDryingRecipeTest(NativeDryingRecipeTest test) noexcept
{
    dryingRecipeTest.store(test, std::memory_order_release);
}

std::vector<DryingCraftCompletion> takeDryingCraftCompletions(uint64_t world)
{
    std::vector<DryingCraftCompletion> completed;
    const std::lock_guard<std::mutex> guard(dryingHistoryLock);
    if (dryingHistory.revision != world) {
        if (dryingHistory.revision < world) {
            dryingHistory.pending.clear();
            dryingHistory.revision = world;
        }
        return completed;
    }
    completed.swap(dryingHistory.pending);
    return completed;
}

void clearDryingCraftCompletions()
{
    const auto revision = worldSaveState().revision;
    const std::lock_guard<std::mutex> guard(dryingHistoryLock);
    dryingHistory.pending.clear();
    dryingHistory.revision = revision;
}

std::vector<HandcraftCompletion> takeHandcraftCompletions(uint64_t world)
{
    const std::lock_guard<std::mutex> guard(handcraftHistoryLock);
    if (handcraftHistory.revision < world) {
        handcraftHistory.pending.clear();
        handcraftHistory.revision = world;
    }
    if (handcraftHistory.revision != world)
        return {};
    return std::exchange(handcraftHistory.pending, {});
}

void clearHandcraftCompletions()
{
    const auto revision = worldSaveState().revision;
    const std::lock_guard<std::mutex> guard(handcraftHistoryLock);
    handcraftHistory.pending.clear();
    handcraftHistory.revision = revision;
}

std::vector<CraftOutcome> craftOutcomesAfter(uint64_t world, uint64_t sequence)
{
    auto* recipes = activeCraftRecipes();
    if (!recipes || history.latest <= sequence || history.revision != world || worldSaveState().revision != world)
        return {};

    const auto count = std::min(history.latest - sequence, static_cast<uint64_t>(history.rows.size()));
    std::vector<CraftOutcome> rows;
    rows.reserve(static_cast<size_t>(count));
    for (auto index = history.latest - count; index < history.latest; ++index) {
        const auto& row = history.rows[index % history.rows.size()];
        if (auto recipe = recipes->nativeName(row.recipe); !recipe.empty())
            rows.push_back({row.sequence, std::move(recipe), row.status});
    }
    return rows;
}

std::optional<CraftOutcome> craftOutcomeForTicket(uint64_t world, uint32_t ticket)
{
    auto* recipes = activeCraftRecipes();
    if (!ticket || !recipes || history.revision != world || worldSaveState().revision != world)
        return {};
    const auto oldest = history.latest - std::min(history.latest, static_cast<uint64_t>(historyCapacity));
    for (auto index = history.latest; index > oldest; --index) {
        const auto& row = history.rows[(index - 1) % historyCapacity];
        if (row.ticket == ticket) {
            auto recipe = recipes->nativeName(row.recipe);
            if (recipe.empty())
                return {};
            return CraftOutcome{row.sequence, std::move(recipe), row.status};
        }
    }
    return {};
}

std::optional<CraftOutcomeItems> craftItemsForOutcome(uint64_t world, uint64_t sequence)
{
    if (!sequence || sequence > history.latest || history.latest - sequence >= historyCapacity ||
        history.revision != world || worldSaveState().revision != world)
        return {};
    return history.rows[(sequence - 1) % historyCapacity].items;
}

std::vector<uint32_t> submitTrackedCrafts(uint64_t world, const CraftRecipeAction& recipe,
    const NativeCraftActions& actions, int count)
{
    if (count < 1 || count > NativeCraftActionFrame::batchLimit || !actions.requests || !actions.plan ||
        world != worldSaveState().revision)
        return {};
    useWorld(world);
    size_t reserved = static_cast<size_t>(count);
    for (auto* parent = submitting; parent; parent = parent->parent)
        reserved += parent->remaining;
    if (reserved > lastTicketValue - lastTicket)
        return {};

    Submission state{world, actions.requests, static_cast<uint32_t>(recipe.index), static_cast<size_t>(count), {}, submitting};
    try {
        state.tickets.reserve(state.remaining);
        history.pending.reserve(history.pending.size() + reserved);
    } catch (const std::exception&) {
        return {};
    }
    const SubmissionScope scope(state);
    actions.plan(actions.actor, recipe.index, count, 0, actions.context);
    return std::move(state.tickets);
}

bool submitSelectedHandcraft(const CraftRecipeAction& recipe, const NativeCraftActions& actions, uint32_t item) noexcept
{
    const CraftSelection selection{worldSaveState().revision, actions.actor, recipe.index, item};
    const CraftSelectionScope scope(&selection);
    return actions.plan(actions.actor, recipe.index, 1, item, actions.context) == 1;
}

uint64_t observeCraftAppend(NativeCraftRequestQueue* queue, const unsigned char* request, const void* location,
    uint64_t* appended, void* context, AppendCraftRequest append) noexcept
{
    auto* submission = submitting;
    if (!submission || submission->queue != queue || !submission->remaining || !request || !appended ||
        request[0] != craftAction || recipeIndex(request) != submission->recipe ||
        submission->world != worldSaveState().revision)
        return append(queue, request, location, appended, context);

    --submission->remaining;
    const RequestIdentity identity{submission->recipe, ++lastTicket};
    alignas(8) std::array<unsigned char, requestSize> stamped;
    std::memcpy(stamped.data(), request, stamped.size());
    setRequestTicket(stamped.data(), identity.ticket);
    history.pending.push_back({identity});
    const auto result = append(queue, stamped.data(), location, appended, context);
    if (history.revision == submission->world) {
        if (*appended)
            submission->tickets.push_back(identity.ticket);
        else if (const auto pending = findPending(identity); pending != history.pending.end())
            history.pending.erase(pending);
    }
    return result;
}

void refreshTrackedCrafts(uint64_t world, const unsigned char* actor, const NativeCraftRequestQueue* requests) noexcept
{
    if (world != worldSaveState().revision)
        return;
    useWorld(world);
    if (history.pending.empty() || !actor || !requests || !readable(requests, sizeof(*requests)))
        return;
    const auto count = requests->count;
    const auto active = actor[ef4PlayerItemActionCountOffset];
    if (count < 0 || static_cast<uint64_t>(count) > std::numeric_limits<size_t>::max() / requestSize ||
        (count != 0 && !readable(requests->data, static_cast<size_t>(count) * requestSize)) || active > nativeItemActionCapacity)
        return;

    for (auto& pending : history.pending)
        pending.found = false;
    const auto note = [](const unsigned char* request) {
        if (request[0] == craftAction) {
            if (auto pending = findPending(requestIdentity(request)); pending != history.pending.end())
                pending->found = true;
        }
    };
    for (int64_t index = 0; index < count; ++index)
        note(requests->data + static_cast<size_t>(index) * requestSize);
    for (size_t index = 0; index < active; ++index)
        note(actor + itemActionsOffset + index * itemActionSize);

    // At the world callback both the input pump and the actor step have returned.
    const auto remaining = std::remove_if(history.pending.begin(), history.pending.end(), [](const PendingRequest& pending) {
        if (!pending.found)
            publish(pending.identity, CraftOutcomeStatus::Interrupted);
        return !pending.found;
    });
    history.pending.erase(remaining, history.pending.end());
}

void observeCraftFinish(const unsigned char* image, const unsigned char* local, unsigned char* actor, const unsigned char* action,
    void* context, CraftFinish finish) noexcept
{
    const bool track = localCraft(local, actor, action);
    const auto world = track ? worldSaveState().revision : 0;
    FinishObservation observation{actor, track ? requestIdentity(action) : RequestIdentity{}, std::nullopt, std::nullopt};
    auto* previous = std::exchange(observing, track ? &observation : nullptr);
    finish(actor, action, context);
    observing = previous;
    if (observation.matched.has_value()) {
        const auto status = *observation.matched ? CraftOutcomeStatus::Completed : CraftOutcomeStatus::InputsUnavailable;
        if (observation.items && world == worldSaveState().revision) {
            for (auto& item : observation.items->createdItems) {
                if (const auto snapshot = nativeInventoryItem(image, item.id))
                    item.container = snapshot->owner;
            }
        }
        record(world, observation.request, status, std::move(observation.items));
    }
}

void observeCraftMatch(const unsigned char* actor, int64_t recipe, bool matched, const NativeCraftMatches* items) noexcept
{
    if (!observing || observing->actor != actor || observing->request.recipe != recipe)
        return;
    observing->matched = matched;
    observing->items.reset();
    if (matched && items) {
        try {
            if (auto inputs = copyCraftInputSelection(*items))
                observing->items = CraftOutcomeItems{std::move(*inputs), {}};
        } catch (const std::exception&) {
            // The engine can continue the craft if the observer cannot copy its scratch result.
        }
    }
}

void observeCraftItemCreated(uint32_t item) noexcept
{
    if (!item || !observing || !observing->items)
        return;
    try {
        observing->items->createdItems.push_back({item, 0});
    } catch (const std::exception&) {
        observing->items.reset();
    }
}

void observeCraftRefusal(const unsigned char* local, const unsigned char* actor, const unsigned char* request) noexcept
{
    if (localCraft(local, actor, request))
        record(worldSaveState().revision, requestIdentity(request), CraftOutcomeStatus::Refused);
}

void observeCraftInterruption(const unsigned char* local, unsigned char* actor, const void* reason,
    void* context, ClearItemActions clear) noexcept
{
    if (!local || actor != local) {
        clear(actor, reason, context);
        return;
    }
    const auto world = worldSaveState().revision;
    const auto actions = std::min<size_t>(actor[ef4PlayerItemActionCountOffset], nativeItemActionCapacity);
    std::array<RequestIdentity, nativeItemActionCapacity> captured{};
    size_t count = 0;
    for (size_t index = 0; index < actions; ++index) {
        const auto* action = actor + itemActionsOffset + index * itemActionSize;
        if (action[0] == craftAction)
            captured[count++] = requestIdentity(action);
    }
    clear(actor, reason, context);
    if (actor[ef4PlayerItemActionCountOffset] == 0) {
        for (size_t index = 0; index < count; ++index)
            record(world, captured[index], CraftOutcomeStatus::Interrupted);
    }
}
}

extern "C" __declspec(dllexport) uint64_t PzreNativeCraftAppend(pzre::NativeCraftRequestQueue* queue,
    const unsigned char* request, const void* location, uint64_t* appended, void* context) noexcept
{
    const auto append = reinterpret_cast<pzre::AppendCraftRequest>(pzre::gameImage() + 0x1497e0);
    return pzre::observeCraftAppend(queue, request, location, appended, context, append);
}

extern "C" __declspec(dllexport) uint8_t PzreNativeCraftPrepare(unsigned char* actor, const unsigned char* request,
    unsigned char* action, void* context) noexcept
{
    using Prepare = uint8_t (*)(unsigned char*, const unsigned char*, unsigned char*, void*);
    const auto prepare = reinterpret_cast<Prepare>(pzre::gameImage() + 0x66e90);
    const auto accepted = prepare(actor, request, action, context);
    if (!accepted)
        pzre::observeCraftRefusal(pzre::localPlayer(), actor, request);
    return accepted;
}

extern "C" __declspec(dllexport) uint8_t PzreNativeCraftStart(unsigned char* actor, const unsigned char* action,
    void* context) noexcept
{
    using Start = uint8_t (*)(unsigned char*, const unsigned char*, void*);
    const auto start = reinterpret_cast<Start>(pzre::gameImage() + 0x645e0);
    const auto accepted = start(actor, action, context);
    if (!accepted)
        pzre::observeCraftRefusal(pzre::localPlayer(), actor, action);
    return accepted;
}

extern "C" __declspec(dllexport) void PzreNativeCraftFinish(unsigned char* actor, const unsigned char* action,
    void* context) noexcept
{
    const auto finish = reinterpret_cast<pzre::CraftFinish>(pzre::gameImage() + 0x68490);
    pzre::observeCraftFinish(pzre::gameImage(), pzre::localPlayer(), actor, action, context, finish);
}

extern "C" __declspec(dllexport) uint8_t PzreNativeCraftFinishMatch(const unsigned char* actor, int64_t recipe,
    const pzre::NativeCraftSources* sources, void* reservedItems, uint32_t item, pzre::NativeCraftMatches* matches,
    void* context) noexcept
{
    const auto match = reinterpret_cast<pzre::NativeCraftActions::Match>(pzre::gameImage() + 0x61360);
    const auto matched = match(actor, recipe, sources, reservedItems, item, matches, context);
    pzre::observeCraftMatch(actor, recipe, matched != 0, matches);
    return matched;
}

extern "C" __declspec(dllexport) uint32_t PzreNativeCraftCreateItem(uint32_t definition, uint32_t container,
    void* context) noexcept
{
    using Create = uint32_t (*)(uint32_t, uint32_t, void*);
    const auto create = reinterpret_cast<Create>(pzre::gameImage() + 0x5a1a70);
    const auto item = create(definition, container, context);
    pzre::observeCraftItemCreated(item);
    return item;
}

extern "C" __declspec(dllexport) void PzreNativeCraftInterrupt(unsigned char* actor, const void* reason,
    void* context) noexcept
{
    const auto clear = reinterpret_cast<pzre::ClearItemActions>(pzre::gameImage() + 0x5aaf20);
    pzre::observeCraftInterruption(pzre::localPlayer(), actor, reason, context, clear);
}

extern "C" __declspec(dllexport) uint64_t PzreFiveAcHandcraftAppend(pzre::NativeCraftRequestQueue* queue,
    const unsigned char* request, const void* location, uint64_t* appended, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    const auto append = reinterpret_cast<pzre::AppendCraftRequest>(image + pzre::fiveAcHandcraftAppend);
    const auto* selection = pzre::selectedHandcraft;
    if (!selection || reinterpret_cast<const unsigned char*>(queue) != image + pzre::fiveAcHandcraftQueue ||
        selection->world != pzre::worldSaveState().revision || !request || request[0] != pzre::craftAction ||
        selection->recipe != pzre::recipeIndex(request))
        return append(queue, request, location, appended, context);
    alignas(8) std::array<unsigned char, pzre::requestSize> stamped;
    std::memcpy(stamped.data(), request, stamped.size());
    std::memcpy(stamped.data() + pzre::selectedItemMarkerOffset, &pzre::selectedItemMarker, sizeof(uint32_t));
    std::memcpy(stamped.data() + pzre::selectedItemOffset, &selection->item, sizeof selection->item);
    return append(queue, stamped.data(), location, appended, context);
}

extern "C" __declspec(dllexport) void PzreFiveAcHandcraftStart(unsigned char* actor, const unsigned char* request,
    unsigned char* action, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    using CraftStart = void (*)(unsigned char*, const unsigned char*, unsigned char*, void*);
    const auto start = reinterpret_cast<CraftStart>(image + pzre::fiveAcHandcraftStart);
    const auto selection = pzre::selectedItemFor(image, actor, request);
    const pzre::CraftSelectionScope scope(selection ? &*selection : nullptr);
    start(actor, request, action, context);
}

extern "C" __declspec(dllexport) void PzreFiveAcHandcraftFinish(unsigned char* actor,
    const unsigned char* action, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    const auto finish = reinterpret_cast<pzre::CraftFinish>(image + pzre::fiveAcHandcraftFinish);
    const auto selection = pzre::selectedItemFor(image, actor, action);
    const pzre::CraftSelectionScope scope(selection ? &*selection : nullptr);
    std::optional<pzre::HandcraftObservation> observed;
    try {
        observed = pzre::beginHandcraft(image, actor, action, context);
    } catch (const std::exception& error) {
        pzre::log("Could not observe native handcraft", error.what());
    }
    auto* previous = std::exchange(pzre::observingHandcraft, observed ? &*observed : nullptr);
    finish(actor, action, context);
    pzre::observingHandcraft = previous;
    if (observed) {
        try {
            pzre::publishHandcraft(image, *observed);
        } catch (const std::exception& error) {
            pzre::log("Could not publish native handcraft", error.what());
        }
    }
}

extern "C" __declspec(dllexport) uint8_t PzreFiveAcHandcraftMatch(const unsigned char* actor, int64_t recipe,
    const pzre::NativeCraftSources* sources, void* reservedItems, uint32_t item, pzre::NativeCraftMatches* matches,
    void* context) noexcept
{
    const auto* image = pzre::gameImage();
    const auto match = reinterpret_cast<pzre::NativeCraftActions::Match>(image + pzre::fiveAcHandcraftMatch);
    const auto* selection = pzre::selectedHandcraft;
    const bool pinned = selection && selection->actor == actor && selection->recipe == recipe &&
        selection->world == pzre::worldSaveState().revision;
    const auto matched = match(actor, recipe, sources, reservedItems, pinned ? selection->item : item, matches, context);
    if (matched && pinned) {
        try {
            const auto inputs = matches ? pzre::copyCraftInputSelection(*matches) : std::nullopt;
            if (!inputs || std::none_of(inputs->begin(), inputs->end(), [&](const auto& input) {
                return std::find(input.begin(), input.end(), selection->item) != input.end();
            }))
                return 0;
        } catch (const std::exception&) {
            return 0;
        }
    }
    auto* observed = pzre::observingHandcraft;
    if (matched && observed && observed->actor == actor && observed->recipe == recipe) {
        try {
            observed->capturedInputs = pzre::captureHandcraftInputs(image, *observed, matches, context);
            if (!observed->capturedInputs) {
                pzre::noteLoad("recipe", observed->completion.recipe.c_str(), false,
                    "could not capture native handcraft inputs");
            }
        } catch (const std::exception& error) {
            pzre::log("Could not capture native handcraft inputs", error.what());
        }
    }
    return matched;
}

extern "C" __declspec(dllexport) void PzreFiveAcHandcraftProducts(unsigned char* actor,
    const unsigned char* recipe, const pzre::NativeCraftMatches* matches,
    const pzre::HandcraftProducts* products, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    using FinishProducts = void (*)(unsigned char*, const unsigned char*, const pzre::NativeCraftMatches*,
        const pzre::HandcraftProducts*, void*);
    const auto postprocess = reinterpret_cast<FinishProducts>(image + pzre::fiveAcHandcraftPostprocess);
    auto* observed = pzre::observingHandcraft;
    if (observed && observed->actor == actor && observed->row == recipe && observed->capturedInputs) {
        try {
            observed->capturedProducts = pzre::captureHandcraftProducts(image, *observed, products, context);
            if (!observed->capturedProducts) {
                pzre::noteLoad("recipe", observed->completion.recipe.c_str(), false,
                    "could not capture native handcraft products");
            }
        } catch (const std::exception& error) {
            pzre::log("Could not capture native handcraft products", error.what());
        }
    }
    postprocess(actor, recipe, matches, products, context);
}

extern "C" __declspec(dllexport) void PzreNativeDryingFinish(unsigned char* rack, const int32_t* square,
    int64_t slot, uint32_t cancel, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    using Finish = void (*)(unsigned char*, const int32_t*, int64_t, uint32_t, void*);
    const auto finish = reinterpret_cast<Finish>(image + pzre::fiveAcDryingRemove);
    std::optional<pzre::DryingObservation> observed;
    if (!cancel && pzre::fiveAcLayout()) {
        try {
            observed = pzre::captureDrying(image, rack, square, slot, context);
        } catch (const std::exception& error) {
            pzre::log("Could not capture native drying inputs", error.what());
        }
    }
    finish(rack, square, slot, cancel, context);
    if (observed) {
        try {
            pzre::publishDrying(image, *observed);
        } catch (const std::exception& error) {
            pzre::log("Could not capture native drying results", error.what());
        }
    }
}

extern "C" __declspec(dllexport) uint8_t PzreNativeDryingStart(const unsigned char* rack,
    int64_t* recipe, int64_t* count, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    using Select = uint8_t (*)(const unsigned char*, int64_t*, int64_t*, void*);
    const auto select = reinterpret_cast<Select>(image + pzre::fiveAcDryingSelect);
    const auto accepted = select(rack, recipe, count, context);
    if (!accepted || !pzre::fiveAcLayout() || pzre::networkRole() != pzre::NetworkRole::Standalone)
        return accepted;
    try {
        return pzre::testDryingSelection(image, rack, *recipe, *count, context) ? accepted : 0;
    } catch (const std::exception& error) {
        pzre::log("Could not test native drying inputs", error.what());
        return 0;
    }
}
