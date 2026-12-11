#pragma once

#include <cstdint>
#include <vector>

namespace pzre {
struct ZombieState;
struct ZombieUpdateBatch {
    const void* collection;
    std::vector<uint32_t> ids;
};

// Owns the completed native zombie steps within one play invocation.
class ZombieUpdateFrame {
public:
    explicit ZombieUpdateFrame(bool capture) noexcept;
    ~ZombieUpdateFrame();
    ZombieUpdateFrame(const ZombieUpdateFrame&) = delete;
    ZombieUpdateFrame& operator=(const ZombieUpdateFrame&) = delete;

    std::vector<ZombieUpdateBatch> finish() noexcept;

private:
    uint64_t ticket = 0;
};

void retireEf4ZombieUpdates() noexcept;
void noteDeb8ZombieFakeDeath(uint32_t id) noexcept;
bool hasDeb8ZombieFakeDeath(uint32_t id) noexcept;
bool deb8ZombieWasFakeDead(const ZombieState& zombie) noexcept;
std::vector<uint32_t> deb8ZombieFakeDeaths();
void clearDeb8ZombieFakeDeaths() noexcept;
bool wantsLuaZombieUpdates() noexcept;
}
