#include "context_menu.hpp"
#include "lua_ui_assets.hpp"
#include "model_preview.hpp"
#include "runtime.hpp"
#include "runtime_performance.hpp"
#include "ui_vulkan.hpp"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <jni.h>
#include <mutex>
#include <string>
#include <unordered_map>

namespace pzre {
bool offerModClick(int screenX, int screenY, int phase);
namespace {
std::mutex viewpointOverlayMutex;
std::vector<uint8_t> viewpointOverlayRgba;
int viewpointOverlayWidth = 0;
int viewpointOverlayHeight = 0;
uint64_t viewpointOverlayGeneration = 0;
bool viewpointOverlayOpaque3d = false;
std::atomic<bool> viewpointVulkanActive{false};

void JNICALL submitViewpointFrame(JNIEnv* env, jclass, jobject buffer, jint w, jint h, jboolean opaque3d) noexcept
{
    if (!buffer || w <= 0 || h <= 0)
        return;
    const auto* data = static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffer));
    const jlong capacity = env->GetDirectBufferCapacity(buffer);
    const size_t expected = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    if (!data || capacity < static_cast<jlong>(expected))
        return;
    try {
        const std::lock_guard<std::mutex> lock(viewpointOverlayMutex);
        viewpointOverlayRgba.assign(data, data + expected);
        viewpointOverlayWidth = w;
        viewpointOverlayHeight = h;
        viewpointOverlayOpaque3d = opaque3d != JNI_FALSE;
        ++viewpointOverlayGeneration;
    } catch (...) {}
}

void JNICALL clearViewpointFrame(JNIEnv*, jclass) noexcept
{
    const std::lock_guard<std::mutex> lock(viewpointOverlayMutex);
    if (!viewpointOverlayRgba.empty()) {
        viewpointOverlayRgba.clear();
        viewpointOverlayWidth = 0;
        viewpointOverlayHeight = 0;
        viewpointOverlayOpaque3d = false;
        ++viewpointOverlayGeneration;
    }
    viewpointVulkanActive.store(false, std::memory_order_release);
}

void blitViewpointOverlay(unsigned char* dstBits, int dstW, int dstH, int dstPitch,
    const uint8_t* srcRgba, int srcW, int srcH) noexcept
{
    if (!srcRgba || srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0)
        return;
    for (int dy = 0; dy < dstH; ++dy) {
        // OpenGL glReadPixels is bottom-up; DIB section is top-down.
        const int sy = srcH - 1 - (dy * srcH) / dstH;
        const uint8_t* srcRow = srcRgba + static_cast<size_t>(sy) * static_cast<size_t>(srcW) * 4u;
        unsigned char* dstRow = dstBits + static_cast<size_t>(dy) * static_cast<size_t>(dstPitch);
        for (int dx = 0; dx < dstW; ++dx) {
            const int sx = (dx * srcW) / dstW;
            const uint8_t* sp = srcRow + static_cast<size_t>(sx) * 4u;
            const unsigned int a = sp[3];
            if (a == 0)
                continue;
            unsigned char* dp = dstRow + static_cast<size_t>(dx) * 4u;
            if (a == 255) {
                dp[0] = sp[2];
                dp[1] = sp[1];
                dp[2] = sp[0];
                dp[3] = 255;
            } else {
                dp[0] = static_cast<unsigned char>((sp[2] * a + 127) / 255);
                dp[1] = static_cast<unsigned char>((sp[1] * a + 127) / 255);
                dp[2] = static_cast<unsigned char>((sp[0] * a + 127) / 255);
                dp[3] = static_cast<unsigned char>(a);
            }
        }
    }
}
constexpr int rowHeight = 26;
constexpr int rowPad = 16;
constexpr COLORREF ink = RGB(20, 18, 16);
constexpr COLORREF bone = RGB(230, 220, 200);
constexpr COLORREF muted = RGB(154, 143, 122);
constexpr COLORREF hover = RGB(58, 42, 34);
constexpr COLORREF accent = RGB(196, 69, 54);

struct MenuState {
    HWND window = nullptr;
    HFONT font = nullptr;
    std::vector<MenuEntry> rows;
    int hover = -1;
    int childHover = -1;
    int scroll = 0;
    int columnWidth = 180;
    int childWidth = 0;
    int pending = -1;
    int clickRow = -1;
    bool rightDown = false;
    bool leftDown = false;
    bool escapeDown = false;
    bool primed = false;
    bool notice = false;
    unsigned long long noticeUntil = 0;
    std::vector<std::vector<MenuEntry>> history;
};

MenuState& menu()
{
    static MenuState state;
    return state;
}

int textWidth(HDC dc, const std::wstring& text)
{
    SIZE size{};
    if (!GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size))
        return 80;
    return size.cx;
}

int columnWidth(const std::vector<MenuEntry>& rows)
{
    HDC dc = GetDC(nullptr);
    HFONT previous = static_cast<HFONT>(SelectObject(dc, menu().font));
    int width = 160;
    for (const auto& row : rows)
        width = std::max(width, textWidth(dc, row.label) + rowPad * 2 + 8);
    SelectObject(dc, previous);
    ReleaseDC(nullptr, dc);
    return std::min(width, 480);
}

RECT menuRect()
{
    RECT rect{};
    if (menu().window)
        GetWindowRect(menu().window, &rect);
    return rect;
}

bool cursorInside()
{
    POINT cursor{};
    RECT rect = menuRect();
    return menu().window && IsWindowVisible(menu().window) && GetCursorPos(&cursor) && PtInRect(&rect, cursor);
}

int visibleRows(int count, int monitorHeight)
{
    const int fit = std::max(1, (monitorHeight - 48) / rowHeight);
    return std::min(count, fit);
}

void layout(int x, int y)
{
    auto& state = menu();
    state.columnWidth = columnWidth(state.rows);
    const bool children = state.hover >= 0 && state.hover < static_cast<int>(state.rows.size()) &&
        !state.rows[static_cast<size_t>(state.hover)].children.empty();
    state.childWidth = children ? columnWidth(state.rows[static_cast<size_t>(state.hover)].children) : 0;
    const int width = state.columnWidth + state.childWidth;
    const int shown = visibleRows(static_cast<int>(state.rows.size()), GetSystemMetrics(SM_CYSCREEN));
    const int height = shown * rowHeight + 8;
    POINT origin{x, y};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof info;
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (GetMonitorInfoW(monitor, &info))
        work = info.rcWork;
    if (origin.x + width > work.right)
        origin.x = std::max(work.left, work.right - width);
    if (origin.y + height > work.bottom)
        origin.y = std::max(work.top, work.bottom - height);
    state.scroll = std::min(state.scroll, std::max(0, static_cast<int>(state.rows.size()) - shown));
    SetWindowPos(state.window, HWND_TOPMOST, origin.x, origin.y, width, height,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void hideMenu()
{
    auto& state = menu();
    if (state.window)
        ShowWindow(state.window, SW_HIDE);
    state.rows.clear();
    state.history.clear();
    state.hover = -1;
    state.childHover = -1;
    state.scroll = 0;
}

void flattenWrappers(std::vector<MenuEntry>& rows)
{
    bool nested = false;
    for (const auto& row : rows) {
        if (!row.children.empty() && row.action < 0)
            nested = true;
    }
    if (!nested)
        return;
    std::vector<MenuEntry> flat;
    for (auto& row : rows) {
        if (!row.children.empty() && row.action < 0) {
            for (auto& child : row.children)
                flat.push_back(std::move(child));
        }
        else
            flat.push_back(std::move(row));
    }
    rows = std::move(flat);
}

struct WindowSearch {
    HWND hwnd = nullptr;
    int area = 0;
};

BOOL CALLBACK findGameWindow(HWND hwnd, LPARAM param)
{
    auto* search = reinterpret_cast<WindowSearch*>(param);
    DWORD process = 0;
    GetWindowThreadProcessId(hwnd, &process);
    if (process != GetCurrentProcessId() || !IsWindowVisible(hwnd))
        return TRUE;
    wchar_t name[64]{};
    GetClassNameW(hwnd, name, 64);
    if (lstrcmpW(name, L"PzreModMenu") == 0 || lstrcmpW(name, L"PzreModDraw") == 0)
        return TRUE;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect))
        return TRUE;
    const int area = static_cast<int>(rect.right - rect.left) * static_cast<int>(rect.bottom - rect.top);
    if (area > search->area) {
        search->area = area;
        search->hwnd = hwnd;
    }
    return TRUE;
}

void raiseGameWindow()
{
    const HMODULE sdl = GetModuleHandleW(L"SDL2.dll");
    if (!sdl)
        return;
    using Focus = void* (*)();
    using Flags = unsigned (*)(void*);
    using SetFull = int (*)(void*, unsigned);
    const auto focus = reinterpret_cast<Focus>(GetProcAddress(sdl, "SDL_GetKeyboardFocus"));
    const auto mouse = reinterpret_cast<Focus>(GetProcAddress(sdl, "SDL_GetMouseFocus"));
    const auto flagsOf = reinterpret_cast<Flags>(GetProcAddress(sdl, "SDL_GetWindowFlags"));
    const auto setFull = reinterpret_cast<SetFull>(GetProcAddress(sdl, "SDL_SetWindowFullscreen"));
    void* window = focus ? focus() : nullptr;
    if (!window && mouse)
        window = mouse();
    if (!window || !flagsOf || !setFull)
        return;
    const unsigned flags = flagsOf(window);
    constexpr unsigned exclusive = 0x1u;
    constexpr unsigned desktop = 0x1000u;
    if ((flags & exclusive) != 0 && (flags & desktop) == 0)
        setFull(window, exclusive | desktop);
}

