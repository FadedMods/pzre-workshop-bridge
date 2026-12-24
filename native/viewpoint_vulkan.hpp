#pragma once

namespace pzre {
// Composites the latest opaque Viewpoint 3D frame directly into PZ:RE's Vulkan
// world color target right before PZ:RE's native UI pass draws on top of it.
// Returns true if the Vulkan composite succeeded for this frame.
bool compositeViewpointIntoVulkanWorld(const unsigned char* image, void* command, void* target) noexcept;
}
