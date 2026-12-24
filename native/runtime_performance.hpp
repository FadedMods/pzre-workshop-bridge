#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace pzre {

enum class GameplayPhase { NativePlay, BridgeFrame, JavaFrame, LuaEvents, LuaUi, UiRaster, Count };

// One call per graphical game-loop iteration, including inactive frames.
void sampleGameplayFrame(bool active) noexcept;

class GameplayTimingScope {
public:
    explicit GameplayTimingScope(GameplayPhase phase) noexcept;
    ~GameplayTimingScope();
    GameplayTimingScope(const GameplayTimingScope&) = delete;
    GameplayTimingScope& operator=(const GameplayTimingScope&) = delete;

private:
    GameplayPhase phase;
    int64_t start = 0;
    uint64_t frame = 0;
};

bool gameplayLuaCallbackTimingEnabled() noexcept;
bool gameplayLuaCallbackTimingRequested() noexcept;

struct LuaApiCounts {
    int64_t traits = 0, queries = 0, queryTicks = 0, items = 0, zombies = 0;
};

struct LuaCallbackTimingStamp {
    int64_t start = 0;
    uint64_t frame = 0;
    int64_t accounted = 0;
    LuaApiCounts api{};
};

LuaCallbackTimingStamp beginLuaCallbackTiming() noexcept;
int64_t elapsedLuaCallbackTiming(LuaCallbackTimingStamp stamp) noexcept;
void recordLuaCallbackTiming(std::string_view event, std::string_view source, int64_t elapsed) noexcept;

class LuaCallbackTimingScope {
public:
    // Arguments must remain valid for the duration of the protected call.
    LuaCallbackTimingScope(std::string_view event, std::string_view source, int line = 0) noexcept;
    ~LuaCallbackTimingScope();
    LuaCallbackTimingScope(const LuaCallbackTimingScope&) = delete;
    LuaCallbackTimingScope& operator=(const LuaCallbackTimingScope&) = delete;

private:
    LuaCallbackTimingStamp stamp;
    std::string_view event, source;
    int line;
};

}
