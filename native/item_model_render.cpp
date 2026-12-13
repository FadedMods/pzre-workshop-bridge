#include "item_model_render.hpp"
#include "script_tokens.hpp"

#include "animal_animation.hpp"
#include "directx_mesh.hpp"
#include "java_values.hpp"
#include "runtime.hpp"

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cwctype>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>

namespace pzre {
namespace {
// ef4deb575 town_add_held, wardrobe texture registry and tile lighting.
constexpr uintptr_t addModelRva = 0x779e20;
constexpr uintptr_t registerTextureRva = 0x63ef80;
constexpr uintptr_t requestTextureRva = 0x502b20;
constexpr uintptr_t sampleLightRva = 0x687e90;
constexpr uintptr_t tileLightingRva = 0x290bea8;
constexpr uintptr_t loadedTownRva = 0x2c3f0a0;

constexpr jlong unsupported = 0;
constexpr jlong failed = -1;
constexpr jlong loading = -2;
constexpr std::string_view spacing = " \t\r\n";
constexpr float degrees = 0.01745329251994329577f;

template<typename T>
struct Slice { const T* data = nullptr; int64_t size = 0; };

struct WorldModel {
    uint64_t reserved[2]{};
    Slice<AnimalPoint> positions{};
    Slice<AnimalPoint> normals{};
    Slice<MeshUv> uv{};
    Slice<uint32_t> triangles{};
    uint32_t texture = 0;
    float lighting[34]{};
    AnimalPoint anchor{};
    int32_t lightAtAnchor = 0;
    float translucency = 0;
    Slice<AnimalPoint> vertexTint{};
    float overlayAlpha = 0;
    uint32_t overlayTexture = 0;
    uint32_t overlayMask = 0;
    int32_t gpuMesh[5]{};
};
static_assert(sizeof(WorldModel) == 0x120);
static_assert(offsetof(WorldModel, positions) == 0x10);
static_assert(offsetof(WorldModel, texture) == 0x50);
static_assert(offsetof(WorldModel, anchor) == 0xdc);
static_assert(offsetof(WorldModel, gpuMesh) == 0x10c);

struct NativeString { const char* data; int64_t size; };
struct NativeTexture { uint64_t resident; uint64_t info; uint32_t handle; uint32_t state[5]; };
static_assert(sizeof(NativeTexture) == 0x28);
static_assert(offsetof(NativeTexture, handle) == 0x10);

template<typename Function>
Function nativeCall(uintptr_t rva) noexcept
{
    return reinterpret_cast<Function>(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) + rva);
}

bool validAsset(std::string_view name)
{
    return !name.empty() && name.front() != '/' && name.front() != '\\' &&
        name.find("..") == std::string_view::npos &&
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-/\\ .") ==
            std::string_view::npos;
}

std::string_view unquote(std::string_view value)
{
    return value.size() >= 2 && value.front() == '"' && value.back() == '"' ?
        value.substr(1, value.size() - 2) : value;
}


std::string qualified(std::string_view module, std::string_view name)
{
    return name.find('.') == std::string_view::npos ? std::string(module) + '.' + std::string(name) : std::string(name);
}

struct ModelScript {
    std::string mesh;
    std::string texture;
    std::string animationMesh;
    std::vector<std::string> directories;
    std::string prefix;
    float scale = 1;
    bool isStatic = false;
};

struct TextureAsset {
    std::string path;
    int index = -1;
    bool registered = false;
};

struct ItemAsset {
    const DirectXMesh* mesh = nullptr;
    TextureAsset* texture = nullptr;
    float scale = 1;
};

bool supportedMeshFrame(std::string_view text)
{
    // The .x reader extracts one surface. Refuse additional surfaces or an
    // unhandled authoring-frame transform before consuming its vertex data.
    size_t surfaces = 0;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const auto line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        const auto start = line.find_first_not_of(spacing);
        if (start == std::string_view::npos)
            continue;
        auto content = line.substr(start);
        if (content.compare(0, 5, "Mesh ") == 0 || content.compare(0, 5, "Mesh\t") == 0 ||
            content.compare(0, 5, "Mesh{") == 0)
            ++surfaces;
        if (content.compare(0, 16, "MeshMaterialList") == 0) {
            const auto open = content.find('{');
            if (open == std::string_view::npos)
                return false;
            const auto count = content.find_first_not_of(spacing, open + 1);
            if (count == std::string_view::npos)
                return false;
            unsigned materials = 0;
            const auto parsed = std::from_chars(content.data() + count, content.data() + content.size(), materials);
            if (parsed.ec != std::errc{} || materials != 1)
                return false;
        }
        if (content.compare(0, 20, "FrameTransformMatrix") != 0)
            continue;
        const auto open = content.find('{');
        if (open == std::string_view::npos)
            return false;
        content.remove_prefix(open + 1);
        for (size_t i = 0; i < 16; ++i) {
            const auto value = content.find_first_not_of(" ,;\t\r\n");
            if (value == std::string_view::npos)
                return false;
            content.remove_prefix(value);
            float number = 0;
            const auto parsed = std::from_chars(content.data(), content.data() + content.size(), number);
            const float expected = i % 5 == 0 ? 1.0f : 0.0f;
            if (parsed.ec != std::errc{} || !std::isfinite(number) || std::abs(number - expected) > 1e-5f)
                return false;
            content.remove_prefix(static_cast<size_t>(parsed.ptr - content.data()));
        }
        const auto endMatrix = content.find_first_not_of(" ,;\t\r\n");
        if (endMatrix == std::string_view::npos || content[endMatrix] != '}')
            return false;
    }
    return surfaces == 1;
}

