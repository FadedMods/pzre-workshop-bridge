#include "ragdoll_bridge.hpp"
#include "actor_pose.hpp"
#include "actor_status.hpp"
#include "java_thread.hpp"
#include "runtime.hpp"
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>

namespace pzre {
namespace {
using namespace DirectX;

constexpr size_t jointLimit = 64;
constexpr float stepSeconds = 1.f / 120.f;
constexpr float humanHeightMetres = 1.7f;

struct Link {
    size_t from, to;
    float length, stiffness;
};

struct Body {
    uint64_t world;
    uint16_t actor;
    size_t count;
    std::array<float, 3> origin;
    float height;
    std::array<XMVECTOR, jointLimit> joints, previous;
    std::array<ActorPoseMatrix, jointLimit> initial;
    std::array<float, jointLimit> contactHeight;
    std::array<int, jointLimit> direction;
    std::array<Link, jointLimit * 2> links;
    size_t linkCount = 0;
    float accumulator = 0.f;
    float quiet = 0.f;
    bool sleeping = false;
};

struct Methods {
    JavaVM* vm = nullptr;
    jclass type = nullptr;
    jmethodID eligible = nullptr;
    jmethodID committed = nullptr;
    jmethodID release = nullptr;
};

Methods methods;
thread_local const unsigned char* actorImage = nullptr;
thread_local float frameSeconds = 0.f;
thread_local bool steppedFrame = false;
thread_local std::optional<Body> body;

XMVECTOR position(const ActorPoseMatrix& matrix) noexcept
{
    const auto& c = matrix.columns;
    return XMVectorSet(c[12], c[13], c[14], 0.f);
}

float length(FXMVECTOR value) noexcept
{
    return XMVectorGetX(XMVector3Length(value));
}

float bindHeight(const ActorPoseBone& bone) noexcept
{
    XMFLOAT4X4 values;
    static_assert(sizeof values == sizeof bone.inverseBind);
    std::memcpy(&values, bone.inverseBind.data(), sizeof values);
    return XMVectorGetY(XMMatrixInverse(nullptr, XMLoadFloat4x4(&values)).r[3]);
}

void addLink(Body& state, size_t from, size_t to, float stiffness) noexcept
{
    const auto separation = length(XMVectorSubtract(state.joints[to], state.joints[from]));
    if (std::isfinite(separation) && separation > state.height * 0.001f)
        state.links[state.linkCount++] = {from, to, separation, stiffness};
}

std::optional<Body> start(const ActorPoseFrame& frame) noexcept
{
    if (frame.jointCount == 0 || frame.jointCount > jointLimit)
        return {};
    std::optional<float> foot, head;
    for (size_t index = 0; index < frame.jointCount; ++index) {
        const auto& bone = frame.bones[index];
        if (bone.name == "Bip01_L_Foot" || bone.name == "Bip01_R_Foot" ||
            bone.name == "Bip01_L_Toe0" || bone.name == "Bip01_R_Toe0") {
            const auto y = bindHeight(bone);
            if (std::isfinite(y)) foot = foot ? std::min(*foot, y) : y;
        } else if (bone.name == "Bip01_Head") {
            const auto y = bindHeight(bone);
            if (std::isfinite(y)) head = y;
        }
    }
    if (!foot || !head || !(*head - *foot > 0.01f && *head - *foot < 1000.f))
        return {};

    const auto height = *head - *foot;
    Body state{};
    state.world = frame.worldRevision;
    state.actor = frame.actorId;
    state.count = frame.jointCount;
    state.origin = frame.origin;
    state.height = height;
    state.direction.fill(-1);
    for (size_t index = 0; index < state.count; ++index) {
        state.joints[index] = position(frame.joints[index]);
        state.previous[index] = state.joints[index];
        state.initial[index] = frame.joints[index];
        const auto& bone = frame.bones[index];
        const float clearance = bone.name == "Bip01_Head" ? 0.05f : 0.015f;
        state.contactHeight[index] = height * clearance;
        if (bone.name == "Bip01_L_Foot" || bone.name == "Bip01_R_Foot")
            state.contactHeight[index] = std::clamp(bindHeight(bone), 0.f, height * 0.12f);
    }
    for (size_t index = 0; index < state.count; ++index) {
        const int parent = frame.bones[index].parent;
        if (parent < 0) continue;
        const auto parentIndex = static_cast<size_t>(parent);
        if (state.direction[parentIndex] < 0)
            state.direction[parentIndex] = static_cast<int>(index);
        addLink(state, parentIndex, index, 1.f);
        const int grandparent = frame.bones[parentIndex].parent;
        if (grandparent >= 0)
            addLink(state, static_cast<size_t>(grandparent), index, 0.25f);
    }
    return state.linkCount ? std::optional<Body>(state) : std::nullopt;
}

void step(Body& state) noexcept
{
    const float downward = 9.81f * (state.height / humanHeightMetres) * stepSeconds * stepSeconds;
    const XMVECTOR gravity = XMVectorSet(0.f, -downward, 0.f, 0.f);
    for (size_t index = 0; index < state.count; ++index) {
        const auto current = state.joints[index];
        const bool atGround = XMVectorGetY(current) <= state.contactHeight[index] + state.height * 0.015f;
        const float damping = atGround ? 0.62f : 0.985f;
        const auto displacement = XMVectorScale(XMVectorSubtract(current, state.previous[index]), damping);
        state.joints[index] = XMVectorAdd(XMVectorAdd(current, displacement), gravity);
        state.previous[index] = current;
    }
    for (int iteration = 0; iteration < 7; ++iteration) {
        for (size_t index = 0; index < state.linkCount; ++index) {
            const auto& link = state.links[index];
            const auto separation = XMVectorSubtract(state.joints[link.to], state.joints[link.from]);
            const auto distance = length(separation);
            if (distance <= state.height * 0.00001f) continue;
            const auto correction = XMVectorScale(separation, 0.5f * link.stiffness * (1.f - link.length / distance));
            state.joints[link.from] = XMVectorAdd(state.joints[link.from], correction);
            state.joints[link.to] = XMVectorSubtract(state.joints[link.to], correction);
        }
        for (size_t index = 0; index < state.count; ++index)
            state.joints[index] = XMVectorSetY(state.joints[index],
                std::max(state.contactHeight[index], XMVectorGetY(state.joints[index])));
    }
    float movement = 0.f;
    for (size_t index = 0; index < state.count; ++index)
        movement = std::max(movement, length(XMVectorSubtract(state.joints[index], state.previous[index])));
    state.quiet = movement <= state.height * 0.00015f ? state.quiet + stepSeconds : 0.f;
    state.sleeping = state.quiet >= 0.25f;
}

XMVECTOR rotationBetween(FXMVECTOR initial, FXMVECTOR moved) noexcept
{
    if (length(initial) < 1e-6f || length(moved) < 1e-6f)
        return XMQuaternionIdentity();
    const auto a = XMVector3Normalize(initial);
    const auto b = XMVector3Normalize(moved);
    const float dot = XMVectorGetX(XMVector3Dot(a, b));
    if (dot < -0.9999f)
        return XMQuaternionRotationNormal(XMVector3Normalize(XMVector3Orthogonal(a)), XM_PI);
    return XMQuaternionNormalize(XMVectorSetW(XMVector3Cross(a, b), 1.f + dot));
}

void write(const ActorPoseFrame& frame, const Body& state, ActorPoseMatrix* output) noexcept
{
    std::array<XMVECTOR, jointLimit> rotations{};
    for (size_t index = 0; index < state.count; ++index) {
        const int other = state.direction[index];
        const int parent = frame.bones[index].parent;
        auto rotation = parent < 0 ? XMQuaternionIdentity() : rotations[static_cast<size_t>(parent)];
        if (other >= 0) {
            const auto end = static_cast<size_t>(other);
            rotation = rotationBetween(XMVectorSubtract(position(state.initial[end]), position(state.initial[index])),
                XMVectorSubtract(state.joints[end], state.joints[index]));
        }
        rotations[index] = rotation;
        output[index] = state.initial[index];
        auto& out = output[index].columns;
        for (size_t column = 0; column < 12; column += 4) {
            XMFLOAT3 rotated;
            XMStoreFloat3(&rotated, XMVector3Rotate(XMVectorSet(out[column], out[column + 1], out[column + 2], 0.f), rotation));
            out[column] = rotated.x;
            out[column + 1] = rotated.y;
            out[column + 2] = rotated.z;
        }
        XMFLOAT3 translation;
        XMStoreFloat3(&translation, state.joints[index]);
        out[12] = translation.x;
        out[13] = translation.y;
        out[14] = translation.z;
    }
}

void release(JNIEnv* env) noexcept
{
    if (!body) return;
    if (env) {
        env->CallStaticVoidMethod(methods.type, methods.release, static_cast<jlong>(body->world));
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    body.reset();
}

bool evaluate(const ActorPoseFrame& frame, ActorPoseMatrix* output) noexcept
{
    if (!actorImage) return false;
    auto* env = javaEnvironment(methods.vm);
    const auto status = readNativeActorStatus<8>(actorImage + fiveAcPlayerRva);
    constexpr auto knockedDown = actorStatusBit(ActorStatusFlag::KnockedDown) | actorStatusBit(ActorStatusFlag::OnFloor);
    if (!env || (status & knockedDown) == 0 || networkRole() != NetworkRole::Standalone) {
        release(env);
        return false;
    }
    if (body && (body->world != frame.worldRevision || body->actor != frame.actorId || body->count != frame.jointCount ||
        std::abs(body->origin[2] - frame.origin[2]) > 0.125f ||
        std::hypot(body->origin[0] - frame.origin[0], body->origin[1] - frame.origin[1]) > 0.45f))
        release(env);

    const auto allowed = env->CallStaticBooleanMethod(methods.type, methods.eligible, static_cast<jlong>(frame.worldRevision));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        release(env);
        return false;
    }
    if (allowed != JNI_TRUE) {
        release(env);
        return false;
    }
    if (!body) body = start(frame);
    if (!body) return false;
    if (!steppedFrame && !body->sleeping) {
        body->accumulator += frameSeconds;
        while (body->accumulator >= stepSeconds && !body->sleeping) {
            step(*body);
            body->accumulator -= stepSeconds;
        }
    }
    write(frame, *body, output);
    return true;
}

void committed(const ActorPoseFrame& frame) noexcept
{
    if (steppedFrame || !body || body->world != frame.worldRevision) return;
    steppedFrame = true;
    if (auto* env = javaEnvironment(methods.vm)) {
        env->CallStaticVoidMethod(methods.type, methods.committed, static_cast<jlong>(frame.worldRevision),
            static_cast<jboolean>(body->sleeping), frameSeconds);
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
}
}

ActorRagdollFrame::ActorRagdollFrame(const unsigned char* image, float seconds) noexcept
    : previousImage(actorImage), previousSeconds(frameSeconds), previousStepped(steppedFrame)
{
    actorImage = fiveAcLayout() ? image : nullptr;
    frameSeconds = std::isfinite(seconds) ? std::clamp(seconds, 0.f, 0.05f) : 0.f;
    steppedFrame = false;
}

ActorRagdollFrame::~ActorRagdollFrame()
{
    actorImage = previousImage;
    frameSeconds = previousSeconds;
    steppedFrame = previousStepped;
}

bool bindActorRagdolls(JavaVM* vm, JNIEnv* env) noexcept
{
    if (!fiveAcLayout()) return true;
    const auto local = env->FindClass("pzre/bridge/NativeActorRagdolls");
    if (!local) return false;
    Methods bound;
    bound.vm = vm;
    bound.eligible = env->GetStaticMethodID(local, "eligible", "(J)Z");
    bound.committed = env->GetStaticMethodID(local, "committed", "(JZF)V");
    bound.release = env->GetStaticMethodID(local, "release", "(J)V");
    const auto enable = env->GetStaticMethodID(local, "enable", "()V");
    if (bound.eligible && bound.committed && bound.release && enable)
        bound.type = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
    if (!bound.type) return false;
    env->CallStaticVoidMethod(bound.type, enable);
    if (env->ExceptionCheck()) {
        env->DeleteGlobalRef(bound.type);
        return false;
    }
    methods = bound;
    setActorPoseBackend(evaluate, committed);
    return true;
}
}
