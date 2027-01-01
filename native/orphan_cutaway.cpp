#include "fork_world.hpp"
#include "runtime.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <windows.h>
#include <vector>

// The stock game's orphan structures (FBORenderCutaways.OrphanStructures), which PZ:RE 1b6561cfb lacks.
//
// PZ:RE hides the floors above the player only inside the rooms of the building being cut away, one tile
// wider. Bay windows and balconies on generated maps have floor and walls but no room, so every bay above
// the player stayed in the air. The stock game hides those squares too: a square with no building on it or
// under it that has a floor or stairs, or stands just south or east of one that does, and its neighbours.
//
// Here only squares that join on to the building being cut away are hidden. The squares are returned as
// extra rects in cut_buildings' own "hide" list, which the shader, the picker, the weather and the 3D
// sprites already share.
namespace {
using namespace pzre;

struct Rect { int32_t x0, y0, x1, y1; }; // inclusive
struct Rects { const Rect* data; int64_t size; };
static_assert(sizeof(Rect) == 16);

struct Square {
    uint8_t flags, stair;
    uint8_t sprites[10];
    int32_t room;
    uint32_t collision;
};
static_assert(sizeof(Square) == 20);

uintptr_t cutBuildingsRva() noexcept { return c7Layout() ? 0x4cd00 : 0x558680; }
uintptr_t squareRva() noexcept { return c7Layout() ? 0x4b2000 : 0x4e0350; }
uintptr_t buildingAtRva() noexcept { return c7Layout() ? 0x4ac00 : 0x5575f0; } // town_building_at
uintptr_t worldGenRva() noexcept { return c7Layout() ? 0x2fb27c0 : 0x2f29200; } // town_world_gen: a chunk came or went
constexpr uint8_t floorFlag = 1, wallFlags = 4 | 8, presentFlag = 128;
constexpr int reach = 8;          // tiles past the building's rooms that are searched
constexpr int maxSide = 320;
constexpr int streamingCalls = 20;
constexpr int refreshCalls = 240; // picks up walls and floors built or destroyed meanwhile

enum : uint8_t { Covered = 1, Known = 2, Shown = 4, Orphan = 8, Landing = 16, Hidden = 32 };

struct Cache {
    std::vector<Rect> input, output;
    int64_t level = INT64_MIN;
    uint64_t generation = 0;
    int age = 0;
    std::vector<uint8_t> marks;
    std::vector<int8_t> tops; // highest level of each chunk in the box
    std::vector<int> open;
} cache;

void rebuild(const unsigned char* image, int64_t level, void* context)
{
    auto& c = cache;
    c.output = c.input;
    Rect box = c.input.front();
    for (const auto& r : c.input) {
        box.x0 = std::min(box.x0, r.x0); box.y0 = std::min(box.y0, r.y0);
        box.x1 = std::max(box.x1, r.x1); box.y1 = std::max(box.y1, r.y1);
    }
    box.x0 -= reach; box.y0 -= reach; box.x1 += reach; box.y1 += reach;
    const int64_t w64 = int64_t{box.x1} - box.x0 + 1, h64 = int64_t{box.y1} - box.y0 + 1;
    if (box.x0 < 1 || box.y0 < 1 || w64 <= 0 || h64 <= 0 || w64 > maxSide || h64 > maxSide)
        return;
    const int w = static_cast<int>(w64), h = static_cast<int>(h64);
    c.marks.assign(static_cast<size_t>(w) * h, 0);
    for (const auto& r : c.input)
        for (int y = r.y0 - box.y0; y <= r.y1 - box.y0; ++y)
            for (int x = r.x0 - box.x0; x <= r.x1 - box.x0; ++x)
                c.marks[static_cast<size_t>(y) * w + x] |= Covered;

    const int chunkX = box.x0 / 8, chunkY = box.y0 / 8, chunksWide = box.x1 / 8 - chunkX + 1;
    constexpr int8_t unread = 127, absent = -64;
    c.tops.assign(static_cast<size_t>(chunksWide) * (box.y1 / 8 - chunkY + 1), unread);
    const auto top = [&](int x, int y) {
        auto& known = c.tops[static_cast<size_t>(y / 8 - chunkY) * chunksWide + x / 8 - chunkX];
        if (known == unread) {
            const auto chunk = townChunkGeometry(image, x / 8, y / 8, context);
            known = chunk ? static_cast<int8_t>(chunk->maxLevel) : absent;
        }
        return int64_t{known};
    };
    using ReadSquare = bool (*)(int64_t, int64_t, int64_t, Square*, void*);
    using BuildingAt = uint64_t (*)(int64_t, int64_t, int64_t, void*);
    const auto readSquare = reinterpret_cast<ReadSquare>(image + squareRva());
    const auto buildingAt = reinterpret_cast<BuildingAt>(image + buildingAtRva());
    const auto square = [&](int64_t x, int64_t y, int64_t z) {
        Square s{};
        if (!readSquare(x, y, z, &s, context) || !(s.flags & presentFlag))
            s = Square{};
        return s;
    };
    // A floor or stairs outside every room; "below" are stairs that lead up to it.
    const auto stands = [&](int64_t x, int64_t y, int64_t z) {
        const auto s = square(x, y, z);
        return s.flags && s.room == -1 && ((s.flags & floorFlag) || s.stair || square(x, y, z - 1).stair);
    };
    // A square of any building, one tile wider, is that building's own (getAssociatedBuildingAt).
    const auto ofBuilding = [&](int64_t x, int64_t y, int64_t highest) {
        for (int64_t z = -1; z <= highest; ++z)
            for (int64_t dy = -1; dy <= 1; ++dy)
                for (int64_t dx = -1; dx <= 1; ++dx)
                    if (static_cast<uint32_t>(buildingAt(x + dx, y + dy, z, context)) != 0)
                        return true;
        return false;
    };
    const auto look = [&](int i) {
        auto& marks = c.marks[i];
        if (marks & (Covered | Known))
            return;
        marks |= Known;
        const int x = box.x0 + i % w, y = box.y0 + i / w;
        const int64_t highest = top(x, y);
        uint8_t found = 0;
        for (int64_t z = level + 1; z <= highest; ++z) {
            const auto s = square(x, y, z);
            if (!s.flags)
                continue;
            found |= Shown;
            // hasFloorAtTopOfStairs: where the player's stairs lead stays in view.
            if (z == level + 1 && (s.flags & floorFlag) && (square(x, y + 1, level).stair || square(x + 1, y, level).stair))
                found |= Landing;
            // A roomless wall joined to the building is cut with it even where no floor touches it.
            if (!(found & Orphan) && ((s.flags & (floorFlag | wallFlags)) || s.stair ||
                    stands(x, y - 1, z) || stands(x - 1, y, z)))
                found |= Orphan;
        }
        if (found && !ofBuilding(x, y, highest))
            marks |= found;
    };

    const auto around = [&](int i, auto&& visit) {
        const int x = i % w, y = i / w;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if ((dx || dy) && x + dx >= 0 && y + dy >= 0 && x + dx < w && y + dy < h)
                    visit((y + dy) * w + x + dx);
    };
    // From the building outwards over orphan squares, so nothing standing apart from it is touched.
    c.open.clear();
    const auto hide = [&](int i) {
        if (!(c.marks[i] & Shown) || (c.marks[i] & Hidden))
            return;
        c.marks[i] |= Hidden;
        if (c.marks[i] & Orphan)
            c.open.push_back(i);
    };
    for (int i = 0; i < w * h; ++i) {
        if (c.marks[i] & Covered)
            continue;
        bool joined = false;
        around(i, [&](int n) { joined = joined || (c.marks[n] & Covered); });
        if (!joined)
            continue;
        look(i);
        if (c.marks[i] & Orphan)
            hide(i);
    }
    for (size_t k = 0; k < c.open.size(); ++k) {
        const int i = c.open[k];
        around(i, [&](int n) { look(n); hide(n); });
    }

    // Runs along x, joined with the same run in the row above.
    const size_t own = c.output.size();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto cut = [&](int at) {
                return (c.marks[static_cast<size_t>(y) * w + at] & (Hidden | Landing)) == Hidden; };
            if (!cut(x))
                continue;
            const int start = x;
            while (x + 1 < w && cut(x + 1))
                ++x;
            const Rect run{box.x0 + start, box.y0 + y, box.x0 + x, box.y0 + y};
            const auto above = std::find_if(c.output.begin() + own, c.output.end(), [&](const Rect& r) {
                return r.x0 == run.x0 && r.x1 == run.x1 && r.y1 + 1 == run.y0; });
            if (above != c.output.end())
                above->y1 = run.y1;
            else
                c.output.push_back(run);
        }
}
}