class AssetCatalog {
public:
    explicit AssetCatalog(const Config& config) : mediaRoots(config.mediaRoots)
    {
        if (!config.stockLuaRoot.empty())
            mediaRoots.push_back(config.stockLuaRoot.parent_path());
    }

    // Lookup is lazy. No model scan or asset reads for profiles which never
    // ask about clips. This indexes named files, it does not decode poses.
    std::vector<std::string> clipNames(std::string_view fullType)
    {
        // A mod's qualified model normally lives under its package of the
        // same name. Check just those layers before paying for a full scan.
        const auto dot = fullType.find('.');
        if (!indexed && dot != std::string_view::npos && dot && fullType.substr(0,dot) != "Base") {
            const std::string module(fullType.substr(0,dot));
            if (queriedModules.insert(module).second) indexScripts(module);
        }
        if (!indexed) {
            const auto found = models.find(fullType);
            if (found == models.end() || !animationMeshes.count(found->second.animationMesh)) {
                models.clear();
                items.clear();
                animationMeshes.clear();
                indexScripts();
            }
        }
        const auto model = models.find(qualified("Base", fullType));
        if (model == models.end()) return {};
        const auto mesh = animationMeshes.find(model->second.animationMesh);
        if (mesh == animationMeshes.end()) return {};
        if (const auto cached = animations.find(mesh->first); cached != animations.end())
            return cached->second;
        std::set<std::string> names;
        for (const auto& directory : mesh->second.directories) {
            if (!validAsset(directory)) continue;
            for (const auto& media : mediaRoots) {
                const auto path = media / L"anims_X" / fs::u8path(directory);
                std::error_code error;
                for (fs::directory_iterator it(path, fs::directory_options::skip_permission_denied, error);
                     !error && it != fs::directory_iterator{}; it.increment(error)) {
                    const auto& file = it->path();
                    const auto name = file.stem().u8string();
                    if (name.rfind(mesh->second.prefix, 0) != 0 || names.count(name) || !it->is_regular_file(error))
                        continue;
                    const auto ext = file.extension();
                    if (ext != L".glb" && ext != L".x" && ext != L".fbx") continue;
                    const auto source = readAnimalAsset(file);
                    if ((ext == L".glb" && source.compare(0, 4, "glTF") == 0 &&
                         source.find("\"animations\"") != std::string::npos) ||
                        (ext == L".x" && source.find("AnimationSet") != std::string::npos) ||
                        (ext == L".fbx" && source.find("AnimationStack") != std::string::npos))
                        names.insert(name);
                }
            }
        }
        auto& result = animations[mesh->first];
        result.assign(names.begin(), names.end());
        return result;
    }

