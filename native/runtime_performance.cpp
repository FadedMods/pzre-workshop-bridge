#include "runtime_performance.hpp"
#include "mod_profiler.hpp"
#include "runtime.hpp"

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <locale>
#include <new>
#include <sstream>

namespace pzre {
namespace {

constexpr int64_t windowSeconds = 5;
constexpr size_t phaseCount = static_cast<size_t>(GameplayPhase::Count);
constexpr size_t callbackSlots = 2048;
constexpr size_t callbackProbeLimit = 16;
constexpr size_t leadingCallbacks = 10;

bool environmentEnabled(const wchar_t* name) noexcept
{
    wchar_t option[2]{};
    return GetEnvironmentVariableW(name, option, 2) == 1 && option[0] == L'1';
}

struct TimingConfig {
    int64_t frequency = 0;
    bool luaCallbacks = false;
    bool modProfiler = false;
    bool rawFrames = false;
};

const TimingConfig& config() noexcept
{
    static const auto value = []() noexcept {
        LARGE_INTEGER frequency{};
        const bool raw = environmentEnabled(L"PZRE_WORKSHOP_FRAME_TIMING");
        const bool mods = environmentEnabled(L"PZRE_WORKSHOP_MOD_PROFILER");
        if ((!raw && !mods) || !QueryPerformanceFrequency(&frequency))
            return TimingConfig{};
        return TimingConfig{frequency.QuadPart, raw && environmentEnabled(L"PZRE_WORKSHOP_LUA_CALLBACK_TIMING"), mods, raw};
    }();
    return value;
}

int64_t timestamp() noexcept
{
    LARGE_INTEGER now{};
    return QueryPerformanceCounter(&now) ? now.QuadPart : 0;
}

template <size_t Capacity>
void copyLabel(std::array<char, Capacity>& target, std::string_view text, bool retainSuffix = false) noexcept
{
    if (text.size() >= Capacity) {
        if (retainSuffix)
            text.remove_prefix(text.size() - Capacity + 1);
        else
            text = text.substr(0, Capacity - 1);
    }
    size_t count = 0;
    for (const char c : text)
        target[count++] = c == '\t' || c == '\r' || c == '\n' || c == '\0' ? ' ' : c;
    target[count] = '\0';
}

struct CallbackTiming {
    std::array<char, 48> event;
    std::array<char, 144> source;
    uint64_t calls = 0;
    int64_t elapsed = 0;
    int64_t max = 0;
};

uint64_t hashLabel(uint64_t hash, const char* label) noexcept
{
    for (; *label; ++label)
        hash = (hash ^ static_cast<unsigned char>(*label)) * 1099511628211ull;
    return (hash ^ 0xff) * 1099511628211ull;
}

struct FrameTiming {
    std::array<int64_t, 8192> intervals;
    std::array<int64_t, phaseCount> phases{};
    std::array<int64_t, phaseCount> phaseFrame{};
    std::array<int64_t, phaseCount> phaseMax{};
    std::array<CallbackTiming, callbackSlots> callbacks;
    size_t count = 0;
    uint64_t serial = 0;
    uint64_t report = 0;
    uint64_t untrackedCallbacks = 0;
    int64_t start = 0;
    int64_t last = 0;

    void recordCallback(const char* event, const char* source, int64_t elapsed) noexcept
    {
        const auto hash = hashLabel(hashLabel(14695981039346656037ull, event), source);
        for (size_t step = 0; step < callbackProbeLimit; ++step) {
            auto& callback = callbacks[(static_cast<size_t>(hash) + step) % callbacks.size()];
            if (callback.calls == 0) {
                std::memcpy(callback.event.data(), event, std::strlen(event) + 1);
                std::memcpy(callback.source.data(), source, std::strlen(source) + 1);
                callback.calls = 1;
                callback.elapsed = callback.max = elapsed;
                return;
            }
            if (std::strcmp(callback.event.data(), event) == 0 && std::strcmp(callback.source.data(), source) == 0) {
                ++callback.calls;
                callback.elapsed += elapsed;
                callback.max = std::max(callback.max, elapsed);
                return;
            }
        }
        ++untrackedCallbacks;
    }

