#include "mega_map_tiles.hpp"
#include "fork_world.hpp"
#include "runtime.hpp"

#include <windows.h>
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
constexpr uint32_t opLoad = 61;
constexpr uint32_t opCompositeExtract = 81;
constexpr uint32_t opConvertUToPtr = 120;
constexpr uint32_t opIAdd = 128;
constexpr uint32_t opShiftRightLogical = 194;
constexpr uint32_t opBitwiseAnd = 199;
constexpr uint32_t storagePhysical = 5349;
constexpr uintptr_t spriteArrayRva = 0x2F28C88;
constexpr uintptr_t spriteCountRva = 0x2F28C90;

alignas(16) MegaMapOrigin originState{};
std::mutex originLock;
std::once_flag installOnce;
unsigned char* trampolinePage = nullptr;
size_t trampolineUsed = 0;

struct SitePatch {
    uintptr_t rva;
    uint8_t length;
    uint8_t expected[20];
};

bool match(const unsigned char* image, const SitePatch& site) noexcept
{
    return std::memcmp(image + site.rva, site.expected, site.length) == 0;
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

bool patchCall(unsigned char* site, size_t length, unsigned char* trampoline) noexcept
{
    if (!trampoline || length < 5)
        return false;
    unsigned char buffer[20]{};
    buffer[0] = 0xE8;
    const int32_t rel = static_cast<int32_t>(trampoline - (site + 5));
    std::memcpy(buffer + 1, &rel, 4);
    for (size_t i = 5; i < length; ++i)
        buffer[i] = 0x90;
    return writeCode(site, buffer, length);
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

unsigned char* finishRipAdds(std::vector<unsigned char>& code, size_t xAt, size_t yAt)
{
    auto* tramp = emitTrampoline(code.data(), code.size());
    if (!tramp)
        return nullptr;
    const auto origin = reinterpret_cast<uintptr_t>(megaMapOriginAddress());
    if (xAt != size_t(-1)) {
        const int32_t xRel = static_cast<int32_t>(origin - (reinterpret_cast<uintptr_t>(tramp) + xAt + 4));
        std::memcpy(tramp + xAt, &xRel, 4);
    }
    if (yAt != size_t(-1)) {
        const int32_t yRel = static_cast<int32_t>(origin + 4 - (reinterpret_cast<uintptr_t>(tramp) + yAt + 4));
        std::memcpy(tramp + yAt, &yRel, 4);
    }
    return tramp;
}

unsigned char* makeUnpackDxR8Edx()
{
    std::vector<unsigned char> code;
    append(code, {0x44, 0x0F, 0xB7, 0xC2, 0xC1, 0xEA, 0x10, 0x44, 0x03, 0x05});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x03, 0x15});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, xAt, yAt);
}

unsigned char* makeUnpackCxEdxEcx()
{
    std::vector<unsigned char> code;
    append(code, {0x0F, 0xB7, 0xD1, 0xC1, 0xE9, 0x10, 0x03, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x03, 0x0D});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, xAt, yAt);
}

unsigned char* makeUnpackR9EdxEax()
{
    std::vector<unsigned char> code;
    append(code, {0x41, 0x0F, 0xB7, 0xD1});             // movzx edx, r9w
    append(code, {0x03, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x44, 0x8B, 0x10});                   // mov r10d, [rax]
    append(code, {0xC3});
    return finishRipAdds(code, xAt, size_t(-1));
}

unsigned char* makeUnpackR9Y()
{
    std::vector<unsigned char> code;
    append(code, {0x44, 0x89, 0xC8, 0xC1, 0xE8, 0x10, 0x03, 0x05}); // mov eax,r9d; shr eax,16; add eax,originY
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, size_t(-1), yAt);
}

unsigned char* makePackHelper()
{
    std::vector<unsigned char> code;
    append(code, {0x44, 0x8B, 0x12, 0x44, 0x2B, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x44, 0x0F, 0xB6, 0x5A, 0x08, 0x8B, 0x72, 0x04, 0x2B, 0x35});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, xAt, yAt);
}

unsigned char* makeInlinePack()
{
    std::vector<unsigned char> code;
    append(code, {0x8B, 0x54, 0x24, 0x50, 0x2B, 0x15});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0x8B, 0x44, 0x24, 0x54, 0x2B, 0x05});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, xAt, yAt);
}

unsigned char* makeMovzxR15AddX()
{
    std::vector<unsigned char> code;
    append(code, {0x41, 0x0F, 0xB7, 0xC7, 0x03, 0x05});
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, xAt, size_t(-1));
}

unsigned char* makeLoadYAdd()
{
    std::vector<unsigned char> code;
    append(code, {0x8B, 0x4C, 0x24, 0x74, 0x03, 0x0D});
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC3});
    return finishRipAdds(code, size_t(-1), yAt);
}

