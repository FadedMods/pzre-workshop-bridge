#include "viewpoint_vulkan.hpp"
#include "context_menu.hpp"
#include "runtime.hpp"
#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace pzre {
namespace {
struct VulkanCompositeLayout {
    uintptr_t instanceRva;
    uintptr_t physicalDeviceRva;
    uintptr_t deviceRva;
    uintptr_t commandPoolRva;
    uintptr_t commandPoolCountRva;
    uintptr_t imageTableRva;
    uintptr_t imageTableCountRva;
    uintptr_t colorTargetRva;
    uintptr_t windowTargetRva;
};

constexpr uintptr_t commandStride = 0xd0;
constexpr uintptr_t imageStride = 0x70;

constexpr VulkanCompositeLayout a56VulkanLayout{
    0xc12850, 0xc12858, 0xc12ca8,
    0xe5efa8, 0xe92fa8,
    0xdeaf90, 0xe5af90,
    0xef4e70, 0xef50f0
};

constexpr VulkanCompositeLayout b1VulkanLayout{
    0xc1e260, 0xc1e268, 0xc1e6b8,
    0xe6a9b8, 0xe9e9b8,
    0xdf69a0, 0xe669a0,
    0x2bc99f0, 0x2bc9c70
};
constexpr VulkanCompositeLayout c7VulkanLayout{
    0xcaead0, 0xcaead8, 0xcaef28,
    0xefb230, 0xf2f230,
    0xe87218, 0xef7218,
    0x3065da0, 0x3066030
};

const VulkanCompositeLayout* activeVulkanLayout() noexcept
{
    if (c7Layout())
        return &c7VulkanLayout;
    if (b1Layout())
        return &b1VulkanLayout;
    if (a56Layout())
        return &a56VulkanLayout;
    return nullptr;
}

struct TownTarget {
    uint64_t image;
    uint64_t allocation;
    uint64_t descriptor;
    int64_t width;
    int64_t height;
};
static_assert(sizeof(TownTarget) == 0x28);

template<typename T>
T readVal(const void* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

#define VP_VK_FUNCS(F) \
    F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(BindBufferMemory) \
    F(AllocateMemory) F(FreeMemory) F(MapMemory) F(UnmapMemory) \
    F(CreateImage) F(DestroyImage) F(GetImageMemoryRequirements) F(BindImageMemory) \
    F(CmdPipelineBarrier) F(CmdCopyBufferToImage) F(CmdBlitImage) F(DeviceWaitIdle)

struct VkApi {
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memProps{};
#define VP_VK_DECL(name) PFN_vk##name name = nullptr;
    VP_VK_FUNCS(VP_VK_DECL)
#undef VP_VK_DECL

    bool bind(VkInstance instance, VkPhysicalDevice physical, VkDevice logical) noexcept
    {
        if (device == logical && device != VK_NULL_HANDLE)
            return true;
        if (!instance || !physical || !logical)
            return false;
        const HMODULE mod = GetModuleHandleW(L"vulkan-1.dll");
        if (!mod)
            return false;
        const auto getInst = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(mod, "vkGetInstanceProcAddr"));
        if (!getInst)
            return false;
        const auto getDev = reinterpret_cast<PFN_vkGetDeviceProcAddr>(getInst(instance, "vkGetDeviceProcAddr"));
        const auto getMem = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(
            getInst(instance, "vkGetPhysicalDeviceMemoryProperties"));
        if (!getDev || !getMem)
            return false;
#define VP_VK_LOAD(name) \
        name = reinterpret_cast<PFN_vk##name>(getDev(logical, "vk" #name)); \
        if (!name) return false;
        VP_VK_FUNCS(VP_VK_LOAD)
#undef VP_VK_LOAD
        getMem(physical, &memProps);
        device = logical;
        return true;
    }

    bool allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags flags, VkDeviceMemory& out) const noexcept
    {
        for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
            if (!(req.memoryTypeBits & (1u << i)))
                continue;
            if ((memProps.memoryTypes[i].propertyFlags & flags) != flags)
                continue;
            VkMemoryAllocateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            info.allocationSize = req.size;
            info.memoryTypeIndex = i;
            if (AllocateMemory(device, &info, nullptr, &out) == VK_SUCCESS)
                return true;
        }
        return false;
    }
};
#undef VP_VK_FUNCS

struct StagingSlot {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;