    void publish(int64_t elapsed, const TimingConfig& options) noexcept
    {
        std::sort(intervals.begin(), intervals.begin() + count);
        const double millisecondsPerTick = 1000.0 / static_cast<double>(options.frequency);
        const auto percentile = [&](size_t percentage) {
            const auto rank = (count * percentage + 99) / 100;
            return static_cast<double>(intervals[rank - 1]) * millisecondsPerTick;
        };
        const double elapsedMs = static_cast<double>(elapsed) * millisecondsPerTick;
        const double fps = static_cast<double>(count) * 1000.0 / elapsedMs;
        const double p50 = percentile(50), p95 = percentile(95), p99 = percentile(99), max = percentile(100);
        char message[192]{};
        std::snprintf(message, sizeof(message),
            "frames=%zu elapsed_ms=%.3f fps=%.2f p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f max_ms=%.3f",
            count, elapsedMs, fps, p50, p95, p99, max);
        log("Gameplay frame intervals", message);

        try {
            std::wstring executable(32768, L'\0');
            const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
            if (!length || length >= executable.size())
                return;
            executable.resize(length);
            const auto output = fs::path(executable).parent_path() / L"workshop-bridge" / L"runtime" / L"frame-timing.tsv";
            std::ofstream file(output, std::ios::binary | std::ios::app);
            if (!file)
                return;
            file.seekp(0, std::ios::end);
            if (file.tellp() == 0)
                file << "pid\tinterval\tframes\telapsed_ms\tfps\tp50_ms\tp95_ms\tp99_ms\tmax_ms"
                     << "\tnative_play_ms_per_frame\tbridge_frame_ms_per_frame\tjava_frame_ms_per_frame"
                     << "\tlua_events_ms_per_frame\tlua_ui_ms_per_frame\tui_raster_ms_per_frame"
                     << "\tnative_play_max_ms\tbridge_frame_max_ms\tjava_frame_max_ms"
                     << "\tlua_events_max_ms\tlua_ui_max_ms\tui_raster_max_ms"
                     << "\tlua_callback_timing\tuntracked_callback_calls\ttop_lua_callbacks\n";

            std::ostringstream row;
            row.imbue(std::locale::classic());
            row << std::fixed << std::setprecision(3) << GetCurrentProcessId() << '\t' << ++report << '\t'
                << count << '\t' << elapsedMs << '\t' << fps << '\t' << p50 << '\t' << p95 << '\t' << p99 << '\t' << max;
            for (const auto phase : phases)
                row << '\t' << static_cast<double>(phase) * millisecondsPerTick / static_cast<double>(count);
            for (const auto phase : phaseMax)
                row << '\t' << static_cast<double>(phase) * millisecondsPerTick;
            row << '\t' << options.luaCallbacks << '\t' << untrackedCallbacks << '\t';
            if (options.luaCallbacks) {
                std::array<const CallbackTiming*, callbackSlots> ordered;
                size_t used = 0;
                for (const auto& callback : callbacks) {
                    if (callback.calls)
                        ordered[used++] = &callback;
                }
                const auto top = std::min(used, leadingCallbacks);
                std::partial_sort(ordered.begin(), ordered.begin() + top, ordered.begin() + used,
                    [](const auto* left, const auto* right) { return left->elapsed > right->elapsed; });
                for (size_t i = 0; i < top; ++i) {
                    const auto& callback = *ordered[i];
                    if (i != 0)
                        row << " | ";
                    row << callback.event.data() << ' ' << callback.source.data() << " calls=" << callback.calls
                        << " total_ms=" << static_cast<double>(callback.elapsed) * millisecondsPerTick
                        << " max_ms=" << static_cast<double>(callback.max) * millisecondsPerTick;
                }
            }
            file << row.str() << '\n';
        } catch (const std::exception&) {
            log("Could not write gameplay frame timing");
        }
    }

    void reset(int64_t now, bool luaCallbacks) noexcept
    {
        start = last = now;
        count = 0;
        phases.fill(0);
        phaseFrame.fill(0);
        phaseMax.fill(0);
        untrackedCallbacks = 0;
        if (luaCallbacks) {
            for (auto& callback : callbacks)
                callback.calls = 0;
        }
    }