unsigned char* makeWorldChunkX()
{
    std::vector<unsigned char> code;
    append(code, {0x8B, 0xBC, 0x24, 0x80, 0x01, 0x00, 0x00}); // mov edi, [rsp+0x180]
    append(code, {0x89, 0xF8, 0x0F, 0xB7, 0xC0, 0x03, 0x05}); // mov eax,edi; movzx eax,ax; add eax,originX
    const size_t xAt = code.size();
    appendU32(code, 0);
    append(code, {0xC1, 0xE8, 0x03, 0xC3});                   // shr eax, 3
    return finishRipAdds(code, xAt, size_t(-1));
}

unsigned char* makeWorldChunkY()
{
    std::vector<unsigned char> code;
    append(code, {0x89, 0xF8, 0xC1, 0xE8, 0x10, 0x03, 0x05}); // mov eax,edi; shr eax,16; add eax,originY
    const size_t yAt = code.size();
    appendU32(code, 0);
    append(code, {0xC1, 0xE8, 0x03, 0xC3});
    return finishRipAdds(code, size_t(-1), yAt);
}

int alignOrigin(int tile) noexcept
{
    if (tile <= originWindow)
        return 0;
    int origin = tile - originWindow;
    origin &= ~(originAlign - 1);
    return origin < 0 ? 0 : origin;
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

}  // namespace

MegaMapOrigin megaMapOrigin() noexcept
{
    return originState;
}

const MegaMapOrigin* megaMapOriginAddress() noexcept
{
    return &originState;
}

void updateMegaMapOrigin(const unsigned char* image, void* context) noexcept
{
    if (!image || !b1Layout())
        return;
    const auto player = de755Player(image, context);
    if (!player)
        return;
    const int nextX = alignOrigin(static_cast<int>(player->x));
    const int nextY = alignOrigin(static_cast<int>(player->y));
    std::lock_guard<std::mutex> lock(originLock);
    if (nextX == originState.x && nextY == originState.y)
        return;
    const int32_t oldX = originState.x;
    const int32_t oldY = originState.y;
    originState.x = nextX;
    originState.y = nextY;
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

        const SitePatch unpackA{0x5126D9, 7, {0x44, 0x0F, 0xB7, 0xC2, 0xC1, 0xEA, 0x10}};
        const SitePatch unpackB{0x5128DF, 6, {0x0F, 0xB7, 0xD1, 0xC1, 0xE9, 0x10}};
        const SitePatch unpackC{0x513C8D, 6, {0x0F, 0xB7, 0xD1, 0xC1, 0xE9, 0x10}};
        const SitePatch unpackD{0x5181DF, 7, {0x41, 0x0F, 0xB7, 0xD1, 0x44, 0x8B, 0x10}};
        const SitePatch unpackDY{0x518217, 6, {0x44, 0x89, 0xC8, 0xC1, 0xE8, 0x10}};
        const SitePatch packHelper{0x511899, 12, {0x44, 0x0F, 0xB7, 0x12, 0x44, 0x0F, 0xB6, 0x5A, 0x08, 0x8B, 0x72, 0x04}};
        const SitePatch inlinePackA{0x516C0E, 9, {0x0F, 0xB7, 0x54, 0x24, 0x50, 0x8B, 0x44, 0x24, 0x54}};
        const SitePatch inlinePackB{0x516DD2, 9, {0x0F, 0xB7, 0x54, 0x24, 0x50, 0x8B, 0x44, 0x24, 0x54}};
        const SitePatch spriteX{0x54C791, 4, {0x41, 0x0F, 0xB7, 0xC7}};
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
        if (!match(image, chunkX) && !match(image, chunkXOrig)) {
            log("Mega-map tile patch skipped; unexpected packed chunk bytes");
            return;
        }

        auto* mutableImage = const_cast<unsigned char*>(image);
        int applied = 0;
        if (patchCall(mutableImage + unpackA.rva, unpackA.length, makeUnpackDxR8Edx()))
            ++applied;
        if (patchCall(mutableImage + unpackB.rva, unpackB.length, makeUnpackCxEdxEcx()))
            ++applied;
        if (patchCall(mutableImage + unpackC.rva, unpackC.length, makeUnpackCxEdxEcx()))
            ++applied;
        if (patchCall(mutableImage + unpackD.rva, unpackD.length, makeUnpackR9EdxEax()))
            ++applied;
        if (patchCall(mutableImage + unpackDY.rva, unpackDY.length, makeUnpackR9Y()))
            ++applied;
        if (patchCall(mutableImage + packHelper.rva, packHelper.length, makePackHelper()))
            ++applied;
        if (patchCall(mutableImage + inlinePackA.rva, inlinePackA.length, makeInlinePack()))
            ++applied;
        if (patchCall(mutableImage + inlinePackB.rva, inlinePackB.length, makeInlinePack()))
            ++applied;
        if (patchCall(mutableImage + spriteX.rva, spriteX.length, makeMovzxR15AddX()))
            ++applied;
        if (patchCall(mutableImage + spriteYUse.rva, spriteYUse.length, makeLoadYAdd()))
            ++applied;
        if (patchCall(mutableImage + chunkX.rva, chunkX.length, makeWorldChunkX()))
            ++applied;
        if (patchCall(mutableImage + chunkY.rva, chunkY.length, makeWorldChunkY()))
            ++applied;

        if (applied == 12)
            log("Mega-map 16-bit tile origin patches applied (12/12)");
        else
            log("Mega-map 16-bit tile origin patches incomplete", std::to_string(applied).c_str());
    });
}

