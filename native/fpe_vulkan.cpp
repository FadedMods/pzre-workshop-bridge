#include "fpe_vulkan.hpp"
#include "fpe_actor_channel.hpp"
#include "fpe_actor_gpu.hpp"
#include "fork_perspective.hpp"
#include "fpe_vulkan_shaders.hpp"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace pzre {
namespace {
constexpr jint completeCoverage = 0x0f;
constexpr jint nativeActorCoverage = completeCoverage & ~0x02;
constexpr jsize legacyVertexFields = 7;
constexpr jsize vertexFields = 9;
constexpr jsize drawFields = 4;
constexpr jsize maxVertices = 2'000'000;
constexpr jsize maxDraws = 8192;
constexpr jint maxTextureSide = 4096;
constexpr int whiteTexture = -1;
constexpr int lastAtlasPage = 0x7ff;
constexpr size_t maxSupplementalBytes = 128ull << 20;
constexpr VkDeviceSize maxTextureMemory = 256ull << 20;
constexpr uint32_t maxResidentTextures = 256;
constexpr size_t maxRetainedScenes = 3;
constexpr uint32_t maxActorTextures = 128;
constexpr uint32_t descriptorCapacity = maxResidentTextures + maxActorTextures * maxRetainedScenes;
constexpr jint maxTerrainSide = 513;
constexpr unsigned atlasReadsPerFrame = 2;
constexpr unsigned materialReadsPerFrame = 4;

enum class DrawMode : uint8_t {
    Opaque, Cutout, Blend, EffectOpaque, EffectBlend, TracerLines, SmokeTexture, SmokeProcedural,
    ImpactTexture, ImpactSoft, ImpactDroplet, PropCutout, ActorCutout
};

bool blendedMode(DrawMode mode) noexcept
{
    return mode == DrawMode::Blend || (mode >= DrawMode::EffectBlend && mode <= DrawMode::ImpactDroplet);
}
using TextureKey = std::pair<uint64_t, int>;

struct DrawRange {
    int texture;
    uint32_t first;
    uint32_t count;
    DrawMode mode;
    float hue = 0.0f;
};

struct ActorTerrain {
    int x;
    int y;
    int side;
    std::vector<float> heights;

    float height(float tileX, float tileY) const noexcept
    {
        const float column = tileX - static_cast<float>(x);
        const float row = tileY - static_cast<float>(y);
        if (column < 0 || row < 0 || column >= static_cast<float>(side - 1) ||
            row >= static_cast<float>(side - 1)) return 0.0f;
        const int left = static_cast<int>(column);
        const int top = static_cast<int>(row);
        const auto at = static_cast<size_t>(top * side + left);
        const float fractionX = column - static_cast<float>(left);
        const float fractionY = row - static_cast<float>(top);
        const float nearHeight = heights[at] + fractionX * (heights[at + 1] - heights[at]);
        const auto bottom = at + side;
        const float farHeight = heights[bottom] + fractionX * (heights[bottom + 1] - heights[bottom]);
        return nearHeight + fractionY * (farHeight - nearHeight);
    }
};

struct CpuScene {
    uint64_t world;
    uint64_t revision;
    uint64_t serial;
    uint64_t textureGeneration;
    uint32_t width;
    uint32_t height;
    jint coverage;
    std::vector<float> vertices;
    std::vector<DrawRange> draws;
    std::vector<TextureKey> textureKeys;
    std::optional<ActorTerrain> terrain;
};

struct Pixels {
    uint32_t width;
    uint32_t height;
    std::vector<unsigned char> bytes;
};

struct CpuInputs {
    uint64_t world = 0;
    uint64_t nextSerial = 0;
    uint64_t textureGeneration = 0;
    size_t textureBytes = 0;
    std::optional<CpuScene> scene;
    std::map<int, Pixels> textures;

    void selectWorld(uint64_t revision) noexcept
    {
        if (world == revision)
            return;
        scene.reset();
        textures.clear();
        textureBytes = 0;
        world = revision;
        ++textureGeneration;
    }
};

std::mutex inputMutex;
CpuInputs inputs;

#define FPE_VK_FUNCTIONS(F) \
    F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(BindBufferMemory) \
    F(AllocateMemory) F(FreeMemory) F(MapMemory) F(UnmapMemory) \
    F(CreateImage) F(DestroyImage) F(GetImageMemoryRequirements) F(BindImageMemory) \
    F(CreateImageView) F(DestroyImageView) F(CreateSampler) F(DestroySampler) \
    F(CreateDescriptorSetLayout) F(DestroyDescriptorSetLayout) F(CreateDescriptorPool) F(DestroyDescriptorPool) \
    F(AllocateDescriptorSets) F(FreeDescriptorSets) F(UpdateDescriptorSets) \
    F(CreatePipelineLayout) F(DestroyPipelineLayout) F(CreateShaderModule) F(DestroyShaderModule) \
    F(CreateGraphicsPipelines) F(DestroyPipeline) F(CmdPipelineBarrier) F(CmdCopyBufferToImage) \
    F(CmdBindPipeline) F(CmdSetViewport) F(CmdSetScissor) F(CmdBindVertexBuffers) \
    F(CmdPushConstants) F(CmdBindDescriptorSets) F(CmdDraw)

struct DeviceApi {
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory{};
    VkPhysicalDeviceProperties limits{};
#define FPE_VK_DECLARE(name) PFN_vk##name name = nullptr;
    FPE_VK_FUNCTIONS(FPE_VK_DECLARE)
#undef FPE_VK_DECLARE

