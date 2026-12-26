#include "java_ui_bridge.hpp"
#include "java_thread.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

namespace pzre {
namespace {

std::mutex gJavaUiMutex;
std::vector<ModDraw> gPendingDraws;
std::vector<ModHit> gPendingHits;

std::atomic<JavaVM*> gUiVm{nullptr};
jclass gUiManagerClass = nullptr;
jmethodID gTickAndRenderMethod = nullptr;

std::atomic<int> gMouseX{0};
std::atomic<int> gMouseY{0};
std::atomic<bool> gModalVisible{false};
std::atomic<bool> gReplacementActive{false};

float clampColor(double v) noexcept
{
    if (!std::isfinite(v))
        return 1.f;
    return static_cast<float>(std::clamp(v, 0.0, 1.0));
}

std::string jstringToUtf8(JNIEnv* env, jstring value)
{
    if (!env || !value)
        return {};
    const jsize len = env->GetStringLength(value);
    if (len <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(len), L'\0');
    static_assert(sizeof(wchar_t) == sizeof(jchar));
    env->GetStringRegion(value, 0, len, reinterpret_cast<jchar*>(wide.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return {};
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), len, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0)
        return {};
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), len, out.data(), bytes, nullptr, nullptr);
    return out;
}

std::wstring jstringToWide(JNIEnv* env, jstring value)
{
    if (!env || !value)
        return {};
    const jsize len = env->GetStringLength(value);
    if (len <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(len), L'\0');
    static_assert(sizeof(wchar_t) == sizeof(jchar));
    env->GetStringRegion(value, 0, len, reinterpret_cast<jchar*>(wide.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return {};
    }
    return wide;
}

void JNICALL nativeDrawRect(JNIEnv*, jclass, jdouble x, jdouble y, jdouble w, jdouble h,
    jdouble r, jdouble g, jdouble b, jdouble a) noexcept
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) || w <= 0 || h <= 0)
        return;
    ModDraw cmd;
    cmd.kind = "rect";
    cmd.x = static_cast<int>(std::lround(x));
    cmd.y = static_cast<int>(std::lround(y));
    cmd.w = static_cast<int>(std::lround(w));
    cmd.h = static_cast<int>(std::lround(h));
    cmd.r = clampColor(r);
    cmd.g = clampColor(g);
    cmd.b = clampColor(b);
    cmd.a = clampColor(a);
    const std::lock_guard<std::mutex> lock(gJavaUiMutex);
    if (gPendingDraws.size() < 4096)
        gPendingDraws.push_back(std::move(cmd));
}

void JNICALL nativeDrawTexture(JNIEnv* env, jclass, jstring path, jdouble x, jdouble y, jdouble w, jdouble h,
    jdouble r, jdouble g, jdouble b, jdouble a) noexcept
{
    if (!path || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) || w <= 0 || h <= 0)
        return;
    std::wstring widePath = jstringToWide(env, path);
    if (widePath.empty())
        return;
    ModDraw cmd;
    cmd.kind = "tex";
    cmd.path = std::move(widePath);
    cmd.x = static_cast<int>(std::lround(x));
    cmd.y = static_cast<int>(std::lround(y));
    cmd.w = static_cast<int>(std::lround(w));
    cmd.h = static_cast<int>(std::lround(h));
    cmd.r = clampColor(r);
    cmd.g = clampColor(g);
    cmd.b = clampColor(b);
    cmd.a = clampColor(a);
    const std::lock_guard<std::mutex> lock(gJavaUiMutex);
    if (gPendingDraws.size() < 4096)
        gPendingDraws.push_back(std::move(cmd));
}

void JNICALL nativeDrawText(JNIEnv* env, jclass, jint fontSize, jdouble x, jdouble y, jstring text,
    jdouble r, jdouble g, jdouble b, jdouble a) noexcept
{
    if (!text || !std::isfinite(x) || !std::isfinite(y))
        return;
    std::string utf8 = jstringToUtf8(env, text);
    if (utf8.empty())
        return;
    ModDraw cmd;
    cmd.kind = "text";
    cmd.text = std::move(utf8);
    cmd.x = static_cast<int>(std::lround(x));
    cmd.y = static_cast<int>(std::lround(y));
    cmd.h = std::clamp(static_cast<int>(fontSize), 8, 72);
    cmd.r = clampColor(r);
    cmd.g = clampColor(g);
    cmd.b = clampColor(b);
    cmd.a = clampColor(a);
    const std::lock_guard<std::mutex> lock(gJavaUiMutex);
    if (gPendingDraws.size() < 4096)
        gPendingDraws.push_back(std::move(cmd));
}

void JNICALL nativeRegisterHit(JNIEnv*, jclass, jint x, jint y, jint w, jint h, jboolean modal) noexcept
{
    if (w <= 0 || h <= 0)
        return;
    const std::lock_guard<std::mutex> lock(gJavaUiMutex);
    if (gPendingHits.size() < 512)
        gPendingHits.push_back({static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), static_cast<int>(h), modal == JNI_TRUE});
}

