#include "survivor_traversal.hpp"
#include "actor_status.hpp"
#include "native_survivors.hpp"
#include "player_motion.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>

namespace pzre {
namespace {
constexpr uintptr_t findCollisionRva = 0x73f2e0;
constexpr uintptr_t fenceEdgeRva = 0x15a3c0;
constexpr uintptr_t canClimbWindowRva = 0x1598e0;
constexpr uintptr_t canClimbEdgeRva = 0x159600;
constexpr uintptr_t barricadedRva = 0x281540;
constexpr uintptr_t windowVariantMaskRva = 0x250710;
constexpr uintptr_t windowPrimaryVariantRva = 0x251f80;
constexpr uintptr_t windowBrokenVariantRva = 0x253190;
constexpr uintptr_t windowLockedRva = 0x159030;
constexpr uintptr_t windowPermanentLockRva = 0x1591c0;
constexpr uintptr_t queueActionRva = 0x15e810;
constexpr uintptr_t surfaceLevelRva = 0x1a0720;
constexpr uintptr_t townCollisionContextRva = 0x1bb740;
constexpr uintptr_t townCollisionTileRva = 0x1bb9b0;
constexpr uintptr_t doorOpenRva = 0x253f80;
constexpr uintptr_t doorLockedRva = 0x261580;
constexpr uintptr_t doorCannotUseKeyRva = 0x2af560;
constexpr uintptr_t doorCanUnlockRva = 0x264be0;
constexpr uintptr_t doorToggleRva = 0x15b7e0;
constexpr uintptr_t playerStateExitRva = 0x160770;
constexpr uintptr_t playerStateEnterRva = 0x15fac0;
constexpr uintptr_t animatorBooleanRva = 0x0fdd80;
constexpr uintptr_t cancelItemActionsRva = 0x5aaf20;
constexpr size_t positionOffset = 0x165c;
constexpr size_t actorFacingOffset = 0x1674;
constexpr size_t floorOffset = 0x167c;
constexpr size_t deadOffset = 0x2170;
constexpr size_t playerState = ef4PlayerStateOffset;
constexpr size_t actionOffset = ef4PlayerTraversalActionOffset;
constexpr size_t vehicleOffset = 0xa648;
constexpr size_t movingOffset = 0x16a0;
constexpr size_t runningOffset = 0x16a1;
constexpr size_t sprintingOffset = 0x16a2;
constexpr size_t ignoreMovementOffset = 0xa598;
constexpr size_t crouchingOffset = 0x1688;
constexpr size_t climbOffset = 0xa5a0;
constexpr size_t fallSpeedOffset = 0xa680;
constexpr size_t fallingOffset = fallSpeedOffset + 4;

// ef4deb575 Window_Ref and Timed_Action from the Odin type table.
struct WindowRef {
    int64_t x;
    int64_t y;
    int64_t z;
    uint8_t north;
    uint8_t valid;
};
static_assert(sizeof(WindowRef) == 0x20);

struct TimedAction {
    uint8_t kind;
    uint8_t direction;
    WindowRef window;
    uint8_t started;
    float elapsed;
    float duration;
};
static_assert(sizeof(TimedAction) == 0x38 && offsetof(TimedAction, window) == 8 &&
    offsetof(TimedAction, elapsed) == 0x2c);

struct Collision {
    unsigned char data[12];
    int32_t room;
    uint32_t flags;
};
static_assert(sizeof(Collision) == 0x14);

enum WindowFlag : jint { Present = 1, Open = 2, Smashed = 4, Locked = 8, PermanentLock = 16, Barricaded = 32 };

template<class Function>
Function native(uintptr_t rva) noexcept
{
    return reinterpret_cast<Function>(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) + rva);
}

unsigned char* character(jlong world, jlong id, bool writable = false) noexcept
{
    if (!ef4Layout())
        return nullptr;
    if (id != 0)
        return nativeSurvivorBody(static_cast<uint64_t>(world), id, writable);
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world), writable);
    auto* image = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    return context && image ? image + ef4PlayerRva : nullptr;
}

