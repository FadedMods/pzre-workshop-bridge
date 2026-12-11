#include "runtime_memory_query.hpp"
#include "runtime.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>

namespace pzre {

thread_local bool memoryQueryFrameActive = false;

namespace {

constexpr uint64_t querySamplePeriod = 127;
constexpr int64_t reportSeconds = 5;

int64_t frequency() noexcept
{
    static const auto rate = []() noexcept {
        wchar_t flag[2]{};
        LARGE_INTEGER counter{};
        return GetEnvironmentVariableW(L"PZRE_WORKSHOP_MEMORY_QUERY_TIMING", flag, 2) == 1 && flag[0] == L'1' &&
            QueryPerformanceFrequency(&counter) ? counter.QuadPart : 0;
    }();
    return rate;
}

int64_t timestamp() noexcept
{
    LARGE_INTEGER now{};
    return QueryPerformanceCounter(&now) ? now.QuadPart : 0;
}

struct Queries {
    uint64_t frames = 0;
    uint64_t total = 0;
    uint64_t mainImage = 0;
    uint64_t mainData = 0;
    uint64_t privatePages = 0;
    uint64_t mappedPages = 0;
    uint64_t failure = 0;
    uint64_t samples = 0;
    int64_t sampleSum = 0;
    int64_t sampleMax = 0;
};

thread_local Queries queries;
thread_local int64_t windowStart = 0;
thread_local uint64_t sequence = 0;
thread_local uint64_t report = 0;

void writeWindow(int64_t elapsed, int64_t rate) noexcept
{
    try {
        std::wstring executable(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (!length || length >= executable.size())
            return;
        executable.resize(length);
        const auto output = fs::path(executable).parent_path() / L"workshop-bridge" / L"runtime" / L"memory-query.tsv";
        std::ofstream file(output, std::ios::binary | std::ios::app);
        if (!file)
            return;
        file.seekp(0, std::ios::end);
        if (file.tellp() == 0)
            file << "pid\tinterval\tframes\telapsed_ms\tqueries\tqueries_per_frame\tmain_image\tmain_data"
                 << "\tprivate\tmapped\tfailed\tlatency_samples\tsampled_mean_us\tsampled_max_us\testimated_query_ms_per_frame\n";
        const double millisecondsPerTick = 1000.0 / static_cast<double>(rate);
        const double perFrame = static_cast<double>(queries.total) / static_cast<double>(queries.frames);
        const double meanUs = queries.samples ? static_cast<double>(queries.sampleSum) * millisecondsPerTick * 1000.0 /
            static_cast<double>(queries.samples) : 0.0;
        std::ostringstream row;
        row.imbue(std::locale::classic());
        row << std::fixed << std::setprecision(3) << GetCurrentProcessId() << '\t' << ++report << '\t'
            << queries.frames << '\t' << static_cast<double>(elapsed) * millisecondsPerTick << '\t' << queries.total << '\t'
            << perFrame << '\t' << queries.mainImage << '\t' << queries.mainData << '\t' << queries.privatePages << '\t'
            << queries.mappedPages << '\t' << queries.failure << '\t' << queries.samples << '\t' << meanUs << '\t'
            << static_cast<double>(queries.sampleMax) * millisecondsPerTick * 1000.0 << '\t' << meanUs * perFrame / 1000.0
            << '\n';
        file << row.str();
    }
    catch (const std::exception&) {
        log("Could not write memory query timing");
    }
}

}

void sampleMemoryQueryFrame(bool active) noexcept
{
    const auto rate = frequency();
    if (rate <= 0)
        return;
    if (!active) {
        memoryQueryFrameActive = false;
        windowStart = 0;
        queries = {};
        return;
    }
    const auto now = timestamp();
    if (!now)
        return;
    if (!windowStart)
        windowStart = now;
    else {
        ++queries.frames;
        if (now - windowStart >= rate * reportSeconds) {
            writeWindow(now - windowStart, rate);
            queries = {};
            windowStart = now;
        }
    }
    memoryQueryFrameActive = true;
}

void MemoryQueryTimingScope::startSample() noexcept
{
    if (++sequence % querySamplePeriod == 0)
        started = timestamp();
}

void MemoryQueryTimingScope::record(const MEMORY_BASIC_INFORMATION& info, bool queried) noexcept
{
    if (started) {
        const auto elapsed = timestamp() - started;
        if (elapsed > 0) {
            ++queries.samples;
            queries.sampleSum += elapsed;
            queries.sampleMax = std::max(queries.sampleMax, elapsed);
        }
    }
    ++queries.total;
    if (!queried) {
        ++queries.failure;
        return;
    }
    if (info.Type == MEM_IMAGE) {
        static const HMODULE game = GetModuleHandleW(nullptr);
        if (info.AllocationBase == game) {
            ++queries.mainImage;
            const DWORD access = info.Protect & 0xff;
            if (info.State == MEM_COMMIT && (info.Protect & PAGE_GUARD) == 0 &&
                (access == PAGE_READONLY || access == PAGE_READWRITE || access == PAGE_WRITECOPY))
                ++queries.mainData;
        }
    } else if (info.Type == MEM_PRIVATE)
        ++queries.privatePages;
    else if (info.Type == MEM_MAPPED)
        ++queries.mappedPages;
}

}
