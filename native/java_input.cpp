#include "java_input.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pzre {
namespace {
struct Key {
    const char* name;
    int code;
    const char* scancode;
};
#include "stock_keys.inc"

struct ScancodePair {
    int sdlScancode;
    int lwjglCode;
};

struct VkPair {
    int vk;
    int lwjglCode;
};

constexpr VkPair vkMap[] = {
    {VK_ESCAPE, 1},
    {'1', 2}, {'2', 3}, {'3', 4}, {'4', 5}, {'5', 6}, {'6', 7}, {'7', 8}, {'8', 9}, {'9', 10}, {'0', 11},
    {VK_OEM_MINUS, 12}, {VK_OEM_PLUS, 13}, {VK_BACK, 14}, {VK_TAB, 15},
    {'Q', 16}, {'W', 17}, {'E', 18}, {'R', 19}, {'T', 20}, {'Y', 21}, {'U', 22}, {'I', 23}, {'O', 24}, {'P', 25},
    {VK_OEM_4, 26}, {VK_OEM_6, 27}, {VK_RETURN, 28}, {VK_LCONTROL, 29},
    {'A', 30}, {'S', 31}, {'D', 32}, {'F', 33}, {'G', 34}, {'H', 35}, {'J', 36}, {'K', 37}, {'L', 38},
    {VK_OEM_1, 39}, {VK_OEM_7, 40}, {VK_OEM_3, 41}, {VK_LSHIFT, 42}, {VK_OEM_5, 43},
    {'Z', 44}, {'X', 45}, {'C', 46}, {'V', 47}, {'B', 48}, {'N', 49}, {'M', 50},
    {VK_OEM_COMMA, 51}, {VK_OEM_PERIOD, 52}, {VK_OEM_2, 53}, {VK_RSHIFT, 54},
    {VK_MULTIPLY, 55}, {VK_LMENU, 56}, {VK_SPACE, 57}, {VK_CAPITAL, 58},
    {VK_F1, 59}, {VK_F2, 60}, {VK_F3, 61}, {VK_F4, 62}, {VK_F5, 63},
    {VK_F6, 64}, {VK_F7, 65}, {VK_F8, 66}, {VK_F9, 67}, {VK_F10, 68},
    {VK_NUMLOCK, 69}, {VK_SCROLL, 70},
    {VK_NUMPAD7, 71}, {VK_NUMPAD8, 72}, {VK_NUMPAD9, 73}, {VK_SUBTRACT, 74},
    {VK_NUMPAD4, 75}, {VK_NUMPAD5, 76}, {VK_NUMPAD6, 77}, {VK_ADD, 78},
    {VK_NUMPAD1, 79}, {VK_NUMPAD2, 80}, {VK_NUMPAD3, 81}, {VK_NUMPAD0, 82}, {VK_DECIMAL, 83},
    {VK_F11, 87}, {VK_F12, 88},
    {VK_RCONTROL, 157}, {VK_DIVIDE, 181}, {VK_RMENU, 184}, {VK_PAUSE, 197},
    {VK_HOME, 199}, {VK_UP, 200}, {VK_PRIOR, 201}, {VK_LEFT, 203}, {VK_RIGHT, 205},
    {VK_END, 207}, {VK_DOWN, 208}, {VK_NEXT, 209}, {VK_INSERT, 210}, {VK_DELETE, 211},
};

struct SdlInput {
    using GetKeyState = const unsigned char* (*)(int*);
    using GetScanFromName = int (*)(const char*);
    using GetMouseState = uint32_t (*)(int*, int*);

    HMODULE module = GetModuleHandleW(L"SDL2.dll");
    GetKeyState keyState = module ? reinterpret_cast<GetKeyState>(GetProcAddress(module, "SDL_GetKeyboardState")) : nullptr;
    GetScanFromName scanFromName = module ? reinterpret_cast<GetScanFromName>(GetProcAddress(module, "SDL_GetScancodeFromName")) : nullptr;
    GetMouseState mouseState = module ? reinterpret_cast<GetMouseState>(GetProcAddress(module, "SDL_GetMouseState")) : nullptr;
    std::vector<ScancodePair> map;