template<class T>
T read(const unsigned char* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof(value));
    return value;
}

bool inMap(int x, int y, int z) noexcept
{
    return x >= 0 && x < worldTileLimit() && y >= 0 && y < worldTileLimit() && z >= -32 && z < 32;
}

std::optional<uint8_t> direction(int dx, int dy) noexcept
{
    // The native Cardinal values at 0x8e7648 match the stock compass order.
    constexpr int8_t offsets[][2] = {{0,-1}, {-1,-1}, {-1,0}, {-1,1}, {0,1}, {1,1}, {1,0}, {1,-1}};
    for (size_t i = 0; i < std::size(offsets); ++i) {
        if (offsets[i][0] == dx && offsets[i][1] == dy && (i % 2) == 0)
            return static_cast<uint8_t>(i);
    }
    return std::nullopt;
}

bool isWindow(const WindowRef& window, void* context) noexcept
{
    if (!ef4Layout())
        return false;
    Collision tile{};
    using Find = uint8_t (*)(int64_t, int64_t, int64_t, Collision*, void*);
    return native<Find>(findCollisionRva)(window.x, window.y, window.z, &tile, context) != 0 &&
        (tile.flags & (window.north ? 0x400u : 0x800u)) != 0;
}

jint flags(const WindowRef& window, void* context) noexcept
{
    if (!isWindow(window, context))
        return 0;
    using Mask = uint8_t (*)(uint8_t, void*);
    using Variant = uint8_t (*)(int64_t, int64_t, int64_t, void*);
    using Blocked = uint8_t (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    using Lock = uint8_t (*)(const WindowRef*, void*);
    const auto variants = native<Mask>(windowVariantMaskRva)(7, context);
    const auto open = native<Variant>(windowPrimaryVariantRva)(window.x, window.y, window.z, context);
    const auto smashed = native<Variant>(windowBrokenVariantRva)(window.x, window.y, window.z, context);
    const bool barricade = native<Blocked>(barricadedRva)(window.x, window.y, window.z, window.north, context) != 0;
    return Present | ((open & variants) ? Open : 0) | ((smashed & variants) ? Smashed : 0) |
        (native<Lock>(windowLockedRva)(&window, context) ? Locked : 0) |
        (native<Lock>(windowPermanentLockRva)(&window, context) ? PermanentLock : 0) |
        (barricade ? Barricaded : 0);
}

std::array<int, 3> tileUnder(const unsigned char* actor, void* context) noexcept
{
    const float rawX = read<float>(actor + positionOffset);
    const float rawY = read<float>(actor + positionOffset + 4);
    const float rawZ = read<float>(actor + floorOffset);
    if (!(rawX >= 0 && rawX < 1048576.f && rawY >= 0 && rawY < 1048576.f && rawZ >= -32.f && rawZ < 32.f))
        return {-1, -1, 0};
    using Level = int64_t (*)(float, float, float, void*);
    const auto floor = native<Level>(surfaceLevelRva)(rawX, rawY, rawZ, context);
    return {static_cast<int>(rawX / 16.f), static_cast<int>(rawY / 16.f), static_cast<int>(floor)};
}

bool canStart(const unsigned char* actor) noexcept
{
    return actor && read<uint8_t>(actor + deadOffset) == 0 &&
        read<uint8_t>(actor + playerState) == 0 && read<uint8_t>(actor + actionOffset) == 0 &&
        read<uint32_t>(actor + vehicleOffset) == 0;
}

bool adjacent(const unsigned char* actor, const WindowRef& edge, void* context) noexcept
{
    const auto [x, y, z] = tileUnder(actor, context);
    return z == edge.z && ((x == edge.x && y == edge.y) ||
        (x == edge.x - (edge.north ? 0 : 1) && y == edge.y - (edge.north ? 1 : 0)));
}

bool canClimbPane(const unsigned char* actor, const WindowRef& window, void* context) noexcept
{
    using CanClimb = bool (*)(const unsigned char*, const WindowRef*, void*);
    return adjacent(actor, window, context) && isWindow(window, context) &&
        native<CanClimb>(canClimbWindowRva)(actor, &window, context);
}

jint doorFlags(const WindowRef& edge, void* context) noexcept
{
    if (!ef4Layout())
        return 0;
    const uint8_t kind = edge.north ? 1 : 2;
    alignas(8) Collision tile{};
    using GetContext = void* (*)(void*);
    using CollisionAt = void* (*)(Collision*, void*, int64_t, int64_t, int64_t, void*);
    native<CollisionAt>(townCollisionTileRva)(&tile, native<GetContext>(townCollisionContextRva)(context),
        edge.x, edge.y, edge.z, context);
    if (!(tile.data[9] & (1u << (kind - 1))))
        return 0;
    using DoorOpen = uint8_t (*)(const Collision*, int64_t, int64_t, int64_t, uint8_t, void*);
    using DoorLocked = uint8_t (*)(int32_t, int32_t, int32_t, uint8_t, void*);
    using Blocked = uint8_t (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    const bool open = native<DoorOpen>(doorOpenRva)(&tile, edge.x, edge.y, edge.z, kind, context) != 0;
    const bool locked = native<DoorLocked>(doorLockedRva)(static_cast<int32_t>(edge.x),
        static_cast<int32_t>(edge.y), static_cast<int32_t>(edge.z), kind, context) != 0;
    const bool blocked = native<Blocked>(barricadedRva)(edge.x, edge.y, edge.z, edge.north, context) != 0;
    return Present | (open ? Open : 0) | (locked ? Locked : 0) | (blocked ? Barricaded : 0);
}

void queue(unsigned char* actor, const TimedAction& action, void* context) noexcept
{
    using Start = void (*)(unsigned char*, const TimedAction*, void*);
    native<Start>(queueActionRva)(actor, &action, context);
}

jint JNICALL state(JNIEnv*, jclass, jlong world, jlong id) noexcept
{
    const auto* actor = character(world, id);
    if (!actor)
        return 0;
    const auto current = read<uint8_t>(actor + playerState);
    return current != 0 ? current : read<uint8_t>(actor + actionOffset);
}

jint JNICALL windowStatus(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jboolean north) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world));
    return context && inMap(x, y, z) ? flags({x, y, z, north, 1}, context) : 0;
}

