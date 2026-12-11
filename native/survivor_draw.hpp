#pragma once
#include <cstdint>

namespace pzre {
void setLocalActionHandItems(uint32_t primary, uint32_t secondary) noexcept;
void clearLocalActionHandItems() noexcept;

// Stages the native play call's viewport and frame context for its actor pass.
void stageSurvivorDraw(const void* parameters, float delta, void* context) noexcept;
uint64_t survivorDrawSubmissions() noexcept;

}
