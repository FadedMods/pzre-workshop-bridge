#pragma once
#include <cstdint>
#include <string>

struct lua_State;

namespace pzre {
struct WorldSaveState {
    uint64_t revision = 0;
    bool loaded = false;
};
WorldSaveState worldSaveState() noexcept;
bool nativeSaveWorldUnnamedHarness() noexcept;
std::string nativeSaveWorldName();
std::string nativeSaveWorldDirectory();
std::string readPopulationCheckpoint();
bool didSaveWorld(uint64_t revision);
std::string readWorldModData(const unsigned char* image);
void saveNamedWorldModData(lua_State* l, uint64_t revision);
std::string captureLuaWorldSave(const unsigned char* image, void* context, std::string& populationCheckpoint);
}