jboolean JNICALL canClimb(JNIEnv*, jclass, jlong world, jlong id, jint x, jint y, jint z, jboolean north) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world));
    auto* actor = character(world, id);
    if (!context || !actor || !inMap(x, y, z))
        return JNI_FALSE;
    const WindowRef window{x, y, z, north, 1};
    return canClimbPane(actor, window, context) ? JNI_TRUE : JNI_FALSE;
}

bool canClimbFrame(const unsigned char* actor, const WindowRef& edge, void* context) noexcept
{
    if (isWindow(edge, context) || !adjacent(actor, edge, context))
        return false;
    using Blocked = uint8_t (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    if (native<Blocked>(barricadedRva)(edge.x, edge.y, edge.z, edge.north, context))
        return false;
    const int64_t owner[2]{edge.x, edge.y};
    const int64_t other[2]{edge.x - (edge.north ? 0 : 1), edge.y - (edge.north ? 1 : 0)};
    using CanClimb = uint8_t (*)(const unsigned char*, const int64_t*, const int64_t*, int64_t, uint8_t, void*);
    return native<CanClimb>(canClimbEdgeRva)(actor, owner, other, edge.z, edge.north, context) != 0;
}

jboolean JNICALL frameClimbable(JNIEnv*, jclass, jlong world, jlong id, jint x, jint y, jint z,
    jboolean north) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world));
    const auto* actor = character(world, id);
    return context && actor && inMap(x, y, z) && canClimbFrame(actor, {x, y, z, north, 1}, context)
        ? JNI_TRUE : JNI_FALSE;
}

