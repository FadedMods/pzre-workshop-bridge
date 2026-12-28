#include "mega_map_tiles.hpp"
#include "fork_world.hpp"
#include "runtime.hpp"

#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace pzre {
namespace {

constexpr int originAlign = 8;
constexpr int originWindow = 24000;
constexpr uint32_t spvMagic = 0x07230203u;
constexpr uint32_t opTypeInt = 21;
constexpr uint32_t opTypePointer = 32;
constexpr uint32_t opConstant = 43;
constexpr uint32_t opFunction = 54;
constexpr uint32_t opFunctionEnd = 56;
constexpr uint32_t opLoad = 61;
constexpr uint32_t opCompositeExtract = 81;
constexpr uint32_t opBitcast = 124;
constexpr uint32_t opConvertUToPtr = 120;
constexpr uint32_t opIAdd = 128;
constexpr uint32_t opShiftRightLogical = 194;
constexpr uint32_t opBitwiseAnd = 199;
constexpr uint32_t opLabel = 248;
constexpr uint32_t storagePhysical = 5349;
constexpr uintptr_t spriteArrayRva = 0x2F28C88;
constexpr uintptr_t spriteCountRva = 0x2F28C90;
constexpr uintptr_t b1InstanceRva = 0xc1e260;
constexpr uintptr_t b1PhysicalRva = 0xc1e268;
constexpr uintptr_t b1DeviceRva = 0xc1e6b8;
constexpr size_t trampolineCodeOffset = 64;

alignas(16) MegaMapOrigin originState{};
std::mutex originLock;
std::once_flag installOnce;
unsigned char* trampolinePage = nullptr;
size_t trampolineUsed = trampolineCodeOffset;

void* originMapped = nullptr;
uint64_t originGpuAddress = 0;

struct SitePatch {
    uintptr_t rva;
    uint8_t length;
    uint8_t expected[20];
};

bool match(const unsigned char* image, const SitePatch& site) noexcept
{
    return std::memcmp(image + site.rva, site.expected, site.length) == 0;
}

MegaMapOrigin* liveOrigin() noexcept
{
    if (trampolinePage)
        return reinterpret_cast<MegaMapOrigin*>(trampolinePage);
    return &originState;
}

unsigned char* allocateNear(const unsigned char* image) noexcept
{
    const auto base = reinterpret_cast<uintptr_t>(image);
    for (uintptr_t delta = 0x10000000; delta < 0x70000000; delta += 0x08000000) {
        for (int sign : {1, -1}) {
            const uintptr_t hint = sign > 0 ? base + delta : (base > delta ? base - delta : 0);
            if (!hint)
                continue;
            if (void* page = VirtualAlloc(reinterpret_cast<void*>(hint), 0x10000,
                    MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))
                return static_cast<unsigned char*>(page);
        }
    }
    return static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
}

unsigned char* emitTrampoline(const unsigned char* bytes, size_t length) noexcept
{
    if (!trampolinePage || trampolineUsed + length + 16 > 0x10000)
        return nullptr;
    unsigned char* dest = trampolinePage + trampolineUsed;
    std::memcpy(dest, bytes, length);
    trampolineUsed = (trampolineUsed + length + 15) & ~size_t(15);
    return dest;
}

bool writeCode(unsigned char* address, const void* bytes, size_t length) noexcept
{
    DWORD oldProtect = 0;
    if (!VirtualProtect(address, length, PAGE_EXECUTE_READWRITE, &oldProtect))
        return false;
    std::memcpy(address, bytes, length);
    FlushInstructionCache(GetCurrentProcess(), address, length);
    VirtualProtect(address, length, oldProtect, &oldProtect);
    return true;
}

bool withinRel32(const unsigned char* from, const unsigned char* to) noexcept
{
    const intptr_t rel = to - (from + 5);
    return rel >= INT32_MIN && rel <= INT32_MAX;
}

bool patchJump(unsigned char* site, size_t stolen, unsigned char* trampoline) noexcept
{
    if (!site || !trampoline || stolen < 5 || !withinRel32(site, trampoline))
        return false;
    unsigned char buffer[20]{};
    buffer[0] = 0xE9;
    const int32_t rel = static_cast<int32_t>(trampoline - (site + 5));
    std::memcpy(buffer + 1, &rel, 4);
    for (size_t i = 5; i < stolen; ++i)
        buffer[i] = 0x90;
    return writeCode(site, buffer, stolen);
}

void append(std::vector<unsigned char>& out, std::initializer_list<unsigned char> bytes)
{
    out.insert(out.end(), bytes);
}

void appendU32(std::vector<unsigned char>& out, uint32_t value)
{
    out.push_back(static_cast<unsigned char>(value));
    out.push_back(static_cast<unsigned char>(value >> 8));
    out.push_back(static_cast<unsigned char>(value >> 16));
    out.push_back(static_cast<unsigned char>(value >> 24));
}

void patchDisp(unsigned char* tramp, size_t at, uintptr_t target) noexcept
{
    const int32_t rel = static_cast<int32_t>(target - (reinterpret_cast<uintptr_t>(tramp) + at + 4));
    std::memcpy(tramp + at, &rel, 4);
}

unsigned char* finishTrampoline(std::vector<unsigned char>& code, const unsigned char* resume,
    size_t xAt, size_t yAt)
{
    append(code, {0xE9});
    const size_t jmpAt = code.size();
    appendU32(code, 0);
    auto* tramp = emitTrampoline(code.data(), code.size());
    if (!tramp || !resume || !withinRel32(tramp + jmpAt - 1, resume))
        return nullptr;
    const auto origin = reinterpret_cast<uintptr_t>(liveOrigin());
    if (xAt != size_t(-1))
        patchDisp(tramp, xAt, origin);
    if (yAt != size_t(-1))
        patchDisp(tramp, yAt, origin + 4);
    const int32_t back = static_cast<int32_t>(resume - (tramp + jmpAt + 4));
    std::memcpy(tramp + jmpAt, &back, 4);
    return tramp;
}

unsigned char* makeUnpackDxR8Edx(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x44, 0x0F, 0xB7, 0xC2, 0xC1, 0xEA, 0x10, 0x44, 0x03, 0x05});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x03, 0x15});
    const size_t yAt = code.size();
    appendU32(code, 0);
    return finishTrampoline(code, resume, xAt, yAt);
}