void ownMenu()
{
    WindowSearch search;
    EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
    if (search.hwnd && menu().window)
        SetWindowLongPtrW(menu().window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(search.hwnd));
}

void keepGameFocused()
{
    WindowSearch search;
    EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
    if (search.hwnd && GetForegroundWindow() != search.hwnd)
        SetForegroundWindow(search.hwnd);
}

bool rightButton()
{
    if ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0)
        return true;
    const HMODULE sdl = GetModuleHandleW(L"SDL2.dll");
    using Mouse = unsigned (*)(int*, int*);
    const auto mouse = sdl ? reinterpret_cast<Mouse>(GetProcAddress(sdl, "SDL_GetMouseState")) : nullptr;
    int x = 0;
    int y = 0;
    return mouse && (mouse(&x, &y) & 4u) != 0;
}

void showMenu(std::vector<MenuEntry> rows)
{
    auto& state = menu();
    state.notice = false;
    state.history.clear();
    flattenWrappers(rows);
    state.rows = std::move(rows);
    state.hover = -1;
    state.childHover = -1;
    state.scroll = 0;
    raiseGameWindow();
    ownMenu();
    POINT cursor{};
    GetCursorPos(&cursor);
    layout(static_cast<int>(cursor.x), static_cast<int>(cursor.y));
    InvalidateRect(state.window, nullptr, FALSE);
}

int rowAt(int x, int y)
{
    auto& state = menu();
    if (y < 4)
        return -1;
    const int index = state.scroll + (y - 4) / rowHeight;
    const bool child = x >= state.columnWidth && state.childWidth > 0;
    if (!child) {
        if (index < 0 || index >= static_cast<int>(state.rows.size()))
            return -1;
        return index;
    }
    if (state.hover < 0 || state.hover >= static_cast<int>(state.rows.size()))
        return -1;
    const int childIndex = (y - 4) / rowHeight;
    const auto& children = state.rows[static_cast<size_t>(state.hover)].children;
    if (childIndex < 0 || childIndex >= static_cast<int>(children.size()))
        return -1;
    return 1000 + childIndex;
}

void paintMenu(HWND window)
{
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HBRUSH background = CreateSolidBrush(ink);
    FillRect(dc, &client, background);
    DeleteObject(background);
    auto& state = menu();
    HFONT previous = static_cast<HFONT>(SelectObject(dc, state.font));
    SetBkMode(dc, TRANSPARENT);
    const int shown = std::max(1, static_cast<int>(client.bottom - 8) / rowHeight);
    auto drawColumn = [&](const std::vector<MenuEntry>& rows, int left, int width, int selected, int scroll) {
        for (int i = 0; i < shown; ++i) {
            const int index = scroll + i;
            if (index < 0 || index >= static_cast<int>(rows.size()))
                break;
            const auto& row = rows[static_cast<size_t>(index)];
            RECT area{left, 4 + i * rowHeight, left + width, 4 + (i + 1) * rowHeight};
            if (index == selected) {
                HBRUSH mark = CreateSolidBrush(hover);
                FillRect(dc, &area, mark);
                DeleteObject(mark);
                RECT bar = area;
                bar.right = bar.left + 3;
                HBRUSH stripe = CreateSolidBrush(accent);
                FillRect(dc, &bar, stripe);
                DeleteObject(stripe);
            }
            SetTextColor(dc, row.enabled ? bone : muted);
            RECT text = area;
            text.left += rowPad;
            text.right -= 8;
            DrawTextW(dc, row.label.c_str(), static_cast<int>(row.label.size()), &text,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            if (!row.children.empty() && width == state.columnWidth) {
                RECT arrow = area;
                arrow.left = arrow.right - 16;
                DrawTextW(dc, L">", 1, &arrow, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
    };
    const int selected = state.hover;
    drawColumn(state.rows, 0, state.columnWidth, selected, state.scroll);
    if (state.childWidth > 0 && selected >= 0 && selected < static_cast<int>(state.rows.size()))
        drawColumn(state.rows[static_cast<size_t>(selected)].children, state.columnWidth, state.childWidth,
            state.childHover, 0);
    SelectObject(dc, previous);
    EndPaint(window, &paint);
}

LRESULT CALLBACK menuProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
        case WM_PAINT:
            paintMenu(window);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            auto& state = menu();
            const int row = rowAt(static_cast<int>(static_cast<short>(LOWORD(lparam))),
                static_cast<int>(static_cast<short>(HIWORD(lparam))));
            if (row >= 1000) {
                const int nextChild = row - 1000;
                if (nextChild != state.childHover) {
                    state.childHover = nextChild;
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
            if (row != state.hover) {
                state.hover = row;
                state.childHover = -1;
                RECT rect = menuRect();
                layout(rect.left, rect.top);
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            auto& state = menu();
            const int row = rowAt(static_cast<int>(static_cast<short>(LOWORD(lparam))),
                static_cast<int>(static_cast<short>(HIWORD(lparam))));
            const MenuEntry* entry = nullptr;
            if (row >= 1000 && state.hover >= 0 && state.hover < static_cast<int>(state.rows.size())) {
                const auto& children = state.rows[static_cast<size_t>(state.hover)].children;
                const int child = row - 1000;
                if (child >= 0 && child < static_cast<int>(children.size()))
                    entry = &children[static_cast<size_t>(child)];
            }
            else if (row >= 0 && row < static_cast<int>(state.rows.size()))
                entry = &state.rows[static_cast<size_t>(row)];
            if (entry && entry->enabled && entry->action >= 0 && entry->children.empty())
                state.pending = entry->action;
            return 0;
        }
        case WM_MOUSEWHEEL: {
            auto& state = menu();
            const RECT rect = menuRect();
            const int shown = std::max(1, static_cast<int>(rect.bottom - rect.top - 8) / rowHeight);
            const int delta = GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -1 : 1;
            state.scroll = std::clamp(state.scroll + delta, 0,
                std::max(0, static_cast<int>(state.rows.size()) - shown));
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        default:
            return DefWindowProcW(window, message, wparam, lparam);
    }
}

HHOOK mouseHook = nullptr;

LRESULT CALLBACK eatMenuClick(int code, WPARAM wparam, LPARAM lparam)
{
    if (code >= 0 && (wparam == WM_LBUTTONDOWN || wparam == WM_LBUTTONUP || wparam == WM_LBUTTONDBLCLK || wparam == WM_MOUSEMOVE)) {
        auto& state = menu();
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam);
        if (state.window && IsWindowVisible(state.window) && info) {
            const RECT rect = menuRect();
            if (PtInRect(&rect, info->pt)) {
                if (wparam == WM_LBUTTONUP) {
                    POINT local = info->pt;
                    ScreenToClient(state.window, &local);
                    state.clickRow = rowAt(local.x, local.y);
                }
                return 1;
            }
        }
        if (info && !nativeUiHooksAvailable()) {
            int phase = 3;
            if (wparam == WM_LBUTTONDOWN || wparam == WM_LBUTTONDBLCLK)
                phase = 1;
            else if (wparam == WM_LBUTTONUP)
                phase = 2;
            if (offerModClick(info->pt.x, info->pt.y, phase) && phase != 3)
                return 1;
        }
    }
    return CallNextHookEx(mouseHook, code, wparam, lparam);
}

void ensureModMouseHook()
{
    if (!mouseHook)
        mouseHook = SetWindowsHookExW(WH_MOUSE_LL, eatMenuClick, nullptr, 0);
}

void ensureWindow()
{
    auto& state = menu();
    if (state.window)
        return;
    ensureModMouseHook();
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = menuProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"PzreModMenu";
    windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassW(&windowClass);
    state.font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    state.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"PzreModMenu",
        L"", WS_POPUP, 0, 0, 180, rowHeight, nullptr, nullptr, windowClass.hInstance, nullptr);
}

void trackPointer()
{
    auto& state = menu();
    if (!state.window || !IsWindowVisible(state.window))
        return;
    POINT cursor{};
    if (!GetCursorPos(&cursor))
        return;
    ScreenToClient(state.window, &cursor);
    const int row = rowAt(cursor.x, cursor.y);
    if (row >= 1000) {
        const int nextChild = row - 1000;
        if (nextChild != state.childHover) {
            state.childHover = nextChild;
            InvalidateRect(state.window, nullptr, FALSE);
        }
        return;
    }
    if (row != state.hover) {
        state.hover = row;
        state.childHover = -1;
        RECT rect = menuRect();
        layout(rect.left, rect.top);
        InvalidateRect(state.window, nullptr, FALSE);
    }
}

const MenuEntry* entryUnderCursor()
{
    auto& state = menu();
    POINT cursor{};
    if (!state.window || !GetCursorPos(&cursor))
        return nullptr;
    ScreenToClient(state.window, &cursor);
    const int row = rowAt(cursor.x, cursor.y);
    if (row >= 1000 && state.hover >= 0 && state.hover < static_cast<int>(state.rows.size())) {
        const auto& children = state.rows[static_cast<size_t>(state.hover)].children;
        const int child = row - 1000;
        if (child >= 0 && child < static_cast<int>(children.size()))
            return &children[static_cast<size_t>(child)];
    }
    else if (row >= 0 && row < static_cast<int>(state.rows.size()))
        return &state.rows[static_cast<size_t>(row)];
    return nullptr;
}

void openChildren(const MenuEntry& entry)
{
    auto& state = menu();
    std::vector<MenuEntry> children = entry.children;
    state.history.push_back(state.rows);
    MenuEntry back;
    back.label = L"Back";
    back.action = -2;
    children.insert(children.begin(), std::move(back));
    state.rows = std::move(children);
    state.hover = -1;
    state.childHover = -1;
    state.scroll = 0;
    RECT rect = menuRect();
    layout(rect.left, rect.top);
}

void restoreMenu()
{
    auto& state = menu();
    if (state.history.empty())
        return;
    state.rows = std::move(state.history.back());
    state.history.pop_back();
    state.hover = -1;
    state.childHover = -1;
    state.scroll = 0;
    RECT rect = menuRect();
    layout(rect.left, rect.top);
}

}

std::wstring menuLabel(std::string_view text)
{
    if (text.empty())
        return L"Option";
    const int chars = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (chars <= 0)
        return L"Option";
    std::wstring wide(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), chars);
    return wide;
}

void serviceModMenu(const std::function<std::vector<MenuEntry>()>& build,
    const std::function<void(int)>& choose, const std::function<void()>& dismiss)
{
    ensureWindow();
    auto& state = menu();
    const bool right = rightButton();
    const bool left = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool escape = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    if (!state.primed) {
        state.rightDown = right;
        state.leftDown = left;
        state.escapeDown = escape;
        state.primed = true;
        return;
    }
    const bool leftEdge = left && !state.leftDown;
    const bool leftUp = !left && state.leftDown;
    const bool escapeEdge = escape && !state.escapeDown;
    state.rightDown = right;
    state.leftDown = left;
    state.escapeDown = escape;
    const int choice = state.pending;
    state.pending = -1;
    const bool open = state.window && IsWindowVisible(state.window);
    if (state.notice && GetTickCount64() > state.noticeUntil) {
        state.notice = false;
        if (open && !right) {
            hideMenu();
            dismiss();
            return;
        }
    }
    if (open)
        trackPointer();
    const int clicked = state.clickRow;
    state.clickRow = -1;
    if (open && clicked != -1) {
        const MenuEntry* entry = nullptr;
        if (clicked >= 1000 && state.hover >= 0 && state.hover < static_cast<int>(state.rows.size())) {
            const auto& children = state.rows[static_cast<size_t>(state.hover)].children;
            const int child = clicked - 1000;
            if (child >= 0 && child < static_cast<int>(children.size()))
                entry = &children[static_cast<size_t>(child)];
        }
        else if (clicked >= 0 && clicked < static_cast<int>(state.rows.size()))
            entry = &state.rows[static_cast<size_t>(clicked)];
        keepGameFocused();
        if (entry && entry->action == -2) {
            restoreMenu();
            return;
        }
        if (entry && !entry->children.empty()) {
            openChildren(*entry);
            return;
        }
        if (entry && entry->enabled && entry->action >= 0) {
            const int action = entry->action;
            hideMenu();
            choose(action);
        }
        return;
    }
    if (choice >= 0) {
        hideMenu();
        choose(choice);
        return;
    }
    if (open && leftUp && cursorInside()) {
        const MenuEntry* entry = entryUnderCursor();
        keepGameFocused();
        if (entry && entry->action == -2) {
            restoreMenu();
            return;
        }
        if (entry && !entry->children.empty()) {
            openChildren(*entry);
            return;
        }
        if (entry && entry->enabled && entry->action >= 0) {
            const int action = entry->action;
            hideMenu();
            choose(action);
        }
        return;
    }
    if (open && (escapeEdge || (leftEdge && !cursorInside()))) {
        hideMenu();
        dismiss();
        return;
    }
    consumeForkContextMenu();
    (void)build;
}

void showModNotice()
{
    raiseGameWindow();
    ensureWindow();
    auto& state = menu();
    state.notice = true;
    state.noticeUntil = GetTickCount64() + 15000;
    MenuEntry title;
    title.label = L"Common Sense is loaded";
    title.enabled = false;
    MenuEntry hint;
    hint.label = L"Mod actions open with the world menu";
    hint.enabled = false;
    state.rows.clear();
    state.rows.push_back(std::move(title));
    state.rows.push_back(std::move(hint));
    state.hover = -1;
    state.childHover = -1;
    state.scroll = 0;
    ownMenu();
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    MONITORINFO info{};
    info.cbSize = sizeof info;
    if (GetMonitorInfoW(MonitorFromWindow(state.window, MONITOR_DEFAULTTONEAREST), &info))
        work = info.rcWork;
    const int width = 460;
    const int x = static_cast<int>(work.left) + (static_cast<int>(work.right - work.left) - width) / 2;
    layout(x, static_cast<int>(work.top) + 36);
    InvalidateRect(state.window, nullptr, FALSE);
    noteLoad("menu", "notice", true, "shown");
}

void showModResult(const std::wstring& text)
{
    ensureWindow();
    auto& state = menu();
    state.notice = true;
    state.noticeUntil = GetTickCount64() + 8000;
    state.history.clear();
    MenuEntry row;
    row.label = text.empty() ? L"That action did not run." : text;
    row.enabled = false;
    state.rows.clear();
    state.rows.push_back(std::move(row));
    state.hover = -1;
    state.childHover = -1;
    state.scroll = 0;
    POINT cursor{};
    GetCursorPos(&cursor);
    const int width = columnWidth(state.rows);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof info;
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (GetMonitorInfoW(monitor, &info))
        work = info.rcWork;
    const int mid = static_cast<int>(work.left + work.right) / 2;
    const int x = cursor.x < mid
        ? static_cast<int>(work.right) - width - 20
        : static_cast<int>(work.left) + 20;
    layout(x, cursor.y - 8);
    InvalidateRect(state.window, nullptr, FALSE);
}

namespace {
struct PanelWindow {
    HWND window = nullptr;
    std::vector<ModPanel> panels;
    int noted = -1;
};

PanelWindow& panels()
{
    static PanelWindow state;
    return state;
}

void paintPanels(HWND window)
{
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HBRUSH clear = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &client, clear);
    DeleteObject(clear);
    auto& state = panels();
    HFONT previous = static_cast<HFONT>(SelectObject(dc, menu().font));
    SetBkMode(dc, TRANSPARENT);
    for (const auto& panel : state.panels) {
        RECT area{panel.x, panel.y, panel.x + panel.width, panel.y + panel.height};
        HBRUSH fill = CreateSolidBrush(ink);
        FillRect(dc, &area, fill);
        DeleteObject(fill);
        RECT bar = area;
        bar.bottom = bar.top + 3;
        HBRUSH stripe = CreateSolidBrush(accent);
        FillRect(dc, &bar, stripe);
        DeleteObject(stripe);
        SetTextColor(dc, bone);
        RECT text = area;
        text.left += 10;
        text.top += 8;
        const std::wstring& title = panel.title.empty() ? std::wstring(L"Mod") : panel.title;
        DrawTextW(dc, title.c_str(), static_cast<int>(title.size()), &text,
            DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    }
    SelectObject(dc, previous);
    EndPaint(window, &paint);
}

LRESULT CALLBACK panelProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_PAINT) {
        paintPanels(window);
        return 0;
    }
    if (message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(window, message, wparam, lparam);
}
}