    bool bind(const ForkPerspectiveTarget& target) noexcept
    {
        const auto module = GetModuleHandleW(L"vulkan-1.dll");
        if (!module)
            return false;
        const auto instance = reinterpret_cast<VkInstance>(target.instance);
        const auto physical = reinterpret_cast<VkPhysicalDevice>(target.physicalDevice);
        const auto logical = reinterpret_cast<VkDevice>(target.device);
        const auto getInstance = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(module, "vkGetInstanceProcAddr"));
        if (!getInstance)
            return false;
        const auto getDevice = reinterpret_cast<PFN_vkGetDeviceProcAddr>(getInstance(instance, "vkGetDeviceProcAddr"));
        const auto getMemory = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(
            getInstance(instance, "vkGetPhysicalDeviceMemoryProperties"));
        const auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
            getInstance(instance, "vkGetPhysicalDeviceProperties"));
        if (!getDevice || !getMemory || !getProperties)
            return false;

#define FPE_VK_BIND(name) \
        name = reinterpret_cast<PFN_vk##name>(getDevice(logical, "vk" #name)); \
        if (!name) return false;
        FPE_VK_FUNCTIONS(FPE_VK_BIND)
#undef FPE_VK_BIND
        getMemory(physical, &memory);
        getProperties(physical, &limits);
        device = logical;
        return true;
    }

    bool allocate(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags flags,
        VkDeviceMemory& allocation) const noexcept
    {
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if (!(requirements.memoryTypeBits & (1u << i)) ||
                (memory.memoryTypes[i].propertyFlags & flags) != flags) {
                continue;
            }
            VkMemoryAllocateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            info.allocationSize = requirements.size;
            info.memoryTypeIndex = i;
            if (AllocateMemory(device, &info, nullptr, &allocation) == VK_SUCCESS)
                return true;
        }
        return false;
    }
};
#undef FPE_VK_FUNCTIONS

struct Buffer {
    VkBuffer object = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize reserved = 0;

    void release(const DeviceApi& api) noexcept
    {
        if (object)
            api.DestroyBuffer(api.device, object, nullptr);
        if (memory)
            api.FreeMemory(api.device, memory, nullptr);
        *this = {};
    }

    bool upload(const DeviceApi& api, VkBufferUsageFlags usage, const void* data, VkDeviceSize size) noexcept
    {
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = size;
        info.usage = usage;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (api.CreateBuffer(api.device, &info, nullptr, &object) != VK_SUCCESS)
            return false;

        VkMemoryRequirements requirements{};
        api.GetBufferMemoryRequirements(api.device, object, &requirements);
        if (!api.allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, memory) ||
            api.BindBufferMemory(api.device, object, memory, 0) != VK_SUCCESS) {
            release(api);
            return false;
        }

        void* mapped = nullptr;
        if (api.MapMemory(api.device, memory, 0, size, 0, &mapped) != VK_SUCCESS) {
            release(api);
            return false;
        }
        std::memcpy(mapped, data, static_cast<size_t>(size));
        api.UnmapMemory(api.device, memory);
        reserved = requirements.size;
        return true;
    }
};

TextureKey textureKey(uint64_t generation, int key) noexcept
{
    return {key < whiteTexture ? generation : 0, key};
}

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDeviceSize reserved = 0;
    Buffer staging;
    VkExtent3D extent{};
    uint64_t uploadSignal = 0;
    uint64_t lastUse = 0;

    void release(const DeviceApi& api, VkDescriptorPool pool) noexcept
    {
        staging.release(api);
        if (set)
            api.FreeDescriptorSets(api.device, pool, 1, &set);
        if (view)
            api.DestroyImageView(api.device, view, nullptr);
        if (image)
            api.DestroyImage(api.device, image, nullptr);
        if (memory)
            api.FreeMemory(api.device, memory, nullptr);
        *this = {};
    }
};

struct RetainedScene {
    uint64_t serial = 0;
    uint64_t lastUse = 0;
    Buffer vertices;
};

struct PreparedDraw {
    DrawRange range;
    Texture* texture;
};

struct ActorScene {
    Buffer vertices;
    std::map<uint32_t, VkDescriptorSet> textures;
    std::vector<DrawRange> draws;
    uint64_t lastUse = 0;

    void release(const DeviceApi& api, VkDescriptorPool pool) noexcept
    {
        vertices.release(api);
        for (const auto& entry : textures) {
            if (entry.second)
                api.FreeDescriptorSets(api.device, pool, 1, &entry.second);
        }
    }
};

class ComApartment {
public:
    ComApartment() noexcept : result(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    bool usable() const noexcept { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }

private:
    HRESULT result;
};

bool decodeAtlas(int page, Pixels& pixels)
{
    std::vector<unsigned char> png;
    if (!readForkPerspectiveAtlasPng(page, png))
        return false;
    const ComApartment apartment;
    if (!apartment.usable())
        return false;
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> convert;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromMemory(png.data(), static_cast<DWORD>(png.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf())) ||
        FAILED(decoder->GetFrame(0, frame.GetAddressOf())) ||
        FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0 ||
        width > static_cast<UINT>(maxTextureSide) || height > static_cast<UINT>(maxTextureSide) ||
        FAILED(factory->CreateFormatConverter(convert.GetAddressOf())) ||
        FAILED(convert->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return false;
    }
    const UINT stride = width * 4;
    const UINT bytes = stride * height;
    pixels = {width, height, std::vector<unsigned char>(bytes)};
    return SUCCEEDED(convert->CopyPixels(nullptr, stride, bytes, pixels.bytes.data()));
}

constexpr VkShaderStageFlags bothStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr VkFormat textureFormat = VK_FORMAT_R8G8B8A8_UNORM;

struct FrameConstants {
    std::array<float, 16> matrix;
    std::array<float, 4> eyeDaylight;
    std::array<float, 4> horizonFogNear;
    std::array<float, 4> farMode;
};
static_assert(sizeof(FrameConstants) == 112);

class Renderer {
public:
    bool prepare(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame) noexcept;
    void upload(const ForkPerspectiveTarget& target) noexcept;
    void record(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame) noexcept;
    void retire(uint64_t world) noexcept;

private:
    bool initialize(const ForkPerspectiveTarget& target) noexcept;
    bool createLayout() noexcept;
    void releaseLayout() noexcept;
    bool createPipelines(VkFormat color, VkFormat depth) noexcept;
    VkPipeline createPipeline(VkFormat color, VkFormat depth, VkShaderModule vertex, VkShaderModule fragment,
        DrawMode mode) const noexcept;
    bool createTexture(Texture& texture, const Pixels& pixels) const noexcept;
    Texture* findTexture(TextureKey key, const CpuScene& cpu, unsigned& atlasReads, unsigned& materialReads);
    bool prepareScene(const ForkPerspectiveTarget& target, const CpuScene& cpu);
    bool prepareActors(const ForkPerspectiveTarget& target, const CpuScene& cpu, const ForkPerspectiveFrame& frame);
    void collect(uint64_t completed, const CpuScene* cpu) noexcept;
    bool evictUnused(const CpuScene& cpu) noexcept;

