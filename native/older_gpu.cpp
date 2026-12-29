#include "older_gpu.hpp"
#include "runtime.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

// "Older Intel GPU" launch option. PZ: RE demands shaderInt64 and six VK_EXT_extended_dynamic_state3
// features at startup, but its shaders declare the Int64 capability without a single 64-bit integer and
// the only such state its pipelines leave dynamic is polygon mode, which is always "fill". On a card
// without those features this answers the startup check, then keeps every trace of them away from the
// real driver. Nothing here runs unless the launcher sets PZRE_WORKSHOP_OLDER_GPU, and a card that has
// the features is left alone ("force" hides them anyway, to test on newer cards).
namespace pzre {
namespace {
constexpr uint32_t spirvMagic = 0x07230203;
constexpr uint32_t opCapability = 17, opTypeInt = 21, capabilityInt64 = 11;

enum class Mode { Off, Auto, Force };

Mode mode() noexcept
{
    static const Mode selected = [] {
        wchar_t value[16]{};
        const DWORD length = GetEnvironmentVariableW(L"PZRE_WORKSHOP_OLDER_GPU", value, 16);
        if (!length || length >= 16 || !wcscmp(value, L"0"))
            return Mode::Off;
        return wcscmp(value, L"force") ? Mode::Auto : Mode::Force;
    }();
    return selected;
}

PFN_vkGetInstanceProcAddr realInstanceProc = nullptr;
std::atomic<VkInstance> liveInstance{VK_NULL_HANDLE};
std::atomic<PFN_vkGetDeviceProcAddr> realDeviceProc{nullptr};
std::atomic<PFN_vkCreateShaderModule> realCreateShaderModule{nullptr};
std::atomic<PFN_vkCreateGraphicsPipelines> realCreateGraphicsPipelines{nullptr};
// Set once the device exists: what it was created without.
std::atomic<bool> withoutInt64{false};
std::atomic<bool> withoutDynamicState3{false};

void note(const std::string& line) noexcept
{
    log("Older GPU mode", line.c_str());
    static std::mutex gate;
    std::lock_guard<std::mutex> lock(gate);
    static bool started = false;
    FILE* file = nullptr;
    // The game runs from its own folder, where the launcher has already created this directory.
    if (_wfopen_s(&file, L"workshop-bridge\\runtime\\older-gpu.txt", started ? L"a" : L"w") || !file)
        return;
    started = true;
    std::fprintf(file, "%s\n", line.c_str());
    std::fclose(file);
}

template <typename Function>
Function instanceFunction(const char* name) noexcept
{
    return reinterpret_cast<Function>(realInstanceProc(liveInstance.load(), name));
}

struct Missing {
    bool int64 = false;
    bool dynamicState3 = false;
    bool extension = false; // the extension itself is absent, not just some of its features
};

bool requiredDynamicState3(const VkPhysicalDeviceExtendedDynamicState3FeaturesEXT& f) noexcept
{
    return f.extendedDynamicState3PolygonMode && f.extendedDynamicState3SampleMask &&
        f.extendedDynamicState3LogicOpEnable && f.extendedDynamicState3ColorBlendEnable &&
        f.extendedDynamicState3ColorBlendEquation && f.extendedDynamicState3ColorWriteMask;
}

Missing missingFeatures(VkPhysicalDevice device) noexcept
{
    Missing result;
    const auto enumerate = instanceFunction<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
    const auto features = instanceFunction<PFN_vkGetPhysicalDeviceFeatures2>("vkGetPhysicalDeviceFeatures2");
    if (!enumerate || !features)
        return result;
    uint32_t count = 0;
    std::vector<VkExtensionProperties> extensions;
    if (enumerate(device, nullptr, &count, nullptr) != VK_SUCCESS)
        return result;
    extensions.resize(count);
    if (enumerate(device, nullptr, &count, extensions.data()) != VK_SUCCESS)
        return result;
    result.extension = std::none_of(extensions.begin(), extensions.begin() + count, [](const auto& item) {
        return !std::strcmp(item.extensionName, VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
    });
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT state{};
    state.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT;
    VkPhysicalDeviceFeatures2 query{};
    query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    query.pNext = result.extension ? nullptr : &state;
    features(device, &query);
    const bool force = mode() == Mode::Force;
    result.int64 = force || !query.features.shaderInt64;
    result.dynamicState3 = force || result.extension || !requiredDynamicState3(state);
    return result;
}

VkPhysicalDeviceExtendedDynamicState3FeaturesEXT* findDynamicState3(void* chain) noexcept
{
    for (auto* node = static_cast<VkBaseOutStructure*>(chain); node; node = node->pNext)
        if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT)
            return reinterpret_cast<VkPhysicalDeviceExtendedDynamicState3FeaturesEXT*>(node);
    return nullptr;
}

VKAPI_ATTR void VKAPI_CALL getFeatures(VkPhysicalDevice device, VkPhysicalDeviceFeatures* output)
{
    if (const auto real = instanceFunction<PFN_vkGetPhysicalDeviceFeatures>("vkGetPhysicalDeviceFeatures"))
        real(device, output);
    if (missingFeatures(device).int64)
        output->shaderInt64 = VK_TRUE;
}

VKAPI_ATTR void VKAPI_CALL getFeatures2(VkPhysicalDevice device, VkPhysicalDeviceFeatures2* output)
{
    if (const auto real = instanceFunction<PFN_vkGetPhysicalDeviceFeatures2>("vkGetPhysicalDeviceFeatures2"))
        real(device, output);
    const Missing missing = missingFeatures(device);
    if (missing.int64)
        output->features.shaderInt64 = VK_TRUE;
    if (missing.dynamicState3) {
        if (auto* state = findDynamicState3(output->pNext)) {
            void* next = state->pNext;
            *state = {};
            state->sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT;
            state->pNext = next;
            state->extendedDynamicState3PolygonMode = state->extendedDynamicState3SampleMask =
                state->extendedDynamicState3LogicOpEnable = state->extendedDynamicState3ColorBlendEnable =
                state->extendedDynamicState3ColorBlendEquation = state->extendedDynamicState3ColorWriteMask = VK_TRUE;
        }
    }
}

VKAPI_ATTR VkResult VKAPI_CALL enumerateExtensions(VkPhysicalDevice device, const char* layer, uint32_t* count,
    VkExtensionProperties* output)
{
    const auto real = instanceFunction<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
    if (!real)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (layer || !missingFeatures(device).extension)
        return real(device, layer, count, output);
    try {
        uint32_t available = 0;
        VkResult result = real(device, nullptr, &available, nullptr);
        if (result != VK_SUCCESS)
            return result;
        std::vector<VkExtensionProperties> list(available);
        result = real(device, nullptr, &available, list.data());
        if (result != VK_SUCCESS)
            return result;
        list.resize(available);
        VkExtensionProperties extra{};
        strcpy_s(extra.extensionName, VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
        extra.specVersion = VK_EXT_EXTENDED_DYNAMIC_STATE_3_SPEC_VERSION;
        list.push_back(extra);
        const auto total = static_cast<uint32_t>(list.size());
        if (!output) {
            *count = total;
            return VK_SUCCESS;
        }
        *count = std::min(*count, total);
        std::copy_n(list.begin(), *count, output);
        return *count < total ? VK_INCOMPLETE : VK_SUCCESS;
    }
    catch (const std::bad_alloc&) {
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
}

VKAPI_ATTR VkResult VKAPI_CALL createDevice(VkPhysicalDevice physical, const VkDeviceCreateInfo* input,
    const VkAllocationCallbacks* allocator, VkDevice* output)
{
    const auto real = instanceFunction<PFN_vkCreateDevice>("vkCreateDevice");
    if (!real)
        return VK_ERROR_INITIALIZATION_FAILED;
    try {
        const Missing missing = missingFeatures(physical);
        VkDeviceCreateInfo info = *input;
        std::vector<const char*> extensions(info.ppEnabledExtensionNames, info.ppEnabledExtensionNames + info.enabledExtensionCount);
        VkPhysicalDeviceFeatures plain{};
        // The game's own feature chain is edited for the call and put back afterwards.
        VkPhysicalDeviceFeatures2* chained = nullptr;
        VkBool32 chainedInt64 = VK_FALSE;
        VkBaseOutStructure* before = nullptr;
        VkBaseOutStructure* removed = nullptr;
        if (missing.dynamicState3) {
            extensions.erase(std::remove_if(extensions.begin(), extensions.end(), [](const char* name) {
                return !std::strcmp(name, VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
            }), extensions.end());
            info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
            info.ppEnabledExtensionNames = extensions.data();
            if (auto* state = reinterpret_cast<VkBaseOutStructure*>(findDynamicState3(const_cast<void*>(info.pNext)))) {
                if (state == info.pNext)
                    info.pNext = state->pNext;
                else {
                    before = static_cast<VkBaseOutStructure*>(const_cast<void*>(info.pNext));
                    while (before->pNext != state)
                        before = before->pNext;
                    removed = state;
                    before->pNext = state->pNext;
                }
            }
        }
        if (missing.int64) {
            if (info.pEnabledFeatures) {
                plain = *info.pEnabledFeatures;
                plain.shaderInt64 = VK_FALSE;
                info.pEnabledFeatures = &plain;
            }
            for (auto* node = static_cast<VkBaseOutStructure*>(const_cast<void*>(info.pNext)); node; node = node->pNext)
                if (node->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
                    chained = reinterpret_cast<VkPhysicalDeviceFeatures2*>(node);
                    chainedInt64 = chained->features.shaderInt64;
                    chained->features.shaderInt64 = VK_FALSE;
                    break;
                }
        }
        const VkResult result = real(physical, &info, allocator, output);
        if (removed)
            before->pNext = removed;
        if (chained)
            chained->features.shaderInt64 = chainedInt64;
        if (result == VK_SUCCESS) {
            withoutInt64 = missing.int64;
            withoutDynamicState3 = missing.dynamicState3;
        }
        note(std::string("device ") + (result == VK_SUCCESS ? "created" : "refused, VkResult " + std::to_string(result)) +
            "; shaderInt64 " + (missing.int64 ? "worked around" : "supported") +
            "; extended dynamic state 3 " + (missing.dynamicState3 ? "worked around" : "supported"));
        return result;
    }
    catch (const std::bad_alloc&) {
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
}

VKAPI_ATTR VkResult VKAPI_CALL createShaderModule(VkDevice device, const VkShaderModuleCreateInfo* input,
    const VkAllocationCallbacks* allocator, VkShaderModule* output)
{
    const auto real = realCreateShaderModule.load();
    try {
        const auto words = olderGpuShader(input->pCode, input->codeSize / sizeof(uint32_t));
        VkShaderModuleCreateInfo info = *input;
        if (!words.empty()) {
            info.codeSize = words.size() * sizeof(uint32_t);
            info.pCode = words.data();
        }
        const VkResult result = real(device, &info, allocator, output);
        if (result != VK_SUCCESS)
            note("shader module refused, VkResult " + std::to_string(result));
        return result;
    }
    catch (const std::bad_alloc&) {
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
}

bool dynamicState3(VkDynamicState state) noexcept
{
    // Extension 456 owns this whole block of enum values.
    return state >= 1000455000 && state < 1000456000;
}

VKAPI_ATTR VkResult VKAPI_CALL createGraphicsPipelines(VkDevice device, VkPipelineCache cache, uint32_t count,
    const VkGraphicsPipelineCreateInfo* input, const VkAllocationCallbacks* allocator, VkPipeline* output)
{
    const auto real = realCreateGraphicsPipelines.load();
    if (!withoutDynamicState3)
        return real(device, cache, count, input, allocator, output);
    try {
        std::vector<VkGraphicsPipelineCreateInfo> infos(input, input + count);
        std::vector<VkPipelineDynamicStateCreateInfo> dynamics(count);
        std::vector<std::vector<VkDynamicState>> states(count);
        for (uint32_t i = 0; i < count; ++i) {
            if (!infos[i].pDynamicState)
                continue;
            dynamics[i] = *infos[i].pDynamicState;
            states[i].assign(dynamics[i].pDynamicStates, dynamics[i].pDynamicStates + dynamics[i].dynamicStateCount);
            states[i].erase(std::remove_if(states[i].begin(), states[i].end(), dynamicState3), states[i].end());
            dynamics[i].dynamicStateCount = static_cast<uint32_t>(states[i].size());
            dynamics[i].pDynamicStates = states[i].data();
            infos[i].pDynamicState = &dynamics[i];
        }
        const VkResult result = real(device, cache, count, infos.data(), allocator, output);
        if (result < 0)
            note("graphics pipeline refused, VkResult " + std::to_string(result));
        return result;
    }
    catch (const std::bad_alloc&) {
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
}

// The four calls the game makes only reset defaults that its pipelines then fix themselves.
VKAPI_ATTR void VKAPI_CALL skipPolygonMode(VkCommandBuffer, VkPolygonMode) {}
VKAPI_ATTR void VKAPI_CALL skipBlendEnable(VkCommandBuffer, uint32_t, uint32_t, const VkBool32*) {}
VKAPI_ATTR void VKAPI_CALL skipBlendEquation(VkCommandBuffer, uint32_t, uint32_t, const VkColorBlendEquationEXT*) {}
VKAPI_ATTR void VKAPI_CALL skipWriteMask(VkCommandBuffer, uint32_t, uint32_t, const VkColorComponentFlags*) {}

PFN_vkVoidFunction deviceHook(std::string_view name, PFN_vkVoidFunction real) noexcept
{
    if (name == "vkCreateShaderModule" && real) {
        realCreateShaderModule = reinterpret_cast<PFN_vkCreateShaderModule>(real);
        return reinterpret_cast<PFN_vkVoidFunction>(createShaderModule);
    }
    if (name == "vkCreateGraphicsPipelines" && real) {
        realCreateGraphicsPipelines = reinterpret_cast<PFN_vkCreateGraphicsPipelines>(real);
        return reinterpret_cast<PFN_vkVoidFunction>(createGraphicsPipelines);
    }
    if (withoutDynamicState3) {
        if (name == "vkCmdSetPolygonModeEXT")
            return reinterpret_cast<PFN_vkVoidFunction>(skipPolygonMode);
        if (name == "vkCmdSetColorBlendEnableEXT")
            return reinterpret_cast<PFN_vkVoidFunction>(skipBlendEnable);
        if (name == "vkCmdSetColorBlendEquationEXT")
            return reinterpret_cast<PFN_vkVoidFunction>(skipBlendEquation);
        if (name == "vkCmdSetColorWriteMaskEXT")
            return reinterpret_cast<PFN_vkVoidFunction>(skipWriteMask);
    }
    return real;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL deviceProc(VkDevice device, const char* name)
{
    const auto real = realDeviceProc.load();
    if (!real || !name)
        return nullptr;
    if (!std::strcmp(name, "vkGetDeviceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(deviceProc);
    return deviceHook(name, real(device, name));
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL instanceProc(VkInstance instance, const char* name)
{
    const auto real = realInstanceProc(instance, name);
    if (!name)
        return real;
    const std::string_view wanted(name);
    if (wanted == "vkGetInstanceProcAddr")
        return reinterpret_cast<PFN_vkVoidFunction>(instanceProc);
    if (!instance || !real)
        return real;
    liveInstance = instance;
    if (wanted == "vkGetDeviceProcAddr") {
        realDeviceProc = reinterpret_cast<PFN_vkGetDeviceProcAddr>(real);
        return reinterpret_cast<PFN_vkVoidFunction>(deviceProc);
    }
    if (wanted == "vkGetPhysicalDeviceFeatures")
        return reinterpret_cast<PFN_vkVoidFunction>(getFeatures);
    if (wanted == "vkGetPhysicalDeviceFeatures2" || wanted == "vkGetPhysicalDeviceFeatures2KHR")
        return reinterpret_cast<PFN_vkVoidFunction>(getFeatures2);
    if (wanted == "vkEnumerateDeviceExtensionProperties")
        return reinterpret_cast<PFN_vkVoidFunction>(enumerateExtensions);
    if (wanted == "vkCreateDevice")
        return reinterpret_cast<PFN_vkVoidFunction>(createDevice);
    return deviceHook(wanted, real);
}
}

std::vector<uint32_t> olderGpuShader(const uint32_t* words, size_t count)
{
    if (!withoutInt64 || !words || count < 5 || words[0] != spirvMagic)
        return {};
    std::vector<uint32_t> output(words, words + 5);
    output.reserve(count);
    bool removed = false;
    for (size_t at = 5; at < count;) {
        const uint32_t length = words[at] >> 16, op = words[at] & 0xffff;
        if (!length || length > count - at)
            return {};
        // A shader that really uses 64-bit integers has to reach the driver as written.
        if (op == opTypeInt && length >= 3 && words[at + 2] == 64) {
            note("a shader uses 64-bit integers and could not be adapted");
            return {};
        }
        if (op == opCapability && length == 2 && words[at + 1] == capabilityInt64)
            removed = true;
        else
            output.insert(output.end(), words + at, words + at + length);
        at += length;
    }
    return removed ? output : std::vector<uint32_t>{};
}
}

extern "C" __declspec(dllexport) void* PzreVulkanLoader() noexcept
{
    using Loader = void* (*)();
    static const auto original = reinterpret_cast<Loader>(
        GetProcAddress(GetModuleHandleW(L"SDL2.dll"), "SDL_Vulkan_GetVkGetInstanceProcAddr"));
    void* const real = original ? original() : nullptr;
    if (!real || pzre::mode() == pzre::Mode::Off)
        return real;
    pzre::realInstanceProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(real);
    return reinterpret_cast<void*>(pzre::instanceProc);
}