jint JNICALL nativeGetMouseX(JNIEnv*, jclass) noexcept { return gMouseX.load(std::memory_order_relaxed); }
jint JNICALL nativeGetMouseY(JNIEnv*, jclass) noexcept { return gMouseY.load(std::memory_order_relaxed); }
jboolean JNICALL nativeIsModalVisible(JNIEnv*, jclass) noexcept { return gModalVisible.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE; }
jboolean JNICALL nativeIsReplacementActive(JNIEnv*, jclass) noexcept { return gReplacementActive.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE; }

} // namespace

bool bindJavaUiBridge(JavaVM* vm, JNIEnv* env)
{
    if (!vm || !env)
        return false;

    const jclass uiMgr = env->FindClass("zombie/ui/UIManager");
    if (!uiMgr) {
        env->ExceptionClear();
        return false;
    }

    const JNINativeMethod uiMethods[] = {
        {const_cast<char*>("nativeDrawRect"), const_cast<char*>("(DDDDDDDD)V"), reinterpret_cast<void*>(nativeDrawRect)},
        {const_cast<char*>("nativeDrawTexture"), const_cast<char*>("(Ljava/lang/String;DDDDDDDD)V"), reinterpret_cast<void*>(nativeDrawTexture)},
        {const_cast<char*>("nativeDrawText"), const_cast<char*>("(IDDLjava/lang/String;DDDD)V"), reinterpret_cast<void*>(nativeDrawText)},
        {const_cast<char*>("nativeRegisterHit"), const_cast<char*>("(IIIIZ)V"), reinterpret_cast<void*>(nativeRegisterHit)},
        {const_cast<char*>("nativeGetMouseX"), const_cast<char*>("()I"), reinterpret_cast<void*>(nativeGetMouseX)},
        {const_cast<char*>("nativeGetMouseY"), const_cast<char*>("()I"), reinterpret_cast<void*>(nativeGetMouseY)},
        {const_cast<char*>("nativeIsModalVisible"), const_cast<char*>("()Z"), reinterpret_cast<void*>(nativeIsModalVisible)},
        {const_cast<char*>("nativeIsReplacementActive"), const_cast<char*>("()Z"), reinterpret_cast<void*>(nativeIsReplacementActive)},
    };
    const bool uiBound = env->RegisterNatives(uiMgr, uiMethods, static_cast<jint>(std::size(uiMethods))) == JNI_OK;
    if (!uiBound) {
        env->ExceptionClear();
        env->DeleteLocalRef(uiMgr);
        return false;
    }

    gTickAndRenderMethod = env->GetStaticMethodID(uiMgr, "nativeTickAndRender", "(II)V");
    if (!gTickAndRenderMethod) {
        env->ExceptionClear();
    } else {
        gUiManagerClass = static_cast<jclass>(env->NewGlobalRef(uiMgr));
    }
    env->DeleteLocalRef(uiMgr);

    // Also route TextManager.drawMenuText directly into the unified UI engine on modern builds
    // (1b6561cfb / a56 / d4 / 8e) where legacy 3813ee58b java_menu RVAs do not apply.
    if (eightELayout() || f95Layout() || bridgeLayout()) {
        if (const jclass tm = env->FindClass("zombie/ui/TextManager")) {
            const JNINativeMethod tmMethod{
                const_cast<char*>("drawMenuText"),
                const_cast<char*>("(IDDLjava/lang/String;DDDD)V"),
                reinterpret_cast<void*>(nativeDrawText)
            };
            if (env->RegisterNatives(tm, &tmMethod, 1) != JNI_OK)
                env->ExceptionClear();
            env->DeleteLocalRef(tm);
        } else {
            env->ExceptionClear();
        }
    }

    gUiVm.store(vm, std::memory_order_release);
    noteLoad("ui", "java-bridge", true, "UIManager/UIElement/TextManager bound");
    return true;
}

void collectJavaUiFrame(int mouseX, int mouseY, bool modalVisible, bool replacementActive,
    std::vector<ModDraw>& outDraws, std::vector<ModHit>& outHits) noexcept
{
    gMouseX.store(mouseX, std::memory_order_relaxed);
    gMouseY.store(mouseY, std::memory_order_relaxed);
    gModalVisible.store(modalVisible, std::memory_order_relaxed);
    gReplacementActive.store(replacementActive, std::memory_order_relaxed);

    JavaVM* vm = gUiVm.load(std::memory_order_acquire);
    if (vm && gUiManagerClass && gTickAndRenderMethod) {
        if (JNIEnv* env = javaEnvironment(vm)) {
            env->CallStaticVoidMethod(gUiManagerClass, gTickAndRenderMethod,
                static_cast<jint>(mouseX), static_cast<jint>(mouseY));
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    }

    const std::lock_guard<std::mutex> lock(gJavaUiMutex);
    if (!gPendingDraws.empty()) {
        outDraws.insert(outDraws.end(),
            std::make_move_iterator(gPendingDraws.begin()),
            std::make_move_iterator(gPendingDraws.end()));
        gPendingDraws.clear();
    }
    if (!gPendingHits.empty()) {
        outHits.insert(outHits.end(), gPendingHits.begin(), gPendingHits.end());
        gPendingHits.clear();
    }
}

void clearJavaUiFrame() noexcept
{
    const std::lock_guard<std::mutex> lock(gJavaUiMutex);
    gPendingDraws.clear();
    gPendingHits.clear();
}

} // namespace pzre