void showModPanels(const std::vector<ModPanel>& next)
{
    ensureWindow();
    auto& state = panels();
    if (!state.window) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = panelProc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = L"PzreModPanels";
        RegisterClassW(&windowClass);
        state.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
            L"PzreModPanels", L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, windowClass.hInstance, nullptr);
        SetLayeredWindowAttributes(state.window, RGB(0, 0, 0), 0, LWA_COLORKEY);
    }
    if (next.empty()) {
        ShowWindow(state.window, SW_HIDE);
        state.panels.clear();
        return;
    }
    state.panels = next;
    WindowSearch search;
    EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
    RECT game{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (search.hwnd)
        GetWindowRect(search.hwnd, &game);
    SetWindowPos(state.window, HWND_TOPMOST, game.left, game.top, game.right - game.left, game.bottom - game.top,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(state.window, nullptr, FALSE);
    const int count = static_cast<int>(next.size());
    if (count != state.noted) {
        state.noted = count;
        noteLoad("menu", "panels", true, std::to_string(count).c_str());
    }
}

namespace {
struct HotbarWindow {
    HWND window = nullptr;
    std::vector<std::wstring> slots;
    int pending = -1;
    bool noted = false;
};

HotbarWindow& bridgeHotbar()
{
    static HotbarWindow state;
    return state;
}

void paintHotbar(HWND window)
{
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HBRUSH background = CreateSolidBrush(ink);
    FillRect(dc, &client, background);
    DeleteObject(background);
    auto& state = bridgeHotbar();
    HFONT previous = static_cast<HFONT>(SelectObject(dc, menu().font));
    SetBkMode(dc, TRANSPARENT);
    const int count = static_cast<int>(state.slots.size());
    const int slotWidth = count > 0 ? std::max(1, static_cast<int>(client.right) / count) : client.right;
    for (int index = 0; index < count; ++index) {
        RECT area{index * slotWidth + 4, 6, (index + 1) * slotWidth - 4, client.bottom - 6};
        HBRUSH fill = CreateSolidBrush(RGB(24, 24, 24));
        FillRect(dc, &area, fill);
        DeleteObject(fill);
        HPEN edge = CreatePen(PS_SOLID, 1, RGB(210, 210, 210));
        HGDIOBJ oldPen = SelectObject(dc, edge);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, area.left, area.top, area.right, area.bottom);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(edge);
        SetTextColor(dc, RGB(240, 240, 240));
        DrawTextW(dc, state.slots[static_cast<size_t>(index)].c_str(), -1, &area,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    SelectObject(dc, previous);
    EndPaint(window, &paint);
}

LRESULT CALLBACK hotbarProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_PAINT) {
        paintHotbar(window);
        return 0;
    }
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_LBUTTONUP) {
        auto& state = bridgeHotbar();
        const int count = static_cast<int>(state.slots.size());
        RECT client{};
        GetClientRect(window, &client);
        const int slotWidth = count > 0 ? std::max(1, static_cast<int>(client.right) / count) : 1;
        const int index = static_cast<int>(static_cast<short>(LOWORD(lparam))) / slotWidth;
        if (index >= 0 && index < count)
            state.pending = index;
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
}

void showBridgeHotbar(const std::vector<std::wstring>& slots)
{
    ensureWindow();
    auto& state = bridgeHotbar();
    if (!state.window) {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = hotbarProc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = L"PzreBridgeHotbar";
        RegisterClassW(&windowClass);
        state.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"PzreBridgeHotbar", L"", WS_POPUP, 0, 0, 480, 64, nullptr, nullptr, windowClass.hInstance, nullptr);
    }
    if (slots.empty()) {
        ShowWindow(state.window, SW_HIDE);
        return;
    }
    state.slots = slots;
    WindowSearch search;
    EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
    RECT game{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (search.hwnd)
        GetWindowRect(search.hwnd, &game);
    const int width = std::min(static_cast<int>(game.right - game.left) - 80, 140 * static_cast<int>(slots.size()));
    const int x = game.left + (static_cast<int>(game.right - game.left) - width) / 2;
    const int y = game.bottom - 110;
    SetWindowPos(state.window, HWND_TOPMOST, x, y, width, 72, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(state.window, nullptr, FALSE);
    if (!state.noted) {
        state.noted = true;
        noteLoad("menu", "hotbar", true, "bridge");
    }
}

int takeBridgeHotbarClick()
{
    auto& state = bridgeHotbar();
    const int slot = state.pending;
    state.pending = -1;
    return slot;
}

namespace {
struct Bitmap {
    std::vector<unsigned char> pixels;
    int width = 0;
    int height = 0;
};

int channel(float value)
{
    if (value < 0.f)
        return 0;
    if (value > 1.f)
        return 255;
    return static_cast<int>(value * 255.f + 0.5f);
}

void blend(unsigned char* pixel, int red, int green, int blue, int alpha)
{
    const int inverse = 255 - alpha;
    pixel[0] = static_cast<unsigned char>((blue * alpha + pixel[0] * inverse) / 255);
    pixel[1] = static_cast<unsigned char>((green * alpha + pixel[1] * inverse) / 255);
    pixel[2] = static_cast<unsigned char>((red * alpha + pixel[2] * inverse) / 255);
    pixel[3] = static_cast<unsigned char>(alpha + (pixel[3] * inverse) / 255);
}

const Bitmap* loadBitmap(const std::wstring& relative, const std::wstring& atlasFile)
{
    static std::unordered_map<std::wstring, Bitmap> cache;
    const bool atlas = !atlasFile.empty();
    const std::wstring key = atlas ? L"atlas::" + atlasFile : relative;
    const auto found = cache.find(key);
    if (found != cache.end())
        return found->second.width > 0 ? &found->second : nullptr;
    Bitmap image;
    const auto file = atlas ? std::optional<std::wstring>(atlasFile) : findMediaFile(relative);
    if (!file) {
        cache.emplace(key, Bitmap{});
        return nullptr;
    }
    const HRESULT started = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(file->c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        UINT width = 0;
        UINT height = 0;
        if (SUCCEEDED(converter->GetSize(&width, &height)) && width > 0 && height > 0 &&
            width <= 4096 && height <= (atlas ? 65535U : 4096U)) {
            const size_t bytes = static_cast<size_t>(width) * height * 4;
            // The baked item sheet grows vertically when Workshop items add icons.
            const size_t maximumBytes = (atlas ? 128u : 64u) * 1024 * 1024;
            if (bytes <= maximumBytes) {
                image.pixels.resize(bytes);
                if (SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(bytes), image.pixels.data()))) {
                    image.width = static_cast<int>(width);
                    image.height = static_cast<int>(height);
                } else {
                    image = {};
                }
            }
        }
    }
    if (converter)
        converter->Release();
    if (frame)
        frame->Release();
    if (decoder)
        decoder->Release();
    if (factory)
        factory->Release();
    if (SUCCEEDED(started))
        CoUninitialize();
    const bool usable = image.width > 0;
    const Bitmap& stored = cache.emplace(key, std::move(image)).first->second;
    if (atlasFile == nativeUiAtlasImage && usable)
        noteLoad("ui", "native-atlas", true, "data/textures/ui/game_ui.png");
    return usable ? &stored : nullptr;
}

RECT drawBounds(int width, int height, const ModDraw& command, int x, int y, int w, int h)
{
    const auto end = [](int start, int span, int limit) {
        return static_cast<LONG>(std::clamp<int64_t>(static_cast<int64_t>(start) + span, 0, limit));
    };
    RECT bounds{std::clamp(x, 0, width), std::clamp(y, 0, height), end(x, w, width), end(y, h, height)};
    if (const auto& clip = command.clip) {
        bounds.left = std::max(bounds.left, static_cast<LONG>(clip->x));
        bounds.top = std::max(bounds.top, static_cast<LONG>(clip->y));
        bounds.right = std::min(bounds.right, end(clip->x, clip->width, width));
        bounds.bottom = std::min(bounds.bottom, end(clip->y, clip->height, height));
    }
    return bounds;
}

bool paintLine(unsigned char* bits, int pitch, int width, int height, const ModDraw& command)
{
    const auto bounds = drawBounds(width, height, command, 0, 0, width, height);
    const int alpha = channel(command.a);
    if (!alpha || bounds.left >= bounds.right || bounds.top >= bounds.bottom)
        return false;
    const int red = channel(command.r), green = channel(command.g), blue = channel(command.b);
    const bool horizontal = std::abs(command.w) >= std::abs(command.h);
    const int major = horizontal ? command.x : command.y;
    const int minor = horizontal ? command.y : command.x;
    const int step = horizontal ? command.w : command.h;
    const int rise = horizontal ? command.h : command.w;
    const int first = std::max(static_cast<int>(horizontal ? bounds.left : bounds.top), std::min(major, major + step));
    const int last = std::min(static_cast<int>(horizontal ? bounds.right : bounds.bottom) - 1, std::max(major, major + step));
    const int low = horizontal ? bounds.top : bounds.left;
    const int high = horizontal ? bounds.bottom : bounds.right;
    const double slope = step ? static_cast<double>(rise) / step : 0.0;
    bool painted = false;
    for (int i = first; i <= last; ++i) {
        const auto j = static_cast<int>(std::lround(minor + (i - major) * slope));
        if (j < low || j >= high)
            continue;
        const int x = horizontal ? i : j;
        const int y = horizontal ? j : i;
        blend(bits + static_cast<size_t>(y) * pitch + x * 4, red, green, blue, alpha);
        painted = true;
    }
    return painted;
}

bool paintSector(unsigned char* bits, int pitch, int width, int height, const ModDraw& command)
{
    constexpr double pi = 3.14159265358979323846;
    const auto& sector = command.sector;
    const double radius = std::min(command.w, command.h) * 0.5;
    const int alpha = channel(command.a);
    if (radius <= 0 || alpha == 0 || !std::isfinite(sector.startAngle) ||
        !std::isfinite(sector.sweepAngle) || !std::isfinite(sector.innerRadius) ||
        sector.sweepAngle <= 0 || sector.sweepAngle > pi + 0.00001 ||
        sector.innerRadius < 0 || sector.innerRadius >= radius)
        return false;
    const auto area = drawBounds(width, height, command, command.x, command.y, command.w, command.h);
    const double centerX = command.x + command.w * 0.5;
    const double centerY = command.y + command.h * 0.5;
    const double startX = std::cos(sector.startAngle), startY = std::sin(sector.startAngle);
    const double endAngle = sector.startAngle + sector.sweepAngle;
    const double endX = std::cos(endAngle), endY = std::sin(endAngle);
    const double inner = sector.innerRadius;
    const double minSquared = inner * inner;
    const double maxSquared = radius * radius;
    const int red = channel(command.r), green = channel(command.g), blue = channel(command.b);
    bool painted = false;
    for (LONG row = area.top; row < area.bottom; ++row) {
        const double y = row + 0.5 - centerY;
        const double squaredY = y * y;
        for (LONG column = area.left; column < area.right; ++column) {
            const double x = column + 0.5 - centerX;
            const double squared = x * x + squaredY;
            const double afterStart = startX * y - startY * x;
            const double beforeEnd = x * endY - y * endX;
            if (squared > maxSquared || squared < minSquared || afterStart < 0 || beforeEnd < 0)
                continue;
            const double outerEdge = (maxSquared - squared) / (2 * radius);
            const double innerEdge = inner > 0 ? (squared - minSquared) / (2 * inner) : 1.0;
            const double coverage = std::min({1.0, afterStart, beforeEnd, outerEdge, innerEdge});
            const auto covered = static_cast<int>(alpha * coverage + 0.5);
            if (covered > 0) {
                blend(bits + row * pitch + column * 4, red, green, blue, covered);
                painted = true;
            }
        }
    }
    return painted;
}

std::array<unsigned char, 4> sampleLinear(const Bitmap& image, const ModHit& source, double x, double y)
{
    x = std::clamp(x, 0.0, static_cast<double>(source.width - 1));
    y = std::clamp(y, 0.0, static_cast<double>(source.height - 1));
    const auto left = static_cast<int>(x);
    const auto top = static_cast<int>(y);
    const auto right = std::min(left + 1, source.width - 1);
    const auto bottom = std::min(top + 1, source.height - 1);
    const auto pixel = [&](int px, int py) {
        return image.pixels.data() + (static_cast<size_t>(source.y + py) * image.width + source.x + px) * 4;
    };
    const auto* upperLeft = pixel(left, top);
    const auto* upperRight = pixel(right, top);
    const auto* lowerLeft = pixel(left, bottom);
    const auto* lowerRight = pixel(right, bottom);
    const double xWeight = x - left;
    const double yWeight = y - top;
    std::array<unsigned char, 4> out{};
    for (size_t channel = 0; channel < out.size(); ++channel) {
        const double upper = upperLeft[channel] + (upperRight[channel] - upperLeft[channel]) * xWeight;
        const double lower = lowerLeft[channel] + (lowerRight[channel] - lowerLeft[channel]) * xWeight;
        out[channel] = static_cast<unsigned char>(upper + (lower - upper) * yWeight + 0.5);
    }
    return out;
}

bool paintTextureRegion(unsigned char* bits, int pitch, int width, int height, const ModDraw& command,
    const Bitmap& image, const ModHit& sourceArea)
{
    const auto area = drawBounds(width, height, command, command.x, command.y, command.w, command.h);
    const int tintA = channel(command.a);
    if (IsRectEmpty(&area) || tintA == 0)
        return false;
    if (sourceArea.x < 0 || sourceArea.y < 0 || sourceArea.width <= 0 || sourceArea.height <= 0 ||
        sourceArea.width > image.width - sourceArea.x || sourceArea.height > image.height - sourceArea.y)
        return false;
    const int tintR = channel(command.r);
    const int tintG = channel(command.g);
    const int tintB = channel(command.b);
    bool painted = false;
    for (LONG destY = area.top; destY < area.bottom; ++destY) {
        const auto offsetY = static_cast<int64_t>(destY) - command.y;
        const auto sourceY = sourceArea.y + (command.tiled ? offsetY % sourceArea.height :
            offsetY * sourceArea.height / command.h);
        for (LONG destX = area.left; destX < area.right; ++destX) {
            const auto offsetX = static_cast<int64_t>(destX) - command.x;
            const auto sourceX = sourceArea.x + (command.tiled ? offsetX % sourceArea.width :
                offsetX * sourceArea.width / command.w);
            const unsigned char* source = image.pixels.data() + (static_cast<size_t>(sourceY) * image.width + sourceX) * 4;
            std::array<unsigned char, 4> sample{};
            if (command.linearSampling) {
                const double x = (static_cast<double>(destX) - command.x + 0.5) * sourceArea.width / command.w - 0.5;
                const double y = (static_cast<double>(destY) - command.y + 0.5) * sourceArea.height / command.h - 0.5;
                sample = sampleLinear(image, sourceArea, x, y);
                source = sample.data();
            }
            const int alpha = source[3] * tintA / 255;
            if (alpha > 0) {
                blend(bits + destY * pitch + destX * 4, source[2] * tintR / 255,
                    source[1] * tintG / 255, source[0] * tintB / 255, alpha);
                painted = true;
            }
        }
    }
    return painted;
}

std::array<int, 4> ninePatchCuts(const Bitmap& image, bool horizontal)
{
    const int end = horizontal ? image.width : image.height;
    int first = 0, limit = end;
    const size_t stride = horizontal ? 4 : static_cast<size_t>(image.width) * 4;
    // Vanilla uses the first opaque run in each guide, with 128 as the alpha cutoff.
    for (int i = 1; i < end; ++i) {
        if (image.pixels[static_cast<size_t>(i) * stride + 3] >= 128) {
            if (!first)
                first = i;
        } else if (first) {
            limit = i;
            break;
        }
    }
    return {1, std::max(1, first), limit, end};
}

std::array<int, 4> ninePatchDestinations(const std::array<int, 4>& cuts, int size)
{
    const int first = std::min(cuts[1] - cuts[0], size);
    const int last = std::min(cuts[3] - cuts[2], size - first);
    return {0, first, size - last, size};
}

bool paintTexture(unsigned char* bits, int pitch, int width, int height, const ModDraw& command)
{
    if (command.path.empty() || command.w <= 0 || command.h <= 0 || channel(command.a) == 0)
        return false;
    const auto* image = loadBitmap(command.path, command.atlasFile);
    if (!image)
        return false;
    if (command.kind != "nine-patch") {
        const auto source = command.atlasSource.value_or(ModHit{0, 0, image->width, image->height});
        return paintTextureRegion(bits, pitch, width, height, command, *image, source);
    }
    if (image->width < 2 || image->height < 2)
        return false;
    const auto columns = ninePatchCuts(*image, true);
    const auto rows = ninePatchCuts(*image, false);
    const auto x = ninePatchDestinations(columns, command.w);
    const auto y = ninePatchDestinations(rows, command.h);
    auto piece = command;
    bool painted = false;
    for (size_t row = 0; row < 3; ++row) {
        for (size_t col = 0; col < 3; ++col) {
            piece.x = command.x + x[col];
            piece.y = command.y + y[row];
            piece.w = x[col + 1] - x[col];
            piece.h = y[row + 1] - y[row];
            const ModHit source{columns[col], rows[row], columns[col + 1] - columns[col], rows[row + 1] - rows[row]};
            painted = paintTextureRegion(bits, pitch, width, height, piece, *image, source) || painted;
        }
    }
    return painted;
}

struct TextMask {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> alpha;
};

TextMask rasterText(HDC screen, HFONT font, const std::string& utf8)
{
    const int chars = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (chars <= 1)
        return {};
    std::wstring text(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, text.data(), chars);
    text.pop_back();
    HDC dc = CreateCompatibleDC(screen);
    if (!dc)
        return {};
    HFONT previous = static_cast<HFONT>(SelectObject(dc, font));
    SIZE measured{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &measured);
    const int textWidth = std::max(1, static_cast<int>(measured.cx) + 2);
    const int textHeight = std::max(1, static_cast<int>(measured.cy) + 2);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = textWidth;
    info.bmiHeader.biHeight = -textHeight;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* raw = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
    if (!dib || !raw) {
        if (dib)
            DeleteObject(dib);
        DeleteDC(dc);
        return {};
    }
    const auto previousBitmap = SelectObject(dc, dib);
    RECT area{0, 0, textWidth, textHeight};
    SetBkColor(dc, RGB(0, 0, 0));
    SetTextColor(dc, RGB(255, 255, 255));
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &area, text.c_str(), static_cast<UINT>(text.size()), nullptr);
    GdiFlush();
    const auto* source = static_cast<const unsigned char*>(raw);
    TextMask mask{textWidth, textHeight, std::vector<unsigned char>(static_cast<size_t>(textWidth) * textHeight)};
    for (size_t i = 0; i < mask.alpha.size(); ++i)
        mask.alpha[i] = source[i * 4];
    SelectObject(dc, previous);
    SelectObject(dc, previousBitmap);
    DeleteObject(dib);
    DeleteDC(dc);
    return mask;
}

