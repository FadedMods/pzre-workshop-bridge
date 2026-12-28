#include "zombie_motion.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace pzre {
namespace {
constexpr uintptr_t thinkRva = 0x004e7130;
constexpr uintptr_t setGoalRva = 0x004e8530;
constexpr uintptr_t inspectClimbRva = 0x004fae00;
constexpr uintptr_t beginClimbRva = 0x004fb2e0;
inline int mapSize() noexcept { return worldTileLimit(); }

struct Point { float x; float y; };
struct Cell { int x; int y; int z; };
struct PathRequest { Point position; int z; uint16_t who; };
struct ClimbRequest {
    int dx = 0;
    int dy = 0;
    std::optional<ZombieWindowEdge> window;
};
struct Motions {
    uint32_t due = 0;
    Point move{};
    std::optional<PathRequest> path;
    std::optional<ClimbRequest> climb;
};
struct Identity {
    const void* collection;
    uint32_t id;

    bool operator==(const Identity& other) const noexcept
    {
        return collection == other.collection && id == other.id;
    }
};
struct IdentityHash {
    size_t operator()(const Identity& key) const noexcept
    {
        return std::hash<const void*>{}(key.collection) ^ std::hash<uint32_t>{}(key.id);
    }
};

struct MotionLock {
    void lock() noexcept { AcquireSRWLockExclusive(&native); }
    void unlock() noexcept { ReleaseSRWLockExclusive(&native); }
    SRWLOCK native = SRWLOCK_INIT;
} motionLock;
std::atomic<uint64_t> occupiedBuckets{0};
struct PendingMotions {
    std::array<size_t, 64> bucketSizes{};
    std::unordered_map<Identity, Motions, IdentityHash> entries;
    ~PendingMotions() { occupiedBuckets.store(0, std::memory_order_release); }
} pending;

const unsigned char* game() noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return image;
}

