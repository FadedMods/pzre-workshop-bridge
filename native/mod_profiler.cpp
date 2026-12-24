#include "mod_profiler.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace pzre {
namespace {
int64_t counter() noexcept
{
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

// Keep absolute paths out of reports, including labels supplied by scripts.
std::string label(std::string_view text)
{
    const auto slash = text.find_last_of("/\\:");
    if (slash != text.npos)
        text.remove_prefix(slash + 1);
    std::string result(text.substr(0, 160));
    for (char& c : result)
        if (static_cast<unsigned char>(c) < 32) c = ' ';
    return result.empty() ? "unknown" : result;
}

struct Cost {
    uint64_t calls = 0;
    int64_t total = 0, peak = 0;
    std::string slowest;

    void add(int64_t ticks, std::string_view event, std::string_view source, int line)
    {
        ++calls;
        total += ticks;
        if (ticks > peak) {
            peak = ticks;
            slowest = label(event) + " " + label(source);
            if (line > 0) slowest += ":" + std::to_string(line);
        }
    }
};

struct Mod {
    Cost boot, game, frame;
    LuaApiCounts api{}, frameApi{};
    int64_t worstFrame = 0;
    uint64_t heavyFrames = 0;
};

using Row = std::pair<const std::string, Mod>;
struct Spike {
    uint64_t frame = 0;
    int64_t interval = 0, largest = 0;
    FramePhases phases{};
    std::string name, callback;
};

struct Report {
    fs::path output;
    int64_t frequency;
    std::map<std::string, Mod> mods;
    std::map<std::string, Mod*, std::less<>> owners;
    std::vector<std::pair<const char*, int64_t>> stages;
    std::array<Spike, 8> spikes;
    uint64_t frames = 0, slow = 0, entries = 0, dropped = 0;
    int64_t duration = 0, entryTime = 0;
    FramePhases totals{};
    bool entering = false;
    std::string stock;

    Report(const Config& config, int64_t hz)
        : output(config.profilePath.parent_path() / L"mod-profile.txt"), frequency(hz)
    {
        if (!config.stockLuaRoot.empty())
            stock = (config.stockLuaRoot / L"").u8string();
        for (const auto& script : config.lua) {
            auto parent = script.path.lexically_normal().parent_path();
            while (!parent.empty() && parent != parent.root_path()) {
                const auto it = config.modRoots.find(parent);
                if (it != config.modRoots.end()) {
                    owners.emplace(script.path.u8string(), &mods[label(it->second)]);
                    break;
                }
                parent = parent.parent_path();
            }
        }
    }

    Mod& owner(std::string_view source)
    {
        const auto found = owners.find(source);
        if (found != owners.end()) return *found->second;
        if (!stock.empty() && source.substr(0, stock.size()) == stock) return mods["[stock Lua]"];
        return mods["[unattributed]"];
    }

    double ms(int64_t ticks) const noexcept
    {
        return static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency);
    }

    void finishFrame(int64_t interval, const FramePhases& phases)
    {
        if (entering) {
            ++entries;
            entryTime += interval;
        } else {
            ++frames;
            duration += interval;
            if (interval * 60 > frequency) ++slow;
            for (size_t i = 0; i < phases.size(); ++i) totals[i] += phases[i];
        }
        Row* leader = nullptr;
        for (auto& row : mods) {
            auto& mod = row.second;
            const auto& sample = mod.frame;
            if (!sample.calls) continue;
            auto& cost = entering ? mod.boot : mod.game;
            cost.calls += sample.calls;
            cost.total += sample.total;
            if (sample.peak > cost.peak) {
                cost.peak = sample.peak;
                cost.slowest = sample.slowest;
            }
            if (!entering) {
                mod.api.traits += mod.frameApi.traits;
                mod.api.items += mod.frameApi.items;
                mod.api.zombies += mod.frameApi.zombies;
                mod.api.queries += mod.frameApi.queries;
                mod.api.queryTicks += mod.frameApi.queryTicks;
                mod.worstFrame = std::max(mod.worstFrame, sample.total);
                if (sample.total * 1000 >= frequency * 4) ++mod.heavyFrames;
                if (!leader || sample.total > leader->second.frame.total) leader = &row;
            }
        }
        if (!entering && interval > spikes.back().interval) {
            auto& spike = spikes.back();
            spike = {frames, interval, 0, phases, "-", "-"};
            if (leader) {
                spike.name = leader->first;
                spike.largest = leader->second.frame.total;
                spike.callback = leader->second.frame.slowest;
            }
            std::sort(spikes.begin(), spikes.end(), [](const Spike& a, const Spike& b) {
                return a.interval > b.interval;
            });
        }
        clearFrame();
    }

    void clearFrame() noexcept
    {
        entering = false;
        for (auto& row : mods) {
            row.second.frameApi = {};
            if (auto& cost = row.second.frame; cost.calls) {
                cost.calls = 0;
                cost.total = cost.peak = 0;
                cost.slowest.clear();
            }
        }
    }

    void publish() const
    {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::fixed << std::setprecision(3)
            << "Workshop Bridge  |  Lua mod profiler  |  PID " << GetCurrentProcessId() << "\r\n"
            << "Gameplay   " << frames << " frames   " << (duration ? 1000.0 * frames / ms(duration) : 0.0)
            << " FPS   " << slow << " frames over 16.67 ms   " << dropped << " missed timings\r\n"
            << "World entry   " << entries << " frames   " << ms(entryTime) << " ms (excluded from gameplay)\r\n";
        const auto phase = [&](const FramePhases& values, GameplayPhase id) { return ms(values[static_cast<size_t>(id)]); };
        if (frames)
            out << "Mean ms/frame   native play " << phase(totals, GameplayPhase::NativePlay) / frames
                << "   bridge " << phase(totals, GameplayPhase::BridgeFrame) / frames
                << "   Lua events " << phase(totals, GameplayPhase::LuaEvents) / frames
                << "   Lua UI " << phase(totals, GameplayPhase::LuaUi) / frames
                << "   Java " << phase(totals, GameplayPhase::JavaFrame) / frames << "\r\n";
        out << "Times include work inside Lua calls. Nested timed calls count once. Engine phases can overlap.\r\n"
            << "A slow frame can include rendering, GC or waits. Confirm suspects by retesting the same scene.\r\n";
        out << "\r\nLONGEST GAMEPLAY FRAMES  |  Largest Lua contributor in that frame (ms)\r\n"
            << "    frame    interval      native      bridge      mod ms   Mod  |  Slowest callback\r\n";
        for (const auto& s : spikes) {
            if (!s.frame) continue;
            out << std::setw(9) << s.frame << std::setw(12) << ms(s.interval)
                << std::setw(12) << phase(s.phases, GameplayPhase::NativePlay)
                << std::setw(12) << phase(s.phases, GameplayPhase::BridgeFrame)
                << std::setw(12) << ms(s.largest) << "   " << s.name << "  |  " << s.callback << "\r\n";
        }
        std::vector<const Row*> rows;
        for (const auto& row : mods) rows.push_back(&row);
        const auto rank = [&](auto score) {
            std::sort(rows.begin(), rows.end(), [&](const Row* a, const Row* b) {
                const auto left = score(a->second), right = score(b->second);
                return left != right ? left > right : a->first < b->first;
            });
        };
        out << "\r\nGAMEPLAY  |  Ranked by total Lua time in ms\r\n"
            << " ms/frame   peak/frame   frames>=4ms   peak/call       total       calls   Mod  |  Slowest callback\r\n";
        rank([](const Mod& m) { return m.game.total; });
        for (auto row : rows) {
            const auto& mod = row->second;
            const auto& cost = mod.game;
            if (!cost.calls) continue;
            out << std::setw(9) << ms(cost.total) / frames << std::setw(13) << ms(mod.worstFrame)
                << std::setw(14) << mod.heavyFrames << std::setw(12) << ms(cost.peak)
                << std::setw(12) << ms(cost.total) << std::setw(12) << cost.calls
                << "   " << row->first << "  |  " << cost.slowest << "\r\n";
        }
        if (frames) {
            out << "\r\nGAMEPLAY API  |  Native memory checks inside timed Lua callbacks (included above)\r\n"
                << "Trait checks count hasTrait and CharacterTraits.get. Item calls count item property reads; zombie calls count zombie property reads. Query time covers VirtualQuery across all APIs.\r\n"
                << " query ms/frame   queries/frame   total queries   trait checks   item calls   zombie calls   Mod\r\n";
            rank([](const Mod& m) { return m.api.queryTicks; });
            for (auto row : rows) {
                const auto& api = row->second.api;
                if (!api.queries && !api.traits && !api.items && !api.zombies) continue;
                out << std::setw(15) << ms(api.queryTicks) / frames
                    << std::setw(16) << static_cast<double>(api.queries) / frames
                    << std::setw(16) << api.queries << std::setw(15) << api.traits << std::setw(14) << api.items << std::setw(15) << api.zombies
                    << "   " << row->first << "\r\n";
            }
        }
        out << "\r\nSTARTUP AND WORLD ENTRY  |  Bridge startup stages (ms)\r\n";
        for (const auto& stage : stages)
            out << std::setw(12) << ms(stage.second) << "   " << stage.first << "\r\n";
        out << "       total   peak/call       calls   Mod  |  Slowest script or callback (ms)\r\n";
        rank([](const Mod& m) { return m.boot.total; });
        for (auto row : rows) {
            const auto& cost = row->second.boot;
            if (cost.calls)
                out << std::setw(12) << ms(cost.total) << std::setw(12) << ms(cost.peak)
                    << std::setw(12) << cost.calls << "   " << row->first << "  |  " << cost.slowest << "\r\n";
        }
        auto tmp = output;
        tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
        file << out.str();
        file.close();
        if (!file || !MoveFileExW(tmp.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmp.c_str());
            log("Could not publish mod-profile.txt");
        }
    }
};

std::unique_ptr<Report> report;
std::atomic<bool> ready{false};
thread_local Report* active = nullptr;
thread_local bool loading = false;
thread_local int64_t accounted = 0;
thread_local LuaApiCounts pending{};
}

