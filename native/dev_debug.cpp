#include "dev_debug.hpp"
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace pzre {
namespace {

std::atomic<bool> g_enabled{false};
std::mutex g_mutex;
std::ofstream g_file;
ULONGLONG g_startTick = 0;

std::filesystem::path debugLogPath()
{
    std::wstring exe(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (size == 0 || size >= exe.size())
        return {};
    exe.resize(size);
    const auto dir = std::filesystem::path(exe).parent_path() / L"workshop-bridge" / L"runtime";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir / L"dev-debug.log";
}

void writeLineLocked(const char* category, const char* subject, const char* detail) noexcept
{
    if (!g_file.is_open())
        return;
    const ULONGLONG elapsed = GetTickCount64() - g_startTick;
    const unsigned long long totalSec = elapsed / 1000ULL;
    const unsigned int ms = static_cast<unsigned int>(elapsed % 1000ULL);
    const unsigned int sec = static_cast<unsigned int>(totalSec % 60ULL);
    const unsigned int min = static_cast<unsigned int>((totalSec / 60ULL) % 60ULL);
    const unsigned int hr = static_cast<unsigned int>(totalSec / 3600ULL);
    char prefix[96];
    std::snprintf(prefix, sizeof prefix, "+%02u:%02u:%02u.%03u [tid=%lu] [%s] ",
        hr, min, sec, ms, static_cast<unsigned long>(GetCurrentThreadId()),
        category && *category ? category : "DBG");
    g_file << prefix;
    if (subject && *subject)
        g_file << subject;
    if (detail && *detail) {
        if (subject && *subject)
            g_file << " | ";
        // Keep single-line records clean while preserving multi-line Lua tracebacks indented.
        for (const char* p = detail; *p; ++p) {
            if (*p == '\r')
                continue;
            if (*p == '\n')
                g_file << "\n    ";
            else
                g_file << *p;
        }
    }
    g_file << '\n';
    g_file.flush();
}

} // namespace

void devDebugInit() noexcept
{
    try {
        wchar_t flag[16]{};
        const DWORD len = GetEnvironmentVariableW(L"PZRE_WORKSHOP_DEBUG", flag, static_cast<DWORD>(std::size(flag)));
        if (len == 0 || flag[0] != L'1') {
            g_enabled.store(false, std::memory_order_release);
            return;
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_file.is_open())
            return;
        const auto path = debugLogPath();
        if (path.empty())
            return;
        g_file.open(path, std::ios::binary | std::ios::trunc);
        if (!g_file.is_open())
            return;
        g_startTick = GetTickCount64();
        g_enabled.store(true, std::memory_order_release);
        char header[160];
        std::snprintf(header, sizeof header, "session pid=%lu", static_cast<unsigned long>(GetCurrentProcessId()));
        writeLineLocked("INIT", "PZ:RE Workshop Bridge Dev Debug Mode", header);
    }
    catch (...) {}
}

bool devDebugEnabled() noexcept
{
    return g_enabled.load(std::memory_order_relaxed);
}

void devDebugLog(const char* category, const char* subject, const char* detail) noexcept
{
    if (!devDebugEnabled())
        return;
    try {
        std::lock_guard<std::mutex> lock(g_mutex);
        writeLineLocked(category, subject, detail);
    }
    catch (...) {}
}

void devDebugHeartbeat(float x, float y, float z, bool playing, int uiScene) noexcept
{
    if (!devDebugEnabled())
        return;
    static ULONGLONG lastTick = 0;
    static int lastCellX = INT_MIN;
    static int lastCellY = INT_MIN;
    static bool lastPlaying = false;
    static int lastScene = -1;

    const int cellX = static_cast<int>(std::floor(x / 256.0f));
    const int cellY = static_cast<int>(std::floor(y / 256.0f));
    const ULONGLONG now = GetTickCount64();
    const bool stateChanged = (playing != lastPlaying) || (uiScene != lastScene) ||
        (playing && (cellX != lastCellX || cellY != lastCellY));
    if (!stateChanged && (now - lastTick) < 3000ULL)
        return;

    lastTick = now;
    lastCellX = cellX;
    lastCellY = cellY;
    lastPlaying = playing;
    lastScene = uiScene;

    char buf[160];
    std::snprintf(buf, sizeof buf, "pos=(%.1f, %.1f, %.1f) cell=(%d_%d) playing=%d scene=%d",
        x, y, z, cellX, cellY, playing ? 1 : 0, uiScene);
    devDebugLog("WORLD", stateChanged ? "state-change" : "heartbeat", buf);
}

} // namespace pzre
