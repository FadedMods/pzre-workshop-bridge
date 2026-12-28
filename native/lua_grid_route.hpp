#pragma once

#include "lua_grid.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <queue>
#include <unordered_map>

namespace pzre {
// Shared loaded-square navigation for script actors and animals. Straight-line
// walks use an edge traversal. Detours use bounded A* without corner cutting.
class GridRoute {
public:
    explicit GridRoute(LuaGrid& grid) : grid(grid) {}
    struct Tile {
        int x;
        int y;
        int z;
        bool operator==(const Tile& other) const noexcept { return x == other.x && y == other.y && z == other.z; }
    };
    std::vector<Tile> findRoute(float x, float y, Tile from, Tile to);
    bool canStep(Tile from, Tile to);
private:
    LuaGrid& grid;
    static int worldEdge() noexcept { return worldTileLimit(); }
    static constexpr unsigned maxRouteNodes = 768;
    static constexpr int maxRouteLength = 48;
    bool clearRoute(float x, float y, Tile from, Tile to);
};

inline bool GridRoute::canStep(Tile from, Tile to)
{
    if (from.z != to.z || to.x < 0 || to.y < 0 || to.x >= worldEdge() || to.y >= worldEdge() || to.z < -32 || to.z >= 32)
        return false;
    const int dx = to.x - from.x;
    const int dy = to.y - from.y;
    if (std::abs(dx) > 1 || std::abs(dy) > 1)
        return false;
    if (dx && dy) {
        const Tile horizontal{to.x, from.y, to.z}, vertical{from.x, to.y, to.z};
        return canStep(from, horizontal) && canStep(horizontal, to) &&
            canStep(from, vertical) && canStep(vertical, to);
    }
    const auto flags = grid.walkFlags(to.x, to.y, to.z);
    if (flags & LuaGrid::Blocked)
        return false;
    if (from == to)
        return true;
    if (to.x > from.x) return (flags & LuaGrid::WestWall) == 0;
    if (to.y > from.y) return (flags & LuaGrid::NorthWall) == 0;
    const auto start = grid.walkFlags(from.x, from.y, from.z);
    return (start & (to.x < from.x ? LuaGrid::WestWall : LuaGrid::NorthWall)) == 0;
}

inline bool GridRoute::clearRoute(float x, float y, Tile from, Tile to)
{
    const float dx = static_cast<float>(to.x) + 0.5f - x;
    const float dy = static_cast<float>(to.y) + 0.5f - y;
    const int xDirection = dx > 0 ? 1 : -1;
    const int yDirection = dy > 0 ? 1 : -1;
    while (!(from == to)) {
        const float tx = from.x != to.x ? (static_cast<float>(from.x + (xDirection > 0)) - x) / dx : 2.f;
        const float ty = from.y != to.y ? (static_cast<float>(from.y + (yDirection > 0)) - y) / dy : 2.f;
        constexpr float corner = 0.0001f;
        const Tile next{from.x + (tx <= ty + corner ? xDirection : 0),
            from.y + (ty <= tx + corner ? yDirection : 0), from.z};
        if (!canStep(from, next))
            return false;
        from = next;
    }
    return true;
}

inline std::vector<GridRoute::Tile> GridRoute::findRoute(float x, float y, Tile from, Tile to)
{
    if (from.z != to.z || std::abs(to.x - from.x) + std::abs(to.y - from.y) > maxRouteLength)
        return {};
    if (from == to)
        return canStep(from, to) ? std::vector<Tile>{to} : std::vector<Tile>{};
    if (clearRoute(x, y, from, to))
        return {to};

    struct Node { Tile tile; int parent; int distance; };
    using Candidate = std::pair<int, size_t>;
    const auto remaining = [&](Tile tile) {
        const int dx = std::abs(to.x - tile.x), dy = std::abs(to.y - tile.y);
        return std::max(dx, dy) * 10 + std::min(dx, dy) * 4;
    };
    std::vector<Node> nodes{{from, -1, 0}};
    nodes.reserve(maxRouteNodes);
    std::priority_queue<Candidate, std::vector<Candidate>, std::greater<Candidate>> frontier;
    frontier.emplace(remaining(from), 0);
    std::unordered_map<uint32_t, int> best;
    const auto key = [](Tile tile) { return static_cast<uint32_t>(tile.y) * static_cast<uint32_t>(worldEdge()) + static_cast<uint32_t>(tile.x); };
    best.emplace(key(from), 0);
    constexpr std::array<std::array<int, 2>, 8> directions{{
        {1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}
    }};
    while (!frontier.empty() && nodes.size() < maxRouteNodes) {
        const auto index = frontier.top().second;
        frontier.pop();
        const auto node = nodes[index];
        if (node.tile == to) {
            std::vector<Tile> route;
            for (int at = static_cast<int>(index); nodes[at].parent >= 0; at = nodes[at].parent)
                route.push_back(nodes[at].tile);
            std::reverse(route.begin(), route.end());
            return route;
        }
        if (node.distance != best.at(key(node.tile)) || node.distance >= maxRouteLength * 10)
            continue;
        for (const auto& direction : directions) {
            const Tile next{node.tile.x + direction[0], node.tile.y + direction[1], to.z};
            const int distance = node.distance + (direction[0] && direction[1] ? 14 : 10);
            const int estimate = distance + remaining(next);
            if (estimate > maxRouteLength * 10 ||
                !canStep(node.tile, next))
                continue;
            const auto [row, fresh] = best.try_emplace(key(next), distance);
            if (!fresh && row->second <= distance)
                continue;
            row->second = distance;
            frontier.emplace(estimate, nodes.size());
            nodes.push_back({next, static_cast<int>(index), distance});
        }
    }
    return {};
}
}