unsigned char* makeUnpackCxEdxEcx(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x0F, 0xB7, 0xD1, 0xC1, 0xE9, 0x10, 0x03, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x03, 0x0D});
    const size_t yAt = code.size();
    appendU32(code, 0);
    return finishTrampoline(code, resume, xAt, yAt);
}

unsigned char* makeUnpackR9EdxEax(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x41, 0x0F, 0xB7, 0xD1});
    append(code, {0x03, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x44, 0x8B, 0x10});
    return finishTrampoline(code, resume, xAt, size_t(-1));
}

unsigned char* makeUnpackR9Y(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x44, 0x89, 0xC8, 0xC1, 0xE8, 0x10, 0x03, 0x05});
    const size_t yAt = code.size();
    appendU32(code, 0);
    return finishTrampoline(code, resume, size_t(-1), yAt);
}

unsigned char* makePackHelper(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x44, 0x0F, 0xB7, 0x12, 0x44, 0x2B, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x44, 0x0F, 0xB6, 0x5A, 0x08, 0x8B, 0x72, 0x04, 0x2B, 0x35});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0x45, 0x0F, 0xB7, 0xD2});
    return finishTrampoline(code, resume, xAt, yAt);
}

unsigned char* makeInlinePack(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x0F, 0xB7, 0x54, 0x24, 0x50, 0x2B, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x8B, 0x44, 0x24, 0x54, 0x2B, 0x05});
    const size_t yAt = code.size();
    appendU32(code, 0);
    return finishTrampoline(code, resume, xAt, yAt);
}

unsigned char* makeSpriteX(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x41, 0x0F, 0xB7, 0xC7, 0x03, 0x05});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x44, 0x01, 0xD8});
    return finishTrampoline(code, resume, xAt, size_t(-1));
}