    void record(int64_t now, const TimingConfig& options) noexcept
    {
        if (last == 0 || now <= last) {
            reset(now, options.luaCallbacks);
            if (options.modProfiler) profileFrame(true, 0, phaseFrame, false);
            return;
        }
        intervals[count++] = now - last;
        const auto elapsed = now - start;
        const bool due = elapsed >= options.frequency * windowSeconds || count == intervals.size();
        if (options.modProfiler) profileFrame(true, now - last, phaseFrame, due);
        for (size_t i = 0; i < phaseCount; ++i) {
            phases[i] += phaseFrame[i];
            phaseMax[i] = std::max(phaseMax[i], phaseFrame[i]);
            phaseFrame[i] = 0;
        }
        last = now;
        if (due) {
            if (options.rawFrames) publish(elapsed, options);
            reset(now, options.luaCallbacks);
        }
    }
};

thread_local std::unique_ptr<FrameTiming> timing;

bool activeFrame() noexcept
{
    return timing && timing->last != 0;
}

}

void sampleGameplayFrame(bool active) noexcept
{
    const auto& options = config();
    if (options.frequency <= 0)
        return;
    if (!active) {
        if (activeFrame()) {
            if (options.modProfiler) profileFrame(false, 0, timing->phaseFrame, true);
            timing->reset(0, options.luaCallbacks);
        }
        return;
    }
    if (!timing)
        timing.reset(new (std::nothrow) FrameTiming);
    if (timing) {
        ++timing->serial;
        if (const auto now = timestamp())
            timing->record(now, options);
    }
}

GameplayTimingScope::GameplayTimingScope(GameplayPhase phaseToMeasure) noexcept : phase(phaseToMeasure)
{
    if (activeFrame()) {
        frame = timing->serial;
        start = timestamp();
    }
}

GameplayTimingScope::~GameplayTimingScope()
{
    if (!start || !activeFrame() || timing->serial != frame)
        return;
    const auto now = timestamp();
    if (now > start)
        timing->phaseFrame[static_cast<size_t>(phase)] += now - start;
}

bool gameplayLuaCallbackTimingEnabled() noexcept
{
    return activeFrame() && config().luaCallbacks;
}

bool gameplayLuaCallbackTimingRequested() noexcept
{
    return config().luaCallbacks || config().modProfiler;
}

LuaCallbackTimingStamp beginLuaCallbackTiming() noexcept
{
    if (!gameplayLuaCallbackTimingEnabled() && !collectingModTimes()) return {};
    return {timestamp(), activeFrame() ? timing->serial : 0, accountedModTime(),
        modApiCounts ? *modApiCounts : LuaApiCounts{}};
}

int64_t elapsedLuaCallbackTiming(LuaCallbackTimingStamp stamp) noexcept
{
    if (stamp.start <= 0 || (stamp.frame ? !activeFrame() || timing->serial != stamp.frame : !collectingModTimes()))
        return 0;
    const auto now = timestamp();
    return now > stamp.start ? now - stamp.start : 0;
}

void recordLuaCallbackTiming(std::string_view name, std::string_view location, int64_t elapsed) noexcept
{
    if (elapsed <= 0 || !gameplayLuaCallbackTimingEnabled())
        return;
    std::array<char, 48> event;
    std::array<char, 144> source;
    copyLabel(event, name);
    copyLabel(source, location, true);
    timing->recordCallback(event.data(), source.data(), elapsed);
}

LuaCallbackTimingScope::LuaCallbackTimingScope(std::string_view eventName, std::string_view sourceName, int lineNumber) noexcept
    : stamp(beginLuaCallbackTiming()), event(eventName), source(sourceName), line(lineNumber) {}

LuaCallbackTimingScope::~LuaCallbackTimingScope()
{
    if (!stamp.start) return;
    const auto elapsed = elapsedLuaCallbackTiming(stamp);
    if (elapsed <= 0) return;
    profileCallback(event, source, line, elapsed, stamp);
    recordLuaCallbackTiming(event, source, elapsed);
}

}