thread_local LuaApiCounts* modApiCounts = nullptr;

ModStartup::ModStartup(const Config& config) noexcept
{
    wchar_t option[2]{};
    LARGE_INTEGER hz{};
    if (GetEnvironmentVariableW(L"PZRE_WORKSHOP_MOD_PROFILER", option, 2) != 1 ||
        option[0] != L'1' || !QueryPerformanceFrequency(&hz)) return;
    try {
        report = std::make_unique<Report>(config, hz.QuadPart);
        stage("Selected mods and sandbox");
    } catch (...) { log("Could not start mod profiler"); }
}

void ModStartup::stage(const char* next) noexcept
{
    if (!report) return;
    const auto now = counter();
    if (current) {
        try { report->stages.emplace_back(current, now - started); }
        catch (...) { ++report->dropped; }
    }
    current = next;
    started = now;
}

ModStartup::~ModStartup()
{
    if (!report) return;
    stage(nullptr);
    try { report->publish(); }
    catch (...) { log("Could not write startup profile"); }
    ready.store(true, std::memory_order_release);
}

ModLuaBoot::ModLuaBoot() noexcept
{
    active = report.get();
    loading = true;
}

ModLuaBoot::~ModLuaBoot()
{
    loading = false;
    active = nullptr;
}

void profileFrame(bool playing, int64_t interval, const FramePhases& phases, bool publish) noexcept
{
    if (!ready.load(std::memory_order_acquire)) return;
    try {
        if (active && interval > 0) active->finishFrame(interval, phases);
        else if (active) active->clearFrame();
        if (active && (publish || !playing)) active->publish();
    } catch (...) {
        ++report->dropped;
        report->clearFrame();
    }
    active = playing ? report.get() : nullptr;
    pending = {};
    modApiCounts = active ? &pending : nullptr;
}

