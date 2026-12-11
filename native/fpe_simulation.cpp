#include "fpe_simulation.hpp"
#include "lua_grid.hpp"
#include <chrono>
#include <cmath>
#include <limits>

namespace pzre {
namespace {
using Clock = std::chrono::steady_clock;
constexpr double blockSize = 8;

int block(double position) noexcept
{
    return static_cast<int>(std::floor(position / blockSize));
}

uint64_t blockKey(int x, int y) noexcept
{
    return static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y);
}

uint64_t elapsed(Clock::time_point start) noexcept
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}
}

bool FpeSimulation::finiteTile(double value) noexcept
{
    return std::isfinite(value) && value >= INT32_MIN && value <= INT32_MAX;
}

void FpeSimulation::leave() noexcept
{
    active = false;
    current.tick = 0;
    current.available = false;
    current.zombies = -1;
}

void FpeSimulation::commit(LuaGrid& grid)
{
    const auto start = Clock::now();
    current.available = false;
    current.zombies = -1;
    if (!active) {
        active = true;
        ++current.world;
    }
    ++current.tick;
    ++current.nativeSteps;
    const auto& zombies = grid.zombieSnapshot();
    const auto indexing = Clock::now();
    current.captureNanos += std::chrono::duration_cast<std::chrono::nanoseconds>(indexing - start).count();
    rows.clear();
    blockHeads.clear();
    bool complete = true;
    for (const auto& zombie : zombies) {
        if (zombie.dead || !finiteTile(zombie.x) || !finiteTile(zombie.y) || !finiteTile(zombie.z))
            continue;
        if (rows.size() == zombieLimit) {
            complete = false;
            break;
        }
        auto& head = blockHeads[blockKey(block(zombie.x), block(zombie.y))];
        rows.push_back({{zombie.x, zombie.y, static_cast<int>(std::floor(zombie.z))}, head});
        head = rows.size();
    }
    current.nativeStepNanos += elapsed(indexing);
    if (complete) {
        current.available = true;
        current.zombies = static_cast<int>(rows.size());
    } else {
        ++current.rejectedFrames;
    }
}

FpeSimulation::Nearby FpeSimulation::nearby(const Query& query) const noexcept
{
    Nearby result;
    size_t nearest = rows.size();
    double best = std::numeric_limits<double>::infinity();
    const double limit = query.radius * query.radius;
    const auto consider = [&](size_t index) {
        const auto& row = rows[index].position;
        if (row.floor != query.floor)
            return;
        const double dx = row.x - query.x;
        const double dy = row.y - query.y;
        const double distance = dx * dx + dy * dy;
        if (distance > limit)
            return;
        ++result.hits;
        if (distance < best || (distance == best && index < nearest)) {
            best = distance;
            nearest = index;
        }
    };
    const int left = block(query.x - query.radius);
    const int right = block(query.x + query.radius);
    const int top = block(query.y - query.radius);
    const int bottom = block(query.y + query.radius);
    const auto cells = static_cast<size_t>(right - left + 1) * (bottom - top + 1);
    if (cells < rows.size()) {
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                const auto head = blockHeads.find(blockKey(x, y));
                if (head == blockHeads.end())
                    continue;
                for (size_t row = head->second; row != 0; row = rows[row - 1].previousInBlock)
                    consider(row - 1);
            }
        }
    } else {
        for (size_t i = 0; i < rows.size(); ++i)
            consider(i);
    }
    if (nearest != rows.size())
        result.nearest = rows[nearest].position;
    return result;
}

size_t FpeSimulation::nearbyBatch(const Query* queries, size_t count, Nearby* results) noexcept
{
    request();
    if (!current.available || count == 0)
        return 0;
    const auto start = Clock::now();
    for (size_t i = 0; i < count; ++i)
        results[i] = nearby(queries[i]);
    current.nativeQueryNanos += elapsed(start);
    ++current.nativeBatches;
    current.queries += count;
    return count;
}
}
