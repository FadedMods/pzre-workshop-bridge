#include "animal_animation.hpp"
#include "directx_mesh.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace pzre {
namespace {
struct AnimalRenderLayout {
    uintptr_t drawFloorModels;
    uintptr_t addWorldModel;
    uintptr_t registerTexture;
    uintptr_t requestTexture;
    uintptr_t pumpTextures;
    uintptr_t sampleLight;
    uintptr_t tileLighting;
    uintptr_t loadedTown;
    bool requireTextureResident;
};

constexpr AnimalRenderLayout de755AnimalRender{
    0x1cb650, 0x2709b0, 0x564a60, 0x20c8f0, 0x20d890, 0x3730e0, 0x2bb74b0, 0x2ee9e10, false};
constexpr AnimalRenderLayout fiveAcAnimalRender{
    0x5c2640, 0x18fd80, 0x4138f0, 0x35be10, 0x35cdb0, 0x615c60, 0xc136e0, 0xf466e0, true};

using Vec2 = MeshUv;
using Vec3 = AnimalPoint;

template<typename T>
struct NativeSlice {
    const T* data;
    int64_t size;
};

// CPU mesh submission used by the fork's floor models and held items.
struct WorldModel {
    uint64_t reserved[2]{};
    NativeSlice<Vec3> positions{};
    NativeSlice<Vec3> normals{};
    NativeSlice<Vec2> uv{};
    NativeSlice<uint32_t> triangles{};
    uint32_t texture = 0;
    float lighting[34]{};
    Vec3 anchor{};
    int32_t lightAtAnchor = 1;
    float translucency = 0;
    NativeSlice<Vec3> vertexTint{};
    float overlayAlpha = 0;
    uint32_t overlayTexture = 0;
    uint32_t overlayMask = 0;
    int32_t gpuMesh[5]{};
    uint64_t fiveAcTail = 0;
};
// The older queue copies the 0x120-byte prefix. 5ac21e1a8 copies the
// extended packet and zeroes its last eight bytes for stock floor meshes.
static_assert(sizeof(WorldModel) == 0x128);
static_assert(offsetof(WorldModel, positions) == 0x10);
static_assert(offsetof(WorldModel, texture) == 0x50);
static_assert(offsetof(WorldModel, anchor) == 0xdc);
static_assert(offsetof(WorldModel, gpuMesh) == 0x10c);
static_assert(offsetof(WorldModel, fiveAcTail) == 0x120);

struct Mesh : DirectXMesh {
    struct PoseFrame {
        std::string animset;
        AnimalPose pose = AnimalPose::Idle;
        uint32_t frame = 0;
        uint64_t age = 0;
        std::vector<Vec3> positions;
        std::vector<Vec3> normals;
    };

