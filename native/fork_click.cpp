#include "runtime.hpp"
#include <windows.h>
#include <psapi.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace pzre {
namespace {
// The context-menu filler in pz_de755460d. The prologue is checked before the hook is written.
constexpr uintptr_t menuFill = 0x56a490;
constexpr size_t hookBytes = 14;
constexpr ptrdiff_t clickX = 0x9e0;
constexpr ptrdiff_t clickY = 0x9e8;
constexpr ptrdiff_t clickZ = 0x9f0;
constexpr ptrdiff_t clickLive = 0x9f8;

struct Click {
    bool valid = false;
    int x = 0;
    int y = 0;
    int z = 0;
};

Click& click()
{
    static Click value;
    return value;
}

using Fill = void (*)(void*, void*, void*);
Fill originalFill = nullptr;

void remember(void* world)
{
    if (!readable(world, static_cast<size_t>(clickLive) + 1))
        return;
    const auto* bytes = static_cast<const unsigned char*>(world);
    if (bytes[clickLive] == 0)
        return;
    int x = 0;
    int y = 0;
    int z = 0;
    std::memcpy(&x, bytes + clickX, sizeof x);
    std::memcpy(&y, bytes + clickY, sizeof y);
    std::memcpy(&z, bytes + clickZ, sizeof z);
    auto& target = click();
    if (target.valid && target.x == x && target.y == y && target.z == z)
        return;
    target = Click{true, x, y, z};
    char detail[64];
    std::snprintf(detail, sizeof detail, "%d %d %d", x, y, z);
    noteLoad("fork", "click", true, detail);
}

bool contextMenuStopped = false;
bool contextMenuReady = false;

void fillHook(void* context, void* world, void* extra)
{
    remember(world);
    if (originalFill)
        originalFill(context, world, extra);
    if (!world || !readable(world, static_cast<size_t>(clickLive) + 1))
        return;
    const auto* bytes = static_cast<const unsigned char*>(world);
    if (bytes[clickLive] != 0)
        noteForkContextMenu();
}

bool prologueMatches(const unsigned char* code)
{
    const unsigned char expected[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00};
    return std::memcmp(code, expected, sizeof expected) == 0;
}
}

std::atomic<int> forkMenuRequests{0};

void noteForkContextMenu() noexcept
{
    forkMenuRequests.fetch_add(1, std::memory_order_release);
}

bool consumeForkContextMenu() noexcept
{
    return forkMenuRequests.exchange(0, std::memory_order_acq_rel) > 0;
}

bool forkClick(int& x, int& y, int& z) noexcept
{
    const auto& target = click();
    if (!target.valid)
        return false;
    x = target.x;
    y = target.y;
    z = target.z;
    return true;
}

void clearForkClick() noexcept
{
    click() = {};
    forkMenuRequests.store(0, std::memory_order_release);
}

bool hotbarStopped = false;

bool hotbarBranchPresent() noexcept
{
    constexpr uintptr_t branch = 0x1a9d38;
    const unsigned char expected[] = {0x0F, 0x8E, 0xCF, 0x3D, 0x00, 0x00};
    const auto* code = reinterpret_cast<const unsigned char*>(
        reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + branch);
    return readable(code, sizeof expected) && std::memcmp(code, expected, sizeof expected) == 0;
}

bool forkInWorld() noexcept
{
    if (de755WorldLayout())
        return de755InPlay();
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof counters;
    using Query = BOOL (WINAPI*)(HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD);
    const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"KERNEL32.dll"), "K32GetProcessMemoryInfo"));
    if (!query || !query(GetCurrentProcess(), &counters, sizeof counters))
        return false;
    return counters.WorkingSetSize >= 1000ull * 1024ull * 1024ull;
}

bool writeCode(uintptr_t rva, const unsigned char* expected, const unsigned char* replacement, size_t size) noexcept
{
    auto* code = reinterpret_cast<unsigned char*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + rva);
    if (!readable(code, size))
        return false;
    if (std::memcmp(code, replacement, size) == 0)
        return true;
    if (std::memcmp(code, expected, size) != 0)
        return false;
    DWORD previous = 0;
    if (!VirtualProtect(code, size, PAGE_EXECUTE_READWRITE, &previous))
        return false;
    std::memcpy(code, replacement, size);
    VirtualProtect(code, size, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), code, size);
    return true;
}

bool stopHotbarDraw() noexcept
{
    if (hotbarStopped)
        return true;
    if (!forkInWorld())
        return false;
    // The fork already skips its numbered hotbar when this byte is clear. Force that skip.
    const unsigned char hotbarGate[] = {0x74, 0x17};
    const unsigned char hotbarSkip[] = {0xEB, 0x17};
    // Keep the layout value from the previous HUD row and do not draw the heart bar.
    const unsigned char healthCall[] = {0xE8, 0x56, 0x63, 0xFF, 0xFF};
    const unsigned char healthKeep[] = {0x4C, 0x89, 0xF8, 0x90, 0x90};
    static bool noted = false;
    if (!writeCode(0x117e2b, hotbarGate, hotbarSkip, sizeof hotbarSkip)) {
        if (!noted) {
            noted = true;
            noteLoad("fork", "hotbar", false, "gate changed");
        }
        return false;
    }
    if (!writeCode(0x1be2d5, healthCall, healthKeep, sizeof healthKeep)) {
        if (!noted) {
            noted = true;
            noteLoad("fork", "health", false, "call changed");
        }
        return false;
    }
    hotbarStopped = true;
    noteLoad("fork", "hotbar", true, "stopped");
    noteLoad("fork", "health", true, "stopped");
    return true;
}

