#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

namespace pzre {
enum class ZombieSwitch : int8_t { Native = -1, Off = 0, On = 1 };
using ZombieSwitchRef = std::shared_ptr<std::atomic<ZombieSwitch>>;

bool bindEf4ZombieMelee(const void* collection, uint32_t id, const ZombieSwitchRef& attack,
    const ZombieSwitchRef& biteDone) noexcept;
void unbindEf4ZombieMelee(const void* collection, uint32_t id, const ZombieSwitchRef& owner) noexcept;
void clearEf4ZombieMelee() noexcept;
}
