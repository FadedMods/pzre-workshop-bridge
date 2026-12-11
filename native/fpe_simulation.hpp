#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace pzre {
class LuaGrid;

class FpeSimulation {
public:
    static constexpr size_t zombieLimit = 8192;
    static constexpr size_t queryLimit = 128;
    static constexpr size_t systemLimit = 64;
    static constexpr char backend[] = "pzre";

    struct Query {
        double x;
        double y;
        int floor;
        double radius;
    };

    struct Position {
        float x;
        float y;
        int floor;
    };

    struct Nearby {
        size_t hits = 0;
        std::optional<Position> nearest;
    };

    struct Status {
        uint64_t world = 0;
        uint64_t tick = 0;
        uint64_t nativeSteps = 0;
        uint64_t nativeBatches = 0;
        uint64_t queries = 0;
        uint64_t callbacks = 0;
        uint64_t rejectedFrames = 0;
        uint64_t captureNanos = 0;
        uint64_t nativeStepNanos = 0;
        uint64_t nativeQueryNanos = 0;
        int zombies = -1;
        bool available = false;
    };

    static bool finiteTile(double value) noexcept;
    bool requested() const noexcept { return tracking; }
    void request() noexcept { tracking = true; }
    void leave() noexcept;
    void commit(LuaGrid& grid);
    void recordCallback() noexcept { ++current.callbacks; }
    const Status& status() const noexcept { return current; }
    size_t nearbyBatch(const Query* queries, size_t count, Nearby* results) noexcept;

private:
    struct Row {
        Position position;
        size_t previousInBlock;
    };
    bool tracking = false;
    bool active = false;
    Status current;
    std::vector<Row> rows;
    std::unordered_map<uint64_t, size_t> blockHeads;

    Nearby nearby(const Query& query) const noexcept;
};
}
