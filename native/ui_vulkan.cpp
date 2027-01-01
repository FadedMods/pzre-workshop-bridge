#include "ui_vulkan.hpp"
#include "runtime.hpp"
#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace pzre {
namespace {

constexpr uint32_t kModUiTextureId = 99;
constexpr uintptr_t kCommandStride = 0xd0;
constexpr uintptr_t kImageStride = 0x70;

// Verified 1b6561cfb RVAs (matching viewpoint_vulkan.cpp and model_preview.cpp).
struct B1UiVulkanLayout {
    uintptr_t instanceRva = 0xc1e260;
    uintptr_t physicalDeviceRva = 0xc1e268;
    uintptr_t deviceRva = 0xc1e6b8;
    uintptr_t commandPoolRva = 0xe6a9b8;
    uintptr_t commandPoolCountRva = 0xe9e9b8;
    uintptr_t imageTableRva = 0xdf69a0;
    uintptr_t imageTableCountRva = 0xe669a0;

    // Native gpu / imgui texture registration procedures in 1b6561cfb
    uintptr_t texMemReqRva = 0x25c640;
    uintptr_t gpuAllocRva = 0x25c050;
    uintptr_t texCreateRva = 0x25e6c0;
    uintptr_t descAllocRva = 0x262340;
    uintptr_t descBindRva = 0x261fe0;
    uintptr_t imguiRegisterImageRva = 0x366bd0;

    // Read-only descriptors/source-locations reused from b1Preview.record (0x365745..0x365887)
    uintptr_t gpuAllocatorGlobalRva = 0x928158;
    uintptr_t allocLocRva = 0x925b10;
    uintptr_t createLocRva = 0x925b40;
    uintptr_t viewInfoRgba8Rva = 0x926e00;
};

constexpr B1UiVulkanLayout kB1Layout{};
constexpr B1UiVulkanLayout kC7Layout{
    0xcaead0, 0xcaead8, 0xcaef28,
    0xefb230, 0xf2f230,
    0xe87218, 0xef7218,
    0x3e1170, 0x3e0b80, 0x3e31f0,
    0x3e6d20, 0x3e6970, 0x671050,
    0x9cd5a8, 0x9caf40, 0x9caf70, 0x9cc1e0
};

const B1UiVulkanLayout& uiVkLayout() noexcept
{
    return c7Layout() ? kC7Layout : kB1Layout;
}

struct GpuTextureDesc {
    int64_t type;       // 1 = 2D
    int64_t width;
    int64_t height;
    int64_t depth;      // 1
    int64_t mipCount;   // 1
    int64_t arrayCount; // 1
    int64_t samples;    // 0 (1x)
    int64_t format;     // 0x12 = RGBA8_UNORM
    uint64_t usage;     // 5 = Sampled | ColorAttachment (plus TransferDst in gpu2vk)
};
static_assert(sizeof(GpuTextureDesc) == 0x48);

struct NativeExtent {
    int64_t width;
    int64_t height;
};

template<typename T>
T readVal(const void* address) noexcept
{
    T value{};
    std::memcpy(&value, address, sizeof value);
    return value;
}

#define UI_VK_FUNCS(F) \
    F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(BindBufferMemory) \
    F(AllocateMemory) F(FreeMemory) F(MapMemory) F(UnmapMemory) \
    F(CmdPipelineBarrier) F(CmdCopyBufferToImage) F(DeviceWaitIdle)

struct UiVkApi {
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memProps{};
#define UI_VK_DECL(name) PFN_vk##name name = nullptr;
    UI_VK_FUNCS(UI_VK_DECL)
#undef UI_VK_DECL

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
#define UI_VK_LOAD(name) \
        name = reinterpret_cast<PFN_vk##name>(getDev(logical, "vk" #name)); \
        if (!name) return false;
        UI_VK_FUNCS(UI_VK_LOAD)
#undef UI_VK_LOAD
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
#undef UI_VK_FUNCS

struct UiStagingSlot {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;

    void release(const UiVkApi& api) noexcept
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

    bool ensure(const UiVkApi& api, VkDeviceSize needed) noexcept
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

struct UiVulkanState {
    std::mutex publishMutex;
    std::vector<uint8_t> pendingRgba;
    int pendingWidth = 0;
    int pendingHeight = 0;
    uint64_t pendingGeneration = 0;
    bool pendingVisible = false;

