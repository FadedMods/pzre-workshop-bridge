#include "fork_corpses.hpp"
#include "fork_world.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <unordered_set>

namespace pzre {
namespace {
// The two BodySet registries and the inventory opener used by native loot UI.
struct CorpseLayout {
    uintptr_t bodySets[2], playerCarriedBody, survivorRows;
    size_t survivorCarriedBody;
    uintptr_t explore;
};
constexpr CorpseLayout deb8Corpses{{0xbdf3d8, 0xba48c0}, 0xbdbcd4, 0x2925058, 0xa51c, 0x51fdb0};
constexpr CorpseLayout f95Corpses{{0xba99f8, 0xb6ef60}, 0xba62f4, 0xe78558, 0xa524, 0x27e180};

const CorpseLayout& corpseLayout() noexcept
{
    return f95Layout() ? f95Corpses : deb8Corpses;
}
constexpr size_t maxRows = 1 << 24;
constexpr size_t idField = 0x28;
constexpr size_t heightField = 0x50;
constexpr size_t femaleField = 0x1e0;
constexpr float levelTolerance = 0.001f;
inline int mapEdge() noexcept { return worldTileLimit(); }

template<class T>
struct Slice {
    const T* data;
    int64_t size;
};

template<class T>
T read(const unsigned char* address) noexcept
{
    T value{};
    if (readable(address, sizeof value))
        std::memcpy(&value, address, sizeof value);
    return value;
}

template<class T>
Slice<T> readSlice(const unsigned char* address) noexcept
{
    const auto slice = read<Slice<T>>(address);
    if (slice.size <= 0 || static_cast<uint64_t>(slice.size) > maxRows ||
        !readable(slice.data, static_cast<size_t>(slice.size) * sizeof(T)))
        return {};
    return slice;
}

struct Position {
    float x, y;
};

struct BodyReference {
    const unsigned char* registry;
    int64_t row;
    uint32_t id;
    int32_t x, y, z;
    uint8_t female;
    uint8_t padding[3];
    uint32_t inventory;
};
static_assert(sizeof(BodyReference) == 0x28);
static_assert(offsetof(BodyReference, inventory) == 0x24);
}

bool nativePlayerDraggingBody(const unsigned char* image) noexcept
{
    return image && (deb8Layout() || f95Layout()) &&
        read<uint32_t>(image + corpseLayout().playerCarriedBody) != 0;
}

void readNativeCorpses(const unsigned char* image, std::vector<NativeCorpse>& corpses)
{
    corpses.clear();
    if (!image || (!deb8Layout() && !f95Layout()))
        return;

    const auto& layout = corpseLayout();
    std::unordered_set<uint32_t> carried;
    const auto playerBody = read<uint32_t>(image + layout.playerCarriedBody);
    if (playerBody)
        carried.insert(playerBody);
    const auto survivors = readSlice<const unsigned char*>(image + layout.survivorRows);
    for (int64_t row = 0; row < survivors.size; ++row) {
        const auto* survivor = survivors.data[row];
        if (!survivor)
            continue;
        const auto body = read<uint32_t>(survivor + layout.survivorCarriedBody);
        if (body)
            carried.insert(body);
    }

    for (const auto offset : layout.bodySets) {
        const auto* registry = image + offset;
        const auto positions = readSlice<Position>(registry);
        const auto ids = readSlice<uint32_t>(registry + idField);
        const auto heights = readSlice<float>(registry + heightField);
        const auto females = readSlice<uint8_t>(registry + femaleField);
        const auto length = std::min({positions.size, ids.size, heights.size, females.size});
        for (int64_t row = 0; row < length; ++row) {
            const auto id = ids.data[row];
            const auto position = positions.data[row];
            const float height = heights.data[row] + levelTolerance;
            if (!id || carried.count(id) || !(position.x >= 0.f && position.x < mapEdge() &&
                position.y >= 0.f && position.y < mapEdge() && height >= -32.f && height < 32.f))
                continue;
            corpses.push_back({registry, row, id, position.x, position.y, heights.data[row],
                static_cast<int32_t>(std::floor(height)), females.data[row] != 0});
        }
    }
}

uint32_t openNativeCorpseInventory(const unsigned char* image, void* context, const NativeCorpse& corpse) noexcept
{
    const auto& layout = corpseLayout();
    if (!image || !context || (!deb8Layout() && !f95Layout()) || de755NetworkRole(image) != NetworkRole::Standalone ||
        (corpse.registry != image + layout.bodySets[0] && corpse.registry != image + layout.bodySets[1]))
        return 0;
    const auto ids = readSlice<uint32_t>(corpse.registry + idField);
    if (corpse.row < 0 || corpse.row >= ids.size || ids.data[corpse.row] != corpse.id)
        return 0;

    BodyReference body{
        corpse.registry, corpse.row, corpse.id, static_cast<int32_t>(corpse.x),
        static_cast<int32_t>(corpse.y), corpse.level,
        static_cast<uint8_t>(corpse.female), {}, 0
    };
    using Explore = uint32_t (*)(BodyReference*, void*);
    return reinterpret_cast<Explore>(image + layout.explore)(&body, context);
}
}