enum class WindowAction { Pane, Frame, OpenClose, FrameOrPane };

bool startWindow(unsigned char* actor, void* context, const WindowRef& window, WindowAction operation) noexcept
{
    if (!context || !canStart(actor) || !adjacent(actor, window, context))
        return false;
    if (operation == WindowAction::OpenClose) {
        const auto status = flags(window, context);
        if (!(status & Present) || (status & (Smashed | PermanentLock | Barricaded)))
            return false;
    } else {
        const bool frame = operation == WindowAction::Frame ||
            (operation == WindowAction::FrameOrPane && !isWindow(window, context));
        if (frame ? !canClimbFrame(actor, window, context) : !canClimbPane(actor, window, context))
            return false;
    }
    TimedAction action{};
    action.kind = operation == WindowAction::OpenClose ? 4 : 3;
    action.window = window;
    queue(actor, action, context);
    return true;
}

jboolean JNICALL queueFrame(JNIEnv*, jclass, jlong world, jlong id, jint x, jint y, jint z, jboolean north) noexcept
{
    return inMap(x, y, z) && startWindow(character(world, id, true), nativeSurvivorContext(world, true),
        {x, y, z, north, 1}, WindowAction::Frame) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL hoppable(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jint dx, jint dy) noexcept
{
    return ef4HoppableBetween(nativeSurvivorContext(static_cast<uint64_t>(world)), x, y, z, dx, dy)
        ? JNI_TRUE : JNI_FALSE;
}

bool startFence(unsigned char* actor, void* context, int dx, int dy) noexcept
{
    const auto dir = direction(dx, dy);
    if (!context || !dir || !canStart(actor))
        return false;
    const auto [x, y, z] = tileUnder(actor, context);
    if (!ef4HoppableBetween(context, x, y, z, dx, dy))
        return false;
    TimedAction action{};
    action.kind = 1;
    action.direction = *dir;
    queue(actor, action, context);
    return true;
}

jboolean JNICALL queueFence(JNIEnv*, jclass, jlong world, jlong id, jint dx, jint dy) noexcept
{
    return startFence(character(world, id, true), nativeSurvivorContext(world, true), dx, dy) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL queueWindow(JNIEnv*, jclass, jlong world, jlong id, jint x, jint y, jint z,
    jboolean north, jboolean openClose) noexcept
{
    return inMap(x, y, z) && startWindow(character(world, id, true), nativeSurvivorContext(world, true),
        {x, y, z, north, 1}, openClose ? WindowAction::OpenClose : WindowAction::Pane) ? JNI_TRUE : JNI_FALSE;
}

void JNICALL clearPending(JNIEnv*, jclass, jlong world, jlong id, jint kind) noexcept
{
    auto* actor = character(world, id, true);
    const auto pending = actor ? read<uint8_t>(actor + actionOffset) : 0;
    if (pending != 0 && (kind == 0 || pending == kind))
        std::memset(actor + actionOffset, 0, sizeof(TimedAction));
}

jint JNICALL doorStatus(JNIEnv*, jclass, jlong world, jint x, jint y, jint z, jboolean north) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world));
    return context && inMap(x, y, z) ? doorFlags({x, y, z, north, 1}, context) : 0;
}