    AnimalRig rig;
    std::array<PoseFrame, 12> poseCache;
    uint64_t poseAge = 0;
};

bool safeAssetName(std::string_view name)
{
    return !name.empty() && name.front() != '/' && name.find("..") == std::string_view::npos &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-/ .") ==
            std::string_view::npos;
}

std::optional<fs::path> modelFile(const std::string& name)
{
    if (!safeAssetName(name))
        return std::nullopt;
    const auto separator = name.find('.');
    if (separator != std::string::npos && name.compare(0, separator, "Base") != 0) {
        const auto mod = fs::path(L"models_X") / fs::u8path(name.substr(0, separator));
        if (const auto file = animalMediaFile(mod / fs::u8path(name.substr(separator + 1) + ".x")))
            return file;
    }
    const auto id = separator == std::string::npos ? name : name.substr(separator + 1);
    return animalMediaFile(fs::path(L"models_X/Skinned") / fs::u8path(id + ".x"));
}

std::optional<fs::path> textureFile(const std::string& name)
{
    if (!safeAssetName(name))
        return std::nullopt;
    const auto file = fs::u8path(name + ".png");
    if (const auto body = animalMediaFile(fs::path(L"textures/Body") / file))
        return body;
    return animalMediaFile(fs::path(L"textures") / file);
}

Mesh* renderMesh(const std::string& model)
{
    static std::map<std::string, Mesh> meshes;
    const auto entry = meshes.try_emplace(model);
    auto& mesh = entry.first->second;
    if (entry.second) {
        if (const auto path = modelFile(model)) {
            const auto text = readAnimalAsset(*path);
            if (readDirectXMesh(text, mesh)) {
                readAnimalRig(mesh.rig, text, mesh.sourceCount, mesh.sourceIndices);
                return &mesh;
            }
        }
        log("Animal model unavailable", model.c_str());
    }
    return mesh.triangles.empty() ? nullptr : &mesh;
}

uint32_t renderTexture(const unsigned char* image, const AnimalRenderLayout& layout, const std::string& name, void* context)
{
    struct Texture {
        std::string path;
        int index = -1;
    };
    struct NativeString { const char* data; int64_t length; };
    struct NativeTexture { uint64_t resident; uint64_t info; uint32_t handle; uint32_t state[5]; };
    static_assert(sizeof(NativeTexture) == 0x28);
    static_assert(offsetof(NativeTexture, handle) == 0x10);
    static std::map<std::string, Texture> textures;
    const auto entry = textures.try_emplace(name);
    auto& texture = entry.first->second;
    if (entry.second) {
        if (const auto path = textureFile(name)) {
            texture.path = path->generic_u8string();
            const NativeString native{texture.path.c_str(), static_cast<int64_t>(texture.path.size())};
            using Register = int (*)(const NativeString*, void*);
            texture.index = reinterpret_cast<Register>(image + layout.registerTexture)(&native, context);
        }
        else {
            log("Animal texture unavailable", name.c_str());
        }
    }
    if (texture.index < 0 || texture.index > std::numeric_limits<uint16_t>::max())
        return 0;
    NativeTexture native{};
    using Request = NativeTexture* (*)(NativeTexture*, uint32_t, void*);
    reinterpret_cast<Request>(image + layout.requestTexture)(&native, static_cast<uint32_t>(texture.index), context);
    return layout.requireTextureResident && !native.resident ? 0 : native.handle;
}

constexpr float poseSamplesPerSecond = 30;

const Mesh::PoseFrame& poseFrame(Mesh& mesh, const AnimalVisual& animal, uint32_t frame)
{
    const auto found = std::find_if(mesh.poseCache.begin(), mesh.poseCache.end(), [&](const auto& cached) {
        return cached.age && cached.pose == animal.pose && cached.frame == frame && cached.animset == animal.animset;
    });
    if (found != mesh.poseCache.end()) {
        found->age = ++mesh.poseAge;
        return *found;
    }
    auto& cached = *std::min_element(mesh.poseCache.begin(), mesh.poseCache.end(), [](const auto& a, const auto& b) {
        return a.age < b.age;
    });
    cached.animset = animal.animset;
    cached.pose = animal.pose;
    cached.frame = frame;
    cached.age = ++mesh.poseAge;
    auto sample = animal;
    sample.animationSeconds = static_cast<float>(frame) / poseSamplesPerSecond;
    static thread_local AnimalPalette palette;
    sampleAnimalPose(sample, mesh.rig, palette);
    cached.positions = mesh.positions;
    cached.normals = mesh.normals;
    for (size_t vertex = 0; vertex < mesh.positions.size(); ++vertex)
        skinAnimalVertex(mesh.rig, palette, vertex, cached.positions[vertex], cached.normals[vertex]);
    return cached;
}

struct BatchKey {
    uint32_t texture;
    int chunkX;
    int chunkY;
    int level;
    std::array<int, 3> ambient;

    bool operator==(const BatchKey& other) const noexcept
    {
        return texture == other.texture && chunkX == other.chunkX && chunkY == other.chunkY &&
            level == other.level && ambient == other.ambient;
    }
};

struct MeshBatch {
    BatchKey key{};
    Vec3 anchor{};
    Vec3 light{};
    size_t animals = 0;
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uv;
    std::vector<uint32_t> triangles;
};

class DrawBatches {
public:
    void clear() noexcept { used = 0; }

    MeshBatch& append(const BatchKey& key, const AnimalVisual& animal, Vec3 light, size_t vertices)
    {
        constexpr size_t batchLimit = 16384;
        for (size_t index = 0; index < used; ++index) {
            auto& batch = batches[index];
            if (batch.key == key && batch.positions.size() + vertices <= batchLimit)
                return batch;
        }
        if (used == batches.size())
            batches.emplace_back();
        auto& batch = batches[used++];
        batch.key = key;
        batch.anchor = {animal.x + 0.25f, animal.y + 0.25f, animal.z};
        batch.light = light;
        batch.animals = 0;
        batch.positions.clear();
        batch.normals.clear();
        batch.uv.clear();
        batch.triangles.clear();
        return batch;
    }

