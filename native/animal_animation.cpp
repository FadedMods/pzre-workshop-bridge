#include "animal_animation.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <tuple>

namespace pzre {
namespace {
using namespace DirectX;
constexpr std::string_view whiteSpace = " \t\r\n";

std::string_view trim(std::string_view value)
{
    const auto first = value.find_first_not_of(whiteSpace);
    return first == std::string_view::npos ? std::string_view{} :
        value.substr(first, value.find_last_not_of(whiteSpace) - first + 1);
}

struct Block {
    std::string_view name;
    std::string_view text;
};

bool nextBlock(std::string_view& input, std::string_view keyword, Block& block)
{
    size_t start = 0;
    while (start < input.size()) {
        const auto end = input.find('\n', start);
        const auto line = input.substr(start, end == std::string_view::npos ? end : end - start);
        const auto first = line.find_first_not_of(whiteSpace);
        if (first != std::string_view::npos && line.substr(first, keyword.size()) == keyword) {
            const auto rest = line.substr(first + keyword.size());
            if (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' || rest.front() == '{')) {
                const auto brace = rest.find('{');
                if (brace != std::string_view::npos) {
                    const size_t body = start + first + keyword.size() + brace + 1;
                    size_t depth = 1;
                    bool quoted = false;
                    for (size_t cursor = body; cursor < input.size(); ++cursor) {
                        const auto ch = input[cursor];
                        if (ch == '"') quoted = !quoted;
                        else if (!quoted && ch == '{') ++depth;
                        else if (!quoted && ch == '}' && --depth == 0) {
                            block = {trim(rest.substr(0, brace)), input.substr(body, cursor - body)};
                            input.remove_prefix(cursor + 1);
                            return true;
                        }
                    }
                    return false;
                }
            }
        }
        if (end == std::string_view::npos)
            break;
        start = end + 1;
    }
    return false;
}

class Numbers {
public:
    explicit Numbers(std::string_view text) : input(text) {}

    template<typename T>
    bool read(T& value)
    {
        const auto first = input.find_first_not_of(" ,;\r\n\t");
        if (first == std::string_view::npos)
            return false;
        input.remove_prefix(first + static_cast<size_t>(input[first] == '+'));
        const auto result = std::from_chars(input.data(), input.data() + input.size(), value);
        if (result.ec != std::errc{})
            return false;
        input.remove_prefix(static_cast<size_t>(result.ptr - input.data()));
        return true;
    }

    bool readFloats(float* values, size_t count)
    {
        for (size_t index = 0; index < count; ++index) {
            if (!read(values[index]) || !std::isfinite(values[index]))
                return false;
        }
        return true;
    }

private:
    std::string_view input;
};

using JointIndex = std::unordered_map<std::string_view, size_t>;

bool readJoints(std::string_view input, int parent, std::vector<AnimalRig::Joint>& joints, unsigned depth = 0)
{
    if (depth > 64)
        return false;
    Block joint;
    while (nextBlock(input, "Frame", joint)) {
        if (joints.size() >= 512 || joint.name.empty())
            return false;
        auto contents = joint.text;
        Block local;
        AnimalRig::Joint result;
        result.name = joint.name;
        result.parent = parent;
        XMStoreFloat4x4(&result.local, XMMatrixIdentity());
        XMStoreFloat4x4(&result.inverseBind, XMMatrixIdentity());
        if (nextBlock(contents, "FrameTransformMatrix", local)) {
            std::array<float, 16> matrix;
            if (!Numbers(local.text).readFloats(matrix.data(), matrix.size()))
                return false;
            result.local = XMFLOAT4X4(matrix.data());
        }
        const auto index = static_cast<int>(joints.size());
        joints.push_back(std::move(result));
        if (!readJoints(contents, index, joints, depth + 1))
            return false;
    }
    return true;
}

JointIndex indexJoints(const AnimalRig& rig)
{
    JointIndex result;
    for (size_t index = 0; index < rig.joints.size(); ++index)
        result.emplace(rig.joints[index].name, index);
    return result;
}

bool readWeights(AnimalRig& rig, const JointIndex& names, std::string_view text)
{
    Block weights;
    while (nextBlock(text, "SkinWeights", weights)) {
        const auto first = weights.text.find('"');
        const auto last = first == std::string_view::npos ? first : weights.text.find('"', first + 1);
        if (last == std::string_view::npos)
            return false;
        const auto joint = names.find(weights.text.substr(first + 1, last - first - 1));
        if (joint == names.end())
            continue;
        Numbers numbers(weights.text.substr(last + 1));
        uint32_t count = 0;
        if (!numbers.read(count) || count > rig.weights.size())
            return false;
        std::vector<uint32_t> points(count);
        for (auto& index : points) {
            if (!numbers.read(index) || index >= rig.weights.size())
                return false;
        }
        for (const auto index : points) {
            float weight = 0;
            if (!numbers.read(weight) || !std::isfinite(weight) || weight < 0 || weight > 1.001f)
                return false;
            if (weight > 0)
                rig.weights[index].push_back({joint->second, weight});
        }
        std::array<float, 16> matrix;
        if (!numbers.readFloats(matrix.data(), matrix.size()))
            return false;
        rig.joints[joint->second].inverseBind = XMFLOAT4X4(matrix.data());
    }
    return true;
}

struct Key {
    float tick = 0;
    std::array<float, 16> value{};
};

struct Track {
    std::vector<Key> rotation, scale, translation, matrix;
};

struct Clip {
    std::string name;
    std::vector<Track> tracks;
    float ticksPerSecond = 4800;
    float duration = 0;
    std::optional<size_t> deferredJoint;
    XMFLOAT4X4 firstDeferred{};
};

bool readKeys(Track& track, std::string_view text, float& duration)
{
    Numbers numbers(text);
    uint32_t type = 0, count = 0;
    if (!numbers.read(type) || !numbers.read(count) || count < 1 || count > 18000)
        return false;
    auto* keys = &track.matrix;
    unsigned components = 16;
    switch (type) {
        case 0: keys = &track.rotation; components = 4; break;
        case 1: keys = &track.scale; components = 3; break;
        case 2: keys = &track.translation; components = 3; break;
        case 3:
        case 4: break;
        default: return false;
    }
    keys->resize(count);
    float previousTick = 0;
    for (auto& key : *keys) {
        uint32_t size = 0;
        if (!numbers.read(key.tick) || !std::isfinite(key.tick) || key.tick < previousTick ||
            !numbers.read(size) || size != components || !numbers.readFloats(key.value.data(), components))
            return false;
        previousTick = key.tick;
    }
    duration = std::max(duration, previousTick);
    return true;
}

bool readClip(Clip& clip, const AnimalRig& rig, std::string_view text, std::string_view deferred)
{
    Block block;
    auto rateSource = text;
    if (nextBlock(rateSource, "AnimTicksPerSecond", block) &&
        (!Numbers(block.text).read(clip.ticksPerSecond) || !std::isfinite(clip.ticksPerSecond) ||
            clip.ticksPerSecond < 1 || clip.ticksPerSecond > 50000))
        return false;
    if (!nextBlock(text, "AnimationSet", block))
        return false;
    text = block.text;
    const auto names = indexJoints(rig);
    if (const auto found = names.find(deferred); found != names.end())
        clip.deferredJoint = found->second;
    clip.tracks.resize(rig.joints.size());
    size_t channels = 0;
    while (nextBlock(text, "Animation", block)) {
        auto body = trim(block.text);
        const auto end = body.find('}');
        if (end == std::string_view::npos || body.front() != '{')
            continue;
        const auto joint = names.find(trim(body.substr(1, end - 1)));
        if (joint == names.end())
            continue;
        body.remove_prefix(end + 1);
        auto& track = clip.tracks[joint->second];
        while (nextBlock(body, "AnimationKey", block)) {
            if (!readKeys(track, block.text, clip.duration))
                return false;
            ++channels;
        }
    }
    return channels > 0;
}

struct KeySample {
    const Key* before;
    const Key* after;
    float fraction;
};

KeySample sampleKeys(const std::vector<Key>& keys, float tick)
{
    const auto later = std::upper_bound(keys.begin(), keys.end(), tick,
        [](float value, const Key& key) { return value < key.tick; });
    if (later == keys.begin()) return {&keys.front(), &keys.front(), 0};
    if (later == keys.end()) return {&keys.back(), &keys.back(), 0};
    const auto& earlier = *std::prev(later);
    return {&earlier, &*later, (tick - earlier.tick) / (later->tick - earlier.tick)};
}

XMVECTOR sampleVector(const std::vector<Key>& keys, float tick)
{
    const auto sample = sampleKeys(keys, tick);
    const auto& a = sample.before->value;
    const auto& b = sample.after->value;
    return XMVectorLerp(XMVectorSet(a[0], a[1], a[2], 0), XMVectorSet(b[0], b[1], b[2], 0), sample.fraction);
}

XMMATRIX sampleLocal(const XMFLOAT4X4& bind, const Track& track, float tick)
{
    if (!track.matrix.empty()) {
        const auto sample = sampleKeys(track.matrix, tick);
        const XMFLOAT4X4 first(sample.before->value.data());
        const XMFLOAT4X4 last(sample.after->value.data());
        const auto a = XMLoadFloat4x4(&first);
        const auto b = XMLoadFloat4x4(&last);
        return XMMATRIX(XMVectorLerp(a.r[0], b.r[0], sample.fraction), XMVectorLerp(a.r[1], b.r[1], sample.fraction),
            XMVectorLerp(a.r[2], b.r[2], sample.fraction), XMVectorLerp(a.r[3], b.r[3], sample.fraction));
    }
    if (track.scale.empty() && track.rotation.empty() && track.translation.empty())
        return XMLoadFloat4x4(&bind);
    XMVECTOR scale = XMVectorReplicate(1);
    XMVECTOR rotation = XMQuaternionIdentity();
    XMVECTOR position = XMVectorZero();
    if (track.scale.empty() || track.rotation.empty() || track.translation.empty())
        XMMatrixDecompose(&scale, &rotation, &position, XMLoadFloat4x4(&bind));
    if (!track.scale.empty())
        scale = sampleVector(track.scale, tick);
    if (!track.translation.empty())
        position = sampleVector(track.translation, tick);
    if (!track.rotation.empty()) {
        const auto sample = sampleKeys(track.rotation, tick);
        const auto& a = sample.before->value;
        const auto& b = sample.after->value;
        rotation = XMQuaternionSlerp(XMQuaternionNormalize(XMVectorSet(-a[1], -a[2], -a[3], a[0])),
            XMQuaternionNormalize(XMVectorSet(-b[1], -b[2], -b[3], b[0])), sample.fraction);
    }
    auto result = XMMatrixMultiply(XMMatrixScalingFromVector(scale), XMMatrixRotationQuaternion(rotation));
    result.r[3] = XMVectorSetW(position, 1);
    return result;
}

void sampleSkeleton(const AnimalRig& rig, const Clip& clip, float tick, bool stripTravel, AnimalPalette& skeleton)
{
    skeleton.resize(rig.joints.size());
    for (size_t index = 0; index < rig.joints.size(); ++index) {
        const auto& joint = rig.joints[index];
        auto transform = sampleLocal(joint.local, clip.tracks[index], tick);
        if (joint.parent >= 0)
            transform = XMMatrixMultiply(transform, XMLoadFloat4x4(&skeleton[static_cast<size_t>(joint.parent)]));
        if (stripTravel && index == clip.deferredJoint) {
            transform.r[3] = XMVectorSetX(transform.r[3], clip.firstDeferred._41);
            transform.r[3] = XMVectorSetZ(transform.r[3], clip.firstDeferred._43);
        }
        XMStoreFloat4x4(&skeleton[index], transform);
    }
}

std::string_view xmlValue(std::string_view xml, std::string_view tag)
{
    const auto open = xml.find("<" + std::string(tag) + ">");
    if (open == std::string_view::npos)
        return {};
    const auto begin = open + tag.size() + 2;
    const auto end = xml.find('<', begin);
    return end == std::string_view::npos ? std::string_view{} : trim(xml.substr(begin, end - begin));
}

std::string readState(const std::string& animset, AnimalPose pose)
{
    if (animset.empty() || animset.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return {};
    const auto path = fs::path(L"AnimSets") / fs::u8path(animset);
    std::array<const wchar_t*, 3> names{};
    switch (pose) {
        case AnimalPose::Idle: names = {L"idle/default.xml", L"idle/idle1.xml", L"pathfind/pathfindWait.xml"}; break;
        case AnimalPose::Walk: names = {L"walk/defaultWalk.xml", L"walk/default.xml", L"pathfind/defaultPathfind.xml"}; break;
        case AnimalPose::Run: names = {L"walk/run.xml", L"pathfind/runPathfind.xml", nullptr}; break;
        case AnimalPose::Dead: names = {L"deadbody/deadbody.xml", L"deadbody/default.xml", L"onground/onground.xml"}; break;
    }
    for (const auto name : names) {
        if (name) {
            if (const auto file = animalMediaFile(path / name))
                return readAnimalAsset(*file);
        }
    }
    return {};
}

std::string lowerAscii(std::string value)
{
    for (auto& ch : value) {
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch + ('a' - 'A'));
    }
    return value;
}

std::optional<fs::path> animationFile(const std::string& model, const std::string& clip)
{
    static const auto stock = [] {
        std::map<std::string, fs::path> files;
        const auto media = stockMediaRoot();
        if (media.empty())
            return files;
        std::error_code error;
        fs::recursive_directory_iterator cursor(media / L"anims_X", fs::directory_options::skip_permission_denied, error);
        for (; !error && cursor != fs::recursive_directory_iterator(); cursor.increment(error)) {
            const auto& file = cursor->path();
            if (file.extension() == L".x" && cursor->is_regular_file(error))
                files.try_emplace(lowerAscii(file.stem().u8string()), file);
        }
        return files;
    }();
    if (clip.empty() || clip.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return std::nullopt;
    const auto separator = model.find('.');
    if (separator != std::string::npos) {
        if (const auto file = animalMediaFile(fs::path(L"anims_X") / fs::u8path(model.substr(0, separator)) /
            fs::u8path(clip + ".x")))
            return file;
    }
    const auto found = stock.find(lowerAscii(clip));
    return found == stock.end() ? std::nullopt : std::optional<fs::path>(found->second);
}

const Clip& getClip(const AnimalVisual& animal, const AnimalRig& rig)
{
    static std::map<std::tuple<std::string, std::string, AnimalPose>, Clip> clips;
    const auto entry = clips.try_emplace(std::make_tuple(animal.model, animal.animset, animal.pose));
    auto& clip = entry.first->second;
    if (!entry.second)
        return clip;
    const auto xml = readState(animal.animset, animal.pose);
    const auto name = std::string(xmlValue(xml, "m_AnimName"));
    auto deferred = xmlValue(xml, "m_DeferredBoneName");
    if (deferred.empty())
        deferred = "Bip01";
    if (const auto file = animationFile(animal.model, name)) {
        if (readClip(clip, rig, readAnimalAsset(*file), deferred)) {
            clip.name = name;
            if (clip.deferredJoint) {
                AnimalPalette first;
                sampleSkeleton(rig, clip, 0, false, first);
                clip.firstDeferred = first[*clip.deferredJoint];
            }
            log("Animal renderer loaded animation", name.c_str());
            return clip;
        }
    }
    clip = {};
    return clip;
}
}

std::optional<fs::path> animalMediaFile(const fs::path& relative)
{
    if (const auto mod = findMediaFile(relative.generic_wstring()))
        return fs::path(*mod);
    const auto stock = stockMediaRoot();
    std::error_code error;
    if (!stock.empty() && fs::is_regular_file(stock / relative, error))
        return stock / relative;
    return std::nullopt;
}

std::string readAnimalAsset(const fs::path& path)
{
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error || size > 8 * 1024 * 1024)
        return {};
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void readAnimalRig(AnimalRig& rig, std::string_view text, size_t vertices, const std::vector<uint32_t>& sourceIndices)
{
    if (!readJoints(text, -1, rig.joints) || rig.joints.empty()) {
        rig = {};
        return;
    }
    rig.weights.resize(vertices);
    if (!readWeights(rig, indexJoints(rig), text) ||
        std::none_of(rig.weights.begin(), rig.weights.end(), [](const auto& weights) { return !weights.empty(); })) {
        rig = {};
        return;
    }
    if (!sourceIndices.empty()) {
        const auto original = std::move(rig.weights);
        rig.weights.clear();
        rig.weights.reserve(sourceIndices.size());
        for (const auto index : sourceIndices)
            rig.weights.push_back(original[index]);
    }
}

void sampleAnimalPose(const AnimalVisual& animal, const AnimalRig& rig, AnimalPalette& palette)
{
    palette.clear();
    if (rig.joints.empty())
        return;
    const auto& clip = getClip(animal, rig);
    if (clip.name.empty())
        return;
    const bool moving = animal.pose == AnimalPose::Walk || animal.pose == AnimalPose::Run;
    const float tick = animal.pose == AnimalPose::Dead ? clip.duration : clip.duration > 0 ?
        std::fmod(animal.animationSeconds * clip.ticksPerSecond, clip.duration) : 0;
    sampleSkeleton(rig, clip, tick, moving, palette);
    for (size_t index = 0; index < palette.size(); ++index)
        XMStoreFloat4x4(&palette[index], XMMatrixMultiply(XMLoadFloat4x4(&rig.joints[index].inverseBind),
            XMLoadFloat4x4(&palette[index])));
}

void skinAnimalVertex(const AnimalRig& rig, const AnimalPalette& palette, size_t vertex,
    AnimalPoint& position, AnimalPoint& normal)
{
    if (palette.empty() || rig.weights[vertex].empty())
        return;
    const auto rest = XMVectorSet(position.x, position.y, position.z, 1);
    const auto direction = XMVectorSet(normal.x, normal.y, normal.z, 0);
    auto point = XMVectorZero();
    auto facing = XMVectorZero();
    float total = 0;
    for (const auto& influence : rig.weights[vertex]) {
        const auto matrix = XMLoadFloat4x4(&palette[influence.joint]);
        const auto weight = XMVectorReplicate(influence.weight);
        point = XMVectorMultiplyAdd(XMVector3TransformCoord(rest, matrix), weight, point);
        facing = XMVectorMultiplyAdd(XMVector3TransformNormal(direction, matrix), weight, facing);
        total += influence.weight;
    }
    point = XMVectorScale(point, 1.f / total);
    facing = XMVector3Normalize(facing);
    position = {XMVectorGetX(point), XMVectorGetY(point), XMVectorGetZ(point)};
    normal = {XMVectorGetX(facing), XMVectorGetY(facing), XMVectorGetZ(facing)};
}
}