    // Render-thread owned GPU resources
    UiVkApi api;
    std::array<UiStagingSlot, 3> slots{};
    uint64_t frameIndex = 0;
    uint64_t gpuTextureHandle = 0;
    uint32_t descriptorIndex = 0;
    VkImage dstImage = VK_NULL_HANDLE;
    int texWidth = 0;
    int texHeight = 0;
    uint64_t uploadedGeneration = 0;
    bool loggedActive = false;
    bool failed = false;
};

UiVulkanState& uiState() noexcept
{
    static UiVulkanState instance;
    return instance;
}

void barrierUiImage(const UiVkApi& api, VkCommandBuffer cmd, VkImage image,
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

bool ensureNativeGpuTexture(const unsigned char* image, void* context, int w, int h, UiVulkanState& st) noexcept
{
    if (st.dstImage && st.texWidth == w && st.texHeight == h)
        return true;

    GpuTextureDesc desc{};
    desc.type = 1;
    desc.width = w;
    desc.height = h;
    desc.depth = 1;
    desc.mipCount = 1;
    desc.arrayCount = 1;
    desc.samples = 0;
    desc.format = 0x12; // RGBA8_UNORM
    desc.usage = 5;     // Sampled | ColorAttachment (+ TransferDst)

    uint64_t memAlign = 0;
    using TexMemReq = uint64_t (*)(const GpuTextureDesc*, uint64_t*, void*);
    const auto& vkLayout = uiVkLayout();
    const uint64_t memSize = reinterpret_cast<TexMemReq>(image + vkLayout.texMemReqRva)(&desc, &memAlign, context);
    if (memSize == 0)
        return false;

    uint64_t allocHandle = 0;
    uint64_t mappedOut = 0;
    using GpuAlloc = void (*)(uint64_t, uint64_t, uint64_t, const void*, const void*, uint64_t*, uint64_t*, void*);
    reinterpret_cast<GpuAlloc>(image + vkLayout.gpuAllocRva)(
        1, memAlign, memSize,
        image + vkLayout.gpuAllocatorGlobalRva,
        image + vkLayout.allocLocRva,
        &mappedOut, &allocHandle, context);
    if (allocHandle == 0)
        return false;

    using TexCreate = uint64_t (*)(const GpuTextureDesc*, uint64_t, uint64_t, uint64_t, const void*, const void*, void*);
    const uint64_t gpuTex = reinterpret_cast<TexCreate>(image + vkLayout.texCreateRva)(
        &desc, allocHandle, 0, 0, nullptr, image + vkLayout.createLocRva, context);
    if (gpuTex == 0)
        return false;

    const auto imageCapacity = (vkLayout.imageTableCountRva - vkLayout.imageTableRva) / kImageStride;
    const auto imgIndex = static_cast<uint32_t>(gpuTex & 0xffffffffull);
    const auto imgCount = readVal<uint64_t>(image + vkLayout.imageTableCountRva);
    if (imgIndex >= imageCapacity || imgIndex >= imgCount)
        return false;
    const auto vkImg = reinterpret_cast<VkImage>(
        readVal<uintptr_t>(image + vkLayout.imageTableRva + static_cast<uintptr_t>(imgIndex) * kImageStride));
    if (!vkImg)
        return false;

    if (st.descriptorIndex == 0) {
        using DescAlloc = uint32_t (*)(void*);
        st.descriptorIndex = reinterpret_cast<DescAlloc>(image + vkLayout.descAllocRva)(context);
    }
    using DescBind = void (*)(uint32_t, uint64_t, const void*, void*);
    reinterpret_cast<DescBind>(image + vkLayout.descBindRva)(
        st.descriptorIndex, gpuTex, image + vkLayout.viewInfoRgba8Rva, context);

    const NativeExtent extent{w, h};
    using RegisterImage = void (*)(uint32_t, uint32_t, const NativeExtent*, void*);
    reinterpret_cast<RegisterImage>(image + vkLayout.imguiRegisterImageRva)(
        kModUiTextureId, st.descriptorIndex, &extent, context);

    st.gpuTextureHandle = gpuTex;
    st.dstImage = vkImg;
    st.texWidth = w;
    st.texHeight = h;
    st.uploadedGeneration = 0; // force upload into new image
    return true;
}

} // namespace

bool vulkanModUiSupported() noexcept
{
    static const bool disabled = [] {
        wchar_t flag[2]{};
        return GetEnvironmentVariableW(L"PZRE_DISABLE_VULKAN_UI", flag, 2) == 1 && flag[0] == L'1';
    }();
    return !disabled && (b1Layout() || c7Layout()) && !uiState().failed;
}

void publishVulkanModUiFrame(const uint8_t* bgraPremul, int width, int height,
    uint64_t generation, bool visible) noexcept
{
    auto& st = uiState();
    const std::lock_guard<std::mutex> lock(st.publishMutex);
    if (!visible || !bgraPremul || width <= 0 || height <= 0) {
        st.pendingVisible = false;
        st.pendingGeneration = generation;
        return;
    }
    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    const size_t byteCount = pixelCount * 4u;
    if (st.pendingRgba.size() != byteCount)
        st.pendingRgba.resize(byteCount);

    // Convert premultiplied BGRA (GDI/surface.pixels) to straight-alpha RGBA8
    // for PZ:RE's imgui main_pipeline (SRC_ALPHA, ONE_MINUS_SRC_ALPHA).
    const uint8_t* src = bgraPremul;
    uint8_t* dst = st.pendingRgba.data();
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint8_t b = src[0];
        const uint8_t g = src[1];
        const uint8_t r = src[2];
        const uint8_t a = src[3];
        if (a == 0) {
            dst[0] = 0;
            dst[1] = 0;
            dst[2] = 0;
            dst[3] = 0;
        } else if (a == 255) {
            dst[0] = r;
            dst[1] = g;
            dst[2] = b;
            dst[3] = 255;
        } else {
            const uint32_t half = static_cast<uint32_t>(a) >> 1;
            dst[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(r) * 255u + half) / a));
            dst[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(g) * 255u + half) / a));
            dst[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(b) * 255u + half) / a));
            dst[3] = a;
        }
        src += 4;
        dst += 4;
    }

    st.pendingWidth = width;
    st.pendingHeight = height;
    st.pendingGeneration = generation;
    st.pendingVisible = true;
}

