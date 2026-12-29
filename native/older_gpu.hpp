#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <vulkan/vulkan_core.h>

namespace pzre {
// The shader without its unused Int64 capability, for a device that was created without shaderInt64.
// Empty when the original words can be used as they are.
std::vector<uint32_t> olderGpuShader(const uint32_t* words, size_t count);
}
