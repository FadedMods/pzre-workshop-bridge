#pragma once

#include "craft_recipes.hpp"
#include "lua_inventory.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace pzre {
enum class CraftOutcomeStatus : uint8_t { Completed, InputsUnavailable, Refused, Interrupted };

struct CraftOutcome {
    uint64_t sequence;
    std::string recipe;
    CraftOutcomeStatus status;
};

struct CreatedCraftItem {
    uint32_t id;
    uint32_t container;
};

struct CraftOutcomeItems {
    CraftInputSelection matchedInputs;
    std::vector<CreatedCraftItem> createdItems;
};

struct DryingCraftCompletion {
    std::string recipe;
    std::string onCreate;
    std::array<int32_t, 3> square;
    uint32_t heldContainer;
    std::vector<NativeInventoryItemSnapshot> consumed;
    std::vector<uint32_t> created;
};

struct HandcraftCompletion {
    std::string recipe;
    std::string onCreate;
    std::vector<NativeInventoryItemSnapshot> consumed;
    std::vector<uint32_t> created;
};

struct DryingCraftTest {
    std::string recipe;
    std::string callback;
    std::vector<uint32_t> inputs;
};

using NativeDryingRecipeTest = bool (*)(const DryingCraftTest&, const unsigned char* image, void* context);
void setNativeDryingRecipeTest(NativeDryingRecipeTest test) noexcept;

std::vector<CraftOutcome> craftOutcomesAfter(uint64_t world, uint64_t sequence);
std::optional<CraftOutcome> craftOutcomeForTicket(uint64_t world, uint32_t ticket);
std::optional<CraftOutcomeItems> craftItemsForOutcome(uint64_t world, uint64_t sequence);
const char* craftOutcomeStatusName(CraftOutcomeStatus status) noexcept;
std::vector<DryingCraftCompletion> takeDryingCraftCompletions(uint64_t world);
std::vector<HandcraftCompletion> takeHandcraftCompletions(uint64_t world);
void clearDryingCraftCompletions();
void clearHandcraftCompletions();

using CraftFinish = void (*)(unsigned char* actor, const unsigned char* action, void* context);
using ClearItemActions = void (*)(unsigned char* actor, const void* reason, void* context);
using AppendCraftRequest = uint64_t (*)(NativeCraftRequestQueue* queue, const unsigned char* request,
    const void* location, uint64_t* appended, void* context);

std::vector<uint32_t> submitTrackedCrafts(uint64_t world, const CraftRecipeAction& recipe,
    const NativeCraftActions& actions, int count);
bool submitSelectedHandcraft(const CraftRecipeAction& recipe, const NativeCraftActions& actions, uint32_t item) noexcept;
uint64_t observeCraftAppend(NativeCraftRequestQueue* queue, const unsigned char* request, const void* location,
    uint64_t* appended, void* context, AppendCraftRequest append) noexcept;
void refreshTrackedCrafts(uint64_t world, const unsigned char* actor, const NativeCraftRequestQueue* requests) noexcept;

void observeCraftFinish(const unsigned char* image, const unsigned char* local, unsigned char* actor, const unsigned char* action,
    void* context, CraftFinish finish) noexcept;
void observeCraftMatch(const unsigned char* actor, int64_t recipe, bool matched,
    const NativeCraftMatches* items = nullptr) noexcept;
void observeCraftItemCreated(uint32_t item) noexcept;
void observeCraftRefusal(const unsigned char* local, const unsigned char* actor, const unsigned char* request) noexcept;
void observeCraftInterruption(const unsigned char* local, unsigned char* actor, const void* reason,
    void* context, ClearItemActions clear) noexcept;
}