template<class T>
T read(const unsigned char* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<class T>
T* rowAt(const void* collection, size_t offset, int64_t row) noexcept
{
    struct Slice { T* data; int64_t size; };
    const auto slice = read<Slice>(static_cast<const unsigned char*>(collection) + offset);
    return slice.data && row >= 0 && row < slice.size ? slice.data + row : nullptr;
}

unsigned bucket(uint32_t id) noexcept { return id & 63u; }
uint64_t mask(unsigned index) noexcept { return uint64_t{1} << index; }

auto erase(decltype(pending.entries)::iterator entry) noexcept
{
    const auto index = bucket(entry->first.id);
    if (--pending.bucketSizes[index] == 0)
        occupiedBuckets.fetch_and(~mask(index), std::memory_order_release);
    return pending.entries.erase(entry);
}

template<class Update>
bool enqueue(const ZombieState& zombie, Update update)
{
    if (!zombie.collection || zombie.dead || zombie.mode == ZombieMode::Unknown)
        return false;

    const auto due = ef4ZombieLodStep(zombie.collection) + 1u;
    const std::lock_guard<MotionLock> guard(motionLock);
    const auto [entry, inserted] = pending.entries.try_emplace(Identity{zombie.collection, zombie.id});
    auto& request = entry->second;
    if (request.due != due)
        request = {};
    request.due = due;
    if (inserted) {
        const auto index = bucket(zombie.id);
        ++pending.bucketSizes[index];
        occupiedBuckets.fetch_or(mask(index), std::memory_order_release);
    }
    return update(request);
}

std::optional<Motions> take(void* collection, int64_t row) noexcept
{
    const uint64_t buckets = occupiedBuckets.load(std::memory_order_acquire);
    if (!buckets)
        return std::nullopt;
    const auto* id = rowAt<uint32_t>(collection, 0x28, row);
    if (!id || !(buckets & mask(bucket(*id))))
        return std::nullopt;

    const std::lock_guard<MotionLock> guard(motionLock);
    const auto entry = pending.entries.find({collection, *id});
    if (entry == pending.entries.end() || entry->second.due != ef4ZombieLodStep(collection))
        return std::nullopt;
    const auto request = entry->second;
    erase(entry);
    return request;
}

bool inMap(Point p) noexcept
{
    return p.x >= 0.f && p.x < mapSize() && p.y >= 0.f && p.y < mapSize();
}

bool canSteer(ZombieMode mode) noexcept
{
    return mode == ZombieMode::Idle || mode == ZombieMode::Walk || mode == ZombieMode::Toward ||
        mode == ZombieMode::Path || mode == ZombieMode::Lunge || mode == ZombieMode::Turn;
}

std::optional<Cell> cellAt(Point at, float level) noexcept
{
    if (!inMap(at) || !(level >= -32.f && level < 32.f))
        return std::nullopt;
    return Cell{static_cast<int>(at.x), static_cast<int>(at.y), static_cast<int>(std::floor(level))};
}

std::optional<Cell> windowDestination(Cell from, const ZombieWindowEdge& edge) noexcept
{
    if (edge.z != from.z)
        return std::nullopt;
    const Cell other{edge.x - (edge.north ? 0 : 1), edge.y - (edge.north ? 1 : 0), edge.z};
    if (from.x == edge.x && from.y == edge.y)
        return other;
    if (from.x == other.x && from.y == other.y)
        return Cell{edge.x, edge.y, edge.z};
    return std::nullopt;
}

bool canCross(const unsigned char* image, void* context, Cell from, Cell to, ZombieClimb kind) noexcept
{
    if (to.x < 0 || to.x >= mapSize() || to.y < 0 || to.y >= mapSize())
        return false;
    using Inspect = ZombieClimb (*)(int64_t, int64_t, int64_t, int64_t, int64_t, uint8_t, void*);
    const auto inspect = reinterpret_cast<Inspect>(image + inspectClimbRva);
    // The native zombie worker permits an outward fall. The climb action owns its outcome.
    return inspect(from.x, from.y, to.x, to.y, from.z, 1, context) == kind;
}

uint64_t pack(Point p) noexcept
{
    uint64_t result = 0;
    static_assert(sizeof p == sizeof result);
    std::memcpy(&result, &p, sizeof p);
    return result;
}

uint64_t pack(Cell cell) noexcept
{
    return static_cast<uint32_t>(cell.x) | (static_cast<uint64_t>(static_cast<uint32_t>(cell.y)) << 32);
}

void setPath(void* collection, int64_t row, const unsigned char* senses, const PathRequest& path, void* context) noexcept
{
    const bool samePlayer = read<uint16_t>(senses) == path.who;
    const Point position = samePlayer ? read<Point>(senses + 4) : path.position;
    const int64_t z = samePlayer ? read<int64_t>(senses + 0x10) : path.z;
    if (!inMap(position) || z < -32 || z >= 32)
        return;

    using SetGoal = void (*)(void*, int64_t, uint64_t, int, uint8_t, void*);
    // A target goal follows the worker's selected player. A different player can still supply a spatial goal.
    reinterpret_cast<SetGoal>(game() + setGoalRva)(collection, row, pack(position), static_cast<int>(z),
        samePlayer ? 1 : 2, context);
}

void startClimb(void* collection, int64_t row, const unsigned char* senses, const ClimbRequest& climb,
    void* context) noexcept
{
    const auto* position = rowAt<Point>(collection, 0, row);
    const auto* level = rowAt<float>(collection, 0x50, row);
    if (!position || !level)
        return;
    const auto from = cellAt(*position, *level);
    if (!from)
        return;

    const auto kind = climb.window ? ZombieClimb::Window : ZombieClimb::Fence;
    const auto to = climb.window ? windowDestination(*from, *climb.window) :
        std::optional<Cell>{Cell{from->x + climb.dx, from->y + climb.dy, from->z}};
    if (!to || !canCross(game(), context, *from, *to, kind))
        return;
    using Begin = void (*)(void*, int64_t, const void*, uint64_t, uint64_t, ZombieClimb, void*);
    reinterpret_cast<Begin>(game() + beginClimbRva)(collection, row, senses, pack(*from), pack(*to), kind, context);
}

bool deadOrCrawling(void* collection, int64_t row, bool includeCrawler) noexcept
{
    struct Cold { unsigned char bytes[0x158]; };
    struct Mind { unsigned char bytes[0x7c]; };
    const auto* cold = rowAt<Cold>(collection, 0x168, row);
    const auto* mind = rowAt<Mind>(collection, 0x140, row);
    return !cold || cold->bytes[0x119] || (includeCrawler && (!mind || mind->bytes[0x75]));
}

void addMove(void* collection, int64_t row, Point move) noexcept
{
    if (move.x == 0.f && move.y == 0.f)
        return;
    const auto* state = rowAt<ZombieMode>(collection, 0xa0, row);
    auto* next = rowAt<Point>(collection, 0x190, row);
    if (!state || !canSteer(*state) || !next || deadOrCrawling(collection, row, false))
        return;
    const Point requested{next->x + move.x, next->y + move.y};
    if (inMap(requested))
        *next = requested;
}
}