    const ItemAsset* find(std::string_view fullType)
    {
        if (!indexed)
            indexScripts();
        const auto item = items.find(fullType);
        if (item == items.end())
            return nullptr;
        const auto model = models.find(item->second);
        if (model == models.end() || !model->second.isStatic)
            return nullptr;
        const auto [entry, inserted] = loaded.try_emplace(model->first);
        auto& asset = entry->second;
        if (inserted)
            loadAsset(model->second, asset);
        return &asset;
    }

private:
    std::vector<fs::path> mediaRoots;
    bool indexed = false;
    std::set<std::string> queriedModules;
    std::map<std::string, ModelScript, std::less<>> models;
    std::map<std::string, ModelScript, std::less<>> animationMeshes;
    std::map<std::string, std::vector<std::string>> animations;
    std::map<std::string, std::string, std::less<>> items;
    std::map<std::string, ItemAsset, std::less<>> loaded;
    std::map<fs::path, DirectXMesh> meshes;
    std::map<fs::path, TextureAsset> textures;

    void indexScripts(std::string_view module = {})
    {
        // Mirror the runtime's selected media precedence, including files
        // with identical relative paths provided by different roots.
        std::set<std::wstring> seen;
        for (const auto& media : mediaRoots) {
            if (!module.empty() && media.parent_path().filename().u8string() != module &&
                media.parent_path().parent_path().filename().u8string() != module) continue;
            const auto scripts = media / L"scripts";
            std::error_code error;
            const fs::recursive_directory_iterator begin(scripts, fs::directory_options::skip_permission_denied, error);
            std::vector<fs::path> paths;
            for (auto it = begin; !error && it != fs::recursive_directory_iterator{}; it.increment(error)) {
                if (it->is_regular_file(error) && it->path().extension() == L".txt")
                    paths.push_back(it->path());
            }
            std::sort(paths.begin(), paths.end());
            for (const auto& path : paths) {
                auto key = path.lexically_relative(scripts).generic_wstring();
                for (auto& ch : key)
                    ch = static_cast<wchar_t>(std::towlower(ch));
                if (!seen.emplace(std::move(key)).second)
                    continue;
                const auto source = readAnimalAsset(path);
                if (source.find("WorldStaticModel") != std::string::npos || source.find("model ") != std::string::npos ||
                    source.find("animationsMesh") != std::string::npos)
                    indexScript(source);
            }
        }
        indexed = module.empty();
    }

    void indexScript(std::string_view source)
    {
        ScriptTokens tokens(source);
        for (auto token = tokens.next(); !token.empty(); token = tokens.next()) {
            if (token == "{") {
                tokens.skipBlock();
            } else if (token == "module") {
                const auto module = tokens.next();
                if (!module.empty() && tokens.next() == "{")
                    indexModule(tokens, module);
            }
        }
    }

    void indexModule(ScriptTokens& tokens, std::string_view module)
    {
        for (auto declaration = tokens.next(); !declaration.empty() && declaration != "}"; declaration = tokens.next()) {
            if (declaration == "{") {
                tokens.skipBlock();
                continue;
            }
            if (declaration != "model" && declaration != "item" && declaration != "animationsMesh")
                continue;
            const auto name = tokens.next();
            if (name.empty() || tokens.next() != "{")
                return;
            ModelScript model;
            std::string itemModel;
            for (auto field = tokens.next(); !field.empty() && field != "}"; field = tokens.next()) {
                if (field == "{") {
                    tokens.skipBlock();
                    continue;
                }
                if (field != "mesh" && field != "texture" && field != "scale" && field != "static" &&
                    field != "WorldStaticModel" && field != "animationsMesh" &&
                    field != "animationDirectory" && field != "animationPrefix")
                    continue;
                if (tokens.next() != "=")
                    continue;
                const auto value = unquote(tokens.next());
                if (field == "mesh")
                    model.mesh = value;
                else if (field == "animationsMesh")
                    model.animationMesh = qualified(module, value);
                else if (field == "animationDirectory")
                    model.directories.emplace_back(value);
                else if (field == "animationPrefix")
                    model.prefix = value;
                else if (field == "texture")
                    model.texture = value;
                else if (field == "static")
                    model.isStatic = value == "true";
                else if (field == "scale" && !value.empty()) {
                    float scale = 0.0f;
                    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), scale);
                    if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() &&
                        std::isfinite(scale) && scale > 0)
                        model.scale = scale;
                } else if (field == "WorldStaticModel" && !value.empty()) {
                    itemModel = qualified(module, value);
                }
            }
            if (declaration == "model")
                models.try_emplace(qualified(module, name), std::move(model));
            else if (declaration == "animationsMesh")
                animationMeshes.try_emplace(qualified(module, name), std::move(model));
            else if (!itemModel.empty())
                items.try_emplace(qualified(module, name), std::move(itemModel));
        }
    }

    void loadAsset(const ModelScript& model, ItemAsset& output)
    {
        if (!validAsset(model.mesh) || !validAsset(model.texture))
            return;
        auto meshPath = fs::u8path(model.mesh);
        auto texturePath = fs::u8path(model.texture);
        if (meshPath.extension().empty())
            meshPath += L".x";
        if (texturePath.extension().empty())
            texturePath += L".png";
        if (meshPath.extension() != L".x" || texturePath.extension() != L".png")
            return;
        const auto meshFile = animalMediaFile(fs::path(L"models_X") / meshPath);
        const auto textureFile = animalMediaFile(fs::path(L"textures") / texturePath);
        if (!meshFile || !textureFile)
            return;
        const auto [mesh, meshInserted] = meshes.try_emplace(*meshFile);
        if (meshInserted) {
            const auto text = readAnimalAsset(*meshFile);
            if (!supportedMeshFrame(text) || !readDirectXMesh(text, mesh->second))
                mesh->second = {};
        }
        if (mesh->second.triangles.empty())
            return;
        const auto [texture, textureInserted] = textures.try_emplace(*textureFile);
        if (textureInserted)
            texture->second.path = textureFile->generic_u8string();
        output = {&mesh->second, &texture->second, model.scale};
    }
};