    DeviceApi api;
    ForkPerspectiveActorGpuRenderer actorGpu;
    VkDescriptorSetLayout textureLayout = VK_NULL_HANDLE;
    VkDescriptorPool texturePool = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkPipeline opaque = VK_NULL_HANDLE;
    VkPipeline blended = VK_NULL_HANDLE;
    VkPipeline tracerLines = VK_NULL_HANDLE;
    VkFormat colorFormat = VK_FORMAT_UNDEFINED;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkDeviceSize textureBytes = 0;
    uint64_t completedValue = 0;
    std::map<TextureKey, Texture> textures;
    std::vector<RetainedScene> scenes;
    std::vector<ActorScene> actors;
    RetainedScene* preparedScene = nullptr;
    ActorScene* preparedActors = nullptr;
    std::vector<PreparedDraw> preparedDraws;
    std::vector<Texture*> pendingUploads;
};

Renderer renderer;

bool Renderer::initialize(const ForkPerspectiveTarget& target) noexcept
{
    if (api.device)
        return api.device == reinterpret_cast<VkDevice>(target.device) &&
            colorFormat == static_cast<VkFormat>(target.colorFormat) && depthFormat == static_cast<VkFormat>(target.depthFormat);
    if (!api.bind(target))
        return false;

    colorFormat = static_cast<VkFormat>(target.colorFormat);
    depthFormat = static_cast<VkFormat>(target.depthFormat);
    if (createLayout() && createPipelines(colorFormat, depthFormat))
        return true;
    releaseLayout();
    api = {};
    return false;
}

bool Renderer::createLayout() noexcept
{
    VkSamplerCreateInfo sampling{};
    sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampling.magFilter = VK_FILTER_LINEAR;
    sampling.minFilter = VK_FILTER_LINEAR;
    sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampling.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampling.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (api.CreateSampler(api.device, &sampling, nullptr, &sampler) != VK_SUCCESS)
        return false;

    const VkDescriptorSetLayoutBinding bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, &sampler}
    };
    VkDescriptorSetLayoutCreateInfo descriptors{};
    descriptors.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    descriptors.bindingCount = 2;
    descriptors.pBindings = bindings;
    if (api.CreateDescriptorSetLayout(api.device, &descriptors, nullptr, &textureLayout) != VK_SUCCESS)
        return false;

    const VkDescriptorPoolSize poolSizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, descriptorCapacity}, {VK_DESCRIPTOR_TYPE_SAMPLER, descriptorCapacity}
    };
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool.maxSets = descriptorCapacity;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = poolSizes;
    if (api.CreateDescriptorPool(api.device, &pool, nullptr, &texturePool) != VK_SUCCESS)
        return false;

    const VkPushConstantRange push{bothStages, 0, static_cast<uint32_t>(sizeof(FrameConstants))};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &textureLayout;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    return api.CreatePipelineLayout(api.device, &layout, nullptr, &pipelineLayout) == VK_SUCCESS;
}

void Renderer::releaseLayout() noexcept
{
    actorGpu.release();
    if (opaque)
        api.DestroyPipeline(api.device, opaque, nullptr);
    if (blended)
        api.DestroyPipeline(api.device, blended, nullptr);
    if (tracerLines)
        api.DestroyPipeline(api.device, tracerLines, nullptr);
    if (pipelineLayout)
        api.DestroyPipelineLayout(api.device, pipelineLayout, nullptr);
    if (texturePool)
        api.DestroyDescriptorPool(api.device, texturePool, nullptr);
    if (textureLayout)
        api.DestroyDescriptorSetLayout(api.device, textureLayout, nullptr);
    if (sampler)
        api.DestroySampler(api.device, sampler, nullptr);
    opaque = blended = tracerLines = VK_NULL_HANDLE;
    pipelineLayout = VK_NULL_HANDLE;
    texturePool = VK_NULL_HANDLE;
    textureLayout = VK_NULL_HANDLE;
    sampler = VK_NULL_HANDLE;
}

bool Renderer::createPipelines(VkFormat color, VkFormat depth) noexcept
{
    VkShaderModuleCreateInfo shader{};
    shader.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    shader.codeSize = sizeof(fpeVertexShader);
    shader.pCode = fpeVertexShader;
    VkShaderModule vertex = VK_NULL_HANDLE;
    if (api.CreateShaderModule(api.device, &shader, nullptr, &vertex) != VK_SUCCESS)
        return false;

    shader.codeSize = sizeof(fpeFragmentShader);
    shader.pCode = fpeFragmentShader;
    VkShaderModule fragment = VK_NULL_HANDLE;
    if (api.CreateShaderModule(api.device, &shader, nullptr, &fragment) == VK_SUCCESS) {
        opaque = createPipeline(color, depth, vertex, fragment, DrawMode::Opaque);
        if (opaque)
            blended = createPipeline(color, depth, vertex, fragment, DrawMode::Blend);
        if (blended)
            tracerLines = createPipeline(color, depth, vertex, fragment, DrawMode::TracerLines);
        api.DestroyShaderModule(api.device, fragment, nullptr);
    }
    api.DestroyShaderModule(api.device, vertex, nullptr);
    return opaque && blended && tracerLines;
}

