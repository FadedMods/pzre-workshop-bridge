#include "zombie_melee.hpp"
#include "fork_world.hpp"
#include <windows.h>
#include <cstring>
#include <exception>
#include <unordered_map>

namespace pzre {
namespace {
constexpr uintptr_t chooseState = 0x004f29c0;
constexpr uintptr_t biteContact = 0x004f86b0;

struct Override {
    const void* collection;
    ZombieSwitchRef attack;
    ZombieSwitchRef biteDone;
};

SRWLOCK overrideLock = SRWLOCK_INIT;
std::atomic<bool> anyOverrides{false};
struct Registry {
    std::unordered_map<uint32_t, Override> entries;
    ~Registry() { anyOverrides.store(false, std::memory_order_release); }
} registry;

const unsigned char* image() noexcept
{
    static const auto* executable = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return executable;
}

template<typename T>
const T* zombieRow(const void* collection, size_t offset, int64_t row) noexcept
{
    struct Slice {
        const T* data;
        int64_t size;
    };
    Slice slice{};
    std::memcpy(&slice, static_cast<const unsigned char*>(collection) + offset, sizeof slice);
    return slice.data && row >= 0 && row < slice.size ? slice.data + row : nullptr;
}

bool blocked(const void* collection, int64_t row, bool starting) noexcept
{
    if (!anyOverrides.load(std::memory_order_acquire) ||
        de755NetworkRole(image()) != NetworkRole::Standalone)
        return false;
    const auto* id = zombieRow<uint32_t>(collection, 0x28, row);
    if (!id)
        return false;
    if (starting) {
        const auto* state = zombieRow<ZombieMode>(collection, 0xa0, row);
        if (!state || *state == ZombieMode::Attack)
            return false;
    }

    bool suppress = false;
    AcquireSRWLockShared(&overrideLock);
    const auto found = registry.entries.find(*id);
    if (found != registry.entries.end() && found->second.collection == collection) {
        const auto& entry = found->second;
        if (starting) {
            suppress = entry.attack && entry.attack->load(std::memory_order_relaxed) == ZombieSwitch::Off;
            if (!suppress && entry.biteDone)
                entry.biteDone->store(ZombieSwitch::Native, std::memory_order_relaxed);
        } else {
            suppress = entry.biteDone && entry.biteDone->load(std::memory_order_relaxed) == ZombieSwitch::On;
        }
    }
    ReleaseSRWLockShared(&overrideLock);
    return suppress;
}
}

bool bindEf4ZombieMelee(const void* collection, uint32_t id, const ZombieSwitchRef& attack,
    const ZombieSwitchRef& biteDone) noexcept
{
    if (!collection || (!attack && !biteDone))
        return false;
    bool bound = false;
    AcquireSRWLockExclusive(&overrideLock);
    try {
        registry.entries.insert_or_assign(id, Override{collection, attack, biteDone});
        anyOverrides.store(true, std::memory_order_release);
        bound = true;
    } catch (const std::exception&) { }
    ReleaseSRWLockExclusive(&overrideLock);
    return bound;
}

void unbindEf4ZombieMelee(const void* collection, uint32_t id, const ZombieSwitchRef& owner) noexcept
{
    if (!owner || !anyOverrides.load(std::memory_order_acquire))
        return;
    AcquireSRWLockExclusive(&overrideLock);
    const auto found = registry.entries.find(id);
    if (found != registry.entries.end() && found->second.collection == collection && found->second.biteDone == owner)
        registry.entries.erase(found);
    anyOverrides.store(!registry.entries.empty(), std::memory_order_release);
    ReleaseSRWLockExclusive(&overrideLock);
}

void clearEf4ZombieMelee() noexcept
{
    if (!anyOverrides.load(std::memory_order_acquire))
        return;
    AcquireSRWLockExclusive(&overrideLock);
    registry.entries.clear();
    anyOverrides.store(false, std::memory_order_release);
    ReleaseSRWLockExclusive(&overrideLock);
}
}

extern "C" __declspec(dllexport) void PzreZombieChooseState(void* collection, int64_t row,
    pzre::ZombieMode next, void* context) noexcept
{
    // This tail call from the ordinary AI also handles idle, turning and vehicles.
    if (next == pzre::ZombieMode::Attack && pzre::blocked(collection, row, true))
        return;
    using Choose = void (*)(void*, int64_t, pzre::ZombieMode, void*);
    reinterpret_cast<Choose>(pzre::image() + pzre::chooseState)(collection, row, next, context);
}

extern "C" __declspec(dllexport) void PzreZombieBiteContact(void* collection, int64_t row, void* player,
    uint64_t contact, void* context) noexcept
{
    // The native dispatcher has already consumed the animation event at this call site.
    if (pzre::blocked(collection, row, false))
        return;
    using Bite = void (*)(void*, int64_t, void*, uint64_t, void*);
    reinterpret_cast<Bite>(pzre::image() + pzre::biteContact)(collection, row, player, contact, context);
}