uint32_t ef4ZombieLodStep(const void* collection) noexcept
{
    return read<uint32_t>(static_cast<const unsigned char*>(collection) + 0x3c0);
}

bool hasEf4ZombieMotion() noexcept
{
    return occupiedBuckets.load(std::memory_order_acquire) != 0;
}

bool queueEf4ZombiePath(const ZombieState& zombie, const unsigned char* nativePlayer, const PlayerState& player)
{
    if (player.dead || !inMap({player.x, player.y}) || !(player.z >= -32.f && player.z < 32.f))
        return false;
    return enqueue(zombie, [&](Motions& request) {
        request.path = PathRequest{{player.x, player.y}, static_cast<int>(std::floor(player.z)),
            read<uint16_t>(nativePlayer)};
        return true;
    });
}

bool queueEf4ZombieMove(const ZombieState& zombie, float dx, float dy)
{
    if (!std::isfinite(dx) || !std::isfinite(dy))
        return false;
    if (dx == 0.f && dy == 0.f)
        return true;
    return enqueue(zombie, [&](Motions& request) {
        const Point total{request.move.x + dx, request.move.y + dy};
        if (!std::isfinite(total.x) || !std::isfinite(total.y))
            return false;
        request.move = total;
        return true;
    });
}

bool queueEf4ZombieFence(const ZombieState& zombie, int dx, int dy)
{
    return enqueue(zombie, [&](Motions& request) {
        request.climb = ClimbRequest{dx, dy, std::nullopt};
        return true;
    });
}

bool queueEf4ZombieWindow(const ZombieState& zombie, const ZombieWindowEdge& edge)
{
    return enqueue(zombie, [&](Motions& request) {
        request.climb = ClimbRequest{0, 0, edge};
        return true;
    });
}

bool canEf4ZombieClimbWindow(const unsigned char* image, void* context, const ZombieState& zombie,
    const ZombieWindowEdge& edge) noexcept
{
    if (!image || !context || zombie.dead || zombie.crawling || !canSteer(zombie.mode))
        return false;
    const auto from = cellAt({zombie.x, zombie.y}, zombie.z);
    const auto to = from ? windowDestination(*from, edge) : std::nullopt;
    return to && canCross(image, context, *from, *to, ZombieClimb::Window);
}

void finishEf4ZombieMotionStep(const void* collection, uint32_t step) noexcept
{
    if (!hasEf4ZombieMotion())
        return;
    const std::lock_guard<MotionLock> guard(motionLock);
    for (auto entry = pending.entries.begin(); entry != pending.entries.end();) {
        if (entry->first.collection == collection && entry->second.due == step)
            entry = erase(entry);
        else
            ++entry;
    }
}

void clearEf4ZombieMotion() noexcept
{
    if (!hasEf4ZombieMotion())
        return;
    const std::lock_guard<MotionLock> guard(motionLock);
    pending.entries.clear();
    pending.bucketSizes.fill(0);
    occupiedBuckets.store(0, std::memory_order_release);
}
}

extern "C" __declspec(dllexport) void PzreEf4ThinkZombie(void* collection, int64_t row,
    const unsigned char* senses, float delta, void* context) noexcept
{
    using Think = void (*)(void*, int64_t, const unsigned char*, float, void*);
    static const auto original = reinterpret_cast<Think>(pzre::game() + pzre::thinkRva);
    const auto request = pzre::take(collection, row);
    if (!request || pzre::de755NetworkRole(pzre::game()) != pzre::NetworkRole::Standalone) {
        original(collection, row, senses, delta, context);
        return;
    }

    const auto* mode = pzre::rowAt<pzre::ZombieMode>(collection, 0xa0, row);
    if (mode && pzre::canSteer(*mode) && !pzre::deadOrCrawling(collection, row, false)) {
        if (request->path)
            pzre::setPath(collection, row, senses, *request->path, context);
        if (request->climb && !pzre::deadOrCrawling(collection, row, true))
            pzre::startClimb(collection, row, senses, *request->climb, context);
    }
    original(collection, row, senses, delta, context);
    pzre::addMove(collection, row, request->move);
}
