#pragma once

#include <cstdint>

namespace pzre {

// Returns true when the active fork build supports compositing the replacement UI
// directly inside PZ:RE's Vulkan swapchain pass (eliminating Win32 layered HWNDs).
bool vulkanModUiSupported() noexcept;

// Publishes a premultiplied BGRA UI frame from showModDraw for Vulkan presentation.
// Passing visible=false hides the Vulkan UI quad.
void publishVulkanModUiFrame(const uint8_t* bgraPremul, int width, int height,
    uint64_t generation, bool visible) noexcept;

// Called inside PzreDrawNativeUi -> drawModUi on the render thread.
// Uploads dirty RGBA frames into PZ:RE's bindless Vulkan texture table and returns
// the imgui Texture_Id ready to emit in UiBatch.
bool prepareVulkanModUiQuad(const unsigned char* image, void* command, void* context,
    uint32_t& outTextureId, int& outWidth, int& outHeight) noexcept;

} // namespace pzre