    void submit(const unsigned char* image, const AnimalRenderLayout& layout, void* context) const
    {
        using Submit = void (*)(const WorldModel*, void*);
        const auto drawModel = reinterpret_cast<Submit>(image + layout.addWorldModel);
        for (size_t index = 0; index < used; ++index) {
            const auto& batch = batches[index];
            const auto size = static_cast<int64_t>(batch.positions.size());
            WorldModel draw;
            draw.positions = {batch.positions.data(), size};
            draw.normals = {batch.normals.data(), size};
            draw.uv = {batch.uv.data(), size};
            draw.triangles = {batch.triangles.data(), static_cast<int64_t>(batch.triangles.size())};
            draw.texture = batch.key.texture;
            draw.anchor = batch.anchor;
            // The normal unanchored path uses the vertex's own world depth.
            // Anchoring a herd to the first animal would break occlusion.
            draw.lightAtAnchor = batch.animals == 1 ? 1 : 0;
            draw.lighting[0] = batch.light.x * 0.4f;
            draw.lighting[1] = batch.light.y * 0.4f;
            draw.lighting[2] = batch.light.z * 0.4f;
            draw.lighting[3] = -0.45f;
            draw.lighting[4] = -0.55f;
            draw.lighting[5] = 0.7f;
            draw.lighting[18] = batch.light.x * 0.375f;
            draw.lighting[19] = batch.light.y * 0.375f;
            draw.lighting[20] = batch.light.z * 0.375f;
            drawModel(&draw, context);
        }
    }

private:
    std::vector<MeshBatch> batches;
    size_t used = 0;
};

bool appendAnimal(const unsigned char* image, const AnimalRenderLayout& layout, const AnimalVisual& animal,
    DrawBatches& frame, void* context)
{
    auto* mesh = renderMesh(animal.model);
    if (!mesh)
        return false;
    const uint32_t texture = renderTexture(image, layout, animal.texture, context);
    if (!texture)
        return false;

    Vec3 light{};
    using SampleLight = Vec3* (*)(Vec3*, const void*, const void*, float, float, float, void*);
    reinterpret_cast<SampleLight>(image + layout.sampleLight)(&light, image + layout.tileLighting,
        image + layout.loadedTown, animal.x, animal.y, animal.z, context);
    const auto ambientBucket = [](float channel) { return static_cast<int>(channel * 32.f + 0.5f); };
    const BatchKey key{texture, static_cast<int>(animal.x) / 8, static_cast<int>(animal.y) / 8,
        static_cast<int>(animal.z), {ambientBucket(light.x), ambientBucket(light.y), ambientBucket(light.z)}};
    auto& batch = frame.append(key, animal, light, mesh->positions.size());

    const float sample = animal.pose == AnimalPose::Dead ? 0 : animal.animationSeconds * poseSamplesPerSecond;
    const auto index = static_cast<uint32_t>(sample);
    const float blend = sample - static_cast<float>(index);
    const auto& first = poseFrame(*mesh, animal, index);
    const auto& second = blend > 0 ? poseFrame(*mesh, animal, index + 1) : first;
    const auto interpolate = [blend](const Vec3& a, const Vec3& b) {
        return Vec3{a.x + (b.x - a.x) * blend, a.y + (b.y - a.y) * blend, a.z + (b.z - a.z) * blend};
    };
    const float s = std::sin(animal.facing);
    const float c = std::cos(animal.facing);
    const float width = animal.size * 1.5f;
    const float height = animal.size * 0.61237234f;
    const auto vertexStart = static_cast<uint32_t>(batch.positions.size());
    batch.positions.resize(vertexStart + mesh->positions.size());
    batch.normals.resize(vertexStart + mesh->normals.size());
    for (size_t vertex = 0; vertex < mesh->positions.size(); ++vertex) {
        const auto point = interpolate(first.positions[vertex], second.positions[vertex]);
        const auto normal = interpolate(first.normals[vertex], second.normals[vertex]);
        batch.positions[vertexStart + vertex] = {animal.x + (-point.x * c - point.z * s) * width,
            animal.y + (point.z * c - point.x * s) * width, animal.z + point.y * height};
        batch.normals[vertexStart + vertex] = {-normal.x * c - normal.z * s, normal.z * c - normal.x * s, normal.y};
    }
    batch.uv.insert(batch.uv.end(), mesh->uv.begin(), mesh->uv.end());
    for (const auto triangle : mesh->triangles)
        batch.triangles.push_back(vertexStart + triangle);
    ++batch.animals;
    return true;
}

void drawAnimalFloorModels(const AnimalRenderLayout& layout, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using FloorDraw = void (*)(void*);
    reinterpret_cast<FloorDraw>(image + layout.drawFloorModels)(context);
    try {
        static thread_local std::vector<AnimalVisual> animals;
        animals.clear();
        readAnimalVisuals(animals);
        if (animals.empty())
            return;
        using Pump = void (*)(void*);
        reinterpret_cast<Pump>(image + layout.pumpTextures)(context);

        // Preserve the transformed slices until the town renderer consumes
        // its held-model draw queue later in the same scene.
        static thread_local DrawBatches frame;
        frame.clear();
        static std::map<std::string, bool> submitted;
        for (const auto& animal : animals) {
            if (appendAnimal(image, layout, animal, frame, context) && submitted.emplace(animal.model, true).second)
                log("Animal renderer submitted textured model", animal.model.c_str());
        }
        frame.submit(image, layout, context);
    }
    catch (const std::exception& error) {
        log("Animal rendering failed", error.what());
    }
}
}
}

extern "C" __declspec(dllexport) void PzreDe755FloorModelsDraw(void* context) noexcept
{
    pzre::drawAnimalFloorModels(pzre::de755AnimalRender, context);
}

extern "C" __declspec(dllexport) void PzreFiveAcFloorModelsDraw(void* context) noexcept
{
    if (pzre::fiveAcLayout())
        pzre::drawAnimalFloorModels(pzre::fiveAcAnimalRender, context);
}