    void release(const VkApi& api) noexcept
    {
        if ((buffer || memory) && api.device && api.DeviceWaitIdle)
            api.DeviceWaitIdle(api.device);
        if (mapped && memory)
            api.UnmapMemory(api.device, memory);
        if (buffer)
            api.DestroyBuffer(api.device, buffer, nullptr);
        if (memory)
            api.FreeMemory(api.device, memory, nullptr);
        *this = {};
    }

    bool ensure(const VkApi& api, VkDeviceSize needed) noexcept
    {
        if (buffer && mapped && size >= needed)
            return true;
        release(api);
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = needed;
        info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (api.CreateBuffer(api.device, &info, nullptr, &buffer) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req{};
        api.GetBufferMemoryRequirements(api.device, buffer, &req);
        const VkMemoryPropertyFlags hostFlags =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        if (!api.allocate(req, hostFlags, memory) ||
            api.BindBufferMemory(api.device, buffer, memory, 0) != VK_SUCCESS ||
            api.MapMemory(api.device, memory, 0, needed, 0, &mapped) != VK_SUCCESS) {
            release(api);
            return false;
        }
        size = needed;
        return true;
    }
};

struct BlitSourceImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint32_t width = 0;
    uint32_t height = 0;

    void release(const VkApi& api) noexcept
    {
        if ((image || memory) && api.device && api.DeviceWaitIdle)
            api.DeviceWaitIdle(api.device);
        if (image)
            api.DestroyImage(api.device, image, nullptr);
        if (memory)
            api.FreeMemory(api.device, memory, nullptr);
        *this = {};
    }

    bool ensure(const VkApi& api, uint32_t w, uint32_t h) noexcept
    {
        if (image && width == w && height == h)
            return true;
        release(api);
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {w, h, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (api.CreateImage(api.device, &info, nullptr, &image) != VK_SUCCESS)
            return false;
        VkMemoryRequirements req{};
        api.GetImageMemoryRequirements(api.device, image, &req);
        if (!api.allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memory) ||
            api.BindImageMemory(api.device, image, memory, 0) != VK_SUCCESS) {
            release(api);
            return false;
        }
        width = w;
        height = h;
        return true;
    }
};

struct ViewpointVulkanState {
    std::mutex mutex;
    VkApi api;
    std::array<StagingSlot, 3> slots{};
    BlitSourceImage blitSrc{};
    uint64_t frameIndex = 0;
    std::vector<uint8_t> scratchRgba;
    bool loggedActive = false;
    bool loggedFailure = false;
};

ViewpointVulkanState& state() noexcept
{
    static ViewpointVulkanState instance;
    return instance;
}

void barrierImage(const VkApi& api, VkCommandBuffer cmd, VkImage image,
    VkImageLayout oldLayout, VkImageLayout newLayout,
    VkAccessFlags srcAccess, VkAccessFlags dstAccess,
    VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) noexcept
{
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    api.CmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}
}