    SdlInput()
    {
        if (!scanFromName)
            return;
        for (const auto& entry : keys) {
            if (!entry.scancode || entry.code <= 0 || entry.code >= 256)
                continue;
            const int sc = scanFromName(entry.scancode);
            if (sc > 0)
                map.push_back({sc, entry.code});
        }
    }
};

const SdlInput& sdlInput()
{
    static const SdlInput instance;
    return instance;
}

bool gameWindowFocused() noexcept
{
    const HWND fg = GetForegroundWindow();
    if (!fg)
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

bool mouseCaptured = false;
int capturePrimeFrames = 0;
int prevOverlayButtons = 0;

void JNICALL setMouseCaptureNative(JNIEnv*, jclass, jboolean capture) noexcept
{
    const bool want = capture != JNI_FALSE;
    if (want != mouseCaptured) {
        mouseCaptured = want;
        capturePrimeFrames = 0;
    }
}

void JNICALL syncHiddenGlfwWindowNative(JNIEnv*, jclass, jlong hiddenHwnd, jboolean uiOpen, jint buttons, jint mx, jint my) noexcept
{
    if (!hiddenHwnd)
        return;
    HWND hidden = reinterpret_cast<HWND>(static_cast<uintptr_t>(hiddenHwnd));
    const HWND fg = gameWindowFocused() ? GetForegroundWindow() : nullptr;
    if (fg && fg != hidden) {
        RECT rc{};
        if (GetWindowRect(fg, &rc)) {
            SetWindowPos(hidden, nullptr, rc.left, rc.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    const int cur = uiOpen ? buttons : 0;
    const LPARAM lp = MAKELPARAM(mx, my);
    auto postDiff = [&](int bit, UINT downMsg, UINT upMsg, WPARAM wParam) {
        const bool was = (prevOverlayButtons & (1 << bit)) != 0;
        const bool now = (cur & (1 << bit)) != 0;
        if (now != was) {
            SendMessageW(hidden, now ? downMsg : upMsg, now ? wParam : 0, lp);
        }
    };
    postDiff(0, WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON);
    postDiff(1, WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON);
    postDiff(2, WM_MBUTTONDOWN, WM_MBUTTONUP, MK_MBUTTON);
    prevOverlayButtons = cur;
}

jboolean JNICALL pollNative(JNIEnv* env, jclass, jbyteArray keyOut, jintArray mouseOut) noexcept
{
    if (!keyOut || !mouseOut)
        return JNI_FALSE;

    const auto& sdl = sdlInput();
    jbyte keyBuf[256]{};
    const bool focused = gameWindowFocused();

    if (sdl.keyState) {
        int numKeys = 0;
        const unsigned char* state = sdl.keyState(&numKeys);
        if (state && numKeys > 0) {
            for (const auto& pair : sdl.map) {
                if (pair.sdlScancode < numKeys && state[pair.sdlScancode] != 0)
                    keyBuf[pair.lwjglCode] = 1;
            }
        }
    }
    for (const auto& pair : vkMap) {
        if ((GetAsyncKeyState(pair.vk) & 0x8000) != 0)
            keyBuf[pair.lwjglCode] = 1;
    }
    env->SetByteArrayRegion(keyOut, 0, 256, keyBuf);

    jint mouseBuf[6]{};
    int dx = 0, dy = 0;
    const HWND fg = focused ? GetForegroundWindow() : nullptr;
    if (mouseCaptured && fg) {
        RECT rc{};
        POINT pt{};
        if (GetWindowRect(fg, &rc) && GetCursorPos(&pt)) {
            const int cx = (rc.left + rc.right) / 2;
            const int cy = (rc.top + rc.bottom) / 2;
            if (capturePrimeFrames < 3) {
                SetCursorPos(cx, cy);
                capturePrimeFrames++;
            } else {
                const int rawDx = pt.x - cx;
                const int rawDy = pt.y - cy;
                if (rawDx != 0 || rawDy != 0)
                    SetCursorPos(cx, cy);
                if (std::abs(rawDx) <= 300 && std::abs(rawDy) <= 300) {
                    dx = rawDx;
                    dy = rawDy;
                }
            }
            mouseBuf[0] = (rc.right - rc.left) / 2;
            mouseBuf[1] = (rc.bottom - rc.top) / 2;
        }
        int buttons = 0;
        if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) buttons |= (1 << 0);
        if ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) buttons |= (1 << 1);
        if ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0) buttons |= (1 << 2);
        if ((GetAsyncKeyState(VK_XBUTTON1) & 0x8000) != 0) buttons |= (1 << 3);
        if ((GetAsyncKeyState(VK_XBUTTON2) & 0x8000) != 0) buttons |= (1 << 4);
        mouseBuf[2] = buttons;
    } else {
        capturePrimeFrames = 0;
        int buttons = 0;
        if (sdl.mouseState) {
            int mx = 0, my = 0;
            const uint32_t mask = sdl.mouseState(&mx, &my);
            mouseBuf[0] = mx;
            mouseBuf[1] = my;
            if (mask & (1u << 0)) buttons |= (1 << 0);
            if (mask & (1u << 2)) buttons |= (1 << 1);
            if (mask & (1u << 1)) buttons |= (1 << 2);
            if (mask & (1u << 3)) buttons |= (1 << 3);
            if (mask & (1u << 4)) buttons |= (1 << 4);
        }
        POINT pt{};
        if (GetCursorPos(&pt)) {
            if (fg) ScreenToClient(fg, &pt);
            mouseBuf[0] = pt.x;
            mouseBuf[1] = pt.y;
        }
        if (focused) {
            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) buttons |= (1 << 0);
            if ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) buttons |= (1 << 1);
            if ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0) buttons |= (1 << 2);
            if ((GetAsyncKeyState(VK_XBUTTON1) & 0x8000) != 0) buttons |= (1 << 3);
            if ((GetAsyncKeyState(VK_XBUTTON2) & 0x8000) != 0) buttons |= (1 << 4);
        }
        mouseBuf[2] = buttons;
    }
    mouseBuf[3] = 0;
    mouseBuf[4] = dx;
    mouseBuf[5] = dy;
    env->SetIntArrayRegion(mouseOut, 0, 6, mouseBuf);
    return JNI_TRUE;
}
}

bool bindNativeInput(JNIEnv* env)
{
    const jclass cls = env->FindClass("pzre/bridge/NativeInput");
    if (!cls)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("pollNative"), const_cast<char*>("([B[I)Z"), reinterpret_cast<void*>(pollNative)},
        {const_cast<char*>("setMouseCaptureNative"), const_cast<char*>("(Z)V"), reinterpret_cast<void*>(setMouseCaptureNative)},
        {const_cast<char*>("syncHiddenGlfwWindowNative"), const_cast<char*>("(JZIII)V"), reinterpret_cast<void*>(syncHiddenGlfwWindowNative)}
    };
    const bool ok = env->RegisterNatives(cls, methods, 3) == JNI_OK;
    if (ok) {
        if (const jmethodID mark = env->GetStaticMethodID(cls, "markBound", "()V"))
            env->CallStaticVoidMethod(cls, mark);
    }
    env->DeleteLocalRef(cls);
    return ok;
}
}
