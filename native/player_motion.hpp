#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace pzre {
enum class Ef4PlayerControl { Climbing, DeferredMovement, IgnoreContext, FallingClimbParameter, HideWeaponModel };
bool ef4PlayerControl(uint64_t world, Ef4PlayerControl control) noexcept;
bool setEf4PlayerControl(uint64_t world, Ef4PlayerControl control, bool value) noexcept;
bool ef4HidePlayerHandModels(const unsigned char* actor) noexcept;

struct Ef4PlayerPose { float x, y, z; };
enum class Ef4PlayerCoordinate { X, Y, Z };
std::optional<Ef4PlayerPose> ef4LocalPlayerPose(uint64_t world) noexcept;
std::optional<Ef4PlayerPose> setEf4PlayerCoordinate(uint64_t world, Ef4PlayerCoordinate axis, double value) noexcept;
float ef4PlayerLastZ(uint64_t world, float currentZ) noexcept;
bool setEf4PlayerLastZ(uint64_t world, float value) noexcept;

struct Ef4PlayerTransition { uint8_t previous, current; };
struct Ef4PlayerTransitions {
    std::array<Ef4PlayerTransition, 64> entries{};
    size_t count = 0;
};
void queueEf4PlayerTransition(uint64_t world, uint8_t previous, uint8_t current) noexcept;
Ef4PlayerTransitions takeEf4PlayerTransitions(uint64_t world) noexcept;
void clearEf4PlayerMotion() noexcept;

class Ef4PlayerSaveControl {
public:
    explicit Ef4PlayerSaveControl(const unsigned char* image) noexcept;
    ~Ef4PlayerSaveControl();
    Ef4PlayerSaveControl(const Ef4PlayerSaveControl&) = delete;
    Ef4PlayerSaveControl& operator=(const Ef4PlayerSaveControl&) = delete;

private:
    unsigned char* ignoreMovement = nullptr;
    unsigned char previous = 0;
};
}
