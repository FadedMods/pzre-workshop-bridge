#include "zombie_updates.hpp"
#include "actor_status.hpp"
#include "fork_world.hpp"
#include "java_actors.hpp"
#include "zombie_motion.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <atomic>
#include <climits>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <utility>

namespace pzre {
namespace {
constexpr uintptr_t stepRva = 0x004e0c40;
constexpr uintptr_t deb8StepRva = 0x000e1360;
constexpr uintptr_t fiveAcStepRva = 0x338280;
constexpr uintptr_t f95StepRva = 0x548a00;
constexpr FamilyRva familyStepRva{0x1c2b60, 0x292470, 0x300f70, 0x636240, 0x706860};
constexpr uintptr_t deb8SetStateRva = 0x000f4a50;
constexpr uintptr_t f95SetStateRva = 0x55a780;
constexpr FamilyRva familySetStateRva{0x1d62c0, 0x2a5bd0, 0x3146d0, 0x6499a0, 0x71a0f0};
constexpr size_t idsOffset = 0x28;
constexpr size_t statesOffset = 0xa0;

struct BatchLock {
    void lock() noexcept { AcquireSRWLockExclusive(&native); }
    void unlock() noexcept { ReleaseSRWLockExclusive(&native); }
    SRWLOCK native = SRWLOCK_INIT;
} batchLock, historyLock;
std::atomic<uint64_t> activeTicket{0};
uint64_t nextTicket = 0;
std::vector<ZombieUpdateBatch> pending;
std::unordered_set<uint32_t> fakeDeaths;

template<class T>
std::optional<T> rowValue(const unsigned char* collection, size_t offset, int64_t row) noexcept
{
    struct Rows { const T* data; int64_t count; };
    if (!collection || row < 0 || !readable(collection + offset, sizeof(Rows)))
        return std::nullopt;
    Rows values{};
    std::memcpy(&values, collection + offset, sizeof values);
    if (!values.data || row >= values.count || !readable(values.data + row, sizeof(T)))
        return std::nullopt;
    return values.data[row];
}

void captureRows(uint64_t ticket, void* collection) noexcept
{
    struct Rows {
        const uint32_t* ids;
        int64_t count;
    };
    Rows rows{};
    if (!collection)
        return;
    const auto* source = static_cast<const unsigned char*>(collection) + idsOffset;
    if (!readable(source, sizeof rows))
        return;
    std::memcpy(&rows, source, sizeof rows);
    if (rows.count <= 0 || rows.count > INT32_MAX ||
        !readable(rows.ids, static_cast<size_t>(rows.count) * sizeof(*rows.ids)))
        return;

    try {
        ZombieUpdateBatch batch{collection, {rows.ids, rows.ids + rows.count}};
        const std::lock_guard<BatchLock> guard(batchLock);
        if (activeTicket.load(std::memory_order_relaxed) == ticket)
            pending.push_back(std::move(batch));
    } catch (const std::exception& error) {
        log("Could not queue completed native zombie updates", error.what());
    }
}
}

ZombieUpdateFrame::ZombieUpdateFrame(bool capture) noexcept
{
    if (!capture)
        return;
    const std::lock_guard<BatchLock> guard(batchLock);
    if (activeTicket.load(std::memory_order_relaxed) == 0) {
        ticket = ++nextTicket;
        activeTicket.store(ticket, std::memory_order_release);
    }
}

ZombieUpdateFrame::~ZombieUpdateFrame()
{
    finish();
}

std::vector<ZombieUpdateBatch> ZombieUpdateFrame::finish() noexcept
{
    if (!ticket)
        return {};
    std::vector<ZombieUpdateBatch> completed;
    const std::lock_guard<BatchLock> guard(batchLock);
    if (activeTicket.load(std::memory_order_relaxed) == ticket) {
        activeTicket.store(0, std::memory_order_release);
        completed.swap(pending);
    }
    ticket = 0;
    return completed;
}

void retireEf4ZombieUpdates() noexcept
{
    const std::lock_guard<BatchLock> guard(batchLock);
    activeTicket.store(0, std::memory_order_release);
    pending.clear();
}

void noteDeb8ZombieFakeDeath(uint32_t id) noexcept
{
    if (!id)
        return;
    try {
        const std::lock_guard<BatchLock> guard(historyLock);
        fakeDeaths.insert(id);
    } catch (const std::exception& error) {
        log("Could not retain zombie fake-death history", error.what());
    }
}

bool hasDeb8ZombieFakeDeath(uint32_t id) noexcept
{
    const std::lock_guard<BatchLock> guard(historyLock);
    return fakeDeaths.count(id) != 0;
}

bool deb8ZombieWasFakeDead(const ZombieState& zombie) noexcept
{
    if (zombie.fakeDead || zombie.mode == ZombieMode::FakeDead) {
        noteDeb8ZombieFakeDeath(zombie.id);
        return true;
    }
    return hasDeb8ZombieFakeDeath(zombie.id);
}

std::vector<uint32_t> deb8ZombieFakeDeaths()
{
    const std::lock_guard<BatchLock> guard(historyLock);
    return {fakeDeaths.begin(), fakeDeaths.end()};
}

void clearDeb8ZombieFakeDeaths() noexcept
{
    const std::lock_guard<BatchLock> guard(historyLock);
    fakeDeaths.clear();
}
}

