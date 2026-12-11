#include "world_lifecycle.hpp"
#include "fish_school.hpp"
#include "fork_world.hpp"
#include "java_actors.hpp"
#include "java_thread.hpp"
#include "java_transactions.hpp"
#include "native_survivors.hpp"
#include "save_hooks.hpp"
#include "ui_sound.hpp"
#include <windows.h>
#include <atomic>
#include <exception>
#include <limits>

namespace pzre {
namespace {
enum Phase : jint { Init = 1, Update = 2, Close = 4 };

struct Invocation {
    Phase phase;
    bool (*original)(void*) noexcept;
    void* argument;
    bool called = false;
    bool result = false;

    bool run() noexcept
    {
        if (!called && original) {
            called = true;
            result = original(argument);
        }
        return result;
    }
};

std::atomic<jint> enabledPhases{0};
JavaVM* vm = nullptr;
jclass worldClass = nullptr;
jmethodID dispatch = nullptr;
thread_local Invocation* active = nullptr;
thread_local uint64_t retired = std::numeric_limits<uint64_t>::max();

const unsigned char* game() noexcept
{
    return reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
}

bool enabled(Phase phase) noexcept
{
    return (enabledPhases.load(std::memory_order_acquire) & phase) != 0;
}

jboolean JNICALL enable(JNIEnv* env, jclass, jint phases) noexcept
{
    if (!ef4Layout())
        return JNI_FALSE;
    const auto type = env->FindClass("zombie/iso/IsoWorld");
    if (!type)
        return JNI_FALSE;
    const auto method = env->GetStaticMethodID(type, "dispatchNativeLifecycle", "(I)V");
    if (method && env->GetJavaVM(&vm) == JNI_OK)
        worldClass = static_cast<jclass>(env->NewGlobalRef(type));
    env->DeleteLocalRef(type);
    if (!worldClass)
        return JNI_FALSE;
    dispatch = method;
    enabledPhases.store(phases & (Init | Update | Close), std::memory_order_release);
    return JNI_TRUE;
}

jboolean JNICALL forward(JNIEnv* env, jclass, jint phase) noexcept
{
    if (active && active->phase == phase && active->original)
        return active->run() ? JNI_TRUE : JNI_FALSE;
    if (const auto type = env->FindClass("java/lang/IllegalStateException")) {
        env->ThrowNew(type, "IsoWorld lifecycle requires the active native phase");
        env->DeleteLocalRef(type);
    }
    return JNI_FALSE;
}

void dispatchPhase(void* argument) noexcept
{
    auto& call = *static_cast<Invocation*>(argument);
    if (active || !enabled(call.phase))
        return;
    auto* env = javaEnvironment(vm);
    if (!env || env->ExceptionCheck())
        return;
    active = &call;
    env->CallStaticVoidMethod(worldClass, dispatch, static_cast<jint>(call.phase));
    active = nullptr;
    if (env->ExceptionCheck()) {
        enabledPhases.fetch_and(~static_cast<jint>(call.phase), std::memory_order_acq_rel);
        log("IsoWorld Java lifecycle callback failed");
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
}

template <typename Original>
Invocation invocation(Phase phase, Original& original) noexcept
{
    return {phase, [](void* value) noexcept { return (*static_cast<Original*>(value))(); }, &original};
}

void step(Invocation& call, const unsigned char* image, void* context) noexcept
{
    if (enabled(Update)) {
        try {
            const auto player = de755Player(image, context);
            if (player) {
                const NativeFishFrame nativeWorld(image, context);
                const UiSoundFrame sound(image, context);
                const NativeSurvivorFrame survivors(image, context);
                publishJavaTransactionWorld(image);
                publishJavaPlayer(image, *player);
                runLuaJavaWorldCallback(image, context, &*player, dispatchPhase, &call);
            }
        } catch (const std::exception& error) {
            log("IsoWorld Java simulation stage failed", error.what());
        }
    }
    call.run();
}
}

bool bindJavaWorldLifecycle(JNIEnv* env) noexcept
{
    if (!ef4Layout())
        return true;
    const auto type = env->FindClass("pzre/bridge/NativeWorldLifecycle");
    if (!type)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("enable"), const_cast<char*>("(I)Z"), reinterpret_cast<void*>(enable)},
        {const_cast<char*>("forward"), const_cast<char*>("(I)Z"), reinterpret_cast<void*>(forward)}
    };
    const bool registered = env->RegisterNatives(type, methods, 2) == JNI_OK;
    env->DeleteLocalRef(type);
    return registered;
}

void finishJavaWorld(const unsigned char* image, void* context) noexcept
{
    if (!enabled(Close) || retired == worldSaveState().revision)
        return;
    retired = worldSaveState().revision;
    Invocation close{Close, nullptr, nullptr};
    try {
        const NativeFishFrame nativeWorld(image, context);
        const UiSoundFrame sound(image, context);
        const NativeSurvivorFrame survivors(image, context);
        runLuaJavaWorldCallback(image, context, nullptr, dispatchPhase, &close);
    } catch (const std::exception& error) {
        log("IsoWorld Java teardown failed", error.what());
    }
}
}

extern "C" __declspec(dllexport) bool PzreEf4CreateWorld(uint64_t seed, const void* description, void* context) noexcept
{
    using Create = bool (*)(uint64_t, const void*, void*);
    const auto create = reinterpret_cast<Create>(pzre::game() + 0x2b65c0);
    auto original = [&]() noexcept { return create(seed, description, context); };
    auto call = pzre::invocation(pzre::Init, original);
    pzre::dispatchPhase(&call);
    return call.run();
}

extern "C" __declspec(dllexport) void* PzreEf4LoadWorld(void* errorOut, const void* slot, uint8_t* success, void* context) noexcept
{
    using Load = void* (*)(void*, const void*, uint8_t*, void*);
    const auto load = reinterpret_cast<Load>(pzre::game() + 0x6b9f30);
    void* result = nullptr;
    auto original = [&]() noexcept {
        result = load(errorOut, slot, success, context);
        return *success != 0;
    };
    auto call = pzre::invocation(pzre::Init, original);
    pzre::dispatchPhase(&call);
    call.run();
    return result;
}

extern "C" __declspec(dllexport) void PzreEf4GraphicalTick(void* player, void* context) noexcept
{
    const auto* image = pzre::game();
    using Update = void (*)(void*, void*);
    const auto update = reinterpret_cast<Update>(image + 0x1fb1b0);
    auto original = [&]() noexcept { update(player, context); return true; };
    auto call = pzre::invocation(pzre::Update, original);
    pzre::step(call, image, context);
}

extern "C" __declspec(dllexport) void PzreEf4HeadlessTick(void* context) noexcept
{
    const auto* image = pzre::game();
    using Update = void (*)(void*);
    const auto update = reinterpret_cast<Update>(image + 0x2e1520);
    auto original = [&]() noexcept { update(context); return true; };
    auto call = pzre::invocation(pzre::Update, original);
    pzre::step(call, image, context);
}

extern "C" __declspec(dllexport) void PzreEf4FlushOnWorldExit(void* context) noexcept
{
    const auto* image = pzre::game();
    using Flush = void (*)(void*);
    reinterpret_cast<Flush>(image + 0x6b6300)(context);
    pzre::finishJavaWorld(image, context);
}
