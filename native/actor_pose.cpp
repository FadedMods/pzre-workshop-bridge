#include "actor_pose.hpp"
#include "actor_status.hpp"
#include "runtime.hpp"
#include "save_hooks.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace pzre {
namespace {
constexpr uintptr_t poseEvaluatorRva = 0x3d9930;
constexpr uintptr_t rigRva = 0xbff3d0;
constexpr uintptr_t posePaletteRva = 0xbff470;
constexpr size_t animatorOffset = 0x2498;
constexpr size_t animatorAngleOffset = 0x7884;
constexpr size_t positionOffset = 0x165c;
constexpr size_t elevationOffset = 0x167c;
constexpr size_t jointLimit = 64;
constexpr size_t boneNameLimit = 128;
constexpr float horizontalScale = 1.f / 16.f;
constexpr float affineTolerance = 0.001f;

template<typename T>
struct Slice {
    T* data;
    int64_t size;
};

struct alignas(16) NativeBone {
    Slice<const char> name;
    int64_t parent;
    unsigned char beforeInverseBind[0x28];
    ActorPoseMatrix inverseBind;
    unsigned char tail[0x10];
};
static_assert(sizeof(NativeBone) == 0x90 && offsetof(NativeBone, parent) == 0x10 &&
    offsetof(NativeBone, inverseBind) == 0x40);
static_assert(sizeof(ActorPoseMatrix) == 0x40 && alignof(ActorPoseMatrix) == 16);

struct BackendRegistration {
    ActorPoseBackend evaluate;
    ActorPoseCommit commit;
};

std::atomic<BackendRegistration> activeBackend{BackendRegistration{nullptr, nullptr}};
thread_local uint64_t poseEvaluation = 0;
thread_local bool inBackend = false;

template<typename T>
T load(const unsigned char* address) noexcept
{
    T value;
    std::memcpy(&value, address, sizeof value);
    return value;
}

bool finiteMatrix(const ActorPoseMatrix& matrix) noexcept
{
    return std::all_of(matrix.columns.begin(), matrix.columns.end(), [](float value) {
        return std::isfinite(value);
    });
}

bool affine(const ActorPoseMatrix& matrix) noexcept
{
    const auto& c = matrix.columns;
    return finiteMatrix(matrix) && std::abs(c[3]) <= affineTolerance && std::abs(c[7]) <= affineTolerance &&
        std::abs(c[11]) <= affineTolerance && std::abs(c[15] - 1.f) <= affineTolerance;
}

void applyLocalPose(const unsigned char* image, const unsigned char* player, const unsigned char* animator,
    BackendRegistration backend, uint64_t evaluation) noexcept
{
    const auto rig = load<Slice<const NativeBone>>(image + rigRva);
    const auto palette = load<Slice<ActorPoseMatrix>>(image + posePaletteRva);
    if (rig.size <= 0 || rig.size > static_cast<int64_t>(jointLimit) || palette.size != rig.size ||
        reinterpret_cast<uintptr_t>(palette.data) % alignof(ActorPoseMatrix))
        return;
    const auto count = static_cast<size_t>(rig.size);
    const auto paletteBytes = count * sizeof(ActorPoseMatrix);
    if (!readable(rig.data, count * sizeof(NativeBone)) || !readable(palette.data, paletteBytes, true))
        return;

    std::array<ActorPoseBone, jointLimit> bones{};
    std::array<std::array<char, boneNameLimit>, jointLimit> names{};
    for (size_t index = 0; index < count; ++index) {
        NativeBone bone;
        std::memcpy(&bone, rig.data + index, sizeof bone);
        if (bone.name.size <= 0 || bone.name.size > static_cast<int64_t>(boneNameLimit) ||
            !readable(bone.name.data, static_cast<size_t>(bone.name.size)) ||
            bone.parent >= static_cast<int64_t>(index) || !finiteMatrix(bone.inverseBind))
            return;
        const auto length = static_cast<size_t>(bone.name.size);
        std::memcpy(names[index].data(), bone.name.data, length);
        bones[index] = {{names[index].data(), length}, bone.parent < 0 ? -1 : static_cast<int>(bone.parent),
            bone.inverseBind.columns};
    }

    std::array<ActorPoseMatrix, jointLimit> original{};
    std::memcpy(original.data(), palette.data, paletteBytes);
    if (!std::all_of(original.data(), original.data() + count, finiteMatrix))
        return;
    auto output = original;
    const std::array<float, 3> origin{load<float>(player + positionOffset) * horizontalScale,
        load<float>(player + positionOffset + sizeof(float)) * horizontalScale, load<float>(player + elevationOffset)};
    const auto facing = load<float>(animator + animatorAngleOffset);
    if (!std::isfinite(origin[0]) || !std::isfinite(origin[1]) || !std::isfinite(origin[2]) || !std::isfinite(facing))
        return;

    const auto revision = worldSaveState().revision;
    const ActorPoseFrame frame{revision, load<uint16_t>(player), origin, facing, player[ef4PlayerDeadOffset] != 0,
        count, bones.data(), original.data()};
    inBackend = true;
    const bool submitted = backend.evaluate(frame, output.data());
    inBackend = false;
    const auto registered = activeBackend.load(std::memory_order_acquire);
    if (!submitted || evaluation != poseEvaluation || registered.evaluate != backend.evaluate ||
        registered.commit != backend.commit ||
        revision != worldSaveState().revision || !std::all_of(output.data(), output.data() + count, affine))
        return;

    // The evaluator's scratch is shared by other native actor and preview renders.
    const auto current = load<Slice<ActorPoseMatrix>>(image + posePaletteRva);
    if (current.data != palette.data || current.size != palette.size || !readable(current.data, paletteBytes, true) ||
        std::memcmp(current.data, original.data(), paletteBytes) != 0)
        return;
    std::memcpy(current.data, output.data(), paletteBytes);
    if (backend.commit) {
        auto committed = frame;
        committed.joints = output.data();
        inBackend = true;
        backend.commit(committed);
        inBackend = false;
    }
}
}

void setActorPoseBackend(ActorPoseBackend backend, ActorPoseCommit commit) noexcept
{
    activeBackend.store({backend, commit}, std::memory_order_release);
}
}

extern "C" __declspec(dllexport) void PzreEvaluateLocalActorPose(unsigned char* animator, void* context) noexcept
{
    if (!pzre::fiveAcLayout())
        return;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using Evaluate = void (*)(unsigned char*, void*);
    const auto evaluation = ++pzre::poseEvaluation;
    reinterpret_cast<Evaluate>(image + pzre::poseEvaluatorRva)(animator, context);

    const auto backend = pzre::activeBackend.load(std::memory_order_acquire);
    const auto* player = image + pzre::fiveAcPlayerRva;
    if (backend.evaluate && !pzre::inBackend && animator == player + pzre::animatorOffset)
        pzre::applyLocalPose(image, player, animator, backend, evaluation);
}
