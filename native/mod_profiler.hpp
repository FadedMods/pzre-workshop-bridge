#pragma once
#include "runtime_performance.hpp"

namespace pzre {
struct Config;

// Boot may execute on the JVM worker. Only publish the completed boot
// counters to the gameplay thread once runMods has returned from Java.
class ModStartup {
public:
    explicit ModStartup(const Config& config) noexcept;
    ~ModStartup();
    void stage(const char* next) noexcept;
private:
    const char* current = nullptr;
    int64_t started = 0;
};

class ModLuaBoot {
public:
    ModLuaBoot() noexcept;
    ~ModLuaBoot();
};

using FramePhases = std::array<int64_t, static_cast<size_t>(GameplayPhase::Count)>;
void profileFrame(bool active, int64_t interval, const FramePhases& phases, bool publish) noexcept;
void profileWorldEntry() noexcept;
bool collectingModTimes() noexcept;
int64_t accountedModTime() noexcept;
extern thread_local LuaApiCounts* modApiCounts;
void profileCallback(std::string_view event, std::string_view source, int line, int64_t elapsed,
    const LuaCallbackTimingStamp& stamp) noexcept;
}