unsigned char* makeSpriteY(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x0F, 0xB7, 0x4C, 0x24, 0x74, 0x03, 0x0D});
    const size_t yAt = code.size();
    appendU32(code, 0);
    return finishTrampoline(code, resume, size_t(-1), yAt);
}

unsigned char* makeWorldChunkX(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x8B, 0xBC, 0x24, 0x80, 0x01, 0x00, 0x00});
    append(code, {0x89, 0xF8, 0x0F, 0xB7, 0xC0, 0x03, 0x05});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0xC1, 0xE8, 0x03});
    return finishTrampoline(code, resume, xAt, size_t(-1));
}

unsigned char* makeWorldChunkY(const unsigned char* resume)
{
    std::vector<unsigned char> code;
    append(code, {0x89, 0xF8, 0xC1, 0xE8, 0x10, 0x03, 0x05});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC1, 0xE8, 0x03});
    return finishTrampoline(code, resume, size_t(-1), yAt);
}

int alignOrigin(int tile) noexcept
{
    if (tile <= originWindow)
        return 0;
    int origin = tile - originWindow;
    origin &= ~(originAlign - 1);
    return origin < 0 ? 0 : origin;
}

void writeGpuOrigin() noexcept
{
    if (!originMapped)
        return;
    const MegaMapOrigin origin = *liveOrigin();
    std::memcpy(originMapped, &origin, sizeof origin);
}

bool ensureGpuOrigin(const unsigned char* image) noexcept
{
    if (originGpuAddress && originMapped)
        return true;
    if (!image || !b1Layout())
        return false;
    const auto instance = *reinterpret_cast<VkInstance const*>(image + b1InstanceRva);
    const auto physical = *reinterpret_cast<VkPhysicalDevice const*>(image + b1PhysicalRva);
    const auto device = *reinterpret_cast<VkDevice const*>(image + b1DeviceRva);
    if (!instance || !physical || !device)
        return false;
    const HMODULE vulkan = GetModuleHandleW(L"vulkan-1.dll");
    if (!vulkan)
        return false;
    const auto getInstance = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(vulkan, "vkGetInstanceProcAddr"));
    if (!getInstance)
        return false;
    const auto getDevice = reinterpret_cast<PFN_vkGetDeviceProcAddr>(getInstance(instance, "vkGetDeviceProcAddr"));
    const auto getMemory = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(
        getInstance(instance, "vkGetPhysicalDeviceMemoryProperties"));
    if (!getDevice || !getMemory)
        return false;

    const auto createBuffer = reinterpret_cast<PFN_vkCreateBuffer>(getDevice(device, "vkCreateBuffer"));
    const auto destroyBuffer = reinterpret_cast<PFN_vkDestroyBuffer>(getDevice(device, "vkDestroyBuffer"));
    const auto getRequirements = reinterpret_cast<PFN_vkGetBufferMemoryRequirements>(
        getDevice(device, "vkGetBufferMemoryRequirements"));
    const auto allocateMemory = reinterpret_cast<PFN_vkAllocateMemory>(getDevice(device, "vkAllocateMemory"));
    const auto freeMemory = reinterpret_cast<PFN_vkFreeMemory>(getDevice(device, "vkFreeMemory"));
    const auto bindMemory = reinterpret_cast<PFN_vkBindBufferMemory>(getDevice(device, "vkBindBufferMemory"));
    const auto mapMemory = reinterpret_cast<PFN_vkMapMemory>(getDevice(device, "vkMapMemory"));
    const auto unmapMemory = reinterpret_cast<PFN_vkUnmapMemory>(getDevice(device, "vkUnmapMemory"));
    auto bufferAddress = reinterpret_cast<PFN_vkGetBufferDeviceAddress>(getDevice(device, "vkGetBufferDeviceAddress"));
    if (!bufferAddress)
        bufferAddress = reinterpret_cast<PFN_vkGetBufferDeviceAddress>(getDevice(device, "vkGetBufferDeviceAddressKHR"));
    if (!createBuffer || !destroyBuffer || !getRequirements || !allocateMemory || !freeMemory ||
        !bindMemory || !mapMemory || !unmapMemory || !bufferAddress)
        return false;

    VkBufferCreateInfo create{};
    create.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    create.size = 16;
    create.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer buffer = VK_NULL_HANDLE;
    if (createBuffer(device, &create, nullptr, &buffer) != VK_SUCCESS)
        return false;

    VkMemoryRequirements requirements{};
    getRequirements(device, buffer, &requirements);
    VkPhysicalDeviceMemoryProperties memory{};
    getMemory(physical, &memory);
    VkDeviceMemory allocation = VK_NULL_HANDLE;
    constexpr VkMemoryPropertyFlags wanted =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if (!(requirements.memoryTypeBits & (1u << i)))
            continue;
        if ((memory.memoryTypes[i].propertyFlags & wanted) != wanted)
            continue;
        VkMemoryAllocateFlagsInfo addressFlag{};
        addressFlag.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
        addressFlag.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        info.pNext = &addressFlag;
        info.allocationSize = requirements.size;
        info.memoryTypeIndex = i;
        if (allocateMemory(device, &info, nullptr, &allocation) == VK_SUCCESS)
            break;
    }
    void* mapped = nullptr;
    if (!allocation || bindMemory(device, buffer, allocation, 0) != VK_SUCCESS ||
        mapMemory(device, allocation, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) {
        if (allocation)
            freeMemory(device, allocation, nullptr);
        destroyBuffer(device, buffer, nullptr);
        return false;
    }
    VkBufferDeviceAddressInfo addressInfo{};
    addressInfo.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    addressInfo.buffer = buffer;
    const uint64_t gpuAddress = bufferAddress(device, &addressInfo);
    if (!gpuAddress) {
        unmapMemory(device, allocation);
        freeMemory(device, allocation, nullptr);
        destroyBuffer(device, buffer, nullptr);
        return false;
    }

    originMapped = mapped;
    originGpuAddress = gpuAddress;
    writeGpuOrigin();
    (void)buffer;
    (void)allocation;
    log("Mega-map GPU origin buffer ready");
    return true;
}

