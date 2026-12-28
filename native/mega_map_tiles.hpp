#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pzre {

// World-tile origin subtracted before 16-bit packing on 1b6561cfb. Shader unpack
// adds the same origin back, so maps wider than 65,536 tiles keep unique XY.
struct MegaMapOrigin {
    int32_t x = 0;
    int32_t y = 0;
};

MegaMapOrigin megaMapOrigin() noexcept;
const MegaMapOrigin* megaMapOriginAddress() noexcept;
void updateMegaMapOrigin(const unsigned char* image, void* context) noexcept;
void installMegaMapTiles(const unsigned char* image) noexcept;
std::optional<std::vector<unsigned char>> rewriteMegaMapShader(const std::vector<unsigned char>& original);

}