VkPipeline Renderer::createPipeline(VkFormat color, VkFormat depth, VkShaderModule vertex, VkShaderModule fragment,
    DrawMode mode) const noexcept
{
    const bool blend = blendedMode(mode);
    const bool add = mode == DrawMode::TracerLines;
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "vertexMain";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "fragmentMain";

    const VkVertexInputBindingDescription binding{0, vertexFields * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, 3 * sizeof(float)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 5 * sizeof(float)}
    };
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &binding;
    input.vertexAttributeDescriptionCount = 3;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = add ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineViewportStateCreateInfo views{};
    views.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    views.viewportCount = 1;
    views.scissorCount = 1;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;

    VkPipelineDepthStencilStateCreateInfo depthState{};
    depthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthState.depthTestEnable = VK_TRUE;
    depthState.depthWriteEnable = blend ? VK_FALSE : VK_TRUE;
    depthState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendAttachmentState blending{};
    blending.blendEnable = blend ? VK_TRUE : VK_FALSE;
    blending.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blending.dstColorBlendFactor = add ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blending.colorBlendOp = VK_BLEND_OP_ADD;
    blending.srcAlphaBlendFactor = add ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
    blending.dstAlphaBlendFactor = add ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blending.alphaBlendOp = VK_BLEND_OP_ADD;
    blending.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
        VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blendState{};
    blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blendState.attachmentCount = 1;
    blendState.pAttachments = &blending;

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &color;
    rendering.depthAttachmentFormat = depth;

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &views;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthState;
    info.pColorBlendState = &blendState;
    info.pDynamicState = &dynamic;
    info.layout = pipelineLayout;
    info.basePipelineIndex = -1;

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (api.CreateGraphicsPipelines(api.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS) {
        if (pipeline)
            api.DestroyPipeline(api.device, pipeline, nullptr);
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

bool Renderer::createTexture(Texture& texture, const Pixels& pixels) const noexcept
{
    const auto maxSide = api.limits.limits.maxImageDimension2D;
    if (pixels.width > maxSide || pixels.height > maxSide || pixels.bytes.size() > maxTextureMemory - textureBytes)
        return false;

    texture.extent = {pixels.width, pixels.height, 1};
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = textureFormat;
    image.extent = texture.extent;
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (api.CreateImage(api.device, &image, nullptr, &texture.image) != VK_SUCCESS)
        return false;

    VkMemoryRequirements requirements{};
    api.GetImageMemoryRequirements(api.device, texture.image, &requirements);
    const auto budget = maxTextureMemory - textureBytes;
    if (requirements.size > budget - pixels.bytes.size() ||
        !api.allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, texture.memory) ||
        api.BindImageMemory(api.device, texture.image, texture.memory, 0) != VK_SUCCESS ||
        !texture.staging.upload(api, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels.bytes.data(), pixels.bytes.size()) ||
        texture.staging.reserved > budget - requirements.size) {
        return false;
    }
    texture.reserved = requirements.size;

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = texture.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = textureFormat;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (api.CreateImageView(api.device, &view, nullptr, &texture.view) != VK_SUCCESS)
        return false;

    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = texturePool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &textureLayout;
    if (api.AllocateDescriptorSets(api.device, &allocate, &texture.set) != VK_SUCCESS)
        return false;
    VkDescriptorImageInfo info{};
    info.imageView = texture.view;
    info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet descriptor{};
    descriptor.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    descriptor.dstSet = texture.set;
    descriptor.descriptorCount = 1;
    descriptor.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    descriptor.pImageInfo = &info;
    api.UpdateDescriptorSets(api.device, 1, &descriptor, 0, nullptr);
    return true;
}

bool Renderer::evictUnused(const CpuScene& cpu) noexcept
{
    bool released = false;
    for (auto it = textures.begin(); it != textures.end();) {
        const bool requested = std::binary_search(cpu.textureKeys.begin(), cpu.textureKeys.end(), it->first);
        if (requested || std::max(it->second.lastUse, it->second.uploadSignal) > completedValue) {
            ++it;
            continue;
        }
        textureBytes -= it->second.reserved + it->second.staging.reserved;
        it->second.release(api, texturePool);
        it = textures.erase(it);
        released = true;
    }
    return released;
}

Texture* Renderer::findTexture(TextureKey key, const CpuScene& cpu, unsigned& atlasReads, unsigned& materialReads)
{
    const auto existing = textures.find(key);
    if (existing != textures.end())
        return &existing->second;
    if (materialReads >= materialReadsPerFrame)
        return nullptr;

    Pixels decoded{};
    const Pixels* source = nullptr;
    if (key.second >= 0) {
        if (atlasReads >= atlasReadsPerFrame)
            return nullptr;
        ++atlasReads;
        if (!decodeAtlas(key.second, decoded))
            return nullptr;
        source = &decoded;
    } else if (key.second == whiteTexture) {
        decoded = {1, 1, {255, 255, 255, 255}};
        source = &decoded;
    } else {
        const auto item = inputs.textures.find(key.second);
        if (item == inputs.textures.end())
            return nullptr;
        source = &item->second;
    }
    ++materialReads;

    auto addTexture = [&]() -> Texture* {
        if (textures.size() >= maxResidentTextures)
            return nullptr;
        auto it = textures.try_emplace(key).first;
        if (!createTexture(it->second, *source)) {
            it->second.release(api, texturePool);
            textures.erase(it);
            return nullptr;
        }
        textureBytes += it->second.reserved + it->second.staging.reserved;
        return &it->second;
    };
    if (auto* texture = addTexture())
        return texture;
    return evictUnused(cpu) ? addTexture() : nullptr;
}

void Renderer::collect(uint64_t completed, const CpuScene* cpu) noexcept
{
    completedValue = completed;
    for (auto actor = actors.begin(); actor != actors.end();) {
        if (actor->lastUse <= completed) {
            actor->release(api, texturePool);
            actor = actors.erase(actor);
        } else {
            ++actor;
        }
    }
    auto scene = scenes.begin();
    while (scene != scenes.end()) {
        if ((!cpu || scene->serial != cpu->serial) && scene->lastUse <= completed) {
            scene->vertices.release(api);
            scene = scenes.erase(scene);
        } else {
            ++scene;
        }
    }
    for (auto it = textures.begin(); it != textures.end();) {
        auto& texture = it->second;
        if (texture.staging.object && texture.uploadSignal && texture.uploadSignal <= completed) {
            textureBytes -= texture.staging.reserved;
            texture.staging.release(api);
        }
        if (it->first.first && (!cpu || it->first.first != cpu->textureGeneration) &&
            std::max(texture.lastUse, texture.uploadSignal) <= completed) {
            textureBytes -= texture.reserved + texture.staging.reserved;
            texture.release(api, texturePool);
            it = textures.erase(it);
        } else {
            ++it;
        }
    }
}

bool Renderer::prepareScene(const ForkPerspectiveTarget& target, const CpuScene& cpu)
{
    const auto& limits = api.limits.limits;
    if (cpu.width != target.width || cpu.height != target.height ||
        cpu.width > limits.maxFramebufferWidth || cpu.height > limits.maxFramebufferHeight ||
        cpu.width > limits.maxViewportDimensions[0] || cpu.height > limits.maxViewportDimensions[1]) {
        return false;
    }

    for (const auto& key : cpu.textureKeys) {
        if (key.first && inputs.textures.find(key.second) == inputs.textures.end())
            return false;
    }

    unsigned atlasReads = 0;
    unsigned materialReads = 0;
    bool allMaterialsReady = true;
    pendingUploads.reserve(cpu.textureKeys.size());
    for (const auto& key : cpu.textureKeys) {
        if (auto* texture = findTexture(key, cpu, atlasReads, materialReads)) {
            if (!texture->uploadSignal)
                pendingUploads.push_back(texture);
        } else {
            allMaterialsReady = false;
        }
    }
    if (!allMaterialsReady)
        return false;

    preparedDraws.reserve(cpu.draws.size());
    for (const auto& range : cpu.draws) {
        const auto material = textures.find(textureKey(cpu.textureGeneration, range.texture));
        preparedDraws.push_back({range, &material->second});
    }

    const auto mesh = std::find_if(scenes.begin(), scenes.end(), [&](const RetainedScene& candidate) {
        return candidate.serial == cpu.serial;
    });
    if (mesh != scenes.end()) {
        preparedScene = &*mesh;
        return true;
    }
    if (scenes.size() >= maxRetainedScenes)
        return false;
    auto& next = scenes.emplace_back();
    if (!next.vertices.upload(api, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, cpu.vertices.data(),
            cpu.vertices.size() * sizeof(float))) {
        scenes.pop_back();
        return false;
    }
    next.serial = cpu.serial;
    preparedScene = &next;
    return true;
}

bool appendActorMesh(const ForkPerspectiveActorMesh& mesh, const ActorTerrain& terrain,
    const ForkPerspectiveActorTextureBank& bank, std::vector<float>& vertices, std::vector<DrawRange>& draws)
{
    const auto first = static_cast<uint32_t>(vertices.size() / vertexFields);
    if (!bank.descriptorSet || !mesh.texture || mesh.texture >= bank.count || mesh.indices.empty() ||
        mesh.indices.size() % 3 != 0 || mesh.indices.size() > maxVertices - first || draws.size() >= maxDraws)
        return false;
    if (mesh.vertices.empty()) return false;

    auto minimum = mesh.vertices.front().position;
    auto maximum = minimum;
    for (const auto& vertex : mesh.vertices) {
        for (size_t axis = 0; axis < minimum.size(); ++axis) {
            minimum[axis] = std::min(minimum[axis], vertex.position[axis]);
            maximum[axis] = std::max(maximum[axis], vertex.position[axis]);
        }
    }
    // Move this posed mesh as a unit over the terrain. Sampling each vertex would bend the pose on slopes.
    const float relief = minimum[2] + maximum[2] >= 0.0f ?
        terrain.height((minimum[0] + maximum[0]) * 0.5f, (minimum[1] + maximum[1]) * 0.5f) : 0.0f;

    std::vector<std::array<float, vertexFields>> transformed;
    transformed.reserve(mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
        const auto& position = vertex.position;
        const auto& normal = vertex.normal;
        const float lengthSquared = normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2];
        const auto unit = lengthSquared > 0.000001f ? normal : std::array<float, 3>{0.0f, 0.0f, 1.0f};
        const float inverse = lengthSquared > 0.000001f ? 1.0f / std::sqrt(lengthSquared) : 1.0f;
        std::array<float, 3> light{mesh.lighting[0], mesh.lighting[1], mesh.lighting[2]};
        for (size_t i = 0; i < 5; ++i) {
            const auto* direction = mesh.lighting.data() + 3 + i * 3;
            const auto* color = mesh.lighting.data() + 18 + i * 3;
            const float cosine = std::max(0.0f, (unit[0] * direction[0] + unit[1] * direction[1] +
                unit[2] * direction[2]) * inverse);
            for (size_t channel = 0; channel < light.size(); ++channel)
                light[channel] += color[channel] * cosine;
        }
        for (auto& channel : light)
            channel = std::clamp(channel, 0.0f, 1.0f);
        transformed.push_back({position[0], position[2] * 2.85f + relief, position[1], vertex.uv[0], vertex.uv[1],
            light[0], light[1], light[2], 1.0f});
    }
    for (const auto index : mesh.indices) {
        if (index >= transformed.size()) return false;
        const auto& vertex = transformed[index];
        vertices.insert(vertices.end(), vertex.begin(), vertex.end());
    }
    draws.push_back({static_cast<int>(mesh.texture), first, static_cast<uint32_t>(mesh.indices.size()),
        DrawMode::ActorCutout, mesh.lighting[33]});
    return true;
}