struct DrawTicket { jlong id; const DirectXMesh* mesh; uint32_t texture; std::string fullType; };
struct DrawPacket {
    const DirectXMesh* mesh = nullptr;
    uint32_t texture = 0;
    std::string fullType;
    AnimalPoint origin{};
    std::vector<AnimalPoint> positions;
    std::vector<AnimalPoint> normals;
    std::vector<uint32_t> triangles;
};

struct ItemFrame {
    void* context = nullptr;
    size_t used = 0;
    bool submitted = false;
    std::vector<DrawTicket> tickets;
    std::vector<DrawPacket> packets;
};

std::unique_ptr<AssetCatalog> catalog;
std::atomic<jlong> ticketSequence{1};
thread_local ItemFrame frame;

NativeTexture textureHandle(TextureAsset& asset, void* context)
{
    if (!asset.registered) {
        const NativeString path{asset.path.c_str(), static_cast<int64_t>(asset.path.size())};
        using Register = int (*)(const NativeString*, void*);
        asset.index = nativeCall<Register>(registerTextureRva)(&path, context);
        asset.registered = true;
    }
    NativeTexture texture{};
    if (asset.index >= 0 && asset.index <= std::numeric_limits<uint16_t>::max()) {
        using Request = NativeTexture* (*)(NativeTexture*, uint32_t, void*);
        nativeCall<Request>(requestTextureRva)(&texture, static_cast<uint32_t>(asset.index), context);
    }
    return texture;
}

