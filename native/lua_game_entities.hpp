#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

struct lua_State;

namespace pzre {
struct WorldFluidObject {
    int32_t x;
    int32_t y;
    int8_t z;
    uint8_t reserved[3];
    uint32_t sprite;
};

struct NativeWorldFluid {
    const unsigned char* definition;
    unsigned char* state;

    float amount() const noexcept;
    float capacity() const noexcept;
    bool inputLocked() const noexcept;
    bool contains(uint8_t fluid) const noexcept;
};

struct NativeFluidType {
    std::string_view name;
    std::array<float, 3> color;
    uint8_t poisonPower;
};

void addGameEntityScriptLookup(lua_State* l);
void exposeWorldFluidValues(lua_State* l);
uint8_t nativeFluidId(const unsigned char* image, std::string_view name) noexcept;
std::optional<NativeFluidType> nativeFluidType(const unsigned char* image, uint8_t id) noexcept;
float addNativeFluidToState(const unsigned char* image, const unsigned char* definition, unsigned char* state,
    uint8_t type, float amount, void* context) noexcept;
bool hasNativeWorldFluid(const unsigned char* image, const WorldFluidObject& object) noexcept;
std::optional<NativeWorldFluid> nativeWorldFluid(const unsigned char* image, const WorldFluidObject& object,
    void* context) noexcept;
bool emptyNativeWorldFluid(const unsigned char* image, const WorldFluidObject& object, const NativeWorldFluid& fluid,
    void* context) noexcept;
bool addNativeWorldFluid(const unsigned char* image, const WorldFluidObject& object, const NativeWorldFluid& fluid,
    uint8_t type, float amount, bool inputLocked, void* context) noexcept;
}