bool Renderer::prepareActors(const ForkPerspectiveTarget& target, const CpuScene& cpu,
    const ForkPerspectiveFrame& frame)
{
    ForkPerspectiveActorFrame source;
    if (!cpu.terrain || !captureForkPerspectiveActors(frame.nativeImage, frame.nativeTown, source) ||
        source.world != frame.worldRevision) return false;
    const auto& terrain = *cpu.terrain;
    const ForkPerspectiveActorTerrain heightMap{terrain.x, terrain.y, terrain.side, terrain.heights.data(),
        terrain.heights.size()};
    if (source.unresolvedGroups || (source.visibleGroups & ~(source.geometryGroups | source.nativeGpuGroups)))
        return false;
    if (!source.visibleGroups) return true;

    std::vector<float> vertices;
    ActorScene staged;
    for (const auto& mesh : source.bodyMeshes) {
        if (!appendActorMesh(mesh, *cpu.terrain, source.textures, vertices, staged.draws)) return false;
        staged.textures.try_emplace(mesh.texture, VK_NULL_HANDLE);
    }
    if (vertices.empty()) {
        return actorGpu.prepare(target, frame, heightMap, source) && actorGpu.hasDraws() &&
            !(source.visibleGroups & ~source.geometryGroups);
    }
    if (staged.textures.size() > maxActorTextures || actors.size() >= maxRetainedScenes) return false;

    // A texture ID can be recycled by the fork. Copy its descriptor for this submission only.
    actors.emplace_back(std::move(staged));
    auto& scene = actors.back();
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = texturePool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &textureLayout;
    for (auto& entry : scene.textures) {
        if (api.AllocateDescriptorSets(api.device, &allocate, &entry.second) != VK_SUCCESS) return false;
        VkCopyDescriptorSet copy{};
        copy.sType = VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET;
        copy.srcSet = reinterpret_cast<VkDescriptorSet>(source.textures.descriptorSet);
        copy.srcBinding = source.textures.binding;
        copy.srcArrayElement = entry.first;
        copy.dstSet = entry.second;
        copy.descriptorCount = 1;
        api.UpdateDescriptorSets(api.device, 0, nullptr, 1, &copy);
    }
    if (!scene.vertices.upload(api, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices.data(), vertices.size() * sizeof(float)))
        return false;
    if (!actorGpu.prepare(target, frame, heightMap, source) || (source.visibleGroups & ~source.geometryGroups))
        return false;
    preparedActors = &scene;
    return true;
}