bool forkMethodDetected(const char* name) noexcept
{
    if (!name || ef4Layout())
        return false;
    if (std::strcmp(name, "hotbar") == 0) {
        const unsigned char gate[] = {0x74, 0x17};
        const auto* code = reinterpret_cast<const unsigned char*>(
            reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + 0x117e2b);
        return hotbarStopped || (readable(code, sizeof gate) && std::memcmp(code, gate, sizeof gate) == 0);
    }
    if (std::strcmp(name, "context-menu") == 0)
        return contextMenuReady || prologueMatches(reinterpret_cast<const unsigned char*>(
            reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + menuFill));
    return false;
}

bool forkMethodStop(const char* name) noexcept
{
    if (!forkMethodDetected(name))
        return false;
    if (std::strcmp(name, "hotbar") == 0)
        return stopHotbarDraw();
    if (std::strcmp(name, "context-menu") == 0) {
        if (!originalFill && !contextMenuStopped)
            return false;
        contextMenuStopped = true;
        noteLoad("fork", "context-menu", true, "stopped");
        return true;
    }
    return false;
}

bool forkHotbarStopped() noexcept
{
    return hotbarStopped;
}

void watchForkContextMenu() noexcept
{
    static bool installed = false;
    if (installed || nativeLayout())
        return;
    installed = true;
    auto* code = reinterpret_cast<unsigned char*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + menuFill);
    if (!readable(code, hookBytes) || !prologueMatches(code)) {
        noteLoad("fork", "menu", false, "filler changed");
        return;
    }
    auto* trampoline = static_cast<unsigned char*>(VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!trampoline) {
        noteLoad("fork", "menu", false, "no trampoline");
        return;
    }
    std::memcpy(trampoline, code, hookBytes);
    trampoline[hookBytes] = 0xFF;
    trampoline[hookBytes + 1] = 0x25;
    std::memset(trampoline + hookBytes + 2, 0, 4);
    const auto resume = reinterpret_cast<uintptr_t>(code + hookBytes);
    std::memcpy(trampoline + hookBytes + 6, &resume, sizeof resume);
    originalFill = reinterpret_cast<Fill>(trampoline);
    unsigned char jump[hookBytes] = {0xFF, 0x25, 0, 0, 0, 0};
    const auto destination = reinterpret_cast<uintptr_t>(&fillHook);
    std::memcpy(jump + 6, &destination, sizeof destination);
    DWORD previous = 0;
    if (!VirtualProtect(code, hookBytes, PAGE_EXECUTE_READWRITE, &previous)) {
        noteLoad("fork", "menu", false, "page is protected");
        return;
    }
    std::memcpy(code, jump, hookBytes);
    VirtualProtect(code, hookBytes, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), code, hookBytes);
    contextMenuReady = true;
    noteLoad("fork", "menu", true, "watching");
}

volatile unsigned char hotbarSeenFlag = 0;

void watchForkHotbar() noexcept
{
    static bool installed = false;
    if (installed || nativeLayout())
        return;
    installed = true;
    constexpr uintptr_t hotbar = 0x1a9b70;
    constexpr size_t stolen = 17;
    const unsigned char expected[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0xB8, 0x08, 0x11, 0x00, 0x00
    };
    auto* code = reinterpret_cast<unsigned char*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + hotbar);
    if (!readable(code, stolen) || std::memcmp(code, expected, stolen) != 0) {
        noteLoad("fork", "hotbar", false, "entry changed");
        return;
    }
    auto* stub = static_cast<unsigned char*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!stub) {
        noteLoad("fork", "hotbar", false, "no stub");
        return;
    }
    size_t at = 0;
    const unsigned char mark[] = {0x9C, 0x50, 0x48, 0xB8};
    std::memcpy(stub + at, mark, sizeof mark);
    at += sizeof mark;
    const auto flag = reinterpret_cast<uintptr_t>(&hotbarSeenFlag);
    std::memcpy(stub + at, &flag, sizeof flag);
    at += sizeof flag;
    const unsigned char store[] = {0xC6, 0x00, 0x01, 0x58, 0x9D};
    std::memcpy(stub + at, store, sizeof store);
    at += sizeof store;
    std::memcpy(stub + at, code, stolen);
    at += stolen;
    stub[at++] = 0xFF;
    stub[at++] = 0x25;
    std::memset(stub + at, 0, 4);
    at += 4;
    const auto resume = reinterpret_cast<uintptr_t>(code + stolen);
    std::memcpy(stub + at, &resume, sizeof resume);
    unsigned char jump[stolen] = {0xFF, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    const auto destination = reinterpret_cast<uintptr_t>(stub);
    std::memcpy(jump + 6, &destination, sizeof destination);
    DWORD previous = 0;
    if (!VirtualProtect(code, stolen, PAGE_EXECUTE_READWRITE, &previous)) {
        noteLoad("fork", "hotbar", false, "page is protected");
        return;
    }
    std::memcpy(code, jump, stolen);
    VirtualProtect(code, stolen, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), code, stolen);
    FlushInstructionCache(GetCurrentProcess(), stub, 64);
    noteLoad("fork", "hotbar", true, "watching");
}

bool forkHotbarSeen() noexcept
{
    return hotbarSeenFlag != 0;
}
}
