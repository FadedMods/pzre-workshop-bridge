#include "survivor_locomotion.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace pzre {
namespace {
// The native zombie draw list blends two indices from a shared frame buffer.
// Reuse its own skinner to sample the player's clips on the same skeleton.
// The additional frames live past the last standard clip. No new clip number
// enters the game's enum, simulation, save format or network protocol.
constexpr FamilyRva buildFrames{0x1bc0a0, 0x28b9b0, 0x2fa4b0, 0x62f750, 0x6fff40};
constexpr FamilyRva prepareTracks{0x1e1a80, 0x2b1390, 0x31fe90, 0x655160, 0x7258b0};
constexpr FamilyRva sampleFrames{0x1c5f50, 0x295860, 0x304360, 0x639630, 0x709ce0};
constexpr FamilyRva actorClips{0x3003cc8, 0x2d225b8, 0x12f5870, 0x2fd5cf0, 0x3056160};
constexpr FamilyRva playerClips{0x2c15698, 0x2933f28, 0xefdbc8, 0x2bddef8, 0x2c599a8};
constexpr size_t lastClip = 154;
constexpr float rate = 30.f;
constexpr size_t firstFrames = 0xe88, frameCounts = 0x10f4, durations = 0x1360;
constexpr size_t jointLimit = 64;
enum Gait { Idle, Walk, Run, GaitCount };

template<typename T>
struct Span {
    const T* data;
    int64_t count;
    bool valid(int64_t limit) const noexcept
    {
        return count > 0 && count <= limit && data &&
            readable(data, static_cast<size_t>(count) * sizeof(T));
    }
};
using Point = std::array<float, 3>;
using Rotation = std::array<float, 4>;
template<typename T> struct Channel { Span<float> times; Span<T> values; };
struct Joint { Channel<Rotation> rotation; Channel<Point> translation, scale; };
struct Clip { float seconds; uint32_t padding; Span<Joint> joints; };
static_assert(sizeof(Joint) == 96 && sizeof(Clip) == 24);

unsigned char* image() noexcept
{
    static auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    return base;
}

template<typename T>
struct Keys {
    std::vector<float> times;
    std::vector<T> values;

    void append(Channel<T> channel, float offset, float length)
    {
        if (!channel.times.count && !channel.values.count)
            return;
        if (channel.times.count != channel.values.count || !channel.times.valid(4096) ||
            !channel.values.valid(4096))
            throw std::runtime_error("Unexpected key channel");
        for (int64_t index = 0; index < channel.times.count; ++index) {
            const float time = channel.times.data[index];
            if (!std::isfinite(time) || time < -0.001f || time > length + 0.001f ||
                (index && time < channel.times.data[index - 1]))
                throw std::runtime_error("Unexpected sample time");
            if (!index && time > 0.f) {
                times.push_back(offset);
                values.push_back(channel.values.data[0]);
            }
            times.push_back(offset + std::clamp(time, 0.f, length));
            values.push_back(channel.values.data[index]);
        }
        if (times.back() < offset + length) {
            times.push_back(offset + length);
            values.push_back(values.back());
        }
    }

    Channel<T> view() const noexcept
    {
        return {{times.data(), static_cast<int64_t>(times.size())},
            {values.data(), static_cast<int64_t>(values.size())}};
    }
};

struct JointKeys {
    Keys<Rotation> rotation;
    Keys<Point> translation, scale;
    void append(const Joint& joint, float start, float length)
    {
        rotation.append(joint.rotation, start, length);
        translation.append(joint.translation, start, length);
        scale.append(joint.scale, start, length);
    }
};

struct FrameRange { uint32_t start, count; };
struct Atlas {
    std::array<FrameRange, GaitCount> ranges{};
    bool ready = false;
};
Atlas atlas;

// Only the synchronous graphics initialization call borrows the joined tracks.
struct Bake {
    Clip original{};
    Clip* slot = nullptr;
    std::vector<JointKeys> storage;
    std::vector<Joint> joined;
    uint32_t total = 0;

    void prepare()
    {
        auto* table = image() + actorClips.current();
        auto* tail = reinterpret_cast<Clip*>(table) + lastClip;
        const auto* players = image() + playerClips.current();
        const auto& clips = *reinterpret_cast<const Span<Clip>*>(players);
        const auto& names = *reinterpret_cast<const Span<Span<char>>*>(players + 16);
        if (!clips.valid(65536) || clips.count != names.count || !names.valid(65536) ||
            !tail->joints.valid(jointLimit) || std::abs(tail->seconds - 0.7f) > 0.0001f)
            throw std::runtime_error("Unsupported character clip layout");
        constexpr std::string_view wanted[] = {"Bob_Idle", "Bob_Walk", "Bob_Run"};
        std::array<const Clip*, GaitCount> source{};
        for (int64_t i = 0; i < names.count; ++i) {
            const auto name = names.data[i];
            if (!name.valid(512)) continue;
            const std::string_view value(name.data, static_cast<size_t>(name.count));
            for (int j = 0; j < GaitCount; ++j)
                if (value == wanted[j]) source[j] = clips.data + i;
        }
        // The last normal animation is 21 frames. Leave one sample between
        // clips so the game never interpolates across the clip boundary.
        total = 22;
        for (int j = 0; j < GaitCount; ++j) {
            const auto* clip = source[j];
            if (!clip || !clip->joints.valid(jointLimit) || clip->joints.count != tail->joints.count ||
                !(clip->seconds >= 0.1f && clip->seconds <= 5.f))
                throw std::runtime_error("Missing compatible idle, walk or run animation");
            const auto count = static_cast<uint32_t>(std::lround(clip->seconds * rate));
            atlas.ranges[j] = {total, count};
            total += count + 1;
        }
        storage.resize(static_cast<size_t>(tail->joints.count));
        for (size_t bone = 0; bone < storage.size(); ++bone) {
            auto& keys = storage[bone];
            keys.append(tail->joints.data[bone], 0, tail->seconds);
            for (int j = 0; j < GaitCount; ++j) {
                const auto* clip = source[j];
                const auto& joint = clip->joints.data[bone];
                const auto& idle = source[Idle]->joints.data[bone];
                keys.append(joint.rotation.times.count ? joint : idle,
                    static_cast<float>(atlas.ranges[j].start) / rate, clip->seconds);
            }
            joined.push_back({keys.rotation.view(), keys.translation.view(), keys.scale.view()});
        }
        original = *tail;
        slot = tail;
        *slot = {static_cast<float>(total) / rate, 0, {joined.data(), original.joints.count}};
    }