AnimalPoint add(AnimalPoint a, AnimalPoint b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
AnimalPoint times(AnimalPoint a, float factor) noexcept { return {a.x * factor, a.y * factor, a.z * factor}; }
AnimalPoint cross(AnimalPoint a, AnimalPoint b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float dot(AnimalPoint a, AnimalPoint b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct ItemOrientation {
    const float sx, sy, sz, cx, cy, cz;

    AnimalPoint toTown(AnimalPoint v) const noexcept
    {
        // The stock model camera applies Ry(-pi) Rx Ry Rz. Convert its Y-up
        // output into the same world-axis and height units as native meshes.
        const AnimalPoint roll{cz * v.x - sz * v.y, sz * v.x + cz * v.y, v.z};
        const AnimalPoint yaw{cy * roll.x + sy * roll.z, roll.y, -sy * roll.x + cy * roll.z};
        const AnimalPoint pitch{yaw.x, cx * yaw.y - sx * yaw.z, sx * yaw.y + cx * yaw.z};
        return {pitch.x * 1.5f, -pitch.z * 1.5f, pitch.y * 0.61237234f};
    }
};

using Basis = std::array<AnimalPoint, 3>;
AnimalPoint multiply(const Basis& basis, AnimalPoint v) noexcept
{
    return add(add(times(basis[0], v.x), times(basis[1], v.y)), times(basis[2], v.z));
}

bool transform(const DrawTicket& ticket, AnimalPoint origin, AnimalPoint angle, const std::array<float, 16>& matrix)
{
    const auto finite = [](float value) { return std::isfinite(value); };
    if (!finite(origin.x) || !finite(origin.y) || !finite(origin.z) || !finite(angle.x) || !finite(angle.y) ||
        !finite(angle.z) || !std::all_of(matrix.begin(), matrix.end(), finite) ||
        matrix[3] != 0 || matrix[7] != 0 || matrix[11] != 0 || matrix[15] != 1)
        return false;
    const float x = angle.x * degrees, y = angle.y * degrees, z = angle.z * degrees;
    const ItemOrientation rotation{std::sin(x), std::sin(y), std::sin(z), std::cos(x), std::cos(y), std::cos(z)};
    const Basis basis{rotation.toTown({matrix[0], matrix[1], matrix[2]}),
        rotation.toTown({matrix[4], matrix[5], matrix[6]}), rotation.toTown({matrix[8], matrix[9], matrix[10]})};
    const auto translation = add(origin, rotation.toTown({matrix[12], matrix[13], matrix[14]}));
    const Basis cofactors{cross(basis[1], basis[2]), cross(basis[2], basis[0]), cross(basis[0], basis[1])};
    const float determinant = dot(basis[0], cofactors[0]);
    if (!finite(determinant) || std::abs(determinant) < 1e-20f)
        return false;

    if (frame.used == frame.packets.size())
        frame.packets.emplace_back();
    auto& packet = frame.packets[frame.used];
    const auto& mesh = *ticket.mesh;
    packet.positions.resize(mesh.positions.size());
    packet.normals.resize(mesh.normals.size());
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        const auto position = add(translation, multiply(basis, mesh.positions[i]));
        const auto unscaledNormal = multiply(cofactors, mesh.normals[i]);
        const float length = std::sqrt(dot(unscaledNormal, unscaledNormal));
        if (!finite(position.x) || !finite(position.y) || !finite(position.z) || !finite(length))
            return false;
        packet.positions[i] = position;
        packet.normals[i] = length > 0 ? times(unscaledNormal, std::copysign(1.0f / length, determinant)) : AnimalPoint{};
    }
    packet.triangles.clear();
    if (determinant < 0) {
        packet.triangles = mesh.triangles;
        for (size_t i = 0; i < packet.triangles.size(); i += 3)
            std::swap(packet.triangles[i], packet.triangles[i + 1]);
    }
    packet.mesh = ticket.mesh;
    packet.texture = ticket.texture;
    packet.fullType = ticket.fullType;
    packet.origin = origin;
    ++frame.used;
    return true;
}

jlong JNICALL prepare(JNIEnv* env, jclass, jstring item, jfloatArray initial) noexcept
{
    if (!frame.context || frame.submitted || !catalog)
        return unsupported;
    if (!item || !initial || env->GetArrayLength(initial) != 16)
        return failed;
    try {
        const auto fullType = luaString(env, item);
        const auto* asset = catalog->find(fullType);
        if (!asset)
            return unsupported;
        if (!asset->mesh || !asset->texture)
            return failed;
        const auto texture = textureHandle(*asset->texture, frame.context);
        if (texture.handle == 0)
            return failed;
        if (texture.resident == 0)
            return loading;
        std::array<jfloat, 16> matrix{};
        matrix[0] = matrix[5] = matrix[10] = asset->scale;
        matrix[15] = 1.0f;
        env->SetFloatArrayRegion(initial, 0, 16, matrix.data());
        if (env->ExceptionCheck())
            return failed;
        const jlong id = ticketSequence.fetch_add(1, std::memory_order_relaxed);
        if (id <= 0)
            return failed;
        frame.tickets.push_back({id, asset->mesh, texture.handle, fullType});
        return id;
    } catch (const std::exception& error) {
        log("Item model preparation failed", error.what());
        return failed;
    }
}

jboolean JNICALL draw(JNIEnv* env, jclass, jlong id, jfloat x, jfloat y, jfloat z,
    jfloat angleX, jfloat angleY, jfloat angleZ, jfloatArray values) noexcept
{
    if (!frame.context || frame.submitted || id <= 0 || !values || env->GetArrayLength(values) != 16)
        return JNI_FALSE;
    const auto ticket = std::find_if(frame.tickets.begin(), frame.tickets.end(),
        [id](const auto& candidate) { return candidate.id == id; });
    if (ticket == frame.tickets.end())
        return JNI_FALSE;
    std::array<jfloat, 16> matrix{};
    env->GetFloatArrayRegion(values, 0, 16, matrix.data());
    if (env->ExceptionCheck())
        return JNI_FALSE;
    try {
        const bool queued = transform(*ticket, {x, y, z}, {angleX, angleY, angleZ}, matrix);
        if (queued)
            ticket->id = 0;
        return queued ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& error) {
        log("Item model draw failed", error.what());
        return JNI_FALSE;
    }
}

jboolean JNICALL inFrame(JNIEnv*, jclass) noexcept
{
    return frame.context && !frame.submitted && catalog ? JNI_TRUE : JNI_FALSE;
}

template<typename T>
Slice<T> view(const std::vector<T>& values) noexcept { return {values.data(), static_cast<int64_t>(values.size())}; }
}

AnimationLookup makeAnimationLookup(const Config& config)
{
    return [assets = std::make_shared<AssetCatalog>(config)](std::string_view name) {
        return assets->clipNames(name);
    };
}

bool bindItemModelRendering(JNIEnv* env, const Config& config) noexcept
{
    try {
        auto assets = ef4Layout() ? std::make_unique<AssetCatalog>(config) : nullptr;
        const jclass type = env->FindClass("pzre/bridge/NativeItemModels");
        if (!type)
            return false;
        const JNINativeMethod methods[] = {
            {const_cast<char*>("prepare"), const_cast<char*>("(Ljava/lang/String;[F)J"), reinterpret_cast<void*>(prepare)},
            {const_cast<char*>("draw"), const_cast<char*>("(JFFFFFF[F)Z"), reinterpret_cast<void*>(draw)},
            {const_cast<char*>("inFrame"), const_cast<char*>("()Z"), reinterpret_cast<void*>(inFrame)}
        };
        const auto registered = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods)));
        env->DeleteLocalRef(type);
        if (registered != JNI_OK)
            return false;
        catalog = std::move(assets);
        return true;
    } catch (const std::exception& error) {
        log("Item model binding failed", error.what());
        return false;
    }
}