bool paintText(unsigned char* bits, int pitch, int width, int height, const ModDraw& command, HDC screen, HFONT font, RECT* paintedArea = nullptr)
{
    const int alpha = channel(command.a);
    if (command.text.empty() || alpha == 0)
        return false;
    // Color and position change independently of the coverage generated for this font.
    static std::unordered_map<std::string, TextMask> masks;
    static size_t cachedBytes = 0;
    constexpr size_t maxCacheBytes = 4 * 1024 * 1024;
    TextMask scratch;
    const TextMask* mask = nullptr;
    const auto found = masks.find(command.text);
    if (found != masks.end())
        mask = &found->second;
    else {
        scratch = rasterText(screen, font, command.text);
        if (scratch.alpha.empty())
            return false;
        if (scratch.alpha.size() <= maxCacheBytes) {
            if (masks.size() >= 512 || cachedBytes + scratch.alpha.size() > maxCacheBytes) {
                masks.clear();
                cachedBytes = 0;
            }
            cachedBytes += scratch.alpha.size();
            mask = &masks.emplace(command.text, std::move(scratch)).first->second;
        } else
            mask = &scratch;
    }
    const int textWidth = mask->width, textHeight = mask->height;
    int origin = command.x;
    if (command.align == "centre")
        origin -= textWidth / 2;
    else if (command.align == "right")
        origin -= textWidth;
    const int red = channel(command.r);
    const int green = channel(command.g);
    const int blue = channel(command.b);
    const auto areaClipped = drawBounds(width, height, command, origin, command.y, textWidth, textHeight);
    if (paintedArea)
        *paintedArea = areaClipped;
    bool painted = false;
    for (LONG destY = areaClipped.top; destY < areaClipped.bottom; ++destY) {
        for (LONG destX = areaClipped.left; destX < areaClipped.right; ++destX) {
            const auto offset = static_cast<size_t>(destY - command.y) * textWidth + destX - origin;
            const int coverage = mask->alpha[offset] * alpha / 255;
            if (coverage > 0) {
                blend(bits + destY * pitch + destX * 4, red, green, blue, coverage);
                painted = true;
            }
        }
    }
    return painted;
}

