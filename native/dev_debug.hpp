#pragma once
#include <cstdint>

namespace pzre {

// Opt-in Dev Debug Mode (enabled via PZRE_WORKSHOP_DEBUG=1).
// When disabled, devDebugEnabled() is a single relaxed atomic load with zero I/O overhead.
void devDebugInit() noexcept;
bool devDebugEnabled() noexcept;
void devDebugLog(const char* category, const char* subject, const char* detail) noexcept;
void devDebugHeartbeat(float x, float y, float z, bool playing, int uiScene) noexcept;

} // namespace pzre