jboolean JNICALL couldOpenDoor(JNIEnv*, jclass, jlong world, jlong id, jint x, jint y, jint z, jboolean north) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world));
    const auto* actor = character(world, id);
    if (!context || !actor || !inMap(x, y, z))
        return JNI_FALSE;
    const WindowRef edge{x, y, z, north, 1};
    const auto status = doorFlags(edge, context);
    if (!(status & Present) || (status & Barricaded) || !adjacent(actor, edge, context))
        return JNI_FALSE;
    if (!(status & Locked))
        return JNI_TRUE;
    using KeyBlocked = uint8_t (*)(const unsigned char*, int64_t, int64_t, int64_t, uint8_t, void*);
    const uint8_t kind = north ? 1 : 2;
    if (native<KeyBlocked>(doorCannotUseKeyRva)(actor, x, y, z, kind, context))
        return JNI_FALSE;
    using CanUnlock = uint8_t (*)(const unsigned char*, int64_t, int64_t, int64_t, uint8_t, void*);
    return native<CanUnlock>(doorCanUnlockRva)(actor, x, y, z, kind, context) ? JNI_TRUE : JNI_FALSE;
}

jboolean JNICALL toggleDoor(JNIEnv*, jclass, jlong world, jlong id, jint x, jint y, jint z, jboolean north) noexcept
{
    auto* context = nativeSurvivorContext(static_cast<uint64_t>(world), true);
    auto* actor = character(world, id, true);
    if (!context || !canStart(actor) || !inMap(x, y, z))
        return JNI_FALSE;
    const WindowRef edge{x, y, z, north, 1};
    const auto before = doorFlags(edge, context);
    if (!(before & Present) || !adjacent(actor, edge, context))
        return JNI_FALSE;
    const WindowRef door{x, y, z, static_cast<uint8_t>(north ? 1 : 2), 1};
    using Toggle = void (*)(unsigned char*, const WindowRef*, uint8_t, void*);
    native<Toggle>(doorToggleRva)(actor, &door, 0, context);
    return ((before ^ doorFlags(edge, context)) & Open) ? JNI_TRUE : JNI_FALSE;
}

constexpr size_t movementOffsets[]{runningOffset, sprintingOffset, ignoreMovementOffset, movingOffset, crouchingOffset};

jboolean JNICALL movementFlag(JNIEnv*, jclass, jlong world, jlong id, jint kind) noexcept
{
    const auto* actor = character(world, id);
    return actor && kind >= 0 && static_cast<size_t>(kind) < std::size(movementOffsets) &&
        actor[movementOffsets[kind]] != 0 ? JNI_TRUE : JNI_FALSE;
}

jint JNICALL actorStatus(JNIEnv*, jclass, jlong world, jlong id) noexcept
{
    const auto* actor = character(world, id);
    return actor ? static_cast<jint>(readEf4ActorStatus(actor)) : 0;
}

void JNICALL setMovementFlag(JNIEnv*, jclass, jlong world, jlong id, jint kind, jboolean value) noexcept
{
    auto* actor = character(world, id, true);
    if (actor && kind >= 0 && static_cast<size_t>(kind) < std::size(movementOffsets))
        actor[movementOffsets[kind]] = value == JNI_TRUE ? 1 : 0;
}
}

Ef4WindowState readEf4WindowState(void* context, int x, int y, int z, bool north) noexcept
{
    if (!ef4Layout())
        return {};
    const auto value = context && inMap(x, y, z) ? flags({x, y, z, static_cast<uint8_t>(north), 1}, context) : 0;
    return {(value & Present) != 0, (value & Open) != 0, (value & Smashed) != 0, (value & Barricaded) != 0};
}

bool ef4LocalPlayerCanClimbWindow(const unsigned char* image, void* context, int x, int y, int z, bool north,
    bool frame) noexcept
{
    if (!ef4Layout() || !image || !context || !inMap(x, y, z))
        return false;
    const auto* player = image + ef4PlayerRva;
    const WindowRef edge{x, y, z, static_cast<uint8_t>(north), 1};
    return frame && !isWindow(edge, context) ? canClimbFrame(player, edge, context) : canClimbPane(player, edge, context);
}

bool ef4HoppableBetween(void* context, int x, int y, int z, int dx, int dy) noexcept
{
    if (!ef4Layout())
        return false;
    const auto dir = direction(dx, dy);
    if (!context || !dir || !inMap(x, y, z) || !inMap(x + dx, y + dy, z))
        return false;
    using FenceEdge = bool (*)(int64_t, int64_t, int64_t, uint8_t, void*);
    return native<FenceEdge>(fenceEdgeRva)(x, y, z, *dir, context);
}

