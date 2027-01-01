#include "zombie_visuals.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <unordered_map>

namespace pzre {
namespace {
struct AppearanceLayout {
    uintptr_t storeParts, replaceParts, prepareDraw, dressLayers;
    uintptr_t wardrobeItems, wardrobeReady, wardrobeTextureCount, wardrobeHair;
};

constexpr AppearanceLayout deb8Appearance{
    0xdf9d0, 0xdfef0, 0xe4e20, 0x10a920, 0x2cfdba0, 0x2cfe248, 0x2cfda40, 0x2cfdd18};
constexpr AppearanceLayout f95Appearance{
    0x547070, 0x547590, 0x54c530, 0x570310, 0x1251288, 0x1251930, 0x1251128, 0x1251400};
constexpr AppearanceLayout eightEAppearance{
    0x1c0d00, 0x1c1320, 0x1c6680, 0x1ec600, 0x3005808, 0x3005eb0, 0x30056a8, 0x3005980};
constexpr AppearanceLayout d4Appearance{
    0x290610, 0x290c30, 0x295f90, 0x2bbf10, 0x2d240f8, 0x2d247a0, 0x2d23f98, 0x2d24270};
constexpr AppearanceLayout a56Appearance{
    0x2ff110, 0x2ff730, 0x304a90, 0x32aa10, 0x12f73b0, 0x12f7a58, 0x12f7250, 0x12f7528};
constexpr AppearanceLayout b1Appearance{
    0x6343e0, 0x634a00, 0x639d60, 0x660350, 0x2fd7830, 0x2fd7ed8, 0x2fd76d0, 0x2fd79a8};
constexpr AppearanceLayout c7Appearance{
    0x704a00, 0x705020, 0x70a410, 0x730aa0, 0x3057ca0, 0x3058348, 0x3057b40, 0x3057e18};

const AppearanceLayout& appearanceLayout() noexcept
{
    if (eightELayout())
        return pzre::c7Layout() ? c7Appearance : pzre::b1Layout() ? b1Appearance : pzre::a56Layout() ? a56Appearance : pzre::d4Layout() ? d4Appearance : eightEAppearance;
    return f95Layout() ? f95Appearance : deb8Appearance;
}
constexpr size_t idsOffset = 0x28;
constexpr size_t partFirstOffset = 0x208;
constexpr size_t partCountOffset = 0x230;

template<class T>
struct Slice {
    const T* data;
    int64_t count;
};

struct alignas(uint64_t) Part {
    int16_t mesh;
    uint16_t texture;
    unsigned char material[0x44];
};
static_assert(sizeof(Part) == 0x48);

struct PartBuffer {
    Slice<Part> parts;
    int64_t capacity;
    uintptr_t allocator[2];
};
static_assert(sizeof(PartBuffer) == 0x28);

struct BodyWear {
    std::array<float, 18> blood;
    std::array<float, 18> dirt;
    uint32_t holes;
};
static_assert(sizeof(BodyWear) == 0x94 && offsetof(BodyWear, holes) == 0x90);

struct Dressing {
    ZombieWardrobe wardrobe;
    int64_t female;
    BodyWear bodyEffects;
    std::vector<int16_t> suppressedItems;
};

struct DressCapture {
    const Part* output = nullptr;
    std::optional<Dressing> inputs;
};

struct Look {
    const void* collection;
    uint32_t id;
    std::vector<Part> original;
    uint16_t renderedSkin;
    std::optional<Dressing> dressing;
    bool wardrobeEdited = false;
};

struct PendingLook {
    ZombieState zombie;
    std::optional<uint16_t> texture;
    std::optional<ZombieWardrobe> wardrobe;
};

thread_local DressCapture latestDress;
std::atomic_bool observing = false;
std::mutex lookMutex;
std::unordered_map<uint32_t, Look> looks;
std::unordered_map<uint32_t, PendingLook> pendingLooks;
std::vector<int16_t> skeletonModels;
std::vector<uint16_t> skeletonTextures;
uint64_t lookRevision = 0;

const unsigned char* image() noexcept
{
    return reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
}

template<class T>
std::optional<T> read(const void* address) noexcept
{
    T value{};
    if (!readable(address, sizeof value))
        return {};
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<class T>
std::optional<T> rowValue(const void* collection, size_t offset, int64_t row) noexcept
{
    if (!collection || row < 0)
        return {};
    auto list = read<Slice<T>>(static_cast<const unsigned char*>(collection) + offset);
    if (!list || !list->data || row >= list->count)
        return {};
    return read<T>(list->data + row);
}

std::optional<uint32_t> rangeFor(const ZombieState& zombie) noexcept
{
    if (rowValue<uint32_t>(zombie.collection, idsOffset, zombie.row) != zombie.id ||
        !rowValue<uint8_t>(zombie.collection, partCountOffset, zombie.row).value_or(0))
        return {};
    return rowValue<uint32_t>(zombie.collection, partFirstOffset, zombie.row);
}

auto lookFor(const ZombieState& zombie)
{
    const auto first = rangeFor(zombie);
    if (!first)
        return looks.end();
    const auto found = looks.find(*first);
    return found != looks.end() && found->second.collection == zombie.collection && found->second.id == zombie.id
        ? found : looks.end();
}

using DressLayers = void (*)(const Slice<ZombieGarment>*, int64_t, uint32_t, int64_t, int64_t,
    const float*, const BodyWear*, const Slice<ZombieGarment>*, const Slice<int16_t>*, PartBuffer*, void*);

template<class T>
std::vector<T> copySlice(const Slice<T>& slice)
{
    if (slice.count == 0)
        return {};
    if (slice.count < 0 || slice.count > UINT8_MAX || !readable(slice.data, static_cast<size_t>(slice.count) * sizeof(T)))
        throw std::runtime_error("Invalid native zombie wardrobe slice");
    return {slice.data, slice.data + slice.count};
}

template<class T>
Slice<T> view(const std::vector<T>& rows) noexcept
{
    return {rows.data(), static_cast<int64_t>(rows.size())};
}

void captureDressing(const Slice<ZombieGarment>& items, int64_t female, int64_t hair, int64_t beard,
    const float* tint, const BodyWear* effects, const Slice<ZombieGarment>& overlays, const Slice<int16_t>& suppressed,
    const PartBuffer& output)
{
    Dressing inputs{};
    inputs.wardrobe.items = copySlice(items);
    inputs.wardrobe.overlays = copySlice(overlays);
    inputs.wardrobe.hair = hair;
    std::memcpy(inputs.wardrobe.hairTint.data(), tint, sizeof inputs.wardrobe.hairTint);
    inputs.female = female;
    inputs.wardrobe.beard = beard;
    const auto effectBytes = eightELayout() ? sizeof(BodyWear) : offsetof(BodyWear, holes);
    std::memcpy(&inputs.bodyEffects, effects, effectBytes);
    inputs.suppressedItems = copySlice(suppressed);
    // Only a following store of this exact output can attach the capture to a zombie row.
    latestDress = {output.parts.data, std::move(inputs)};
}

void rememberLook(void* collection, int64_t row, const Slice<Part>& parts)
{
    auto capture = std::exchange(latestDress, {});
    const auto first = rowValue<uint32_t>(collection, partFirstOffset, row);
    const auto id = rowValue<uint32_t>(collection, idsOffset, row);
    if (!first || !id || parts.count <= 0 || parts.count > UINT8_MAX ||
        !readable(parts.data, static_cast<size_t>(parts.count) * sizeof(Part)))
        return;
    const std::lock_guard<std::mutex> guard(lookMutex);
    // dress_layers emits the skin first, before overlays, hair and modeled garments.
    if (parts.data[0].mesh != -1) {
        looks.erase(*first);
        return;
    }
    auto dressing = capture.output == parts.data ? std::move(capture.inputs) : std::nullopt;
    if (dressing)
        dressing->wardrobe.revision = ++lookRevision;
    looks.insert_or_assign(*first, Look{collection, *id, {parts.data, parts.data + parts.count},
        parts.data[0].texture, std::move(dressing)});
}

Slice<Part> buildParts(const Dressing& native, const ZombieWardrobe& edited, uint16_t texture, int64_t beard, void* context)
{
    const auto clothes = view(edited.items);
    const auto overlays = view(edited.overlays);
    const auto suppressed = view(native.suppressedItems);
    PartBuffer buffer{};
    std::memcpy(buffer.allocator, static_cast<unsigned char*>(context) + 0x10, sizeof buffer.allocator);
    const auto dress = reinterpret_cast<DressLayers>(image() + appearanceLayout().dressLayers);
    dress(&clothes, native.female, texture, edited.hair, beard, edited.hairTint.data(),
        &native.bodyEffects, &overlays, &suppressed, &buffer, context);
    return buffer.parts;
}

std::vector<Part> redress(const Dressing& native, const ZombieWardrobe& edited, uint16_t texture, void* context)
{
    auto parts = copySlice(buildParts(native, edited, texture, edited.beard, context));
    if (!edited.modeledOverlays.empty()) {
        // Native body visuals use the body texture pass. Modeled overlays get their own pass so a
        // clothing slot that hides the underlying outfit cannot suppress its fitted accessories.
        const ZombieWardrobe models{edited.modeledOverlays, {}, -1, edited.hairTint, edited.revision, {}};
        const auto modelParts = copySlice(buildParts(native, models, texture, -1, context));
        for (const auto& part : modelParts)
            if (part.mesh >= 0)
                parts.push_back(part);
    }
    return parts;
}

void applyLook(const PendingLook& request, void* context)
{
    auto found = lookFor(request.zombie);
    if (found == looks.end())
        return;
    auto& look = found->second;
    const uint16_t texture = request.texture.value_or(look.original.front().texture);
    const bool wardrobeChanged = request.wardrobe.has_value();
    if ((!wardrobeChanged && !look.wardrobeEdited && look.renderedSkin == texture) ||
        texture >= read<int64_t>(image() + appearanceLayout().wardrobeTextureCount).value_or(0))
        return;

    std::vector<Part> parts;
    if (wardrobeChanged) {
        if (!look.dressing || look.dressing->wardrobe.revision != request.wardrobe->revision)
            return;
        if (eightELayout())
            look.dressing->female = request.zombie.female ? 1 : 0;
        parts = redress(*look.dressing, *request.wardrobe, texture, context);
        if (parts.empty() || parts.size() > UINT8_MAX)
            throw std::runtime_error("The native draw accepts up to 255 parts");
    } else {
        parts = look.original;
        parts.front().texture = texture;
    }
    using Replace = void (*)(void*, int64_t, const Slice<Part>*, void*);
    const auto replace = reinterpret_cast<Replace>(image() + appearanceLayout().replaceParts);
    const auto replacement = view(parts);
    replace(const_cast<void*>(request.zombie.collection), request.zombie.row, &replacement, context);
    const auto first = rangeFor(request.zombie);
    if (!first)
        return;
    look.renderedSkin = texture;
    look.wardrobeEdited = wardrobeChanged;
    if (*first != found->first) {
        looks.erase(*first);
        auto moved = looks.extract(found);
        moved.key() = *first;
        looks.insert(std::move(moved));
    }
}

void applyPendingLooks(void* context)
{
    const std::lock_guard<std::mutex> guard(lookMutex);
    decltype(pendingLooks) requests;
    requests.swap(pendingLooks);
    for (const auto& entry : requests) {
        try {
            applyLook(entry.second, context);
        } catch (const std::exception& error) {
            log("Could not apply native zombie appearance", error.what());
        }
    }
}
}

bool nativeZombieAppearanceAvailable() noexcept
{
    return deb8Layout() || f95Layout() || eightELayout();
}

void observeDeb8ZombieVisuals() noexcept
{
    observing.store(true, std::memory_order_relaxed);
}

void retireDeb8ZombieVisuals() noexcept
{
    const std::lock_guard<std::mutex> guard(lookMutex);
    looks.clear();
    pendingLooks.clear();
    latestDress = {};
}

void setDeb8SkeletonAssets(std::vector<int16_t> models, std::vector<uint16_t> textures)
{
    const std::lock_guard<std::mutex> guard(lookMutex);
    skeletonModels = std::move(models);
    skeletonTextures = std::move(textures);
}

bool deb8ZombieIsSkeleton(const ZombieState& zombie) noexcept
{
    if (!nativeZombieAppearanceAvailable())
        return false;
    const std::lock_guard<std::mutex> guard(lookMutex);
    const auto look = lookFor(zombie);
    if (look == looks.end() || look->second.original.empty())
        return false;
    const auto& original = look->second.original;
    if (std::find(skeletonTextures.begin(), skeletonTextures.end(), original.front().texture) != skeletonTextures.end())
        return true;
    return std::any_of(original.begin(), original.end(), [](const Part& part) {
        return std::find(skeletonModels.begin(), skeletonModels.end(), part.mesh) != skeletonModels.end();
    });
}

std::optional<uint16_t> deb8ZombieSkin(const ZombieState& zombie) noexcept
{
    const std::lock_guard<std::mutex> guard(lookMutex);
    const auto found = lookFor(zombie);
    return found == looks.end() ? std::nullopt : std::optional<uint16_t>(found->second.original.front().texture);
}

std::optional<ZombieWardrobe> deb8ZombieWardrobe(const ZombieState& zombie)
{
    const std::lock_guard<std::mutex> guard(lookMutex);
    const auto found = lookFor(zombie);
    if (found == looks.end() || !found->second.dressing)
        return {};
    return found->second.dressing->wardrobe;
}

std::string_view deb8ZombieHairName(int64_t hair) noexcept
{
    constexpr size_t hairStride = 0x30;
    const auto* base = image();
    if (!base || hair < 0)
        return {};
    const auto styles = read<Slice<unsigned char>>(base + appearanceLayout().wardrobeHair);
    if (!styles || !styles->data || hair >= styles->count)
        return {};
    const auto name = read<Slice<char>>(styles->data + hair * hairStride);
    if (!name || name->count <= 0 || name->count > 512 || !readable(name->data, static_cast<size_t>(name->count)))
        return {};
    return {name->data, static_cast<size_t>(name->count)};
}

std::optional<int64_t> workshopGroomingStyle(std::string_view name, bool female, bool beard) noexcept
{
    if (!eightELayout() || !image())
        return {};
    if (name.empty() || (beard && female))
        return -1;
    // Wardrobe.hair, hair_defs, hair_outfits and beards are consecutive Odin dynamic arrays.
    const auto styles = read<Slice<unsigned char>>(image() + appearanceLayout().wardrobeHair + (beard ? 3 * 0x28 : 0));
    if (!styles || !styles->data || styles->count < 1 || styles->count > 32768)
        return {};
    const auto stride = beard ? 0x18 : 0x30;
    for (int64_t i = 0; i < styles->count; ++i) {
        const auto* row = styles->data + i * stride;
        const auto label = read<Slice<char>>(row);
        if (label && label->count == static_cast<int64_t>(name.size()) && readable(label->data, name.size()) &&
            std::string_view(label->data, name.size()) == name &&
            (beard || read<uint8_t>(row + 0x10).value_or(2) == static_cast<uint8_t>(female)))
            return i;
    }
    return {};
}

std::optional<uint16_t> workshopHumanSkin(std::string_view name, void* context) noexcept
{
    if (!eightELayout() || !context || !image() || networkRole() != NetworkRole::Standalone)
        return {};
    // Human textures are baked alongside the clothes but registered lazily by
    // player_skin_texture. Ask that same cache for a validated Player_Look.
    const bool female = name.substr(0, 11) == "FemaleBody0";
    const size_t prefix = female ? 11 : 9;
    const bool hair = !female && name.size() == prefix + 2 && name.back() == 'a';
    if ((!female && name.substr(0, prefix) != "MaleBody0") || (!hair && name.size() != prefix + 1) ||
        name[prefix] < '1' || name[prefix] > '5')
        return {};
    alignas(8) const uint8_t look[0x12]{static_cast<uint8_t>(female), static_cast<uint8_t>(name[prefix] - '0'),
        static_cast<uint8_t>(hair)};
    using Skin = uint16_t (*)(const void*, void*);
    const auto id = reinterpret_cast<Skin>(image() + FamilyRva{0x197580, 0x72f6e0, 0x3890b0, 0x34cc90, 0x409460}.current())(look, context);
    if (id >= read<int64_t>(image() + appearanceLayout().wardrobeTextureCount).value_or(0))
        return {};
    return id;
}

bool deb8WardrobeItemReady(int16_t item, std::string_view name) noexcept
{
    constexpr size_t itemStride = 0x78;
    const auto* base = image();
    const auto& layout = appearanceLayout();
    if (item < 0 || !base || !read<uint8_t>(base + layout.wardrobeReady).value_or(0))
        return false;
    const auto items = read<Slice<unsigned char>>(base + layout.wardrobeItems);
    if (!items || !items->data || item >= items->count)
        return false;
    const auto asset = read<Slice<char>>(items->data + item * itemStride);
    return asset && asset->count == static_cast<int64_t>(name.size()) &&
        readable(asset->data, name.size()) && std::string_view(asset->data, name.size()) == name;
}

bool queueDeb8ZombieLook(const ZombieState& zombie, std::optional<uint16_t> overrideTexture,
    std::optional<ZombieWardrobe> wardrobe)
{
    const std::lock_guard<std::mutex> guard(lookMutex);
    const auto found = lookFor(zombie);
    if (found == looks.end() || (wardrobe && (!found->second.dressing ||
        found->second.dressing->wardrobe.revision != wardrobe->revision)))
        return false;
    pendingLooks.insert_or_assign(zombie.id, PendingLook{zombie, overrideTexture, std::move(wardrobe)});
    return true;
}
}

extern "C" __declspec(dllexport) void PzreDeb8DressZombieLayers(const pzre::Slice<pzre::ZombieGarment>* items,
    int64_t female, uint32_t skin, int64_t hair, int64_t beard, const float* tint, const pzre::BodyWear* effects,
    const pzre::Slice<pzre::ZombieGarment>* overlays, const pzre::Slice<int16_t>* suppressed,
    pzre::PartBuffer* output, void* context) noexcept
{
    const auto dress = reinterpret_cast<pzre::DressLayers>(pzre::image() + pzre::appearanceLayout().dressLayers);
    dress(items, female, skin, hair, beard, tint, effects, overlays, suppressed, output, context);
    if (!pzre::observing.load(std::memory_order_relaxed))
        return;
    try {
        pzre::captureDressing(*items, female, hair, beard, tint, effects, *overlays, *suppressed, *output);
    } catch (const std::exception& error) {
        pzre::latestDress = {};
        pzre::log("Could not read native zombie wardrobe", error.what());
    }
}

extern "C" __declspec(dllexport) void PzreDeb8StoreZombieParts(void* collection, int64_t row,
    const pzre::Slice<pzre::Part>* parts, void* context) noexcept
{
    using Store = void (*)(void*, int64_t, const pzre::Slice<pzre::Part>*, void*);
    reinterpret_cast<Store>(pzre::image() + pzre::appearanceLayout().storeParts)(collection, row, parts, context);
    if (!pzre::observing.load(std::memory_order_relaxed))
        return;
    try {
        pzre::rememberLook(collection, row, *parts);
    } catch (const std::exception& error) {
        pzre::log("Could not read native zombie appearance", error.what());
    }
}

extern "C" __declspec(dllexport) void PzreDeb8PrepareZombieDraw(void* zombies, uint64_t center,
    uint64_t view, float radius, float otherRadius, void* distant, void* context) noexcept
{
    if (pzre::observing.load(std::memory_order_relaxed)) {
        try {
            pzre::applyPendingLooks(context);
        } catch (const std::exception& error) {
            pzre::log("Could not apply native zombie appearance", error.what());
        }
    }
    using Prepare = void (*)(void*, uint64_t, uint64_t, float, float, void*, void*);
    reinterpret_cast<Prepare>(pzre::image() + pzre::appearanceLayout().prepareDraw)(zombies, center, view, radius, otherRadius, distant,
        context);
}
