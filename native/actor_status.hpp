#pragma once

#include "runtime.hpp"
#include <cstddef>
#include <cstdint>

namespace pzre {
inline constexpr uintptr_t ef4PlayerRva = 0xba1910;
inline constexpr size_t ef4PlayerMovingOffset = 0x16a0;
inline constexpr size_t nativePlayerCheats = 0x16a8;
inline constexpr uint16_t nativeGhost = 1u << 1;

inline bool nativePlayerGhost(const unsigned char* actor) noexcept
{
    // ef4 stored a boolean here. The December layouts use a bit field.
    if (fiveAcLayout() || eightELayout())
        return (actor[nativePlayerCheats] & nativeGhost) != 0;
    return ef4Layout() && actor[nativePlayerCheats] != 0;
}
inline constexpr size_t ef4PlayerDeadOffset = 0x2170;
inline constexpr size_t ef4PlayerAsleepOffset = 0xa888;
inline constexpr size_t ef4PlayerStateOffset = 0xa480;
inline constexpr size_t ef4IgnoreMovementOffset = 0xa598;
inline constexpr size_t ef4BlockMovementOffset = 0xa599;
inline constexpr size_t ef4PlayerItemActionCountOffset = 0x15d4;
inline constexpr size_t ef4PlayerTraversalActionOffset = 0xa608;
inline constexpr uintptr_t deb8PlayerRva = 0xbd17b8;
inline constexpr uintptr_t fiveAcPlayerRva = 0xbd14f8;
inline constexpr uintptr_t f95PlayerRva = 0xb9bdd0;
inline constexpr FamilyRva familyPlayerRva{0xbe6188, 0xbe7848, 0xbf3a68, 0xbf9d48, 0xc64250};
inline constexpr size_t deb8PlayerStateOffset = 0xa478;
inline constexpr size_t deb8PlayerAsleepOffset = 0xa880;

enum class ActorStatusFlag : uint32_t {
    Aiming = 1u << 0,
    AimAtFloor = 1u << 1,
    AttackStarted = 1u << 2,
    Attacking = 1u << 3,
    DoShove = 1u << 4,
    ShoveAnimation = 1u << 5,
    RangedWeaponEmpty = 1u << 6,
    Falling = 1u << 7,
    BlockMovement = 1u << 8,
    GettingUp = 1u << 9,
    KnockedDown = 1u << 10,
    IgnoreMovement = 1u << 11,
    Moving = 1u << 12,
    Running = 1u << 13,
    Sprinting = 1u << 14,
    Sneaking = 1u << 15,
    Climbing = 1u << 16,
    OnFloor = 1u << 17,
    TimedActions = 1u << 18,
};

constexpr uint32_t actorStatusBit(ActorStatusFlag flag) noexcept { return static_cast<uint32_t>(flag); }
inline constexpr unsigned char nativeItemActionCapacity = 64;

template<size_t OffsetAdjustment>
inline unsigned char countNativeTimedActions(const unsigned char* actor) noexcept
{
    const auto itemCount = actor[ef4PlayerItemActionCountOffset];
    const auto count = itemCount < nativeItemActionCapacity ? itemCount : nativeItemActionCapacity;
    return static_cast<unsigned char>(count + (actor[ef4PlayerTraversalActionOffset - OffsetAdjustment] != 0));
}

// The deb8 Player layout moves the attack and animation fields used here back by eight bytes.
template<size_t OffsetAdjustment>
inline uint32_t readNativeActorStatus(const unsigned char* actor) noexcept
{
    using Flag = ActorStatusFlag;
    uint32_t flags = 0;
    constexpr struct { size_t offset; Flag flag; } byteFields[] = {
        {0x1689, Flag::Aiming}, {0x2308 - OffsetAdjustment, Flag::AimAtFloor},
        {0x21ca - OffsetAdjustment, Flag::AttackStarted}, {0x21c8 - OffsetAdjustment, Flag::DoShove},
        {0x2488 - OffsetAdjustment, Flag::RangedWeaponEmpty}, {0xa684 - OffsetAdjustment, Flag::Falling},
        {ef4BlockMovementOffset - OffsetAdjustment, Flag::BlockMovement},
        {ef4IgnoreMovementOffset - OffsetAdjustment, Flag::IgnoreMovement},
        {ef4PlayerMovingOffset, Flag::Moving},
        {0x16a1, Flag::Running}, {0x16a2, Flag::Sprinting}, {0x1688, Flag::Sneaking},
    };
    for (const auto& field : byteFields) {
        if (actor[field.offset] != 0)
            flags |= actorStatusBit(field.flag);
    }

    constexpr uint8_t hostileActions = 0x07; // Hostile_Anim.Attack, Shove and Stomp.
    constexpr uint8_t shoveAnimation = 0x02;
    const uint8_t hostile = actor[0x21cf - OffsetAdjustment];
    if ((hostile & hostileActions) || actor[0x22f6 - OffsetAdjustment] || actor[0x21ce - OffsetAdjustment] ||
        (flags & actorStatusBit(Flag::AttackStarted)))
        flags |= actorStatusBit(Flag::Attacking);
    if (hostile & shoveAnimation)
        flags |= actorStatusBit(Flag::ShoveAnimation);
    if (countNativeTimedActions<OffsetAdjustment>(actor) != 0)
        flags |= actorStatusBit(Flag::TimedActions);

    switch (actor[ef4PlayerStateOffset - OffsetAdjustment]) {
    case 1: case 2: case 3: case 17: case 18: // Climb_Fence, Climb_Wall, Climb_Window and rope.
        flags |= actorStatusBit(Flag::Climbing);
        break;
    case 9: case 10: // Fall_Down, On_Ground.
        flags |= actorStatusBit(Flag::OnFloor);
        break;
    case 11: // Get_Up.
        flags |= actorStatusBit(Flag::GettingUp);
        break;
    case 12: // Knocked_Down.
        flags |= actorStatusBit(Flag::KnockedDown) | actorStatusBit(Flag::OnFloor);
        break;
    }
    return flags;
}

inline unsigned char countEf4TimedActions(const unsigned char* actor) noexcept
{
    return countNativeTimedActions<0>(actor);
}

inline uint32_t readEf4ActorStatus(const unsigned char* actor) noexcept
{
    return readNativeActorStatus<0>(actor);
}
}
