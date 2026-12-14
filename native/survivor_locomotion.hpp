#pragma once

#include <cstdint>

struct lua_State;

namespace pzre {
struct SurvivorMotion {
    bool enabled = false;
    bool sampled = false;
    float lastX = 0, lastY = 0;
    float phase = 0, idleTime = 0, speed = 0;
    float walkWeight = 0, runWeight = 0;

    void advance(float x, float y, float seconds) noexcept;
};
const SurvivorMotion* survivorMotionForPose(const void* pose) noexcept;
void updateSurvivorMotion(lua_State* state, float seconds);
}