struct ModSurface {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previousBitmap = nullptr;
    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    POINT origin{};
    RECT lastDirty{};
    bool hasDirty = false;
    ULONGLONG lastCommitTick = 0;
    bool shown = false;
    bool replacementVisible = false;
    std::vector<ModDraw> commands;
    std::vector<ModHit> inputMask;

    ~ModSurface() { resetBitmap(); }

    void resetBitmap()
    {
        if (dc && previousBitmap)
            SelectObject(dc, previousBitmap);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        dc = nullptr;
        bitmap = nullptr;
        previousBitmap = nullptr;
        pixels = nullptr;
        lastDirty = {};
        hasDirty = false;
    }

    bool resize(HDC screen, int newWidth, int newHeight)
    {
        if (pixels && width == newWidth && height == newHeight)
            return true;
        resetBitmap();
        dc = CreateCompatibleDC(screen);
        if (!dc)
            return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof info.bmiHeader;
        info.bmiHeader.biWidth = newWidth;
        info.bmiHeader.biHeight = -newHeight;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* buffer = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &buffer, nullptr, 0);
        if (!bitmap || !buffer) {
            resetBitmap();
            return false;
        }
        previousBitmap = SelectObject(dc, bitmap);
        width = newWidth;
        height = newHeight;
        pixels = static_cast<unsigned char*>(buffer);
        return true;
    }
};
}

