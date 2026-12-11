#pragma once

#include <cstdint>
#include <vector>

namespace pzre {
struct NativeCorpse {
    const unsigned char* registry;
    int64_t row;
    uint32_t id;
    float x;
    float y;
    float z;
    int32_t level;
    bool female;
};

void readNativeCorpses(const unsigned char* image, std::vector<NativeCorpse>& corpses);
bool nativePlayerDraggingBody(const unsigned char* image) noexcept;
uint32_t openNativeCorpseInventory(const unsigned char* image, void* context, const NativeCorpse& corpse) noexcept;
}
