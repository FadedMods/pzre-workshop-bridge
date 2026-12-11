#pragma once

#include "animal_animation.hpp"
#include <string_view>

namespace pzre {
struct MeshUv { float x, y; };

struct DirectXMesh {
    std::vector<AnimalPoint> positions;
    std::vector<AnimalPoint> normals;
    std::vector<MeshUv> uv;
    std::vector<uint32_t> triangles;
    std::vector<uint32_t> sourceIndices;
    size_t sourceCount = 0;
};

bool readDirectXMesh(std::string_view text, DirectXMesh& result);
}
