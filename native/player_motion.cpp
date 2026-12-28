#include "player_motion.hpp"
#include "actor_status.hpp"
#include "fork_world.hpp"
#include "native_survivors.hpp"
#include "save_hooks.hpp"
#include "survivor_traversal.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace pzre {
namespace {
constexpr uintptr_t stepPlayerRva = 0x53de60;
constexpr uintptr_t stepVerticalRva = 0x163e20;
constexpr uintptr_t commitMotionRva = 0x1a0420;
constexpr size_t positionOffset = 0x165c;
constexpr size_t velocityOffset = 0x1664;
constexpr size_t nextOffset = 0x166c;
constexpr size_t zOffset = 0x167c;
constexpr size_t deadOffset = 0x2170;
constexpr size_t deferredOffset = 0x24a0 + 0x78c4;
constexpr size_t ignoreMovementOffset = 0xa598;
constexpr size_t vehicleOffset = 0xa648;
constexpr size_t fallOffset = 0xa680;
constexpr size_t inputBytes = 0xc4;
constexpr size_t inputInteract = 0x15;
constexpr size_t inputCurtain = 0x16;
constexpr float nativeUnits = 16.f;
inline float worldSize() noexcept { return static_cast<float>(worldTileLimit()); }

struct Horizontal { float x, y; };

struct Motion {
    uint64_t world = 0;
    bool climbing = false;
    bool deferred = true;
    bool ignoreContext = false;
    bool fallingClimb = false;
    bool hideWeaponModel = false;
    unsigned char baselineIgnore = 0;
    std::optional<float> lastZ;
    Ef4PlayerTransitions transitions;
};

// Lua gameplay and the graphical fixed step run on the same owner thread.
thread_local Motion motion;

const unsigned char* mainImage() noexcept
{
    static const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    return image;
}

template<class T>
T read(const unsigned char* address) noexcept
{
    T value;
    std::memcpy(&value, address, sizeof value);
    return value;
}

template<class T>
void write(unsigned char* address, const T& value) noexcept
{
    std::memcpy(address, &value, sizeof value);
}

Motion& controls(uint64_t world) noexcept
{
    if (motion.world != world) {
        motion = {};
        motion.world = world;
    }
    return motion;
}

bool standAloneLocal(const unsigned char* image, const unsigned char* actor) noexcept
{
    return actor == image + ef4PlayerRva && de755NetworkRole(image) == NetworkRole::Standalone;
}

unsigned char* localActor(uint64_t world, bool writable) noexcept
{
    if (!ef4Layout() || !nativeSurvivorContext(world, writable))
        return nullptr;
    return const_cast<unsigned char*>(mainImage() + ef4PlayerRva);
}

bool livingOnFoot(const unsigned char* actor) noexcept
{
    return actor && actor[deadOffset] == 0 && read<uint32_t>(actor + vehicleOffset) == 0;
}

bool nativeTraversalOwnsMotion(const unsigned char* actor) noexcept
{
    const auto state = actor[ef4PlayerStateOffset];
    return state == 2 || state == 3 || state == 17 || state == 18;
}

bool held(const unsigned char* image, const unsigned char* actor) noexcept
{
    return motion.climbing && standAloneLocal(image, actor) && motion.world == worldSaveState().revision &&
        livingOnFoot(actor) && !nativeTraversalOwnsMotion(actor);
}

Ef4PlayerPose poseOf(const unsigned char* actor) noexcept
{
    const auto position = read<Horizontal>(actor + positionOffset);
    return {position.x / nativeUnits, position.y / nativeUnits, read<float>(actor + zOffset)};
}

void stopAt(unsigned char* actor, Horizontal position) noexcept
{
    write(actor + velocityOffset, Horizontal{});
    write(actor + nextOffset, position);
}

void clearFall(unsigned char* actor) noexcept
{
    // The native supported-climb route clears speed and falling, then sets Fall.on_ground.
    write(actor + fallOffset, 0.f);
    actor[fallOffset + 4] = 0;
    actor[fallOffset + 5] = 1;
}
}