void repackSpriteRecords(int32_t oldX, int32_t oldY, int32_t newX, int32_t newY) noexcept
{
    if (oldX == newX && oldY == newY)
        return;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!image)
        return;
    const auto* records = *reinterpret_cast<unsigned char* const*>(image + spriteArrayRva);
    const auto count = *reinterpret_cast<const int64_t*>(image + spriteCountRva);
    if (!records || count <= 0 || count > 2'000'000)
        return;
    if (!readable(records, static_cast<size_t>(count) * 0x26, true))
        return;
    auto* writable = const_cast<unsigned char*>(records);
    for (int64_t i = 0; i < count; ++i) {
        unsigned char* record = writable + static_cast<size_t>(i) * 0x26;
        uint32_t packed = 0;
        std::memcpy(&packed, record + 2, 4);
        const int32_t worldX = static_cast<int32_t>(packed & 0xFFFFu) + oldX;
        const int32_t worldY = static_cast<int32_t>(packed >> 16) + oldY;
        const uint32_t next = (static_cast<uint32_t>(worldY - newY) << 16) |
            (static_cast<uint32_t>(worldX - newX) & 0xFFFFu);
        std::memcpy(record + 2, &next, 4);
    }
}

uint32_t readU32(const std::vector<unsigned char>& bytes, size_t offset)
{
    uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, 4);
    return value;
}

void writeU32(std::vector<unsigned char>& bytes, size_t offset, uint32_t value)
{
    std::memcpy(bytes.data() + offset, &value, 4);
}

void emit(std::vector<uint32_t>& out, uint32_t op, const std::vector<uint32_t>& args)
{
    out.push_back((static_cast<uint32_t>(args.size() + 1) << 16) | op);
    out.insert(out.end(), args.begin(), args.end());
}

bool applyHook(unsigned char* image, const SitePatch& site, unsigned char* trampoline) noexcept
{
    return trampoline && patchJump(image + site.rva, site.length, trampoline);
}

}  // namespace

MegaMapOrigin megaMapOrigin() noexcept
{
    return *liveOrigin();
}