bool Renderer::prepare(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame) noexcept
{
    preparedScene = nullptr;
    preparedActors = nullptr;
    preparedDraws.clear();
    pendingUploads.clear();
    actorGpu.discard();
    try {
        const std::lock_guard<std::mutex> lock(inputMutex);
        if (!inputs.scene || inputs.scene->world != frame.worldRevision || inputs.scene->revision != frame.sceneRevision ||
            inputs.scene->width != target.width || inputs.scene->height != target.height || !initialize(target)) {
            return false;
        }
        collect(target.completedValue, &*inputs.scene);
        if (!prepareScene(target, *inputs.scene)) return false;
        if (inputs.scene->coverage != nativeActorCoverage || prepareActors(target, *inputs.scene, frame)) return true;
    } catch (...) {
    }
    actorGpu.discard();
    return false;
}

void Renderer::upload(const ForkPerspectiveTarget& target) noexcept
{
    const auto command = reinterpret_cast<VkCommandBuffer>(target.commandBuffer);
    for (auto* pending : pendingUploads) {
        auto& texture = *pending;
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        api.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
            0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = texture.extent;
        api.CmdCopyBufferToImage(command, texture.staging.object, texture.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        api.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
            0, nullptr, 0, nullptr, 1, &barrier);
        texture.uploadSignal = target.signalValue;
    }
}

void Renderer::record(const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame) noexcept
{
    const auto command = reinterpret_cast<VkCommandBuffer>(target.commandBuffer);
    const VkViewport viewport{0.0f, 0.0f, static_cast<float>(target.width), static_cast<float>(target.height), 0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, {target.width, target.height}};
    api.CmdSetViewport(command, 0, 1, &viewport);
    api.CmdSetScissor(command, 0, 1, &scissor);
    const VkDeviceSize offset = 0;
    api.CmdBindVertexBuffers(command, 0, 1, &preparedScene->vertices.object, &offset);

    FrameConstants push{frame.viewProjection, {}, {}, {frame.camera[24], 0.0f, 0.0f, 0.0f}};
    std::copy_n(frame.camera.begin() + 16, push.eyeDaylight.size(), push.eyeDaylight.begin());
    std::copy_n(frame.camera.begin() + 20, push.horizonFogNear.size(), push.horizonFogNear.begin());
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorSet descriptor = VK_NULL_HANDLE;
    std::optional<DrawMode> mode;
    auto recordDraw = [&](const DrawRange& range, VkDescriptorSet set) {
        const auto wanted = range.mode == DrawMode::TracerLines ? tracerLines :
            blendedMode(range.mode) ? blended : opaque;
        if (pipeline != wanted) {
            api.CmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, wanted);
            pipeline = wanted;
        }
        if (descriptor != set) {
            descriptor = set;
            api.CmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                &descriptor, 0, nullptr);
        }
        if (!mode || *mode != range.mode || push.farMode[2] != range.hue) {
            mode = range.mode;
            push.farMode[1] = static_cast<float>(*mode);
            push.farMode[2] = range.hue;
            api.CmdPushConstants(command, pipelineLayout, bothStages, 0, static_cast<uint32_t>(sizeof(push)), &push);
        }
        api.CmdDraw(command, range.count, 1, range.first, 0);
    };
    bool actorsRecorded = false;
    auto recordActors = [&]() {
        if (actorsRecorded || (!preparedActors && !actorGpu.hasDraws())) return;
        actorsRecorded = true;
        if (preparedActors) {
            api.CmdBindVertexBuffers(command, 0, 1, &preparedActors->vertices.object, &offset);
            for (const auto& range : preparedActors->draws)
                recordDraw(range, preparedActors->textures.find(static_cast<uint32_t>(range.texture))->second);
            preparedActors->lastUse = target.signalValue;
        }
        if (actorGpu.hasDraws()) {
            actorGpu.record(target);
            pipeline = VK_NULL_HANDLE;
            descriptor = VK_NULL_HANDLE;
            mode.reset();
        }
        api.CmdBindVertexBuffers(command, 0, 1, &preparedScene->vertices.object, &offset);
    };
    for (const auto& draw : preparedDraws) {
        if (blendedMode(draw.range.mode)) recordActors();
        recordDraw(draw.range, draw.texture->set);
        draw.texture->lastUse = target.signalValue;
    }
    recordActors();
    preparedScene->lastUse = target.signalValue;
}