    void finish() noexcept
    {
        if (!slot) return;
        *slot = original;
        auto* table = image() + actorClips.current();
        const auto base = reinterpret_cast<uint32_t*>(table + firstFrames)[lastClip];
        auto& count = reinterpret_cast<uint32_t*>(table + frameCounts)[lastClip];
        auto& duration = reinterpret_cast<float*>(table + durations)[lastClip];
        if (count != total || !base) {
            log("Survivor animation buffer unavailable");
            return;
        }
        for (auto& range : atlas.ranges) range.start += base;
        count = 21;
        duration = original.seconds;
        table[0x18b0 + lastClip] = 0; // Window impact is a one-shot.
        atlas.ready = true;
        log("Workshop human locomotion ready", "idle, walk, run");
    }
};
thread_local Bake* building = nullptr;

struct Pair { uint32_t a, b; float mix; };
Pair sample(Gait gait, float cycles) noexcept
{
    const auto range = atlas.ranges[gait];
    const float cursor = (cycles - std::floor(cycles)) * static_cast<float>(range.count);
    const auto index = static_cast<uint32_t>(cursor);
    return {range.start + index % range.count, range.start + (index + 1) % range.count,
        cursor - static_cast<float>(index)};
}

Pair blend(Pair a, Pair b, float weight) noexcept
{
    if (weight <= 0) return a;
    if (weight >= 1) return b;
    return {a.mix < 0.5f ? a.a : a.b, b.mix < 0.5f ? b.a : b.b, weight * weight * (3.f - 2.f * weight)};
}
}

void SurvivorMotion::advance(float x, float y, float seconds) noexcept
{
    if (!(seconds > 0.f && std::isfinite(seconds))) return;
    const float dt = std::min(seconds, 0.25f);
    const float distance = sampled ? std::hypot(x - lastX, y - lastY) : 0.f;
    lastX = x;
    lastY = y;
    sampled = true;
    idleTime = std::fmod(idleTime + dt, 60.f);
    if (distance > std::max(0.65f, 6.f * dt)) {
        speed = walkWeight = runWeight = 0.f;
        return;
    }
    speed += (distance / dt - speed) * std::min(1.f, dt * 16.f);
    walkWeight = std::clamp(walkWeight + (speed > 0.08f ? 1.f : -1.f) * dt * 10.f, 0.f, 1.f);
    runWeight = std::clamp(runWeight + (speed > 2.45f ? 1.f : -1.f) * dt * 8.f, 0.f, 1.f);
    // Horizontal travel of Translation_Data in the Build 42 player loops.
    const float stride = 0.945f + (2.094f - 0.945f) * runWeight;
    phase = std::fmod(phase + distance / stride, 1.f);
}

extern "C" __declspec(dllexport) void PzreBuildActorFrames(void* context) noexcept
{
    Bake bake;
    atlas = {};
    building = &bake;
    reinterpret_cast<void (*)(void*)>(image() + buildFrames.current())(context);
    building = nullptr;
    bake.finish();
}

extern "C" __declspec(dllexport) uint8_t PzrePrepareActorTracks(void* context) noexcept
{
    const auto status = reinterpret_cast<uint8_t (*)(void*)>(image() + prepareTracks.current())(context);
    if (building) {
        try { building->prepare(); }
        catch (const std::exception& e) { log("Could not prepare survivor motion", e.what()); }
    }
    return status;
}

extern "C" __declspec(dllexport) float PzreSampleActorFrames(void* table, void* pose, uint8_t clip, float time,
    float seconds, uint32_t frame, uint32_t* first, uint32_t* second, void* context) noexcept
{
    if (atlas.ready) {
        if (const auto* actor = survivorMotionForPose(pose)) {
            const auto idle = sample(Idle, actor->idleTime * rate / static_cast<float>(atlas.ranges[Idle].count));
            const auto moving = blend(sample(Walk, actor->phase), sample(Run, actor->phase), actor->runWeight);
            const auto pair = blend(idle, moving, actor->walkWeight);
            *first = pair.a;
            *second = pair.b;
            return pair.mix;
        }
    }
    using Original = float (*)(void*, void*, uint8_t, float, float, uint32_t, uint32_t*, uint32_t*, void*);
    return reinterpret_cast<Original>(image() + sampleFrames.current())(table, pose, clip, time,
        seconds, frame, first, second, context);
}
}