bool ef4HasDoor(void* context, int x, int y, int z, bool north) noexcept
{
    if (!ef4Layout())
        return false;
    return context && inMap(x, y, z) && (doorFlags({x, y, z, static_cast<uint8_t>(north), 1}, context) & Present) != 0;
}

bool queueEf4PlayerFence(uint64_t world, int dx, int dy) noexcept
{
    return startFence(character(static_cast<jlong>(world), 0, true), nativeSurvivorContext(world, true), dx, dy);
}

bool queueEf4PlayerWindow(uint64_t world, int x, int y, int z, bool north, bool frame) noexcept
{
    return inMap(x, y, z) && startWindow(character(static_cast<jlong>(world), 0, true),
        nativeSurvivorContext(world, true), {x, y, z, static_cast<uint8_t>(north), 1},
        frame ? WindowAction::FrameOrPane : WindowAction::Pane);
}

std::optional<Ef4FenceCrossing> activeEf4PlayerFence(uint64_t world) noexcept
{
    const auto* actor = character(static_cast<jlong>(world), 0);
    if (!actor || actor[playerState] != 1)
        return std::nullopt;
    return read<Ef4FenceCrossing>(actor + climbOffset);
}

std::optional<uint32_t> finishEf4PlayerFence(uint64_t world) noexcept
{
    auto* actor = character(static_cast<jlong>(world), 0, true);
    auto* context = nativeSurvivorContext(world, true);
    constexpr uint8_t climbFence = 1;
    if (!actor || !context || actor[playerState] != climbFence)
        return std::nullopt;
    // Keep the Animator action separate. The caller can still see it and signal completion.
    using Exit = void (*)(unsigned char*, uint8_t, void*);
    using Enter = void (*)(unsigned char*, void*);
    native<Exit>(playerStateExitRva)(actor, climbFence, context);
    actor[playerState] = 0;
    native<Enter>(playerStateEnterRva)(actor, context);
    queueEf4PlayerTransition(world, climbFence, actor[playerState]);
    return readEf4ActorStatus(actor);
}

std::optional<Ef4ActorFacing> ef4PlayerFacing(uint64_t world) noexcept
{
    const auto* actor = character(static_cast<jlong>(world), 0);
    return actor ? std::optional<Ef4ActorFacing>{read<Ef4ActorFacing>(actor + actorFacingOffset)} : std::nullopt;
}

bool ef4PlayerClimbingRope(uint64_t world) noexcept
{
    return ef4ActorClimbingRope(character(static_cast<jlong>(world), 0), nativeSurvivorContext(world));
}

bool ef4ActorClimbingRope(const unsigned char* actor, void* context) noexcept
{
    if (!ef4Layout() || !actor || !context || (actor[playerState] != 17 && actor[playerState] != 18))
        return false;
    // The vertical step uses Anim_Var.Climb_Rope to decide whether the rope still supports the player.
    using Read = bool (*)(const unsigned char*, uint8_t, void*);
    return native<Read>(animatorBooleanRva)(actor + 0x24a0, 124, context);
}

std::optional<uint32_t> cancelEf4PlayerActions(uint64_t world) noexcept
{
    auto* actor = character(static_cast<jlong>(world), 0, true);
    auto* context = nativeSurvivorContext(world, true);
    if (!actor || !context)
        return std::nullopt;
    constexpr char message[] = "cancelled by Lua";
    struct Reason { const char* text; int64_t length; };
    const Reason reason{message, sizeof(message) - 1};
    using Cancel = void (*)(unsigned char*, const Reason*, void*);
    native<Cancel>(cancelItemActionsRva)(actor, &reason, context);
    if (actor[actionOffset] != 0)
        std::memset(actor + actionOffset, 0, sizeof(TimedAction));
    return readEf4ActorStatus(actor);
}