bool compositeViewpointIntoVulkanWorld(const unsigned char* image, void* command, void* target) noexcept
{
    const auto* layout = activeVulkanLayout();
    if (!image || !layout)
        return false;
    // Only composite once per frame right before the window-target UI pass draws worldTexture.
    if (target != image + layout->windowTargetRva)
        return false;

    auto& st = state();
    const std::lock_guard<std::mutex> lock(st.mutex);

    int vpW = 0;
    int vpH = 0;
    uint64_t gen = 0;
    bool opaque3d = false;
    if (!copyViewpointFrame(st.scratchRgba, vpW, vpH, gen, opaque3d) || !opaque3d ||
        vpW <= 0 || vpH <= 0 || st.scratchRgba.size() < static_cast<size_t>(vpW) * static_cast<size_t>(vpH) * 4u) {
        setViewpointVulkanPresented(false);
        return false;
    }

    const auto commandCapacity = (layout->commandPoolCountRva - layout->commandPoolRva) / commandStride;
    const auto cmdIndex = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(command));
    const auto cmdCount = readVal<uint64_t>(image + layout->commandPoolCountRva);
    if (cmdIndex >= commandCapacity || cmdIndex >= cmdCount) {
        setViewpointVulkanPresented(false);
        return false;
    }
    const auto cmdBuf = reinterpret_cast<VkCommandBuffer>(
        readVal<uintptr_t>(image + layout->commandPoolRva + static_cast<uintptr_t>(cmdIndex) * commandStride));
    const auto instance = reinterpret_cast<VkInstance>(readVal<uintptr_t>(image + layout->instanceRva));
    const auto physical = reinterpret_cast<VkPhysicalDevice>(readVal<uintptr_t>(image + layout->physicalDeviceRva));
    const auto device = reinterpret_cast<VkDevice>(readVal<uintptr_t>(image + layout->deviceRva));
    if (!cmdBuf || !instance || !physical || !device) {
        setViewpointVulkanPresented(false);
        return false;
    }

    const auto imageCapacity = (layout->imageTableCountRva - layout->imageTableRva) / imageStride;
    const auto colorTarget = readVal<TownTarget>(image + layout->colorTargetRva);
    const auto imgIndex = static_cast<uint32_t>(colorTarget.image & 0xffffffffull);
    const auto imgCount = readVal<uint64_t>(image + layout->imageTableCountRva);
    if (colorTarget.width <= 0 || colorTarget.height <= 0 ||
        imgIndex >= imageCapacity || imgIndex >= imgCount) {
        setViewpointVulkanPresented(false);
        return false;
    }
    const auto dstImage = reinterpret_cast<VkImage>(
        readVal<uintptr_t>(image + layout->imageTableRva + static_cast<uintptr_t>(imgIndex) * imageStride));
    if (!dstImage) {
        setViewpointVulkanPresented(false);
        return false;
    }

    if (!st.api.bind(instance, physical, device)) {
        if (!st.loggedFailure) {
            st.loggedFailure = true;
            std::printf("[PZ:RE] Viewpoint Vulkan composite: failed to bind Vulkan device API\n");
        }
        setViewpointVulkanPresented(false);
        return false;
    }

    const auto dstW = static_cast<uint32_t>(colorTarget.width);
    const auto dstH = static_cast<uint32_t>(colorTarget.height);
    const auto srcW = static_cast<uint32_t>(vpW);
    const auto srcH = static_cast<uint32_t>(vpH);
    const VkDeviceSize byteSize = static_cast<VkDeviceSize>(srcW) * static_cast<VkDeviceSize>(srcH) * 4u;

    auto& slot = st.slots[static_cast<size_t>(st.frameIndex++ % st.slots.size())];
    if (!slot.ensure(st.api, byteSize)) {
        setViewpointVulkanPresented(false);
        return false;
    }

    // Flip OpenGL bottom-up RGBA rows into top-down Vulkan image order.
    const size_t rowBytes = static_cast<size_t>(srcW) * 4u;
    auto* dstBytes = static_cast<uint8_t*>(slot.mapped);
    const uint8_t* srcBytes = st.scratchRgba.data();
    for (uint32_t y = 0; y < srcH; ++y) {
        const uint32_t sy = srcH - 1u - y;
        std::memcpy(dstBytes + static_cast<size_t>(y) * rowBytes,
            srcBytes + static_cast<size_t>(sy) * rowBytes, rowBytes);
    }

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {srcW, srcH, 1};

    if (srcW == dstW && srcH == dstH) {
        barrierImage(st.api, cmdBuf, dstImage,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        st.api.CmdCopyBufferToImage(cmdBuf, slot.buffer, dstImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        barrierImage(st.api, cmdBuf, dstImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    } else {
        if (!st.blitSrc.ensure(st.api, srcW, srcH)) {
            setViewpointVulkanPresented(false);
            return false;
        }
        barrierImage(st.api, cmdBuf, st.blitSrc.image,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            0, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        st.api.CmdCopyBufferToImage(cmdBuf, slot.buffer, st.blitSrc.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        barrierImage(st.api, cmdBuf, st.blitSrc.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        barrierImage(st.api, cmdBuf, dstImage,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {static_cast<int32_t>(srcW), static_cast<int32_t>(srcH), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[1] = {static_cast<int32_t>(dstW), static_cast<int32_t>(dstH), 1};
        st.api.CmdBlitImage(cmdBuf, st.blitSrc.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        barrierImage(st.api, cmdBuf, dstImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }

    if (!st.loggedActive) {
        st.loggedActive = true;
        std::printf("[PZ:RE] Viewpoint Vulkan scene composite active (%ux%u -> %ux%u)\n",
            srcW, srcH, dstW, dstH);
    }
    setViewpointVulkanPresented(true);
    return true;
}
}