ItemModelFrameScope::ItemModelFrameScope(void* context) noexcept
{
    if (!context || !ef4Layout() || !catalog || frame.context)
        return;
    ownsFrame = true;
    frame.context = context;
    frame.used = 0;
    frame.submitted = false;
    frame.tickets.clear();
}

ItemModelFrameScope::~ItemModelFrameScope()
{
    if (ownsFrame)
        frame.context = nullptr;
}

void submitItemModels(void* context) noexcept
{
    if (!context || frame.context != context || frame.submitted || frame.used == 0)
        return;
    frame.submitted = true;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Sample = void* (*)(void*, const void*, const void*, float, float, float, void*);
    using Submit = void (*)(const WorldModel*, void*);
    const auto sample = nativeCall<Sample>(sampleLightRva);
    const auto submit = nativeCall<Submit>(addModelRva);
    try {
        for (size_t i = 0; i < frame.used; ++i) {
            const auto& packet = frame.packets[i];
            WorldModel model;
            model.positions = view(packet.positions);
            model.normals = view(packet.normals);
            model.uv = view(packet.mesh->uv);
            model.triangles = view(packet.triangles.empty() ? packet.mesh->triangles : packet.triangles);
            model.texture = packet.texture;
            model.anchor = packet.origin;
            std::array<float, 4> light{};
            sample(light.data(), image + tileLightingRva, image + loadedTownRva,
                packet.origin.x, packet.origin.y, packet.origin.z, context);
            model.lighting[0] = light[0] * 0.4f;
            model.lighting[1] = light[1] * 0.4f;
            model.lighting[2] = light[2] * 0.4f;
            model.lighting[3] = -0.45f;
            model.lighting[4] = -0.55f;
            model.lighting[5] = 0.7f;
            model.lighting[18] = light[0] * 0.375f;
            model.lighting[19] = light[1] * 0.375f;
            model.lighting[20] = light[2] * 0.375f;
            submit(&model, context);
            static thread_local std::set<std::string> reported;
            if (reported.insert(packet.fullType).second)
                log("Item model renderer submitted textured model", packet.fullType.c_str());
        }
    } catch (const std::exception& error) {
        log("Item model submission failed", error.what());
    }
    // Odin's queue stores slices. The packet vectors stay alive until the
    // next town frame, after the held-model pass has consumed this frame.
}
}
