#include "java_game_time.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <cstring>

namespace pzre {
namespace {
constexpr uintptr_t ef4SpeedPaused = 0x1f2cc0;
struct SpeedLayout {
    uintptr_t paused;
    uintptr_t current;
    uintptr_t previous;
    uintptr_t factors;
    uintptr_t set;
};
constexpr SpeedLayout deb8Speed{0x685b70, 0xbdddec, 0xbddded, 0x89e778, 0x6865d0};
constexpr SpeedLayout fiveAcSpeed{0x933f0, 0xbddb2c, 0xbddb2d, 0x8b5618, 0x93e50};
constexpr SpeedLayout f95Speed{0x2d6700, 0xba840c, 0xba840d, 0x86e7c8, 0x2d7160};
constexpr uint8_t maxSpeed = 4;
constexpr uint8_t resumeSpeed = 5;

const SpeedLayout& speedLayout() noexcept
{
    if (f95Layout())
        return f95Speed;
    return fiveAcLayout() ? fiveAcSpeed : deb8Speed;
}

const unsigned char* speedImage() noexcept
{
    return bridgeLayout() || f95Layout() ? reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) : nullptr;
}

jboolean JNICALL isGamePaused(JNIEnv*, jclass) noexcept
{
    return nativeGamePaused() ? JNI_TRUE : JNI_FALSE;
}

jfloat JNICALL getGameMultiplier(JNIEnv*, jclass) noexcept
{
    return nativeGamePaused() ? 0.f : nativeGameSpeedMultiplier();
}
}

bool nativeGamePaused() noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (f95Layout()) {
        constexpr uintptr_t mode = 0xe68808;
        constexpr uint8_t pauseMenu = 1;
        if (image[mode] == pauseMenu)
            return true;
    }
    // The fork checks its speed control, network role, and live-world flag.
    using SpeedPaused = bool (*)();
    const auto address = bridgeLayout() || f95Layout() ? speedLayout().paused : ef4Layout() ? ef4SpeedPaused : 0;
    return address && reinterpret_cast<SpeedPaused>(image + address)();
}

uint8_t nativeGameSpeed() noexcept
{
    const auto* image = speedImage();
    const auto speed = image ? image[speedLayout().current] : 1;
    return speed <= maxSpeed ? static_cast<uint8_t>(speed) : 1;
}

float nativeGameSpeedMultiplier() noexcept
{
    if (eightELayout()) {
        const auto* base=reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        const auto current=base[FamilyRva{0xbf27bc,0xbf3e7c,0xc0009c, 0xc0637c}.current()];
        if (current>maxSpeed) return 1.f;
        float multiplier;
        std::memcpy(&multiplier,base+FamilyRva{0x998188,0x8f3a48,0x948ea8, 0x97ac08}.current()+sizeof(float)*current,sizeof(float));
        return multiplier;
    }
    const auto* image = speedImage();
    float value = 1.f;
    if (image)
        std::memcpy(&value, image + speedLayout().factors + sizeof value * nativeGameSpeed(), sizeof value);
    return value;
}

void setNativeGameSpeed(void* context, uint8_t speed) noexcept
{
    const auto* image = speedImage();
    if (!image || !context || networkRole() != NetworkRole::Standalone)
        return;
    if (speed == resumeSpeed) {
        const auto previous = image[speedLayout().previous];
        speed = previous > 0 && previous <= maxSpeed ? previous : 1;
    }
    if (speed > maxSpeed)
        return;
    struct OdinString { const char* data; int64_t length; };
    constexpr char source[] = "Lua speed controls";
    const OdinString reason{source, sizeof source - 1};
    using SetSpeed = void (*)(uint8_t, const OdinString*, void*);
    reinterpret_cast<SetSpeed>(image + speedLayout().set)(speed, &reason, context);
}

bool bindJavaGameTime(JNIEnv* env) noexcept
{
    if (!ef4Layout() && !bridgeLayout() && !f95Layout())
        return true;
    const auto time = env->FindClass("pzre/bridge/NativeGameTime");
    if (!time)
        return false;
    const JNINativeMethod methods[]{
        {const_cast<char*>("isPaused"), const_cast<char*>("()Z"), reinterpret_cast<void*>(isGamePaused)},
        {const_cast<char*>("multiplier"), const_cast<char*>("()F"), reinterpret_cast<void*>(getGameMultiplier)},
    };
    const bool bound = env->RegisterNatives(time, methods, 2) == JNI_OK;
    env->DeleteLocalRef(time);
    return bound;
}
}
