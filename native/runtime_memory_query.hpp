#pragma once

#include <windows.h>
#include <cstdint>

namespace pzre {

void sampleMemoryQueryFrame(bool active) noexcept;
extern thread_local bool memoryQueryFrameActive;

class MemoryQueryTimingScope {
public:
    MemoryQueryTimingScope() noexcept
    {
        if (memoryQueryFrameActive)
            startSample();
    }

    void complete(const MEMORY_BASIC_INFORMATION& info, bool queried) noexcept
    {
        if (memoryQueryFrameActive)
            record(info, queried);
    }

private:
    void startSample() noexcept;
    void record(const MEMORY_BASIC_INFORMATION& info, bool queried) noexcept;
    int64_t started = 0;
};

}