extern "C" __declspec(dllexport) void* PzreCutBuildings(void* ids, int64_t level, const void* points, uint8_t peek,
    int64_t peekX, int64_t peekY, void* bounds, Rects* hide, void* context) noexcept
{
    using Cut = void* (*)(void*, int64_t, const void*, uint8_t, int64_t, int64_t, void*, Rects*, void*);
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    void* result = reinterpret_cast<Cut>(image + cutBuildingsRva())(ids, level, points, peek, peekX, peekY, bounds, hide, context);
    // Below ground the level above is the land itself, which has floor and no building everywhere.
    if (level < 0 || !hide || !hide->data || hide->size <= 0 || hide->size > 65536)
        return result;
    try {
        auto& c = cache;
        uint64_t generation = 0;
        std::memcpy(&generation, image + worldGenRva(), sizeof generation);
        const bool same = c.level == level &&
            c.input.size() == static_cast<size_t>(hide->size) &&
            std::memcmp(c.input.data(), hide->data, c.input.size() * sizeof(Rect)) == 0;
        ++c.age;
        // Chunks arrive in bursts, one or more a frame, so those are taken together.
        if (!same || c.age >= (c.generation == generation ? refreshCalls : streamingCalls)) {
            // Until the rebuild is complete the cache must not match.
            c.level = INT64_MIN;
            c.input.assign(hide->data, hide->data + hide->size);
            static const bool trace = GetEnvironmentVariableW(L"PZRE_WORKSHOP_CUTAWAY_TRACE", nullptr, 0) != 0;
            LARGE_INTEGER from{}, to{}, rate{};
            if (trace) QueryPerformanceCounter(&from);
            rebuild(image, level, context);
            c.level = level;
            c.generation = generation;
            c.age = 0;
            if (trace) {
                QueryPerformanceCounter(&to);
                QueryPerformanceFrequency(&rate);
                char text[128];
                std::snprintf(text, sizeof text, "level %lld rects %zu -> %zu in %lld us", static_cast<long long>(level),
                    c.input.size(), c.output.size(), static_cast<long long>((to.QuadPart - from.QuadPart) * 1000000 / rate.QuadPart));
                log("Cutaway", text);
            }
        }
        *hide = {c.output.data(), static_cast<int64_t>(c.output.size())};
    }
    catch (...) {
        cache.level = INT64_MIN; // The game's own list stands.
    }
    return result;
}