bool ef4PlayerControl(uint64_t world, Ef4PlayerControl control) noexcept
{
    if (!localActor(world, false))
        return control == Ef4PlayerControl::DeferredMovement;
    const auto& state = controls(world);
    switch (control) {
    case Ef4PlayerControl::Climbing: return state.climbing;
    case Ef4PlayerControl::DeferredMovement: return state.deferred;
    case Ef4PlayerControl::IgnoreContext: return state.ignoreContext;
    case Ef4PlayerControl::FallingClimbParameter: return state.fallingClimb;
    case Ef4PlayerControl::HideWeaponModel: return state.hideWeaponModel;
    }
    return false;
}

bool setEf4PlayerControl(uint64_t world, Ef4PlayerControl control, bool value) noexcept
{
    auto* actor = localActor(world, true);
    if (!actor)
        return false;
    auto& state = controls(world);
    switch (control) {
    case Ef4PlayerControl::Climbing:
        if (value && (!livingOnFoot(actor) || nativeTraversalOwnsMotion(actor)))
            return false;
        if (value && !state.climbing) {
            // Native fence exit clears ignore_movement before the mod takes over.
            state.baselineIgnore = actor[ef4PlayerStateOffset] == 1 ? 0 : actor[ignoreMovementOffset];
            clearFall(actor);
        }
        state.climbing = value;
        break;
    case Ef4PlayerControl::DeferredMovement:
        state.deferred = value;
        if (!value)
            write(actor + deferredOffset, Horizontal{});
        break;
    case Ef4PlayerControl::IgnoreContext: state.ignoreContext = value; break;
    case Ef4PlayerControl::FallingClimbParameter: state.fallingClimb = value; break;
    case Ef4PlayerControl::HideWeaponModel: state.hideWeaponModel = value; break;
    }
    return true;
}

bool ef4HidePlayerHandModels(const unsigned char* actor) noexcept
{
    return motion.hideWeaponModel && standAloneLocal(mainImage(), actor) &&
        motion.world == worldSaveState().revision && actor[deadOffset] == 0;
}

std::optional<Ef4PlayerPose> ef4LocalPlayerPose(uint64_t world) noexcept
{
    const auto* actor = localActor(world, false);
    return actor ? std::optional<Ef4PlayerPose>{poseOf(actor)} : std::nullopt;
}

std::optional<Ef4PlayerPose> setEf4PlayerCoordinate(uint64_t world, Ef4PlayerCoordinate axis, double value) noexcept
{
    auto* actor = localActor(world, true);
    if (!livingOnFoot(actor) || !std::isfinite(value))
        return std::nullopt;
    if (axis == Ef4PlayerCoordinate::Z) {
        const auto z = static_cast<float>(std::clamp(value, -32., 31.));
        write(actor + zOffset, z);
        controls(world).lastZ = z;
    } else {
        if (value < 0. || value >= worldSize())
            return std::nullopt;
        const auto at = std::min(static_cast<float>(value), std::nextafter(worldSize(), 0.f)) * nativeUnits;
        const size_t component = axis == Ef4PlayerCoordinate::X ? 0 : sizeof(float);
        write(actor + positionOffset + component, at);
        write(actor + nextOffset + component, at);
        write(actor + velocityOffset + component, 0.f);
    }
    return poseOf(actor);
}

float ef4PlayerLastZ(uint64_t world, float currentZ) noexcept
{
    return localActor(world, false) ? controls(world).lastZ.value_or(currentZ) : currentZ;
}

bool setEf4PlayerLastZ(uint64_t world, float value) noexcept
{
    if (!localActor(world, true) || !std::isfinite(value))
        return false;
    controls(world).lastZ = value;
    return true;
}

void queueEf4PlayerTransition(uint64_t world, uint8_t previous, uint8_t current) noexcept
{
    if (previous == current)
        return;
    auto& batch = controls(world).transitions;
    if (batch.count < batch.entries.size())
        batch.entries[batch.count++] = {previous, current};
    else
        batch.entries.back().current = current;
}

Ef4PlayerTransitions takeEf4PlayerTransitions(uint64_t world) noexcept
{
    auto& batch = controls(world).transitions;
    const auto result = batch;
    batch.count = 0;
    return result;
}