void profileWorldEntry() noexcept
{
    if (active && !loading) active->entering = true;
}

bool collectingModTimes() noexcept { return active != nullptr; }
int64_t accountedModTime() noexcept { return accounted; }

void profileCallback(std::string_view event, std::string_view source, int line, int64_t elapsed,
    const LuaCallbackTimingStamp& stamp) noexcept
{
    const auto previous = stamp.accounted;
    if (!active || previous < 0 || previous > accounted) return;
    const auto exclusive = std::max<int64_t>(0, elapsed - (accounted - previous));
    accounted += exclusive;
    try {
        auto& mod = active->owner(source);
        // Return to the caller's checkpoint so nested events and widgets
        // charge their own work only. UI checkpoints travel through Lua.
        const auto& before = stamp.api;
        if (modApiCounts && before.traits >= 0 && before.traits <= pending.traits &&
            before.queries >= 0 && before.queries <= pending.queries &&
            before.queryTicks >= 0 && before.queryTicks <= pending.queryTicks &&
            before.items >= 0 && before.items <= pending.items &&
            before.zombies >= 0 && before.zombies <= pending.zombies) {
            mod.frameApi.traits += pending.traits - before.traits;
            mod.frameApi.items += pending.items - before.items;
            mod.frameApi.zombies += pending.zombies - before.zombies;
            mod.frameApi.queries += pending.queries - before.queries;
            mod.frameApi.queryTicks += pending.queryTicks - before.queryTicks;
            pending = before;
        }
        (loading ? mod.boot : mod.frame).add(exclusive, event, source, line);
    } catch (...) { ++active->dropped; }
}
}
