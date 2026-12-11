#pragma once

#include <cstdint>
#include <jni.h>
#include <optional>

namespace pzre {
struct Ef4WindowState { bool present; bool open; bool smashed; bool barricaded; };
Ef4WindowState readEf4WindowState(void* context, int x, int y, int z, bool north) noexcept;
bool ef4LocalPlayerCanClimbWindow(const unsigned char* image, void* context, int x, int y, int z, bool north,
    bool frame) noexcept;
bool ef4HoppableBetween(void* context, int x, int y, int z, int dx, int dy) noexcept;
bool ef4HasDoor(void* context, int x, int y, int z, bool north) noexcept;
bool queueEf4PlayerFence(uint64_t world, int dx, int dy) noexcept;
bool queueEf4PlayerWindow(uint64_t world, int x, int y, int z, bool north, bool frame) noexcept;

struct Ef4FenceCrossing { int64_t startX, startY, endX, endY, z; };
std::optional<Ef4FenceCrossing> activeEf4PlayerFence(uint64_t world) noexcept;
std::optional<uint32_t> finishEf4PlayerFence(uint64_t world) noexcept;

struct Ef4ActorFacing { float x, y; };
std::optional<Ef4ActorFacing> ef4PlayerFacing(uint64_t world) noexcept;
bool ef4PlayerClimbingRope(uint64_t world) noexcept;
bool ef4ActorClimbingRope(const unsigned char* actor, void* context) noexcept;
std::optional<uint32_t> cancelEf4PlayerActions(uint64_t world) noexcept;

enum class Ef4PlayerMovement { Run, Sprint, IgnoreInput, Fall };
std::optional<uint32_t> setEf4PlayerMovement(uint64_t world, Ef4PlayerMovement control, bool value) noexcept;
std::optional<float> ef4PlayerFallSpeed(uint64_t world) noexcept;
bool setEf4PlayerFallSpeed(uint64_t world, float speed) noexcept;
bool bindSurvivorTraversal(JNIEnv* env) noexcept;
}
