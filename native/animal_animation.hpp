#pragma once

#include "runtime.hpp"
#include <DirectXMath.h>
#include <array>

namespace pzre {
struct AnimalPoint { float x, y, z; };

struct AnimalRig {
    struct Joint {
        std::string name;
        int parent = -1;
        DirectX::XMFLOAT4X4 local;
        DirectX::XMFLOAT4X4 inverseBind;
    };
    struct Influence {
        size_t joint;
        float weight;
    };
    std::vector<Joint> joints;
    std::vector<std::vector<Influence>> weights;
};

using AnimalPalette = std::vector<DirectX::XMFLOAT4X4>;

std::optional<fs::path> animalMediaFile(const fs::path& relative);
std::string readAnimalAsset(const fs::path& path);
void readAnimalRig(AnimalRig& rig, std::string_view text, size_t vertices, const std::vector<uint32_t>& sourceIndices);
void sampleAnimalPose(const AnimalVisual& animal, const AnimalRig& rig, AnimalPalette& palette);
void skinAnimalVertex(const AnimalRig& rig, const AnimalPalette& palette, size_t vertex,
    AnimalPoint& position, AnimalPoint& normal);
}
