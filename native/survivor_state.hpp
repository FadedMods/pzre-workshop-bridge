#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <jni.h>

namespace pzre {
inline constexpr int nativeMoodleCount = 21;
inline constexpr int nativeDeathMoodle = nativeMoodleCount;
inline constexpr size_t nativeBodyDamageOffset = 0x16b0;
inline constexpr size_t nativeBodyDamageSize = 0xac0;
inline constexpr size_t nativeThermoOffset = 0x790;
inline constexpr size_t nativeCoreTemperatureOffset = nativeThermoOffset + 688;

enum class NutritionField { Calories, Carbohydrates, Proteins, Lipids, Weight, Gain, GainLot, Loss, Count };

int readNativeMoodleLevel(const unsigned char* image, const unsigned char* actor,
    void* context, int index) noexcept;
float readNativeCharacterStat(const unsigned char* actor, int field) noexcept;
bool writeNativeCharacterStat(unsigned char* actor, int field, float value) noexcept;
float nativeSmokeTime(const unsigned char* actor) noexcept;
bool setNativeSmokeTime(unsigned char* actor, float value) noexcept;
double readNativeNutrition(const unsigned char* player, NutritionField field) noexcept;
bool writeNativeNutrition(unsigned char* player, NutritionField field, double value) noexcept;
std::optional<uint8_t> readEightESkillLevel(const unsigned char* actor, uint8_t id) noexcept;
std::optional<int64_t> readEightESkillXp(const unsigned char* actor, uint8_t id) noexcept;
bool awardEightESkillXp(const unsigned char* image, unsigned char* actor, void* context,
    uint8_t id, float xp, bool multiplier) noexcept;

// DEB8 has a local actor even though it does not implement the EF4 survivor simulation.
class NativePlayerVitalsFrame {
public:
    NativePlayerVitalsFrame(const unsigned char* image, void* context, bool writable) noexcept;
    ~NativePlayerVitalsFrame();
    NativePlayerVitalsFrame(const NativePlayerVitalsFrame&) = delete;
    NativePlayerVitalsFrame& operator=(const NativePlayerVitalsFrame&) = delete;

private:
    const unsigned char* previousImage;
    void* previousContext;
    uint64_t previousRevision;
    bool previousWritable;
};

void* nativePlayerVitalsContext(uint64_t world, bool writable = false) noexcept;

// The native ef4 player fields copied here are fixed records without process-local addresses.
std::string captureSurvivorState(const unsigned char* actor);
bool restoreSurvivorState(const unsigned char* image, unsigned char* actor, void* context,
    std::string_view payload) noexcept;
bool bindNativeCharacterVitals(JNIEnv* env) noexcept;
}