std::optional<uint32_t> setEf4PlayerMovement(uint64_t world, Ef4PlayerMovement control, bool value) noexcept
{
    auto* actor = character(static_cast<jlong>(world), 0, true);
    if (!actor)
        return std::nullopt;
    switch (control) {
    case Ef4PlayerMovement::Run: actor[runningOffset] = value; break;
    case Ef4PlayerMovement::Sprint: actor[sprintingOffset] = value; break;
    case Ef4PlayerMovement::IgnoreInput: actor[ignoreMovementOffset] = value; break;
    case Ef4PlayerMovement::Fall: actor[fallingOffset] = value; break;
    }
    return readEf4ActorStatus(actor);
}

std::optional<float> ef4PlayerFallSpeed(uint64_t world) noexcept
{
    const auto* actor = character(static_cast<jlong>(world), 0);
    return actor ? std::optional<float>{read<float>(actor + fallSpeedOffset)} : std::nullopt;
}

bool setEf4PlayerFallSpeed(uint64_t world, float speed) noexcept
{
    auto* actor = character(static_cast<jlong>(world), 0, true);
    if (!actor || !std::isfinite(speed))
        return false;
    std::memcpy(actor + fallSpeedOffset, &speed, sizeof(speed));
    return true;
}

bool bindSurvivorTraversal(JNIEnv* env) noexcept
{
    const auto type = env->FindClass("pzre/bridge/NativeTraversal");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("state"), const_cast<char*>("(JJ)I"), reinterpret_cast<void*>(state)},
        {const_cast<char*>("windowStatus"), const_cast<char*>("(JIIIZ)I"), reinterpret_cast<void*>(windowStatus)},
        {const_cast<char*>("canClimb"), const_cast<char*>("(JJIIIZ)Z"), reinterpret_cast<void*>(canClimb)},
        {const_cast<char*>("frameClimbable"), const_cast<char*>("(JJIIIZ)Z"), reinterpret_cast<void*>(frameClimbable)},
        {const_cast<char*>("queueFrame"), const_cast<char*>("(JJIIIZ)Z"), reinterpret_cast<void*>(queueFrame)},
        {const_cast<char*>("hoppable"), const_cast<char*>("(JIIIII)Z"), reinterpret_cast<void*>(hoppable)},
        {const_cast<char*>("queueFence"), const_cast<char*>("(JJII)Z"), reinterpret_cast<void*>(queueFence)},
        {const_cast<char*>("queueWindow"), const_cast<char*>("(JJIIIZZ)Z"), reinterpret_cast<void*>(queueWindow)},
        {const_cast<char*>("clearPending"), const_cast<char*>("(JJI)V"), reinterpret_cast<void*>(clearPending)},
        {const_cast<char*>("doorStatus"), const_cast<char*>("(JIIIZ)I"), reinterpret_cast<void*>(doorStatus)},
        {const_cast<char*>("couldOpenDoor"), const_cast<char*>("(JJIIIZ)Z"), reinterpret_cast<void*>(couldOpenDoor)},
        {const_cast<char*>("toggleDoor"), const_cast<char*>("(JJIIIZ)Z"), reinterpret_cast<void*>(toggleDoor)},
        {const_cast<char*>("actorStatus"), const_cast<char*>("(JJ)I"), reinterpret_cast<void*>(actorStatus)},
        {const_cast<char*>("movementFlag"), const_cast<char*>("(JJI)Z"), reinterpret_cast<void*>(movementFlag)},
        {const_cast<char*>("setMovementFlag"), const_cast<char*>("(JJIZ)V"), reinterpret_cast<void*>(setMovementFlag)},
    };
    const bool bound = env->RegisterNatives(type, methods, static_cast<jint>(std::size(methods))) == JNI_OK;
    env->DeleteLocalRef(type);
    return bound;
}
}