const MegaMapOrigin* megaMapOriginAddress() noexcept
{
    return liveOrigin();
}

void updateMegaMapOrigin(const unsigned char* image, void* context) noexcept
{
    if (!image || !b1Layout())
        return;
    ensureGpuOrigin(image);
    const auto player = de755Player(image, context);
    if (!player) {
        writeGpuOrigin();
        return;
    }
    const int nextX = alignOrigin(static_cast<int>(player->x));
    const int nextY = alignOrigin(static_cast<int>(player->y));
    std::lock_guard<std::mutex> lock(originLock);
    if (nextX == liveOrigin()->x && nextY == liveOrigin()->y) {
        writeGpuOrigin();
        return;
    }
    const int32_t oldX = liveOrigin()->x;
    const int32_t oldY = liveOrigin()->y;
    liveOrigin()->x = nextX;
    liveOrigin()->y = nextY;
    originState = *liveOrigin();
    writeGpuOrigin();
    repackSpriteRecords(oldX, oldY, nextX, nextY);
}

void installMegaMapTiles(const unsigned char* image) noexcept
{
    if (!image || !b1Layout())
        return;
    std::call_once(installOnce, [image] {
        trampolinePage = allocateNear(image);
        if (!trampolinePage) {
            log("Mega-map tile trampoline allocation failed");
            return;
        }
        std::memset(trampolinePage, 0, 0x10000);
        trampolineUsed = trampolineCodeOffset;
        *liveOrigin() = originState;

        const SitePatch unpackA{0x5126D9, 7, {0x44, 0x0F, 0xB7, 0xC2, 0xC1, 0xEA, 0x10}};
        const SitePatch unpackB{0x5128DF, 6, {0x0F, 0xB7, 0xD1, 0xC1, 0xE9, 0x10}};
        const SitePatch unpackC{0x513C8D, 6, {0x0F, 0xB7, 0xD1, 0xC1, 0xE9, 0x10}};
        const SitePatch unpackD{0x5181DF, 7, {0x41, 0x0F, 0xB7, 0xD1, 0x44, 0x8B, 0x10}};
        const SitePatch unpackDY{0x518217, 6, {0x44, 0x89, 0xC8, 0xC1, 0xE8, 0x10}};
        const SitePatch packHelper{0x511899, 12, {0x44, 0x0F, 0xB7, 0x12, 0x44, 0x0F, 0xB6, 0x5A, 0x08, 0x8B, 0x72, 0x04}};
        const SitePatch inlinePackA{0x516C0E, 9, {0x0F, 0xB7, 0x54, 0x24, 0x50, 0x8B, 0x44, 0x24, 0x54}};
        const SitePatch inlinePackB{0x516DD2, 9, {0x0F, 0xB7, 0x54, 0x24, 0x50, 0x8B, 0x44, 0x24, 0x54}};
        const SitePatch spriteX{0x54C791, 7, {0x41, 0x0F, 0xB7, 0xC7, 0x44, 0x01, 0xD8}};
        const SitePatch spriteYUse{0x54C7B0, 5, {0x0F, 0xB7, 0x4C, 0x24, 0x74}};
        const SitePatch chunkX{0x549DBC, 17, {0x8B, 0xBC, 0x24, 0x80, 0x01, 0x00, 0x00, 0x89, 0xF8, 0xC1, 0xE8, 0x03, 0x25, 0xFF, 0x7F, 0x00, 0x00}};
        const SitePatch chunkXOrig{0x549DBC, 17, {0x8B, 0xBC, 0x24, 0x80, 0x01, 0x00, 0x00, 0x89, 0xF8, 0xC1, 0xE8, 0x03, 0x25, 0xFF, 0x1F, 0x00, 0x00}};
        const SitePatch chunkY{0x549DD3, 5, {0x89, 0xF8, 0xC1, 0xE8, 0x13}};

        const SitePatch required[] = {
            unpackA, unpackB, unpackC, unpackD, unpackDY, packHelper, inlinePackA, inlinePackB, spriteX, spriteYUse, chunkY
        };
        for (const auto& site : required) {
            if (!match(image, site)) {
                log("Mega-map tile patch skipped; unexpected instruction bytes");
                return;
            }
        }
        const bool widenedChunk = match(image, chunkX);
        if (!widenedChunk && !match(image, chunkXOrig)) {
            log("Mega-map tile patch skipped; unexpected packed chunk bytes");
            return;
        }

        auto* mutableImage = const_cast<unsigned char*>(image);
        int applied = 0;
        if (applyHook(mutableImage, unpackA, makeUnpackDxR8Edx(mutableImage + unpackA.rva + unpackA.length)))
            ++applied;
        if (applyHook(mutableImage, unpackB, makeUnpackCxEdxEcx(mutableImage + unpackB.rva + unpackB.length)))
            ++applied;
        if (applyHook(mutableImage, unpackC, makeUnpackCxEdxEcx(mutableImage + unpackC.rva + unpackC.length)))
            ++applied;
        if (applyHook(mutableImage, unpackD, makeUnpackR9EdxEax(mutableImage + unpackD.rva + unpackD.length)))
            ++applied;
        if (applyHook(mutableImage, unpackDY, makeUnpackR9Y(mutableImage + unpackDY.rva + unpackDY.length)))
            ++applied;
        if (applyHook(mutableImage, packHelper, makePackHelper(mutableImage + packHelper.rva + packHelper.length)))
            ++applied;
        if (applyHook(mutableImage, inlinePackA, makeInlinePack(mutableImage + inlinePackA.rva + inlinePackA.length)))
            ++applied;
        if (applyHook(mutableImage, inlinePackB, makeInlinePack(mutableImage + inlinePackB.rva + inlinePackB.length)))
            ++applied;
        if (applyHook(mutableImage, spriteX, makeSpriteX(mutableImage + spriteX.rva + spriteX.length)))
            ++applied;
        if (applyHook(mutableImage, spriteYUse, makeSpriteY(mutableImage + spriteYUse.rva + spriteYUse.length)))
            ++applied;
        if (applyHook(mutableImage, widenedChunk ? chunkX : chunkXOrig,
                makeWorldChunkX(mutableImage + chunkX.rva + chunkX.length)))
            ++applied;
        if (applyHook(mutableImage, chunkY, makeWorldChunkY(mutableImage + chunkY.rva + chunkY.length)))
            ++applied;

        if (applied == 12)
            log("Mega-map 16-bit tile origin patches applied (12/12)");
        else
            log("Mega-map 16-bit tile origin patches incomplete", std::to_string(applied).c_str());
        ensureGpuOrigin(image);
    });
}

