#pragma once

#include <jni.h>
#include <cstdint>
#include <string>
#include <string_view>

namespace pzre {
inline constexpr char luaTileSquareClass[] = "pzre.IsoGridSquare";
inline constexpr uint64_t tileKey(int x, int y, int z) noexcept
{
    return (static_cast<uint64_t>(z + 32) << 32) | (static_cast<uint64_t>(x) << 16) | static_cast<uint64_t>(y);
}
struct LuaTileSquare {
    int x;
    int y;
    int z;
    int64_t generation;
};

std::string tileObjectDataKey(int x, int y, int z, uint32_t id, std::string_view sprite,
    uint32_t occurrence, bool metadata);
bool bindJavaTileProperties(JNIEnv* env) noexcept;
void preloadTileProperties() noexcept;
}