std::mutex modInputMutex;
std::vector<ModHit> modHits;
std::vector<ModInput> modClicks;
unsigned modButtons = 0;
static HWND modDrawWindow = nullptr;
static HWND modInputOwner = nullptr;
static WNDPROC origGameWndProc = nullptr;
static bool modPointerActive = false;
static POINT lastModPress{};
static DWORD lastModPressTime = 0;
static bool hasModPress = false;
static int modWheelRemainder = 0;

bool modHitAt(POINT point)
{
    const std::lock_guard<std::mutex> lock(modInputMutex);
    return std::any_of(modHits.begin(), modHits.end(), [&](const ModHit& hit) {
        return point.x >= hit.x && point.y >= hit.y &&
            point.x < hit.x + hit.width && point.y < hit.y + hit.height;
    });
}

void queueModInput(ModInput event)
{
    const std::lock_guard<std::mutex> lock(modInputMutex);
    if (event.kind == ModPointer::Move && !modClicks.empty() && modClicks.back().kind == ModPointer::Move)
        modClicks.back() = event;
    else if (modClicks.size() < 64)
        modClicks.push_back(event);
    else if (event.kind == ModPointer::Up || event.kind == ModPointer::RightUp || event.kind == ModPointer::Cancel) {
        modClicks.clear();
        modClicks.push_back({ModPointer::Cancel, event.x, event.y});
    }
}

void cancelModPointer(HWND window)
{
    const bool sameThread = window && GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId();
    if (modButtons || modPointerActive) {
        POINT point{};
        GetCursorPos(&point);
        if (window)
            ScreenToClient(window, &point);
        queueModInput({modButtons ? ModPointer::Cancel : ModPointer::Leave, point.x, point.y});
    }
    const bool ownedCapture = sameThread && modButtons && GetCapture() == window;
    modButtons = 0;
    modPointerActive = false;
    hasModPress = false;
    modWheelRemainder = 0;
    if (ownedCapture)
        ReleaseCapture();
}

bool handleModPointer(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    static bool hasWorldRightDown = false;
    static POINT worldRightDownPoint{};
    static DWORD worldRightDownTime = 0;
    POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    switch (message) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK: {
        if (!modButtons && !modHitAt(point)) {
            if (message == WM_RBUTTONDOWN) {
                hasWorldRightDown = true;
                worldRightDownPoint = point;
                worldRightDownTime = static_cast<DWORD>(GetMessageTime());
            } else {
                hasWorldRightDown = false;
            }
            return false;
        }
        hasWorldRightDown = false;
        const bool left = message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK;
        modButtons |= left ? 1u : 2u;
        SetCapture(window);
        auto kind = left ? ModPointer::Down : ModPointer::RightDown;
        if (left) {
            const auto now = static_cast<DWORD>(GetMessageTime());
            const bool doubleClick = message == WM_LBUTTONDBLCLK ||
                (hasModPress && now - lastModPressTime <= GetDoubleClickTime() &&
                    std::abs(point.x - lastModPress.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
                    std::abs(point.y - lastModPress.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2);
            if (doubleClick)
                kind = ModPointer::DoubleClick;
            hasModPress = !doubleClick;
            lastModPress = point;
            lastModPressTime = now;
        } else {
            hasModPress = false;
        }
        queueModInput({kind, point.x, point.y});
        return true;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP: {
        const bool left = message == WM_LBUTTONUP;
        const unsigned button = left ? 1u : 2u;
        if (!(modButtons & button)) {
            if (!left && hasWorldRightDown) {
                hasWorldRightDown = false;
                const auto now = static_cast<DWORD>(GetMessageTime());
                if (now - worldRightDownTime <= 300 &&
                    std::abs(point.x - worldRightDownPoint.x) <= 8 &&
                    std::abs(point.y - worldRightDownPoint.y) <= 8) {
                    queueModInput({ModPointer::WorldRightClick, point.x, point.y});
                }
            }
            return false;
        }
        modButtons &= ~button;
        queueModInput({left ? ModPointer::Up : ModPointer::RightUp, point.x, point.y});
        if (!modButtons && GetCapture() == window)
            ReleaseCapture();
        return true;
    }
    case WM_MOUSEMOVE:
        if (modButtons || modHitAt(point)) {
            if (!modPointerActive) {
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, window, 0};
                TrackMouseEvent(&track);
                modPointerActive = true;
            }
            queueModInput({ModPointer::Move, point.x, point.y});
            return true;
        }
        if (modPointerActive)
            cancelModPointer(window);
        return false;
    case WM_MOUSEWHEEL: {
        ScreenToClient(window, &point);
        if (!modButtons && !modHitAt(point))
            return false;
        modWheelRemainder -= GET_WHEEL_DELTA_WPARAM(wparam);
        const int steps = modWheelRemainder / WHEEL_DELTA;
        modWheelRemainder %= WHEEL_DELTA;
        if (steps)
            queueModInput({ModPointer::Wheel, point.x, point.y, steps});
        return true;
    }
    case WM_MOUSELEAVE:
        if (!modButtons)
            cancelModPointer(window);
        return false;
    case WM_CAPTURECHANGED:
        if (modButtons)
            cancelModPointer(window);
        return false;
    case WM_CANCELMODE:
    case WM_KILLFOCUS:
        cancelModPointer(window);
        return false;
    default:
        return false;
    }
}

LRESULT CALLBACK gameModWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    const WNDPROC next = origGameWndProc;
    if (message == WM_NCDESTROY) {
        modInputOwner = nullptr;
        origGameWndProc = nullptr;
        {
            const std::lock_guard<std::mutex> lock(modInputMutex);
            modHits.clear();
        }
        cancelModPointer(window);
        if (next)
            SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(next));
    } else if (handleModPointer(window, message, wparam, lparam)) {
        return 0;
    }
    return next ? CallWindowProcW(next, window, message, wparam, lparam)
                : DefWindowProcW(window, message, wparam, lparam);
}

bool bindGameModInput(HWND window)
{
    if (!window || !IsWindow(window))
        return false;
    if (window == modInputOwner)
        return true;
    if (modInputOwner && origGameWndProc) {
        cancelModPointer(modInputOwner);
        if (IsWindow(modInputOwner))
            SetWindowLongPtrW(modInputOwner, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origGameWndProc));
        modInputOwner = nullptr;
        origGameWndProc = nullptr;
    }
    const LONG_PTR prev = SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(gameModWndProc));
    if (!prev)
        return false;
    origGameWndProc = reinterpret_cast<WNDPROC>(prev);
    modInputOwner = window;
    noteLoad("ui", "game-input", true, "GWLP_WNDPROC bound");
    return true;
}