bool prepareVulkanModUiQuad(const unsigned char* image, void* command, void* context,
    uint32_t& outTextureId, int& outWidth, int& outHeight) noexcept
{
    if (!vulkanModUiSupported() || !image || !context)
        return false;

    auto& st = uiState();
    int w = 0;
    int h = 0;
    uint64_t gen = 0;
    bool visible = false;
    bool needUpload = false;
    {
        const std::lock_guard<std::mutex> lock(st.publishMutex);
        visible = st.pendingVisible;
        w = st.pendingWidth;
        h = st.pendingHeight;
        gen = st.pendingGeneration;
        if (!visible || w <= 0 || h <= 0 || st.pendingRgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u)
            return false;
        needUpload = (gen != st.uploadedGeneration) || !st.dstImage || st.texWidth != w || st.texHeight != h;
    }

    if (!ensureNativeGpuTexture(image, context, w, h, st)) {
        st.failed = true;
        log("Vulkan UI compositor: failed to create native GPU UI texture (falling back to layered window)");
        return false;
    }

    if (needUpload) {
        const auto& vkLayout = uiVkLayout();
        const auto commandCapacity = (vkLayout.commandPoolCountRva - vkLayout.commandPoolRva) / kCommandStride;
        const auto cmdIndex = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(command));
        const auto cmdCount = readVal<uint64_t>(image + vkLayout.commandPoolCountRva);
        if (cmdIndex >= commandCapacity || cmdIndex >= cmdCount)
            return false;
        const auto cmdBuf = reinterpret_cast<VkCommandBuffer>(
            readVal<uintptr_t>(image + vkLayout.commandPoolRva + static_cast<uintptr_t>(cmdIndex) * kCommandStride));
        const auto instance = reinterpret_cast<VkInstance>(readVal<uintptr_t>(image + vkLayout.instanceRva));
        const auto physical = reinterpret_cast<VkPhysicalDevice>(readVal<uintptr_t>(image + vkLayout.physicalDeviceRva));
        const auto device = reinterpret_cast<VkDevice>(readVal<uintptr_t>(image + vkLayout.deviceRva));
        if (!cmdBuf || !instance || !physical || !device || !st.api.bind(instance, physical, device)) {
            st.failed = true;
            log("Vulkan UI compositor: failed to bind Vulkan API");
            return false;
        }

        const VkDeviceSize byteSize = static_cast<VkDeviceSize>(w) * static_cast<VkDeviceSize>(h) * 4u;
        auto& slot = st.slots[static_cast<size_t>(st.frameIndex++ % st.slots.size())];
        if (!slot.ensure(st.api, byteSize)) {
            st.failed = true;
            log("Vulkan UI compositor: failed to allocate staging buffer");
            return false;
        }

        {
            const std::lock_guard<std::mutex> lock(st.publishMutex);
            if (!st.pendingVisible || st.pendingWidth != w || st.pendingHeight != h)
                return false;
            std::memcpy(slot.mapped, st.pendingRgba.data(), static_cast<size_t>(byteSize));
            gen = st.pendingGeneration;
        }

        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1};

        barrierUiImage(st.api, cmdBuf, st.dstImage,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        st.api.CmdCopyBufferToImage(cmdBuf, slot.buffer, st.dstImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        barrierUiImage(st.api, cmdBuf, st.dstImage,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

        st.uploadedGeneration = gen;
    }

    if (!st.loggedActive) {
        st.loggedActive = true;
        char msg[96];
        std::snprintf(msg, sizeof msg, "active (%dx%d, tex=%u)", w, h, kModUiTextureId);
        noteLoad("ui", "vulkan-compositor", true, msg);
    }

    outTextureId = kModUiTextureId;
    outWidth = st.texWidth;
    outHeight = st.texHeight;
    return true;
}

} // namespace pzre
