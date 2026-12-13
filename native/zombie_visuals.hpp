#pragma once

#include "fork_world.hpp"
#include <array>

namespace pzre {
struct ZombieGarment {
    int16_t item = -1;
    uint16_t reserved = 0;
    int32_t baseTexture = -1;
    int32_t modelTexture = -1;
    std::array<float, 3> tint{1.f, 1.f, 1.f};
    float hue = 0.f;
    int16_t decal = -1;
    std::array<unsigned char, 0xa2> effects{};
};
static_assert(sizeof(ZombieGarment) == 0xc0 && offsetof(ZombieGarment, effects) == 0x1e);

struct ZombieWardrobe {
    std::vector<ZombieGarment> items;
    std::vector<ZombieGarment> overlays;
    int64_t hair = -1;
    std::array<float, 3> hairTint{};
    uint64_t revision = 0;
    std::vector<ZombieGarment> modeledOverlays;
    int64_t beard = -1;
};

bool nativeZombieAppearanceAvailable() noexcept;
void observeDeb8ZombieVisuals() noexcept;
void retireDeb8ZombieVisuals() noexcept;
void setDeb8SkeletonAssets(std::vector<int16_t> models, std::vector<uint16_t> textures);
bool deb8ZombieIsSkeleton(const ZombieState& zombie) noexcept;
std::optional<uint16_t> deb8ZombieSkin(const ZombieState& zombie) noexcept;
std::optional<ZombieWardrobe> deb8ZombieWardrobe(const ZombieState& zombie);
std::string_view deb8ZombieHairName(int64_t hair) noexcept;
std::optional<int64_t> workshopGroomingStyle(std::string_view name, bool female, bool beard) noexcept;
std::optional<uint16_t> workshopHumanSkin(std::string_view name, void* context) noexcept;
bool deb8WardrobeItemReady(int16_t item, std::string_view name) noexcept;
bool queueDeb8ZombieLook(const ZombieState& zombie, std::optional<uint16_t> overrideTexture,
    std::optional<ZombieWardrobe> wardrobe);
}