LRESULT CALLBACK modDrawProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCDESTROY && modDrawWindow == window) {
        modDrawWindow = nullptr;
        modHits.clear();
        cancelModPointer(modInputOwner ? modInputOwner : window);
    }
    if (message == WM_NCHITTEST) {
        if (modInputOwner)
            return HTTRANSPARENT;
        POINT origin{0, 0};
        ClientToScreen(window, &origin);
        return modHitAt({GET_X_LPARAM(lparam) - origin.x, GET_Y_LPARAM(lparam) - origin.y}) ?
            HTCLIENT : HTTRANSPARENT;
    }
    if (nativeUiHooksAvailable()) {
        if (message == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (!modInputOwner && handleModPointer(window, message, wparam, lparam))
            return 0;
    } else if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) {
        queueModInput({message == WM_LBUTTONDOWN ? ModPointer::Down : ModPointer::Up,
            GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void pumpModWindow()
{
    if (!nativeUiHooksAvailable() || modInputOwner || !modDrawWindow ||
        GetWindowThreadProcessId(modDrawWindow, nullptr) != GetCurrentThreadId())
        return;
    MSG message{};
    for (unsigned count = 0; count < 128 && modDrawWindow &&
        PeekMessageW(&message, modDrawWindow, 0, 0, PM_REMOVE); ++count)
        DispatchMessageW(&message);
}

ModInput takeModInput()
{
    const std::lock_guard<std::mutex> lock(modInputMutex);
    if (modClicks.empty())
        return {};
    const auto event = modClicks.front();
    modClicks.erase(modClicks.begin());
    return event;
}

bool modPointerHeld = false;

bool offerModClick(int screenX, int screenY, int phase)
{
    if (modHits.empty() && !modPointerHeld)
        return false;
    WindowSearch search;
    EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
    POINT origin{0, 0};
    if (search.hwnd)
        ClientToScreen(search.hwnd, &origin);
    const int x = screenX - origin.x;
    const int y = screenY - origin.y;
    const bool over = modHitAt({x, y});
    if (phase == 1) {
        static bool noted = false;
        if (!noted) {
            noted = true;
            char detail[96];
            std::snprintf(detail, sizeof detail, "%d %d over=%d hits=%d", x, y, over ? 1 : 0, static_cast<int>(modHits.size()));
            noteLoad("menu", "pointer", over, detail);
        }
        if (!over)
            return false;
        modPointerHeld = true;
    }
    else if (phase == 2) {
        const bool held = modPointerHeld;
        modPointerHeld = false;
        if (!over && !held)
            return false;
    }
    else if (!over && !modPointerHeld)
        return false;
    queueModInput({static_cast<ModPointer>(phase), x, y});
    return phase != 3;
}

static HFONT modTextFont()
{
    static HFONT font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    return font;
}

// Measure only when a Lua character speaks. Use the same font as the text
// renderer, including when the line contains wide characters or no spaces.
SpeechLayout layoutModSpeech(std::string_view text)
{
    SpeechLayout result;
    if (text.empty()) return result;
    auto wide = menuLabel(text.substr(0, 4096));
    for (auto& ch : wide)
        if (ch < L' ') ch = L' ';
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return result;
    const auto previous = SelectObject(dc, modTextFont());
    for (size_t start = 0; start < wide.size() && result.lines.size() < 8;) {
        start = wide.find_first_not_of(L' ', start);
        if (start == std::wstring::npos) break;
        int count = 0;
        SIZE size{};
        if (!GetTextExtentExPointW(dc, wide.data() + start, static_cast<int>(wide.size() - start),
            300, &count, nullptr, &size) || count <= 0) break;
        size_t end = start + count;
        if (end < wide.size()) {
            const auto space = wide.rfind(L' ', end);
            if (space != std::wstring::npos && space > start) end = space;
            else if (IS_HIGH_SURROGATE(wide[end - 1])) --end;
        }
        if (end <= start) break;
        count = static_cast<int>(end - start);
        GetTextExtentPoint32W(dc, wide.data() + start, count, &size);
        result.width = std::max(result.width, static_cast<int>(size.cx) + 2);
        result.lineHeight = std::max(result.lineHeight, static_cast<int>(size.cy) + 2);
        std::string line(count * 3, '\0');
        line.resize(WideCharToMultiByte(CP_UTF8, 0, wide.data() + start, count, line.data(),
            static_cast<int>(line.size()), nullptr, nullptr));
        result.lines.push_back(std::move(line));
        start = end;
    }
    SelectObject(dc, previous);
    DeleteDC(dc);
    return result;
}

bool showModDraw(int x, int y, int width, int height, const std::vector<ModDraw>& commands,
    const std::vector<ModHit>& hits, bool* replacementVisible)
{
    const GameplayTimingScope timing(GameplayPhase::UiRaster);
    if (replacementVisible)
        *replacementVisible = false;
    HWND& window = modDrawWindow;
    static HFONT font = nullptr;
    static ModSurface surface;
    static uint64_t lastViewpointGeneration = 0;
    static uint64_t vulkanUiGeneration = 0;
    const bool interactive = nativeUiHooksAvailable();
    const bool useVulkanUi = interactive && vulkanModUiSupported();

    std::vector<uint8_t> vpCopy;
    int vpW = 0, vpH = 0;
    uint64_t vpGen = 0;
    {
        const bool vulkanPresenting = viewpointVulkanActive.load(std::memory_order_acquire);
        const std::lock_guard<std::mutex> lock(viewpointOverlayMutex);
        vpGen = viewpointOverlayGeneration;
        if (!viewpointOverlayRgba.empty() && viewpointOverlayWidth > 0 && viewpointOverlayHeight > 0 &&
            !(vulkanPresenting && viewpointOverlayOpaque3d)) {
            vpW = viewpointOverlayWidth;
            vpH = viewpointOverlayHeight;
            if (vpGen != lastViewpointGeneration || !surface.shown)
                vpCopy = viewpointOverlayRgba;
        }
    }
    const bool hasViewpoint = vpW > 0 && vpH > 0;
    const bool hasContent = !commands.empty() || hasViewpoint;

    WindowSearch search;
    if (hasContent) {
        search.hwnd = window ? GetWindow(window, GW_OWNER) : nullptr;
        if (!search.hwnd || !IsWindow(search.hwnd))
            EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
    }
    if (!hasContent || (interactive && (!search.hwnd || IsIconic(search.hwnd)))) {
        {
            const std::lock_guard<std::mutex> lock(modInputMutex);
            modHits.clear();
            modClicks.clear();
        }
        if (const HWND input = modInputOwner ? modInputOwner : window)
            cancelModPointer(input);
        if (window && surface.shown)
            ShowWindow(window, SW_HIDE);
        if (useVulkanUi)
            publishVulkanModUiFrame(nullptr, 0, 0, ++vulkanUiGeneration, false);
        surface.shown = false;
        return false;
    }
    // Windows ignores zero-alpha pixels in layered-window hit testing. The
    // game window can route by Lua widget bounds, including transparent areas.
    const bool routeThroughGame = f95Layout() || eightELayout();
    const bool hostInput = routeThroughGame && bindGameModInput(search.hwnd);
    if (useVulkanUi) {
        if (!font)
            font = modTextFont();
        if (window)
            ShowWindow(window, SW_HIDE);
    } else {
        if (!window) {
            surface.shown = false;
            WNDCLASSW windowClass{};
            if (interactive)
                windowClass.style = CS_DBLCLKS;
            windowClass.lpfnWndProc = modDrawProc;
            windowClass.hInstance = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = L"PzreModDraw";
            RegisterClassW(&windowClass);
            const DWORD extended = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                (interactive ? 0 : WS_EX_TOPMOST) | (hostInput ? WS_EX_TRANSPARENT : 0);
            window = CreateWindowExW(extended, L"PzreModDraw", L"", WS_POPUP, 0, 0, 8, 8,
                search.hwnd, nullptr, windowClass.hInstance, nullptr);
            if (!window)
                return false;
            if (!font)
                font = modTextFont();
        }
        if (!interactive)
            ensureModMouseHook();
        else if (GetWindow(window, GW_OWNER) != search.hwnd)
            SetWindowLongPtrW(window, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(search.hwnd));
        if (routeThroughGame) {
            const auto currentStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
            const auto style = hostInput ? currentStyle | WS_EX_TRANSPARENT : currentStyle & ~WS_EX_TRANSPARENT;
            if (style != currentStyle)
                SetWindowLongPtrW(window, GWL_EXSTYLE, style);
        }
    }
    {
        const std::lock_guard<std::mutex> lock(modInputMutex);
        modHits = hits;
    }
    RECT client{0, 0, width > 8 ? width : 1920, height > 8 ? height : 1080};
    if (search.hwnd)
        GetClientRect(search.hwnd, &client);
    const int pixelWidth = std::max(8, static_cast<int>(client.right - client.left));
    const int pixelHeight = std::max(8, static_cast<int>(client.bottom - client.top));
    (void)x;
    (void)y;
    POINT origin{0, 0};
    if (search.hwnd)
        ClientToScreen(search.hwnd, &origin);
    std::vector<ModHit> pointerMask;
    for (const auto& hit : hits) {
        if (!hostInput && (routeThroughGame || hit.modal))
            pointerMask.push_back(hit);
    }
    if (surface.shown && surface.width == pixelWidth && surface.height == pixelHeight &&
        surface.commands == commands && surface.inputMask == pointerMask && vpGen == lastViewpointGeneration) {
        if (useVulkanUi) {
            if (replacementVisible)
                *replacementVisible = surface.replacementVisible;
            return true;
        }
        if (surface.origin.x != origin.x || surface.origin.y != origin.y) {
            if (UpdateLayeredWindow(window, nullptr, &origin, nullptr, nullptr, nullptr, 0, nullptr, 0))
                surface.origin = origin;
        }
        if (surface.origin.x == origin.x && surface.origin.y == origin.y) {
            if (replacementVisible)
                *replacementVisible = surface.replacementVisible;
            return true;
        }
    }
    // Throttle passive HUD repaints to ~30 Hz (33 ms) only on the legacy Win32 layered-window path.
    // Vulkan in-swapchain compositing runs asynchronously on the GPU with zero DWM stall.
    const ULONGLONG nowTick = GetTickCount64();
    if (!useVulkanUi && !hasViewpoint && surface.shown && surface.width == pixelWidth && surface.height == pixelHeight &&
        surface.origin.x == origin.x && surface.origin.y == origin.y &&
        surface.inputMask == pointerMask && modClicks.empty() &&
        (nowTick - surface.lastCommitTick) < 33) {
        if (replacementVisible)
            *replacementVisible = surface.replacementVisible;
        return true;
    }
    HDC screen = GetDC(nullptr);
    if (!screen || !surface.resize(screen, pixelWidth, pixelHeight)) {
        if (screen)
            ReleaseDC(nullptr, screen);
        if (surface.shown)
            ShowWindow(window, SW_HIDE);
        surface.shown = false;
        modHits.clear();
        cancelModPointer(modInputOwner ? modInputOwner : window);
        return false;
    }
    auto* bits = surface.pixels;
    const int pitch = pixelWidth * 4;
    if (surface.hasDirty && !IsRectEmpty(&surface.lastDirty)) {
        const LONG top = std::max<LONG>(0, surface.lastDirty.top);
        const LONG bottom = std::min<LONG>(pixelHeight, surface.lastDirty.bottom);
        const LONG left = std::max<LONG>(0, surface.lastDirty.left);
        const LONG right = std::min<LONG>(pixelWidth, surface.lastDirty.right);
        if (left < right && top < bottom) {
            const size_t rowSpan = static_cast<size_t>(right - left) * 4u;
            for (LONG row = top; row < bottom; ++row)
                std::memset(bits + static_cast<size_t>(row) * static_cast<size_t>(pitch) + static_cast<size_t>(left) * 4u, 0, rowSpan);
        }
    } else {
        std::memset(bits, 0, static_cast<size_t>(pitch) * static_cast<size_t>(pixelHeight));
    }
    RECT currentDirty{pixelWidth, pixelHeight, 0, 0};
    const auto includeDirty = [&](const RECT& r) {
        if (IsRectEmpty(&r))
            return;
        currentDirty.left = std::min(currentDirty.left, std::max<LONG>(0, r.left));
        currentDirty.top = std::min(currentDirty.top, std::max<LONG>(0, r.top));
        currentDirty.right = std::max(currentDirty.right, std::min<LONG>(pixelWidth, r.right));
        currentDirty.bottom = std::max(currentDirty.bottom, std::min<LONG>(pixelHeight, r.bottom));
    };
    bool visible = !interactive;
    if (hasViewpoint) {
        if (vpCopy.empty()) {
            const std::lock_guard<std::mutex> lock(viewpointOverlayMutex);
            vpCopy = viewpointOverlayRgba;
            vpW = viewpointOverlayWidth;
            vpH = viewpointOverlayHeight;
        }
        if (!vpCopy.empty()) {
            blitViewpointOverlay(bits, pixelWidth, pixelHeight, pitch, vpCopy.data(), vpW, vpH);
            includeDirty({0, 0, pixelWidth, pixelHeight});
            visible = true;
        }
    }
    lastViewpointGeneration = vpGen;
    bool paintedReplacement = false;
    for (const ModDraw& command : commands) {
        bool painted = false;
        if (command.kind == "rect") {
            const int red = channel(command.r);
            const int green = channel(command.g);
            const int blue = channel(command.b);
            const int alpha = channel(command.a);
            const auto area = drawBounds(pixelWidth, pixelHeight, command, command.x, command.y, command.w, command.h);
            painted = alpha > 0 && !IsRectEmpty(&area);
            if (painted) {
                includeDirty(area);
                if (alpha == 255) {
                    const uint32_t solid = 0xff000000u | (static_cast<uint32_t>(red) << 16) |
                        (static_cast<uint32_t>(green) << 8) | static_cast<uint32_t>(blue);
                    for (LONG destY = area.top; destY < area.bottom; ++destY) {
                        auto* row = reinterpret_cast<uint32_t*>(bits + destY * pitch) + area.left;
                        std::fill_n(row, area.right - area.left, solid);
                    }
                } else {
                    for (LONG destY = area.top; destY < area.bottom; ++destY) {
                        for (LONG destX = area.left; destX < area.right; ++destX) {
                            blend(bits + destY * pitch + destX * 4, red, green, blue, alpha);
                        }
                    }
                }
            }
        }
        else if (command.kind == "line") {
            painted = paintLine(bits, pitch, width, height, command);
            if (painted)
                includeDirty({0, 0, pixelWidth, pixelHeight});
        }
        else if (command.kind == "sector") {
            painted = paintSector(bits, pitch, pixelWidth, pixelHeight, command);
            if (painted)
                includeDirty(drawBounds(pixelWidth, pixelHeight, command, command.x - command.w, command.y - command.h, command.w * 2, command.h * 2));
        }
        else if (command.kind == "tex" || command.kind == "nine-patch") {
            painted = paintTexture(bits, pitch, pixelWidth, pixelHeight, command);
            if (painted)
                includeDirty(drawBounds(pixelWidth, pixelHeight, command, command.x, command.y, command.w, command.h));
        }
        else if (command.kind == "text") {
            RECT textArea{};
            painted = paintText(bits, pitch, pixelWidth, pixelHeight, command, screen, font, &textArea);
            if (painted)
                includeDirty(textArea);
        }
        else if (command.kind == "model") {
            const auto area = drawBounds(pixelWidth, pixelHeight, command, command.x, command.y, command.w, command.h);
            // On Vulkan in-swapchain UI, 0 alpha cuts a crystal-clear hole for the 3D portrait.
            // On legacy layered windows, 1 alpha keeps Win32 hit-testing active over the portrait.
            const uint32_t pixel = (!useVulkanUi && interactive) ? 0x01000000 : 0;
            const bool hasArea = !IsRectEmpty(&area);
            painted = hasArea;
            if (hasArea) {
                includeDirty(area);
                for (LONG row = area.top; row < area.bottom; ++row) {
                    auto* first = reinterpret_cast<uint32_t*>(bits + row * pitch) + area.left;
                    std::fill_n(first, area.right - area.left, pixel);
                }
            }
        }
        visible = visible || painted;
        paintedReplacement = paintedReplacement || (command.replacesNativeUi && painted);
    }
    for (const auto& hit : pointerMask) {
        const auto area = drawBounds(pixelWidth, pixelHeight, {}, hit.x, hit.y, hit.width, hit.height);
        visible = visible || !IsRectEmpty(&area);
        includeDirty(area);
        for (LONG row = area.top; row < area.bottom; ++row) {
            for (LONG column = area.left; column < area.right; ++column) {
                auto& alpha = bits[row * pitch + column * 4 + 3];
                if (alpha == 0)
                    alpha = 1;
            }
        }
    }
    if (currentDirty.left >= currentDirty.right || currentDirty.top >= currentDirty.bottom)
        currentDirty = {0, 0, 0, 0};
    RECT uploadDirty = currentDirty;
    if (surface.hasDirty && !IsRectEmpty(&surface.lastDirty)) {
        if (IsRectEmpty(&uploadDirty)) {
            uploadDirty = surface.lastDirty;
        } else {
            uploadDirty.left = std::min(uploadDirty.left, surface.lastDirty.left);
            uploadDirty.top = std::min(uploadDirty.top, surface.lastDirty.top);
            uploadDirty.right = std::max(uploadDirty.right, surface.lastDirty.right);
            uploadDirty.bottom = std::max(uploadDirty.bottom, surface.lastDirty.bottom);
        }
    }
    bool shown = false;
    if (useVulkanUi) {
        publishVulkanModUiFrame(surface.pixels, pixelWidth, pixelHeight, ++vulkanUiGeneration, visible);
        shown = visible;
    } else if (visible) {
        SIZE size{pixelWidth, pixelHeight};
        POINT source{0, 0};
        BLENDFUNCTION blendFunction{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (surface.shown && surface.origin.x == origin.x && surface.origin.y == origin.y &&
            !IsRectEmpty(&uploadDirty)) {
            UPDATELAYEREDWINDOWINFO info{};
            info.cbSize = sizeof(info);
            info.hdcDst = screen;
            info.pptDst = &origin;
            info.psize = &size;
            info.hdcSrc = surface.dc;
            info.pptSrc = &source;
            info.pblend = &blendFunction;
            info.dwFlags = ULW_ALPHA;
            info.prcDirty = &uploadDirty;
            shown = UpdateLayeredWindowIndirect(window, &info) != FALSE;
        } else {
            shown = UpdateLayeredWindow(window, screen, &origin, &size, surface.dc, &source, 0, &blendFunction, ULW_ALPHA) != FALSE;
        }
    }
    surface.lastDirty = currentDirty;
    surface.hasDirty = true;
    surface.lastCommitTick = nowTick;
    ReleaseDC(nullptr, screen);
    if (!useVulkanUi && shown != surface.shown)
        ShowWindow(window, shown ? SW_SHOWNA : SW_HIDE);
    surface.shown = shown;
    surface.replacementVisible = shown && paintedReplacement;
    if (replacementVisible)
        *replacementVisible = surface.replacementVisible;
    if (shown) {
        surface.origin = origin;
        surface.commands = commands;
        surface.inputMask = std::move(pointerMask);
    } else {
        modHits.clear();
        cancelModPointer(modInputOwner ? modInputOwner : window);
    }
    return shown;
}

bool copyViewpointFrame(std::vector<uint8_t>& outRgba, int& outWidth, int& outHeight, uint64_t& outGen,
    bool& outOpaque3d) noexcept
{
    try {
        const std::lock_guard<std::mutex> lock(viewpointOverlayMutex);
        if (viewpointOverlayRgba.empty() || viewpointOverlayWidth <= 0 || viewpointOverlayHeight <= 0)
            return false;
        outRgba = viewpointOverlayRgba;
        outWidth = viewpointOverlayWidth;
        outHeight = viewpointOverlayHeight;
        outGen = viewpointOverlayGeneration;
        outOpaque3d = viewpointOverlayOpaque3d;
        return true;
    } catch (...) {
        return false;
    }
}

void setViewpointVulkanPresented(bool active) noexcept
{
    viewpointVulkanActive.store(active, std::memory_order_release);
}

bool bindViewpointOverlay(JNIEnv* env)
{
    const jclass cls = env->FindClass("pzre/bridge/ViewpointRenderBridge");
    if (!cls)
        return false;
    const JNINativeMethod methods[] = {
        {const_cast<char*>("submitFrame"), const_cast<char*>("(Ljava/nio/ByteBuffer;IIZ)V"),
            reinterpret_cast<void*>(submitViewpointFrame)},
        {const_cast<char*>("clearFrame"), const_cast<char*>("()V"),
            reinterpret_cast<void*>(clearViewpointFrame)}
    };
    const bool ok = env->RegisterNatives(cls, methods, 2) == JNI_OK;
    if (ok) {
        if (const jmethodID mark = env->GetStaticMethodID(cls, "markBound", "()V"))
            env->CallStaticVoidMethod(cls, mark);
    }
    env->DeleteLocalRef(cls);
    return ok;
}
}