void Renderer::retire(uint64_t world) noexcept
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    if (inputs.world != world)
        return;
    inputs.selectWorld(0);
    preparedScene = nullptr;
    preparedActors = nullptr;
    actorGpu.discard();
    preparedDraws.clear();
    pendingUploads.clear();
    if (api.device)
        collect(completedValue, nullptr);
}

bool validVertices(const std::vector<float>& vertices) noexcept
{
    for (size_t row = 0; row < vertices.size(); row += vertexFields) {
        const auto* vertex = vertices.data() + row;
        if (!std::all_of(vertex, vertex + vertexFields, [](float value) { return std::isfinite(value); }) ||
            vertex[3] < 0.0f || vertex[3] > 1.0f || vertex[4] < 0.0f || vertex[4] > 1.0f ||
            vertex[5] < 0.0f || vertex[6] < 0.0f || vertex[7] < 0.0f ||
            vertex[5] > 16.0f || vertex[6] > 16.0f || vertex[7] > 16.0f || vertex[8] < 0.0f || vertex[8] > 1.0f) {
            return false;
        }
    }
    return true;
}

bool buildDraws(CpuScene& scene, const std::vector<jint>& fields)
{
    const auto vertexCount = static_cast<jint>(scene.vertices.size() / vertexFields);
    scene.draws.reserve(fields.size() / drawFields);
    scene.textureKeys.reserve(fields.size() / drawFields);
    bool blending = false;
    jint consumed = 0;
    for (size_t row = 0; row < fields.size(); row += drawFields) {
        const jint texture = fields[row];
        const jint first = fields[row + 1];
        const jint count = fields[row + 2];
        const jint mode = fields[row + 3];
        if (texture > lastAtlasPage || first != consumed || count <= 0 || first > vertexCount ||
            count > vertexCount - first || mode < 0 || mode > static_cast<jint>(DrawMode::PropCutout)) {
            return false;
        }
        const auto drawMode = static_cast<DrawMode>(mode);
        if (count % (drawMode == DrawMode::TracerLines ? 2 : 3) != 0 || (blending && !blendedMode(drawMode)))
            return false;
        blending = blendedMode(drawMode);
        consumed += count;
        scene.draws.push_back({texture, static_cast<uint32_t>(first), static_cast<uint32_t>(count), drawMode});
        scene.textureKeys.push_back(textureKey(scene.textureGeneration, texture));
    }
    std::sort(scene.textureKeys.begin(), scene.textureKeys.end());
    const auto distinct = std::unique(scene.textureKeys.begin(), scene.textureKeys.end());
    scene.textureKeys.erase(distinct, scene.textureKeys.end());
    return consumed == vertexCount && scene.textureKeys.size() <= maxResidentTextures;
}
}

bool installFpeVulkanBackend() noexcept
{
    const ForkPerspectiveBackend backend{
        &renderer,
        [](void* owner, const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame) noexcept {
            return static_cast<Renderer*>(owner)->prepare(target, frame);
        },
        [](void* owner, const ForkPerspectiveTarget& target, const ForkPerspectiveFrame&) noexcept {
            static_cast<Renderer*>(owner)->upload(target);
        },
        [](void* owner, const ForkPerspectiveTarget& target, const ForkPerspectiveFrame& frame) noexcept {
            static_cast<Renderer*>(owner)->record(target, frame);
        },
        [](void* owner, uint64_t world) noexcept { static_cast<Renderer*>(owner)->retire(world); }
    };
    return setForkPerspectiveBackend(&backend);
}

bool hasFpeVulkanScene(uint64_t world, uint64_t scene) noexcept
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    return inputs.scene && inputs.scene->world == world && inputs.scene->revision == scene;
}

