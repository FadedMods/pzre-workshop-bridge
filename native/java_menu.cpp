#include "java_menu.hpp"
#include "java_thread.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>

namespace pzre {
namespace {
struct MenuFrame {
    void* context = nullptr;
    const unsigned char* image = nullptr;
    std::deque<std::string> labels;
};

thread_local MenuFrame menu;
std::atomic<JavaVM*> menuVm{nullptr};
jclass menuClass = nullptr;
jmethodID menuMethod = nullptr;

template<typename Function>
Function native(const unsigned char* image, uintptr_t rva)
{
    return reinterpret_cast<Function>(image + rva);
}

void JNICALL drawMenuText(JNIEnv* env, jclass, jint size, jdouble x, jdouble y, jstring value,
    jdouble red, jdouble green, jdouble blue, jdouble alpha)
{
    const double numbers[] = {x, y, red, green, blue, alpha};
    if (!menu.context || !value || size < 1 ||
        !std::all_of(std::begin(numbers), std::end(numbers), [](double n) { return std::isfinite(n); }))
        return;
    try {
        const jsize length = env->GetStringLength(value);
        std::wstring text(static_cast<size_t>(length), L'\0');
        static_assert(sizeof(wchar_t) == sizeof(jchar));
        env->GetStringRegion(value, 0, length, reinterpret_cast<jchar*>(text.data()));
        if (env->ExceptionCheck())
            return;
        const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, nullptr, 0, nullptr, nullptr);
        if (bytes == 0)
            return;
        std::string label(static_cast<size_t>(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, label.data(), bytes, nullptr, nullptr);
        label += "###pzre-java-menu-" + std::to_string(menu.labels.size());
        menu.labels.emplace_back(std::move(label));
        const std::string& stored = menu.labels.back();
        struct { const char* data; int64_t size; } string{stored.data(), static_cast<int64_t>(stored.size())};
        const auto component = [](double n) { return static_cast<float>(std::clamp(n, 0.0, 1.0)); };
        alignas(16) const float color[4] = {component(red), component(green), component(blue), component(alpha)};
        using SetNumber = void (*)(float, void*);
        using SetAlignment = void (*)(int, void*);
        using SetColor = void (*)(const float*, void*);
        using DrawLabel = void* (*)(uint64_t, const void*, void*);
        const auto* image = menu.image;
        void* context = menu.context;
        // The same position, style, and text commands used by PZ: RE's autosave label.
        native<SetNumber>(image, 0x745f30)(static_cast<float>(x), context);
        native<SetNumber>(image, 0x7461a0)(static_cast<float>(y), context);
        native<SetNumber>(image, 0x745c50)(static_cast<float>(std::max(1.0, static_cast<double>(bytes) * size)), context);
        native<SetNumber>(image, 0x745d50)(static_cast<float>(size) * 1.4f, context);
        native<SetNumber>(image, 0x743510)(static_cast<float>(size), context);
        native<SetAlignment>(image, 0x74bed0)(0, context);
        native<SetColor>(image, 0x74dfd0)(color, context);
        if (native<DrawLabel>(image, 0x734ec0)(8, &string, context)) {
            static bool first = true;
            if (first) {
                first = false;
                log("Native menu drew Java text", stored.substr(0, static_cast<size_t>(bytes)).c_str());
            }
        }
    }
    catch (const std::exception& failure) {
        log("Java menu text error", failure.what());
    }
}

void drawJavaMenu(const unsigned char* image, void* context)
{
    JavaVM* vm = menuVm.load(std::memory_order_acquire);
    if (!vm || image[0xba6770] != 2)
        return;
    JNIEnv* env = javaEnvironment(vm);
    if (!env)
        return;
    menu.labels.clear();
    menu.context = context;
    menu.image = image;
    env->CallStaticVoidMethod(menuClass, menuMethod);
    menu.context = nullptr;
    if (env->ExceptionCheck()) {
        log("Java main-menu callback failed");
        env->ExceptionDescribe();
        env->ExceptionClear();
        menuVm.store(nullptr, std::memory_order_release);
    }
}
}

bool bindJavaMenu(JavaVM* vm, JNIEnv* env)
{
    const jclass text = env->FindClass("zombie/ui/TextManager");
    if (!text)
        return false;
    const JNINativeMethod method{
        const_cast<char*>("drawMenuText"), const_cast<char*>("(IDDLjava/lang/String;DDDD)V"),
        reinterpret_cast<void*>(drawMenuText)
    };
    if (env->RegisterNatives(text, &method, 1) != JNI_OK)
        return false;
    const jclass screen = env->FindClass("zombie/gameStates/MainScreenState");
    if (!screen)
        return false;
    menuMethod = env->GetStaticMethodID(screen, "finishNativeBackground", "()V");
    if (!menuMethod)
        return false;
    menuClass = static_cast<jclass>(env->NewGlobalRef(screen));
    if (!menuClass)
        return false;
    menuVm.store(vm, std::memory_order_release);
    return true;
}
}

extern "C" __declspec(dllexport) void PzreFinishMainMenu(void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (image[0xba6770] == 2) {
        try {
            pzre::runLuaMainMenuFrame();
        }
        catch (const std::exception& error) {
            pzre::log("Lua main menu dispatch error", error.what());
        }
    }
    pzre::drawJavaMenu(image, context);
    pzre::native<void (*)(void*)>(image, 0x7424f0)(context);
}
