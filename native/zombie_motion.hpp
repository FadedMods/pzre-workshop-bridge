#pragma once

#include "fork_world.hpp"
#include <optional>

namespace pzre {
struct ZombieWindowEdge {
    int x;
    int y;
    int z;
    bool north;
};

bool queueEf4ZombiePath(const ZombieState& zombie, const unsigned char* nativePlayer, const PlayerState& player);
bool queueEf4ZombieMove(const ZombieState& zombie, float dx, float dy);
bool queueEf4ZombieFence(const ZombieState& zombie, int dx, int dy);
bool queueEf4ZombieWindow(const ZombieState& zombie, const ZombieWindowEdge& edge);
bool canEf4ZombieClimbWindow(const unsigned char* image, void* context, const ZombieState& zombie,
    const ZombieWindowEdge& edge) noexcept;
bool hasEf4ZombieMotion() noexcept;
uint32_t ef4ZombieLodStep(const void* collection) noexcept;
void finishEf4ZombieMotionStep(const void* collection, uint32_t step) noexcept;
void clearEf4ZombieMotion() noexcept;
}