std::optional<std::vector<unsigned char>> rewriteMegaMapShader(const std::vector<unsigned char>& original)
{
    if (!b1Layout() || original.size() < 20 || (original.size() & 3) != 0)
        return std::nullopt;
    if (readU32(original, 0) != spvMagic)
        return std::nullopt;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!ensureGpuOrigin(image) || !originGpuAddress)
        return std::nullopt;

    struct Inst {
        uint32_t op = 0;
        std::vector<uint32_t> words;
    };
    std::vector<Inst> insts;
    for (size_t offset = 20; offset + 4 <= original.size();) {
        const uint32_t header = readU32(original, offset);
        const uint32_t count = header >> 16;
        if (count == 0 || offset + count * 4 > original.size())
            return std::nullopt;
        Inst inst;
        inst.op = header & 0xFFFFu;
        inst.words.resize(count);
        for (uint32_t i = 0; i < count; ++i)
            inst.words[i] = readU32(original, offset + i * 4);
        insts.push_back(std::move(inst));
        offset += count * 4;
    }

    std::unordered_map<uint32_t, uint32_t> constants;
    std::unordered_map<uint32_t, uint32_t> extractMember3;
    std::unordered_map<uint32_t, uint32_t> bitcastFrom;
    uint32_t uintType = 0;
    uint32_t ulongType = 0;
    uint32_t bound = readU32(original, 12);
    for (const auto& inst : insts) {
        if (inst.op == opTypeInt && inst.words.size() >= 4 && inst.words[2] == 32 && inst.words[3] == 0)
            uintType = inst.words[1];
        if (inst.op == opTypeInt && inst.words.size() >= 4 && inst.words[2] == 64 && inst.words[3] == 0)
            ulongType = inst.words[1];
        if (inst.op == opConstant && inst.words.size() >= 4)
            constants[inst.words[2]] = inst.words[3];
        if (inst.op == opCompositeExtract && inst.words.size() >= 5 && inst.words[4] == 3)
            extractMember3[inst.words[2]] = inst.words[3];
        if (inst.op == opBitcast && inst.words.size() >= 4)
            bitcastFrom[inst.words[2]] = inst.words[3];
    }
    if (!uintType)
        return std::nullopt;

    std::unordered_map<uint32_t, bool> maskIds;
    std::unordered_map<uint32_t, bool> shiftIds;
    for (const auto& [id, value] : constants) {
        if (value == 65535)
            maskIds[id] = true;
        if (value == 16)
            shiftIds[id] = true;
    }
    if (maskIds.empty() || shiftIds.empty())
        return std::nullopt;

    std::unordered_map<uint32_t, bool> andSources;
    std::unordered_map<uint32_t, bool> shiftSources;
    for (const auto& inst : insts) {
        if (inst.op == opBitwiseAnd && inst.words.size() >= 5 && inst.words[1] == uintType) {
            const uint32_t source = maskIds.count(inst.words[4]) ? inst.words[3] :
                maskIds.count(inst.words[3]) ? inst.words[4] : 0;
            if (source)
                andSources[source] = true;
        }
        if (inst.op == opShiftRightLogical && inst.words.size() >= 5 && inst.words[1] == uintType &&
            shiftIds.count(inst.words[4]))
            shiftSources[inst.words[3]] = true;
    }

    auto packedSource = [&](uint32_t source) {
        if (!source || !andSources.count(source) || !shiftSources.count(source))
            return false;
        if (extractMember3.count(source))
            return true;
        const auto cast = bitcastFrom.find(source);
        if (cast != bitcastFrom.end() && extractMember3.count(cast->second))
            return true;
        for (const auto& inst : insts) {
            if (inst.op == opLoad && inst.words.size() >= 4 && inst.words[2] == source && inst.words[1] == uintType)
                return true;
        }
        return false;
    };

    std::unordered_map<uint32_t, uint32_t> unpackX;
    std::unordered_map<uint32_t, uint32_t> unpackY;
    std::unordered_map<uint32_t, bool> packedSources;
    for (const auto& inst : insts) {
        if (inst.op == opBitwiseAnd && inst.words.size() >= 5 && inst.words[1] == uintType) {
            const uint32_t source = maskIds.count(inst.words[4]) ? inst.words[3] :
                maskIds.count(inst.words[3]) ? inst.words[4] : 0;
            if (source && packedSource(source)) {
                unpackX[inst.words[2]] = source;
                packedSources[source] = true;
            }
        }
    }
    for (const auto& inst : insts) {
        if (inst.op == opShiftRightLogical && inst.words.size() >= 5 && inst.words[1] == uintType &&
            shiftIds.count(inst.words[4]) && packedSources.count(inst.words[3]))
            unpackY[inst.words[2]] = inst.words[3];
    }
    if (unpackX.empty() || unpackY.empty())
        return std::nullopt;

    auto nextId = [&] { return bound++; };
    if (!ulongType)
        ulongType = nextId();
    const uint32_t ptrType = nextId();
    const uint32_t addrX = nextId();
    const uint32_t addrY = nextId();

    std::unordered_map<uint32_t, uint32_t> replace;
    for (const auto& [xId, packed] : unpackX) {
        (void)packed;
        replace[xId] = nextId();
    }
    for (const auto& [yId, packed] : unpackY) {
        (void)packed;
        replace[yId] = nextId();
    }

    std::vector<uint32_t> types;
    bool haveLong = false;
    for (const auto& inst : insts)
        if (inst.op == opTypeInt && inst.words.size() >= 4 && inst.words[2] == 64)
            haveLong = true;
    if (!haveLong)
        emit(types, opTypeInt, {ulongType, 64, 0});
    emit(types, opTypePointer, {ptrType, storagePhysical, uintType});
    emit(types, opConstant, {ulongType, addrX, static_cast<uint32_t>(originGpuAddress),
        static_cast<uint32_t>(originGpuAddress >> 32)});
    emit(types, opConstant, {ulongType, addrY, static_cast<uint32_t>(originGpuAddress + 4),
        static_cast<uint32_t>((originGpuAddress + 4) >> 32)});

    std::vector<uint32_t> rebuilt;
    bool typesInserted = false;
    uint32_t functionDepth = 0;
    bool functionHasUnpack = false;
    bool loadsInserted = false;
    uint32_t originXId = 0;
    uint32_t originYId = 0;
    uint32_t ptrX = 0;
    uint32_t ptrY = 0;
    bool anyLoads = false;

    auto functionContainsUnpack = [&](size_t start) {
        int depth = 0;
        for (size_t i = start; i < insts.size(); ++i) {
            if (insts[i].op == opFunction)
                ++depth;
            if (depth && ((insts[i].op == opBitwiseAnd && insts[i].words.size() >= 3 && unpackX.count(insts[i].words[2])) ||
                    (insts[i].op == opShiftRightLogical && insts[i].words.size() >= 3 && unpackY.count(insts[i].words[2]))))
                return true;
            if (insts[i].op == opFunctionEnd) {
                --depth;
                if (depth <= 0)
                    return false;
            }
        }
        return false;
    };

    for (size_t index = 0; index < insts.size(); ++index) {
        const auto& inst = insts[index];
        if (!typesInserted && inst.op == opFunction) {
            rebuilt.insert(rebuilt.end(), types.begin(), types.end());
            typesInserted = true;
        }
        if (inst.op == opFunction) {
            ++functionDepth;
            functionHasUnpack = functionContainsUnpack(index);
            loadsInserted = false;
            originXId = nextId();
            originYId = nextId();
            ptrX = nextId();
            ptrY = nextId();
        }

        Inst copy = inst;
        if (functionDepth) {
            for (size_t i = 1; i < copy.words.size(); ++i) {
                const bool resultId = (copy.op == opBitwiseAnd || copy.op == opShiftRightLogical) && i == 2;
                if (resultId)
                    continue;
                const auto found = replace.find(copy.words[i]);
                if (found != replace.end())
                    copy.words[i] = found->second;
            }
        }
        rebuilt.insert(rebuilt.end(), copy.words.begin(), copy.words.end());

        if (inst.op == opLabel && functionDepth && functionHasUnpack && !loadsInserted) {
            emit(rebuilt, opConvertUToPtr, {ptrType, ptrX, addrX});
            emit(rebuilt, opLoad, {uintType, originXId, ptrX, 2, 4});
            emit(rebuilt, opConvertUToPtr, {ptrType, ptrY, addrY});
            emit(rebuilt, opLoad, {uintType, originYId, ptrY, 2, 4});
            loadsInserted = true;
            anyLoads = true;
        }
        if (inst.op == opBitwiseAnd && inst.words.size() >= 3 && replace.count(inst.words[2]))
            emit(rebuilt, opIAdd, {uintType, replace[inst.words[2]], inst.words[2], originXId});
        if (inst.op == opShiftRightLogical && inst.words.size() >= 3 && replace.count(inst.words[2]))
            emit(rebuilt, opIAdd, {uintType, replace[inst.words[2]], inst.words[2], originYId});
        if (inst.op == opFunctionEnd && functionDepth)
            --functionDepth;
    }
    if (!typesInserted)
        rebuilt.insert(rebuilt.end(), types.begin(), types.end());
    if (!anyLoads)
        return std::nullopt;

    std::vector<unsigned char> output(20 + rebuilt.size() * 4);
    std::memcpy(output.data(), original.data(), 20);
    writeU32(output, 12, bound);
    for (size_t i = 0; i < rebuilt.size(); ++i)
        writeU32(output, 20 + i * 4, rebuilt[i]);
    return output;
}

}