std::optional<std::vector<unsigned char>> rewriteMegaMapShader(const std::vector<unsigned char>& original)
{
    if (!b1Layout() || original.size() < 20 || (original.size() & 3) != 0)
        return std::nullopt;
    if (readU32(original, 0) != spvMagic)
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
    }
    if (!uintType)
        return std::nullopt;

    uint32_t maskId = 0;
    uint32_t shiftId = 0;
    for (const auto& [id, value] : constants) {
        if (value == 65535)
            maskId = id;
        if (value == 16)
            shiftId = id;
    }
    if (!maskId || !shiftId)
        return std::nullopt;

    std::unordered_map<uint32_t, uint32_t> unpackX;
    std::unordered_map<uint32_t, uint32_t> unpackY;
    std::unordered_map<uint32_t, bool> packedSources;
    for (const auto& inst : insts) {
        if (inst.op == opBitwiseAnd && inst.words.size() >= 5 && inst.words[1] == uintType) {
            const uint32_t source = inst.words[4] == maskId ? inst.words[3] : inst.words[3] == maskId ? inst.words[4] : 0;
            if (source && extractMember3.count(source)) {
                unpackX[inst.words[2]] = source;
                packedSources[source] = true;
            }
        }
    }
    for (const auto& inst : insts) {
        if (inst.op == opShiftRightLogical && inst.words.size() >= 5 && inst.words[1] == uintType &&
            inst.words[4] == shiftId && packedSources.count(inst.words[3]))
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
    const uint32_t ptrX = nextId();
    const uint32_t ptrY = nextId();
    const uint32_t originXId = nextId();
    const uint32_t originYId = nextId();

    std::unordered_map<uint32_t, uint32_t> replace;
    for (const auto& [xId, packed] : unpackX) {
        (void)packed;
        replace[xId] = nextId();
    }
    for (const auto& [yId, packed] : unpackY) {
        (void)packed;
        replace[yId] = nextId();
    }
    if (replace.empty())
        return std::nullopt;

    std::vector<uint32_t> types;
    if (!ulongType || true) {
        bool haveLong = false;
        for (const auto& inst : insts)
            if (inst.op == opTypeInt && inst.words.size() >= 4 && inst.words[2] == 64)
                haveLong = true;
        if (!haveLong)
            emit(types, opTypeInt, {ulongType, 64, 0});
    }
    emit(types, opTypePointer, {ptrType, storagePhysical, uintType});
    const uint64_t originAddress = reinterpret_cast<uint64_t>(megaMapOriginAddress());
    emit(types, opConstant, {ulongType, addrX, static_cast<uint32_t>(originAddress), static_cast<uint32_t>(originAddress >> 32)});
    emit(types, opConstant, {ulongType, addrY, static_cast<uint32_t>(originAddress + 4), static_cast<uint32_t>((originAddress + 4) >> 32)});

    std::vector<uint32_t> rebuilt;
    bool typesInserted = false;
    bool loadsInserted = false;
    uint32_t functionDepth = 0;
    for (const auto& inst : insts) {
        if (!typesInserted && (inst.op == opFunction || inst.op == 59 || inst.op == 33)) {
            rebuilt.insert(rebuilt.end(), types.begin(), types.end());
            typesInserted = true;
        }
        if (inst.op == opFunction)
            ++functionDepth;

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

        if (inst.op == 248 && functionDepth && !loadsInserted) {
            emit(rebuilt, opConvertUToPtr, {ptrType, ptrX, addrX});
            emit(rebuilt, opLoad, {uintType, originXId, ptrX, 2, 4});
            emit(rebuilt, opConvertUToPtr, {ptrType, ptrY, addrY});
            emit(rebuilt, opLoad, {uintType, originYId, ptrY, 2, 4});
            loadsInserted = true;
        }
        if (inst.op == opBitwiseAnd && inst.words.size() >= 3 && replace.count(inst.words[2]))
            emit(rebuilt, opIAdd, {uintType, replace[inst.words[2]], inst.words[2], originXId});
        if (inst.op == opShiftRightLogical && inst.words.size() >= 3 && replace.count(inst.words[2]))
            emit(rebuilt, opIAdd, {uintType, replace[inst.words[2]], inst.words[2], originYId});
        if (inst.op == 56 && functionDepth)
            --functionDepth;
    }
    if (!typesInserted)
        rebuilt.insert(rebuilt.end(), types.begin(), types.end());
    if (!loadsInserted)
        return std::nullopt;

    std::vector<unsigned char> output(20 + rebuilt.size() * 4);
    std::memcpy(output.data(), original.data(), 20);
    writeU32(output, 12, bound);
    for (size_t i = 0; i < rebuilt.size(); ++i)
        writeU32(output, 20 + i * 4, rebuilt[i]);
    return output;
}

}