extern "C" __declspec(dllexport) void PzreDeb8WakeFakeDeadZombie(void* collection, int64_t row,
    uint8_t mode, void* context) noexcept
{
    // The caller clears the active fake-death flag before this transition.
    const auto* zombies = static_cast<const unsigned char*>(collection);
    if (pzre::rowValue<pzre::ZombieMode>(zombies, pzre::statesOffset, row) == pzre::ZombieMode::FakeDead)
        pzre::noteDeb8ZombieFakeDeath(pzre::rowValue<uint32_t>(zombies, pzre::idsOffset, row).value_or(0));
    using SetState = void (*)(void*, int64_t, uint8_t, void*);
    static const auto original = reinterpret_cast<SetState>(
        reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) +
        (pzre::eightELayout() ? pzre::familySetStateRva.current() : pzre::f95Layout() ? pzre::f95SetStateRva : pzre::deb8SetStateRva));
    original(collection, row, mode, context);
}

extern "C" __declspec(dllexport) void PzreEf4StepZombies(void* collection, const void* players,
    float delta, uint8_t island, void* context) noexcept
{
    const auto ticket = pzre::activeTicket.load(std::memory_order_acquire);
    const bool hasMotion = pzre::hasEf4ZombieMotion();
    const auto before = ticket || hasMotion ? pzre::ef4ZombieLodStep(collection) : 0;
    using Step = void (*)(void*, const void*, float, uint8_t, void*);
    static const auto original = reinterpret_cast<Step>(
        reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + pzre::stepRva);
    original(collection, players, delta, island, context);
    // The step counter advances only through the path that schedules or runs the row workers.
    if (!ticket && !hasMotion)
        return;
    const auto after = pzre::ef4ZombieLodStep(collection);
    if (after == before)
        return;
    if (hasMotion)
        pzre::finishEf4ZombieMotionStep(collection, after);
    if (ticket)
        pzre::captureRows(ticket, collection);
}

extern "C" __declspec(dllexport) void PzreDeb8StepZombies(void* collection, const void* players,
    float delta, uint8_t island, void* context) noexcept
{
    const auto ticket = pzre::activeTicket.load(std::memory_order_acquire);
    const auto before = ticket ? pzre::ef4ZombieLodStep(collection) : 0;
    using Step = void (*)(void*, const void*, float, uint8_t, void*);
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    static const uintptr_t address = pzre::f95Layout() ? pzre::f95StepRva :
        pzre::fiveAcLayout() ? pzre::fiveAcStepRva : pzre::deb8StepRva;
    static const auto original = reinterpret_cast<Step>(image + address);
    if (pzre::javaVetoesLocalZombieTarget(image))
        pzre::forgetFiveAcLocalZombieTargets(image + pzre::fiveAcPlayerRva, players, collection);
    original(collection, players, delta, island, context);
    // These profiles use the same Zombies.lod.step offset.
    if (ticket && pzre::ef4ZombieLodStep(collection) != before)
        pzre::captureRows(ticket, collection);
}

extern "C" __declspec(dllexport) void PzreEightEStepZombies(void* collection, const void* players,
    float delta, uint8_t worldLater, void* context) noexcept
{
    const auto ticket = pzre::activeTicket.load(std::memory_order_acquire);
    // 8e retains Zombies.lod.step at +0x3c0. Only a native row step advances it.
    const auto before = ticket ? pzre::ef4ZombieLodStep(collection) : 0;
    using Step = void (*)(void*, const void*, float, uint8_t, void*);
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    static const auto original = reinterpret_cast<Step>(image + pzre::familyStepRva.current());
    original(collection, players, delta, worldLater, context);
    if (!worldLater)
        pzre::finishWorkshopZombieStep(image, collection, context);
    if (ticket && pzre::ef4ZombieLodStep(collection) != before)
        pzre::captureRows(ticket, collection);
}