void clearEf4PlayerMotion() noexcept { motion = {}; }

Ef4PlayerSaveControl::Ef4PlayerSaveControl(const unsigned char* image) noexcept
{
    if (!ef4Layout() || !motion.climbing || !image)
        return;
    auto* actor = const_cast<unsigned char*>(image + ef4PlayerRva);
    if (held(image, actor)) {
        // The Lua hold is transient. The synchronous encoder gets the movement baseline.
        ignoreMovement = actor + ignoreMovementOffset;
        previous = *ignoreMovement;
        *ignoreMovement = motion.baselineIgnore;
    }
}

Ef4PlayerSaveControl::~Ef4PlayerSaveControl()
{
    if (ignoreMovement)
        *ignoreMovement = previous;
}

void stepEf4LocalPlayer(unsigned char* actor, const unsigned char* input, uint64_t flags, void* context) noexcept
{
    const auto* image = mainImage();
    using Step = void (*)(unsigned char*, const unsigned char*, uint64_t, void*);
    const auto step = reinterpret_cast<Step>(image + stepPlayerRva);
    if (!standAloneLocal(image, actor)) {
        step(actor, input, flags, context);
        return;
    }
    const auto world = worldSaveState().revision;
    auto& state = controls(world);
    if (!livingOnFoot(actor)) {
        state.climbing = false;
        state.deferred = true;
        state.ignoreContext = false;
        state.fallingClimb = false;
        state.hideWeaponModel = false;
    }
    state.lastZ = read<float>(actor + zOffset);
    const auto previous = actor[ef4PlayerStateOffset];
    if (!state.deferred || held(image, actor))
        write(actor + deferredOffset, Horizontal{});
    if (state.ignoreContext) {
        alignas(8) std::array<unsigned char, inputBytes> filtered;
        std::memcpy(filtered.data(), input, filtered.size());
        filtered[inputInteract] = 0;
        filtered[inputCurtain] = 0;
        step(actor, filtered.data(), flags, context);
    } else {
        step(actor, input, flags, context);
    }
    const auto current = actor[ef4PlayerStateOffset];
    if (previous != current && (previous == 8 || current == 8))
        state.fallingClimb = state.climbing || ef4ActorClimbingRope(actor, context);
    if (previous != current && nativeTraversalOwnsMotion(actor)) {
        state.climbing = false;
        state.hideWeaponModel = false;
    }
    queueEf4PlayerTransition(world, previous, current);
}

void stepEf4PlayerVertical(unsigned char* actor, void* context) noexcept
{
    const auto* image = mainImage();
    if (held(image, actor))
        clearFall(actor);
    else {
        using Step = void (*)(unsigned char*, void*);
        reinterpret_cast<Step>(image + stepVerticalRva)(actor, context);
    }
}

void commitEf4PlayerMotion(unsigned char* actor, void* context) noexcept
{
    const auto* image = mainImage();
    using Commit = void (*)(unsigned char*, void*);
    const auto commit = reinterpret_cast<Commit>(image + commitMotionRva);
    if (!held(image, actor)) {
        commit(actor, context);
        return;
    }
    const auto position = read<Horizontal>(actor + positionOffset);
    const auto z = read<float>(actor + zOffset);
    stopAt(actor, position);
    commit(actor, context);
    // The collision pass can resnap a supported height. An authored pose owns that height during a hold.
    write(actor + positionOffset, position);
    write(actor + zOffset, z);
    stopAt(actor, position);
}
}

extern "C" __declspec(dllexport) void PzreEf4StepLocalPlayer(unsigned char* actor, const unsigned char* input,
    uint64_t flags, void* context) noexcept
{
    pzre::stepEf4LocalPlayer(actor, input, flags, context);
}

extern "C" __declspec(dllexport) void PzreEf4StepPlayerVertical(unsigned char* actor, void* context) noexcept
{
    pzre::stepEf4PlayerVertical(actor, context);
}

extern "C" __declspec(dllexport) void PzreEf4CommitPlayerMotion(unsigned char* actor, void* context) noexcept
{
    pzre::commitEf4PlayerMotion(actor, context);
}