namespace {
jboolean uploadFpeScene(JNIEnv* env, jlong world, jlong revision, jint width, jint height,
    jint coverage, jfloatArray vertices, jintArray draws, jsize stride) noexcept
{
    if (world <= 0 || !forkPerspectiveFrameWorld(static_cast<uint64_t>(world)) ||
        revision <= 0 || width <= 0 || height <= 0 || !vertices || !draws ||
        (coverage != completeCoverage && (coverage != nativeActorCoverage || stride != vertexFields))) {
        return JNI_FALSE;
    }
    const jsize floatCount = env->GetArrayLength(vertices);
    const jsize drawCount = env->GetArrayLength(draws);
    if (floatCount <= 0 || floatCount > maxVertices * stride || floatCount % stride != 0 ||
        drawCount <= 0 || drawCount > maxDraws * drawFields || drawCount % drawFields != 0) {
        return JNI_FALSE;
    }

    try {
        const std::lock_guard<std::mutex> lock(inputMutex);
        const auto nativeWorld = static_cast<uint64_t>(world);
        const auto nativeRevision = static_cast<uint64_t>(revision);
        const auto viewportWidth = static_cast<uint32_t>(width);
        const auto viewportHeight = static_cast<uint32_t>(height);
        inputs.selectWorld(nativeWorld);
        const auto packedFields = static_cast<size_t>(floatCount / stride) * vertexFields;
        if (inputs.scene && inputs.scene->revision == nativeRevision) {
            if (inputs.scene->coverage != coverage || inputs.scene->vertices.size() != packedFields ||
                inputs.scene->draws.size() != static_cast<size_t>(drawCount / drawFields)) {
                return JNI_FALSE;
            }
            inputs.scene->width = viewportWidth;
            inputs.scene->height = viewportHeight;
            return JNI_TRUE;
        }

        CpuScene next{nativeWorld, nativeRevision, 0, inputs.textureGeneration, viewportWidth, viewportHeight,
            coverage, std::vector<float>(packedFields), {}, {}, {}};
        std::vector<jint> drawData(static_cast<size_t>(drawCount));
        if (stride == vertexFields) {
            env->GetFloatArrayRegion(vertices, 0, floatCount, next.vertices.data());
        } else {
            std::vector<float> legacy(static_cast<size_t>(floatCount));
            env->GetFloatArrayRegion(vertices, 0, floatCount, legacy.data());
            if (env->ExceptionCheck())
                return JNI_FALSE;
            for (jsize source = 0, dest = 0; source < floatCount; source += stride, dest += vertexFields) {
                std::copy_n(legacy.begin() + source, 5, next.vertices.begin() + dest);
                std::fill_n(next.vertices.begin() + dest + 5, 3, legacy[source + 5]);
                next.vertices[dest + 8] = legacy[source + 6];
            }
        }
        if (env->ExceptionCheck())
            return JNI_FALSE;
        env->GetIntArrayRegion(draws, 0, drawCount, drawData.data());
        if (env->ExceptionCheck() || !validVertices(next.vertices) || !buildDraws(next, drawData))
            return JNI_FALSE;
        next.serial = ++inputs.nextSerial;
        inputs.scene = std::move(next);
        return JNI_TRUE;
    } catch (...) {
        return JNI_FALSE;
    }
}
}

jboolean JNICALL uploadFpeVulkanScene(JNIEnv* env, jclass, jlong world, jlong revision,
    jint width, jint height, jint coverage, jfloatArray vertices, jintArray draws) noexcept
{
    return uploadFpeScene(env, world, revision, width, height, coverage, vertices, draws, legacyVertexFields);
}

jboolean JNICALL uploadFpeVulkanColoredScene(JNIEnv* env, jclass, jlong world, jlong revision,
    jint width, jint height, jint coverage, jfloatArray vertices, jintArray draws) noexcept
{
    return uploadFpeScene(env, world, revision, width, height, coverage, vertices, draws, vertexFields);
}

jboolean JNICALL uploadFpeVulkanActorTerrain(JNIEnv* env, jclass, jlong world, jlong revision,
    jint x, jint y, jint side, jfloatArray heights) noexcept
{
    if (world <= 0 || !forkPerspectiveFrameWorld(static_cast<uint64_t>(world)) || revision <= 0 ||
        side < 0 || side == 1 || side > maxTerrainSide || !heights || env->GetArrayLength(heights) != side * side)
        return JNI_FALSE;
    try {
        const std::lock_guard<std::mutex> lock(inputMutex);
        if (!inputs.scene || inputs.scene->world != static_cast<uint64_t>(world) ||
            inputs.scene->revision != static_cast<uint64_t>(revision) || inputs.scene->coverage != nativeActorCoverage)
            return JNI_FALSE;
        ActorTerrain terrain{x, y, side, std::vector<float>(static_cast<size_t>(side * side))};
        if (side) env->GetFloatArrayRegion(heights, 0, side * side, terrain.heights.data());
        if (env->ExceptionCheck() || !std::all_of(terrain.heights.begin(), terrain.heights.end(),
            [](float height) { return std::isfinite(height); })) return JNI_FALSE;
        inputs.scene->terrain = std::move(terrain);
        return JNI_TRUE;
    } catch (...) {
        return JNI_FALSE;
    }
}

jboolean JNICALL uploadFpeVulkanTexture(JNIEnv* env, jclass, jlong world, jint key,
    jint width, jint height, jbyteArray rgba) noexcept
{
    if (world <= 0 || !forkPerspectiveFrameWorld(static_cast<uint64_t>(world)) || key >= whiteTexture ||
        width <= 0 || height <= 0 || width > maxTextureSide || height > maxTextureSide || !rgba) {
        return JNI_FALSE;
    }
    const auto bytes = static_cast<jsize>(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    if (env->GetArrayLength(rgba) != bytes)
        return JNI_FALSE;

    try {
        const std::lock_guard<std::mutex> lock(inputMutex);
        inputs.selectWorld(static_cast<uint64_t>(world));
        const auto textureWidth = static_cast<uint32_t>(width);
        const auto textureHeight = static_cast<uint32_t>(height);
        if (const auto cached = inputs.textures.find(key); cached != inputs.textures.end()) {
            return cached->second.width == textureWidth && cached->second.height == textureHeight ? JNI_TRUE : JNI_FALSE;
        }
        const auto size = static_cast<size_t>(bytes);
        if (size > maxSupplementalBytes - inputs.textureBytes)
            return JNI_FALSE;
        Pixels next{textureWidth, textureHeight, std::vector<unsigned char>(size)};
        env->GetByteArrayRegion(rgba, 0, bytes, reinterpret_cast<jbyte*>(next.bytes.data()));
        if (env->ExceptionCheck())
            return JNI_FALSE;
        inputs.textures.emplace(key, std::move(next));
        inputs.textureBytes += size;
        return JNI_TRUE;
    } catch (...) {
        return JNI_FALSE;
    }
}
}
