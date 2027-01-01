#include "offline_text.hpp"
#include "item_definition.hpp"
#include "runtime.hpp"
#include "dev_debug.hpp"
#include "model_preview.hpp"
#include "craft_recipes.hpp"
#include "fjl_runtime.hpp"
#include "java_actors.hpp"
#include "fish_school.hpp"
#include "java_transactions.hpp"
#include "native_survivors.hpp"
#include "survivor_state.hpp"
#include "fork_world.hpp"
#include "mega_map_tiles.hpp"
#include "loot.hpp"
#include "lua_inventory.hpp"
#include "lua_sandbox.hpp"
#include "ragdoll_bridge.hpp"
#include "runtime_performance.hpp"
#include "mod_profiler.hpp"
#include "runtime_memory_query.hpp"
#include "ui_sound.hpp"
#include "context_menu.hpp"
#include "viewpoint_vulkan.hpp"
#include "world_feed.hpp"
#include "world_lifecycle.hpp"
#include "zombie_updates.hpp"
#include "zombie_visuals.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <cstdint>
#include <cstdio>
#include <charconv>
#include <cstring>
#include <cctype>
#include <fstream>
#include <sstream>
#include <map>
#include <initializer_list>
#include <iterator>
#include <vector>
#include <limits>
#include <mutex>
#include <stdexcept>

namespace pzre {
namespace {
enum class ForkLayout { Imported, Legacy, De755, Ef4, Deb8, FiveAc, F95, EightE, D4, A56, B1, C7 };

ForkLayout forkLayout() noexcept
{
    static const ForkLayout layout = [] {
        try {
            std::wstring exe(32768, L'\0');
            const DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
            if (size != 0 && size < exe.size()) {
                exe.resize(size);
                std::ifstream stream(fs::path(exe).parent_path() / L"workshop-bridge" / L"runtime" / L"layout.txt");
                std::string id;
                std::getline(stream, id);
                if (id == "3813ee58b")
                    return ForkLayout::Legacy;
                if (id == "de755460d")
                    return ForkLayout::De755;
                if (id == "ef4deb575")
                    return ForkLayout::Ef4;
                if (id == "deb8f98f7")
                    return ForkLayout::Deb8;
                if (id == "5ac21e1a8")
                    return ForkLayout::FiveAc;
                if (id == "f95f254a1")
                    return ForkLayout::F95;
                if (id == "d4f04ee7b")
                    return ForkLayout::D4;
                if (id == "1b6561cfb")
                    return ForkLayout::B1;
                if (id == "c7d4c2dc2")
                    return ForkLayout::C7;
                if (id == "a56fb6516")
                    return ForkLayout::A56;
                if (id == "8e26fe268")
                    return ForkLayout::EightE;
            }
        }
        catch (const std::exception&) {}
        return ForkLayout::Imported;
    }();
    return layout;
}

std::atomic<bool> de755Playing{false};
}

bool nativeLayout() noexcept
{
    return forkLayout() == ForkLayout::Legacy;
}

bool de755WorldLayout() noexcept
{
    return forkLayout() == ForkLayout::De755;
}

bool ef4Layout() noexcept
{
    return forkLayout() == ForkLayout::Ef4;
}

bool deb8Layout() noexcept
{
    return forkLayout() == ForkLayout::Deb8;
}

bool fiveAcLayout() noexcept
{
    return forkLayout() == ForkLayout::FiveAc;
}

bool f95Layout() noexcept
{
    return forkLayout() == ForkLayout::F95;
}

bool eightELayout() noexcept
{
    const auto layout = forkLayout();
    return layout == ForkLayout::EightE || layout == ForkLayout::D4 || layout == ForkLayout::A56 || layout == ForkLayout::B1 || layout == ForkLayout::C7;
}

bool d4Layout() noexcept
{
    return forkLayout() == ForkLayout::D4;
}

bool b1Layout() noexcept
{
    return forkLayout() == ForkLayout::B1;
}

bool c7Layout() noexcept
{
    return forkLayout() == ForkLayout::C7;
}

bool a56Layout() noexcept
{
    return forkLayout() == ForkLayout::A56;
}

bool bridgeLayout() noexcept
{
    const auto layout = forkLayout();
    return layout == ForkLayout::Deb8 || layout == ForkLayout::FiveAc;
}

bool townWorldLayout() noexcept
{
    const auto layout = forkLayout();
    return layout == ForkLayout::De755 || layout == ForkLayout::Ef4;
}

bool townFrameLayout() noexcept
{
    return townWorldLayout() || bridgeLayout();
}

bool nativeWorldLifecycle() noexcept
{
    return townFrameLayout() || f95Layout() || eightELayout();
}

bool de755InPlay() noexcept
{
    return de755Playing.load(std::memory_order_acquire);
}

namespace {
// Committed regions readable() has queried inside the current ReadableScope (one bridge call).
struct ScopedRange {
    uintptr_t begin = 0;
    size_t length = 0;
    bool canWrite = false;
};
thread_local int readableScopes = 0;
thread_local std::array<ScopedRange, 256> scopedRanges{};
thread_local size_t nextScopedRange = 0;
thread_local size_t scopedRangeCount = 0;
}

ReadableScope::ReadableScope() noexcept
{
    if (readableScopes++ == 0) {
        nextScopedRange = 0;
        scopedRangeCount = 0;
    }
}

ReadableScope::~ReadableScope()
{
    if (--readableScopes == 0) {
        nextScopedRange = 0;
        scopedRangeCount = 0;
    }
}

bool readable(const void* memory, size_t size, bool writable) noexcept
{
    if (!memory)
        return false;
    const uintptr_t address = reinterpret_cast<uintptr_t>(memory);
    struct ImageRange {
        uintptr_t begin = 0;
        size_t length = 0;
        bool canWrite = false;

        bool contains(uintptr_t start, size_t bytes) const noexcept
        {
            return length && start >= begin && start - begin < length && bytes <= length - (start - begin);
        }
    };
    // The main executable remains mapped for the process lifetime. Only cache its
    // non-executable image data. Odin heap, thread stacks and hookable code are queried live.
    static const HMODULE executable = GetModuleHandleW(nullptr);
    thread_local std::array<ImageRange, 16> imageRanges;
    thread_local size_t nextImageRange = 0;
    for (const auto& range : imageRanges) {
        if (range.contains(address, size))
            return !writable || range.canWrite;
    }
    // Within one bridge call the game thread is parked in the bridge, so a region it just confirmed is reused
    // instead of paying VirtualQuery (tens of microseconds on the fork's heap) for every field read.
    if (readableScopes > 0 && scopedRangeCount > 0) {
        // Newest first: a getter usually re-reads the region it just used.
        for (size_t step = 0; step < scopedRangeCount; ++step) {
            const auto& range = scopedRanges[(nextScopedRange + scopedRanges.size() - 1 - step) % scopedRanges.size()];
            if (address >= range.begin && address - range.begin < range.length &&
                size <= range.length - (address - range.begin))
                return !writable || range.canWrite;
        }
    }

    MEMORY_BASIC_INFORMATION info{};
    MemoryQueryTimingScope memoryQuery;
    LARGE_INTEGER start{};
    if (modApiCounts) QueryPerformanceCounter(&start);
    const bool queried = VirtualQuery(memory, &info, sizeof info) != 0;
    if (modApiCounts) {
        LARGE_INTEGER end{};
        QueryPerformanceCounter(&end);
        ++modApiCounts->queries;
        modApiCounts->queryTicks += end.QuadPart - start.QuadPart;
    }
    memoryQuery.complete(info, queried);
    if (!queried || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0)
        return false;

    const auto begin = reinterpret_cast<uintptr_t>(info.BaseAddress);
    const uintptr_t offset = address - begin;
    const DWORD access = info.Protect & 0xff;
    const bool canWrite = access == PAGE_READWRITE || access == PAGE_WRITECOPY;
    if (info.Type == MEM_IMAGE && info.AllocationBase == executable && (canWrite || access == PAGE_READONLY)) {
        imageRanges[nextImageRange] = {begin, info.RegionSize, canWrite};
        nextImageRange = (nextImageRange + 1) % imageRanges.size();
    } else if (readableScopes > 0) {
        scopedRanges[nextScopedRange] = {begin, info.RegionSize, canWrite};
        nextScopedRange = (nextScopedRange + 1) % scopedRanges.size();
        if (scopedRangeCount < scopedRanges.size())
            ++scopedRangeCount;
    }
    return offset <= info.RegionSize && size <= info.RegionSize - offset && (!writable || canWrite);
}

namespace {
std::string loadField(const char* text)
{
    std::string value = text ? text : "";
    for (char& ch : value)
        if (ch == '\t' || ch == '\r' || ch == '\n')
            ch = ' ';
    return value;
}

thread_local unsigned loadBatchDepth = 0;
thread_local bool batchHasRows = false;
void writeLoad(const char* kind, const char* name, bool ok, const char* detail, bool start, bool finish = false)
{
    static std::mutex gate;
    static std::string pending;
    static bool reset = false;
    static const auto path = [] {
        std::wstring exe(32768, L'\0');
        const DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (size == 0 || size >= exe.size())
            return fs::path{};
        exe.resize(size);
        const auto directory = fs::path(exe).parent_path() / L"workshop-bridge" / L"runtime";
        std::error_code error;
        fs::create_directories(directory, error);
        return directory / L"loaded.tsv";
    }();
    if (path.empty())
        return;

    std::lock_guard<std::mutex> lock(gate);
    if (start) {
        pending.clear();
        reset = true;
    }
    if (kind)
        pending += loadField(kind) + '\t' + loadField(name) + '\t' + (ok ? "ok" : "fail") + '\t' + loadField(detail) + "\r\n";
    if (loadBatchDepth && kind)
        batchHasRows = true;
    if (pending.empty() || (loadBatchDepth && ok && !start && !finish && pending.size() < 65536))
        return;

    // Preserve rows while a reader has the report open without write sharing.
    for (unsigned attempt = 0; ; ++attempt) {
        const HANDLE file = CreateFileW(path.c_str(), reset ? GENERIC_WRITE : FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, reset ? CREATE_ALWAYS : OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            if (finish && attempt < 25 && (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION)) {
                Sleep(10);
                continue;
            }
            return;
        }
        reset = false;
        DWORD written = 0;
        const auto bytes = static_cast<DWORD>(std::min<size_t>(pending.size(), MAXDWORD));
        WriteFile(file, pending.data(), bytes, &written, nullptr);
        CloseHandle(file);
        pending.erase(0, written);
        return;
    }
}
}

LuaLoadBatch::LuaLoadBatch() noexcept { ++loadBatchDepth; }
LuaLoadBatch::~LuaLoadBatch() noexcept
{
    if (--loadBatchDepth == 0) {
        std::fflush(stderr);
        if (batchHasRows) {
            batchHasRows = false;
            try { writeLoad(nullptr, nullptr, true, nullptr, false, true); }
            catch (...) {}
        }
    }
}

void beginLoadReport() noexcept
{
    devDebugInit();
    try {
        char pid[32];
        std::snprintf(pid, sizeof pid, "%lu", GetCurrentProcessId());
        writeLoad("session", pid, true, "started", true);
    }
    catch (const std::exception&) {}
}

void noteLoad(const char* kind, const char* name, bool ok, const char* detail) noexcept
{
    if (devDebugEnabled()) {
        const char* cat = !ok ? "FAIL" : (kind && *kind ? kind : "LOAD");
        devDebugLog(cat, name, detail);
    }
    try { writeLoad(kind, name, ok, detail, false); }
    catch (const std::exception&) {}
}

void finishLoadReport() noexcept
{
    try { writeLoad("done", "ready", true, "ok", false, true); }
    catch (const std::exception&) {}
}

namespace {
bool nativeLootStartup() noexcept
{
    return nativeWorldLifecycle();
}

// Native offsets verified for PZ: RE 3813ee58b. The installer admits that image by SHA-256.
constexpr uintptr_t itemLoader = 0x3f3bf0;
constexpr uintptr_t nativeReadFile = 0x14ca90;
constexpr uintptr_t nativeOpenZdf = 0x55c2c0;
constexpr uintptr_t nativeLoadItemAtlas = 0x62de20;
constexpr uintptr_t itemTable = 0xbb6218;
constexpr uintptr_t nativeFindItem = 0x404190;
struct ItemRegistryLayout {
    uintptr_t readFile;
    uintptr_t table;
    uintptr_t find;
};

constexpr ItemRegistryLayout legacyItems{nativeReadFile, itemTable, nativeFindItem};
constexpr ItemRegistryLayout de755Items{0xefa20, 0x2bb6dc0, 0x1ba110};
constexpr ItemRegistryLayout ef4Items{0x707e70, 0x290b7b8, 0x5a0d00};
constexpr ItemRegistryLayout deb8Items{0x5b5f70, 0x29250d8, 0x1e1970};
constexpr ItemRegistryLayout fiveAcItems{0x20c150, 0xc12ff0, 0x5b1210};
constexpr ItemRegistryLayout f95Items{0x44ba90, 0xe785d8, 0x35ed60};
constexpr ItemRegistryLayout eightEItems{0x19e90, 0x2c2cb20, 0x659a00};
constexpr ItemRegistryLayout d4Items{0x6f4230, 0x294b3e0, 0x2f2d40};
constexpr ItemRegistryLayout a56Items{0x4683e0, 0xf15080, 0x48b920};
constexpr ItemRegistryLayout b1Items{0x763880, 0x2bf5470, 0x2a64f0};
constexpr ItemRegistryLayout c7Items{0x176be0, 0x2c70f50, 0x19ce60};

const ItemRegistryLayout& itemRegistryLayout() noexcept
{
    if (fiveAcLayout())
        return fiveAcItems;
    if (f95Layout())
        return f95Items;
    if (eightELayout())
        return pzre::c7Layout() ? c7Items : pzre::b1Layout() ? b1Items : pzre::a56Layout() ? a56Items : pzre::d4Layout() ? d4Items : eightEItems;
    if (ef4Layout())
        return ef4Items;
    if (deb8Layout())
        return deb8Items;
    return de755WorldLayout() ? de755Items : legacyItems;
}

constexpr size_t itemDisplayName = 0x10;
constexpr size_t itemKindOffset = 0x30;
constexpr size_t itemWeight = 0x34;

enum class ItemNumberStorage { Byte, Word, RunSpeedDelta, Float };

struct ItemNumberLayout {
    size_t offset;
    ItemNumberStorage storage;
};

// The pinned item parser stores capacity and reduction on the bag definition.
// Its other numeric fields are shared by the movement and durability routines.
constexpr ItemNumberLayout fiveAcItemNumbers[] = {
    {0x42, ItemNumberStorage::Word}, {0x44, ItemNumberStorage::Byte},
    {0x4c, ItemNumberStorage::RunSpeedDelta}, {0x6c, ItemNumberStorage::Byte},
    {0xa8, ItemNumberStorage::Word}, {0x20c, ItemNumberStorage::Float}, {0x210, ItemNumberStorage::Float},
    // Item_Def.combat_speed (pz_item.odin): CombatSpeedModifier less 1, beside run_speed.
    {0x50, ItemNumberStorage::RunSpeedDelta},
};

bool lightNumber(ItemNumberField field) noexcept
{
    return field == ItemNumberField::LightStrength || field == ItemNumberField::LightDistance;
}

const unsigned char* itemNumberAddress(const unsigned char* image, const unsigned char* record,
    ItemNumberField field) noexcept
{
    if (lightNumber(field)) {
        if (!fiveAcLayout())
            return nullptr;
        // The light fields live in the registered item extension, shared by all instances.
        constexpr size_t extensionStride = 0x238;
        struct Extensions { const unsigned char* data; int64_t count; } extensions{};
        uint16_t index{};
        std::memcpy(&index, record + 0x92, sizeof index);
        if (!image || !index || !readable(image + 0xc13018, sizeof extensions))
            return nullptr;
        std::memcpy(&extensions, image + 0xc13018, sizeof extensions);
        if (!extensions.data || index > extensions.count || extensions.count > UINT16_MAX)
            return nullptr;
        record = extensions.data + static_cast<size_t>(index - 1) * extensionStride;
        if (!readable(record, extensionStride, true) || !record[0x21c])
            return nullptr;
    }
    return record + fiveAcItemNumbers[static_cast<size_t>(field)].offset;
}

std::optional<double> readItemNumber(const unsigned char* image, const unsigned char* record, ItemNumberField field) noexcept
{
    const auto layout = fiveAcItemNumbers[static_cast<size_t>(field)];
    const auto* source = itemNumberAddress(image, record, field);
    if (!source)
        return std::nullopt;
    if (layout.storage == ItemNumberStorage::Byte)
        return *source;
    if (layout.storage == ItemNumberStorage::Word) {
        uint16_t value{};
        std::memcpy(&value, source, sizeof value);
        return value;
    }
    float delta{};
    std::memcpy(&delta, source, sizeof delta);
    return layout.storage == ItemNumberStorage::RunSpeedDelta ? delta + 1.f : delta;
}

void writeItemNumber(const unsigned char* image, const unsigned char* record, ItemNumberField field, double value) noexcept
{
    const auto layout = fiveAcItemNumbers[static_cast<size_t>(field)];
    auto* destination = const_cast<unsigned char*>(itemNumberAddress(image, record, field));
    if (!destination)
        return;
    if (layout.storage == ItemNumberStorage::Byte) {
        *destination = static_cast<uint8_t>(value);
    } else if (layout.storage == ItemNumberStorage::Word) {
        const auto converted = static_cast<uint16_t>(value);
        std::memcpy(destination, &converted, sizeof converted);
    } else {
        const auto delta = static_cast<float>(layout.storage == ItemNumberStorage::RunSpeedDelta ? value - 1.0 : value);
        std::memcpy(destination, &delta, sizeof delta);
    }
}
constexpr uintptr_t harnessFrame = 0x463c50;
constexpr uintptr_t playMode = 0xba6770;
constexpr uintptr_t playerReady = 0xecf8e8;
constexpr uintptr_t playerXY = 0xb6db74;
constexpr uintptr_t playerZ = 0xb6db94;
constexpr uintptr_t playerDead = 0xb6e688;
constexpr uintptr_t playerActorAnimationState = 0xb76998;
constexpr uintptr_t playerActionCount = 0xb6daec;
constexpr uintptr_t worldClock = 0xb69f78;
constexpr uintptr_t worldAgeHours = 0x687d30;
constexpr uintptr_t nativeNetworkRole = 0xbc3ef8;
constexpr float unitsPerTile = 16;

struct OdinString {
    const char* data;
    int64_t size;
};

struct OdinArray {
    unsigned char* data;
    int64_t size;
};

fs::path gameFolder()
{
    std::wstring exe(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (size == 0 || size >= exe.size())
        throw std::runtime_error("Cannot locate the PZ: RE launch folder");
    exe.resize(size);
    return fs::path(exe).parent_path();
}

LuaPhase luaPhase(std::string_view module, const fs::path& file)
{
    if (module.compare(0, 12, "@registries/") == 0)
        return LuaPhase::Registry;
    for (auto directory = file.parent_path(); directory.has_parent_path() && directory.parent_path() != directory;
            directory = directory.parent_path()) {
        if (directory.parent_path().filename() != L"lua")
            continue;
        if (directory.filename() == L"shared")
            return LuaPhase::Shared;
        if (directory.filename() == L"client")
            return LuaPhase::Client;
        if (directory.filename() == L"server")
            return LuaPhase::Server;
        break;
    }
    return LuaPhase::All;
}

Config readConfig(const fs::path& path)
{
    std::ifstream stream(path);
    Config config;
    config.profilePath = path;
    std::vector<std::string> selected;
    if (!stream) {
        if (path.filename() != L"profile.tsv")
            throw std::runtime_error("Cannot read the launcher mod selection");
        return config;
    }
    std::string line;
    if (!std::getline(stream, line) || line != "pzre-workshop-runtime\t1")
        throw std::runtime_error("Unsupported runtime profile");
    while (std::getline(stream, line)) {
        if (line.empty())
            continue;
        const auto first = line.find('\t');
        if (first == std::string::npos)
            throw std::runtime_error("Malformed runtime profile row");
        const std::string kind = line.substr(0, first);
        const std::string value = line.substr(first + 1);
        if (kind == "jdk")
            config.javaHome = fs::u8path(value);
        else if (kind == "java-math") {
            if (value.size() != 73 || (value.compare(0, 5, "math-") != 0 && value.compare(0, 5, "joml-") != 0) ||
                value.compare(69, 4, ".jar") != 0 || value.find_first_not_of("0123456789ABCDEF", 5) != 69)
                throw std::runtime_error("Invalid runtime Java math archive");
            config.javaMath = value;
        }
        else if (kind == "stock-lua")
            config.stockLuaRoot = fs::u8path(value);
        else if (kind == "language") {
            if (value != "EN" && value != "RU" && value != "PL" && value != "CN" && value != "DE" && value != "ES")
                throw std::runtime_error("Invalid translation language");
            config.language = value;
        }
        else if (kind == "translations")
            config.translations = fs::u8path(value);
        else if (kind == "user-lua")
            config.userLuaRoot = fs::u8path(value);
        else if (kind == "zb-api")
            config.zombieBuddyApi = fs::u8path(value);
        else if (kind == "java")
            config.jars.push_back(fs::u8path(value));
        else if (kind == "active")
            config.activeMods.push_back(value);
        else if (kind == "mod-root" || kind == "mod-storage-alias" || kind == "mod-version") {
            const auto tab = value.find('\t');
            if (tab == 0 || tab == std::string::npos || tab + 1 == value.size() ||
                value.find('\t', tab + 1) != std::string::npos)
                throw std::runtime_error("Malformed mod storage profile row");
            if (kind == "mod-root")
                config.modRoots.emplace(fs::u8path(value.substr(tab + 1)).lexically_normal(), value.substr(0, tab));
            else if (kind == "mod-version") {
                const auto branch = value.substr(tab + 1);
                if (branch.find_first_not_of("0123456789.") != std::string::npos ||
                    branch.front() == '.' || branch.back() == '.' || branch.find("..") != std::string::npos)
                    throw std::runtime_error("Invalid mod version directory");
                config.modVersions.emplace(value.substr(0, tab), branch);
            }
            else
                config.modStorageAliases.emplace(value.substr(0, tab), value.substr(tab + 1));
        }
        else if (kind == "media-root")
            config.mediaRoots.push_back(fs::u8path(value));
        else if (kind == "sandbox-option") {
            const auto tab = value.find('\t');
            if (tab != std::string::npos && tab > 0)
                config.sandboxOverrides[value.substr(0, tab)] = value.substr(tab + 1);
        }
        else if (kind == "bump-hit") {
            const auto tab = value.find('\t');
            int percent = 0;
            if (tab == std::string::npos || tab == 0 || tab > 3 || value.size() <= tab + 1 ||
                value.size() > 516 || config.bumpEvents.size() >= 4096 ||
                std::from_chars(value.data(), value.data() + tab, percent).ptr != value.data() + tab ||
                percent < 1 || percent > 100)
                throw std::runtime_error("Malformed bump event");
            config.bumpEvents.emplace(value.substr(tab + 1), percent);
        }
        else if (kind == "outfit-template") {
            if (value.size() <= 2 || value.size() > 514 || value[1] != '\t' || value[0] < '1' || value[0] > '3' ||
                config.outfitTemplates.size() >= 8192)
                throw std::runtime_error("Malformed outfit template");
            config.outfitTemplates.emplace(value.substr(2), value[0] - '0');
        }
        else if (kind == "mod")
            selected.push_back(value);
        else if (kind == "item-module") {
            const auto tab = value.find('\t');
            if (tab == std::string::npos || tab == 0 || tab == value.size() - 1)
                throw std::runtime_error("Malformed item module profile row");
            const auto next = value.find('\t', tab + 1);
            if (next == tab + 1 || next == value.size() - 1)
                throw std::runtime_error("Malformed item identity profile row");
            const auto name = value.substr(0, tab);
            config.itemModules.emplace(name, ItemIdentity{
                value.substr(tab + 1, next == std::string::npos ? next : next - tab - 1),
                next == std::string::npos ? name : value.substr(next + 1)});
        }
        else if (kind == "item-tags") {
            const auto firstTag = value.find('\t');
            if (firstTag == 0 || firstTag == std::string::npos || firstTag + 1 == value.size())
                throw std::runtime_error("Malformed item tags profile row");
            auto& tags = config.itemTags[value.substr(0, firstTag)];
            size_t start = firstTag + 1;
            while (start < value.size()) {
                const auto next = value.find('\t', start);
                tags.push_back(value.substr(start, next == std::string::npos ? next : next - start));
                if (next == std::string::npos)
                    break;
                start = next + 1;
            }
        }
        else if (kind == "model-script") {
            const auto tab = value.find('\t');
            if (tab == 0 || tab == std::string::npos || value.find('\t', tab+1) != std::string::npos)
                throw std::runtime_error("Malformed model script row");
            config.modelScripts.insert_or_assign(value.substr(0, tab), value.substr(tab + 1));
        }
        else if (kind == "item-text") {
            const auto tab = value.find('\t');
            const auto next = tab == std::string::npos ? tab : value.find('\t', tab + 1);
            if (tab == 0 || next == std::string::npos || value.find('\t', next + 1) != std::string::npos)
                throw std::runtime_error("Malformed item text profile row");
            const auto field = std::string_view(value).substr(tab + 1, next - tab - 1);
            const auto property = field == "doubleclickrecipe" ? std::optional(ItemTextField::DoubleClickRecipe) :
                field == "tooltip" ? std::optional(ItemTextField::Tooltip) :
                field == "canbandage" ? std::optional(ItemTextField::CanBandage) :
                field == "canbeactivated" ? std::optional(ItemTextField::CanBeActivated) :
                field == "ammotype" ? std::optional(ItemTextField::AmmoType) :
                field == "maxammo" ? std::optional(ItemTextField::MaxAmmo) :
                field == "ammobox" ? std::optional(ItemTextField::AmmoBox) :
                field == "magazinetype" ? std::optional(ItemTextField::MagazineType) :
                field == "ranged" ? std::optional(ItemTextField::Ranged) :
                field == "parttype" ? std::optional(ItemTextField::PartType) :
                field == "mounton" ? std::optional(ItemTextField::MountOn) : std::nullopt;
            if (property)
                config.itemTexts[value.substr(0, tab)].insert_or_assign(*property, value.substr(next + 1));
            else if (!field.empty() && field.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789") == field.npos)
                config.itemProperties[value.substr(0, tab)].insert_or_assign(std::string(field), value.substr(next + 1));
        }
        else if (kind == "item-unbaked") {
            if (value.empty() || value.find('\t') != std::string::npos)
                throw std::runtime_error("Malformed unbaked item profile row");
            config.unbakedItems.insert(std::move(value));
        }
        else if (kind == "asset") {
            const auto tab = value.find('\t');
            if (tab == std::string::npos || tab == 0 || tab == value.size() - 1)
                throw std::runtime_error("Malformed baked asset profile row");
            auto redirect = value.substr(tab + 1);
            if (redirect.rfind("workshop-bridge/runtime/baked/", 0) != 0 ||
                redirect.find_first_of("\\:\t") != std::string::npos || redirect.find("..") != std::string::npos)
                throw std::runtime_error("Invalid baked asset path");
            config.bakedAssets.insert_or_assign(value.substr(0, tab), std::move(redirect));
        }
        else if (kind == "stock")
            config.stockVersion = value;
        else if (kind == "stock-jar" && !value.empty() && value.find('\t') == std::string::npos) {
            // LegacyBoot reads reference JAR metadata without putting the stock JAR on the game classpath.
        }
        else if (kind == "ui" && (value == "fork" || value == "mod" || value == "classic")) {
            config.replaceNativeUi = value == "mod" || value == "classic";
            config.classicVanillaUi = value == "classic";
        }
        else if (kind == "java-skip") {
            const auto tab = value.find('\t');
            if (tab == std::string::npos || tab == 0 || tab == value.size() - 1 ||
                value.find('\t', tab + 1) != std::string::npos)
                throw std::runtime_error("Malformed skipped Java profile row");
            config.javaSkips.emplace_back(value.substr(0, tab), value.substr(tab + 1));
        }
        else if (kind == "fjl" || kind == "zb") {
            config.legacyJava = true;
            config.viewpoint |= kind == "zb" && value.rfind("Viewpoint\t", 0) == 0;
        }
        else if (kind == "lua" || kind == "character-preview") {
            const auto tab = value.find('\t');
            if (tab == std::string::npos || tab == 0 || tab == value.size() - 1)
                throw std::runtime_error("Malformed Lua profile row");
            auto& scripts = kind == "lua" ? config.lua : config.characterPreview;
            const auto module = value.substr(0, tab);
            const auto file = fs::u8path(value.substr(tab + 1));
            scripts.push_back({module, file, luaPhase(module, file)});
        }
        else
            throw std::runtime_error("Unknown runtime profile row");
    }
    if (config.activeMods.empty())
        config.activeMods = std::move(selected);
    return config;
}

namespace {
fs::path runtimeProfilePath()
{
    const auto folder = gameFolder() / L"workshop-bridge" / L"runtime";
    wchar_t name[44]{};
    const DWORD length = GetEnvironmentVariableW(L"PZRE_WORKSHOP_PROFILE", name, static_cast<DWORD>(std::size(name)));
    if (length == 0)
        return folder / L"profile.tsv";
    if (length != 43)
        throw std::runtime_error("Invalid launcher profile name");
    const std::wstring_view file(name, length);
    if (file.substr(0, 7) != L"launch-" || file.substr(39) != L".tsv" ||
        file.substr(7, 32).find_first_not_of(L"0123456789abcdef") != std::wstring_view::npos)
        throw std::runtime_error("Invalid launcher profile name");
    return folder / name;
}
}

const Config& runtimeConfig()
{
    static const Config config = readConfig(runtimeProfilePath());
    return config;
}

// The cell box of the map the game loads: "box CX0 CY0 CX1 CY1" in the served data/town/cells.txt.
struct MapBox {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool known = false;
};

const MapBox& bakedMapBox()
{
    static const MapBox box = [] {
        MapBox found;
        try {
            const auto& assets = runtimeConfig().bakedAssets;
            const auto baked = assets.find("data/town/cells.txt");
            const fs::path cells = baked != assets.end() ? gameFolder() / fs::u8path(baked->second)
                : gameFolder() / L"data" / L"town" / L"cells.txt";
            std::ifstream input(cells);
            std::string line;
            while (std::getline(input, line)) {
                if (line.rfind("box ", 0) != 0)
                    continue;
                std::istringstream parse(line.substr(4));
                if (parse >> found.x0 >> found.y0 >> found.x1 >> found.y1)
                    found.known = found.x1 >= found.x0 && found.y1 >= found.y0;
                break;
            }
        }
        catch (...) {}
        return found;
    }();
    return box;
}

// The 16-bit tile origin in mega_map_tiles.cpp exists for maps whose tile coordinates pass 65,535
// (cell 256). On any smaller map it has to stay off: it moves the origin once the player passes tile
// 24,000 and repacks every sprite record each 8 tiles walked. In 0.36.6.8 that tore the world apart
// on a 144 x 154 cell map, which fits 16 bits without it.
bool megaMapOriginNeeded()
{
    const auto& box = bakedMapBox();
    return box.known && (box.x1 >= 256 || box.y1 >= 256);
}

// The fork's fog of war is a fixed grid of 624 x 504 units of 32 tiles: the stock 78 x 63 cells and no
// more. Past it nothing could be marked, and the world map drew everything there as already explored.
// The grid has one writer (worldmap_mark, which turns tiles into units) and one reader (the world map
// quad shader, which multiplies tiles by 1/32), so on a larger map both use a coarser unit and the same
// grid spans it: 64 tiles up to 156 x 126 cells, 128 tiles up to 312 x 252 cells. Larger maps keep the
// stock unit, because the instructions patched in worldmap_mark take 8-bit operands.
int fogUnitShift()
{
    static const int shift = [] {
        const auto& box = bakedMapBox();
        if (!b1Layout() || !box.known)
            return 5;
        const int64_t width = (static_cast<int64_t>(box.x1) + 1) * 256;
        const int64_t height = (static_cast<int64_t>(box.y1) + 1) * 256;
        for (int candidate = 5; candidate <= 7; ++candidate)
            if (width <= (int64_t{624} << candidate) && height <= (int64_t{504} << candidate))
                return candidate;
        return 5;
    }();
    return shift;
}

void installFogUnit(const unsigned char* image) noexcept
{
    const int shift = fogUnitShift();
    if (!image || shift == 5)
        return;
    // worldmap_mark on 1b6561cfb (0x881c0): x0, y0, y1 and x1 each become a unit by adding 31 for
    // negatives, shifting right by 5 and, for the far edges, testing the low 5 bits.
    struct Site {
        uintptr_t rva;
        uint8_t length;
        uint8_t bytes[4];
        bool mask;
    };
    static constexpr Site sites[] = {
        {0x8820A, 4, {0x41, 0x8d, 0x56, 0x1f}, true},
        {0x88215, 3, {0xc1, 0xfa, 0x05}, false},
        {0x8821F, 4, {0x44, 0x8d, 0x43, 0x1f}, true},
        {0x88229, 4, {0x41, 0xc1, 0xf8, 0x05}, false},
        {0x88234, 3, {0x8d, 0x47, 0x1f}, true},
        {0x8823C, 3, {0xc1, 0xf8, 0x05}, false},
        {0x88243, 3, {0x83, 0xe1, 0x1f}, true},
        {0x88279, 3, {0x83, 0xe0, 0x1f}, true},
        {0x8827C, 3, {0x8d, 0x4e, 0x1f}, true},
        {0x88289, 3, {0xc1, 0xf9, 0x05}, false},
    };
    for (const auto& site : sites) {
        if (std::memcmp(image + site.rva, site.bytes, site.length) != 0) {
            log("World map fog unit left at 32 tiles; unexpected instruction bytes");
            return;
        }
    }
    // worldmap_draw (0x8be40) clips the view against the grid's world size at 0x89e0d0 and draws the
    // fog quad over the rectangle whose far corner is at 0x89e128; both are 19968 x 16128 tiles in stock.
    static constexpr uintptr_t extents[] = {0x89e0d0, 0x89e128};
    const float stockExtent[2] = {19968.0f, 16128.0f};
    for (const uintptr_t rva : extents) {
        if (std::memcmp(image + rva, stockExtent, sizeof stockExtent) != 0) {
            log("World map fog unit left at 32 tiles; unexpected world extent");
            return;
        }
    }
    const float extent[2] = {static_cast<float>(624 << shift), static_cast<float>(504 << shift)};
    for (const uintptr_t rva : extents) {
        auto* target = const_cast<unsigned char*>(image) + rva;
        DWORD protection = 0;
        if (!VirtualProtect(target, sizeof extent, PAGE_READWRITE, &protection)) {
            log("World map fog unit left at 32 tiles; the world extent is not writable");
            return;
        }
        std::memcpy(target, extent, sizeof extent);
        VirtualProtect(target, sizeof extent, protection, &protection);
    }
    for (const auto& site : sites) {
        auto* operand = const_cast<unsigned char*>(image) + site.rva + site.length - 1;
        DWORD protection = 0;
        if (!VirtualProtect(operand, 1, PAGE_EXECUTE_READWRITE, &protection))
            continue;
        *operand = static_cast<unsigned char>(site.mask ? (1 << shift) - 1 : shift);
        FlushInstructionCache(GetCurrentProcess(), operand, 1);
        VirtualProtect(operand, 1, protection, &protection);
    }
    log(shift == 6 ? "World map fog unit set to 64 tiles for this map" : "World map fog unit set to 128 tiles for this map");
}

// The world map quad shader holds the fog unit as one float constant, 1/32. Returns the shader with
// that constant replaced, or nothing when the shader does not hold exactly one such constant.
std::optional<std::vector<unsigned char>> rewriteFogShader(const std::vector<unsigned char>& original, int shift)
{
    if (original.size() < 20 || (original.size() & 3) != 0)
        return std::nullopt;
    const auto word = [&](size_t index) {
        uint32_t value = 0;
        std::memcpy(&value, original.data() + index * 4, 4);
        return value;
    };
    if (word(0) != 0x07230203u)
        return std::nullopt;
    const float stock = 1.0f / 32.0f;
    uint32_t stockBits = 0;
    std::memcpy(&stockBits, &stock, 4);
    std::vector<uint32_t> floatTypes;
    size_t constantAt = 0;
    int matches = 0;
    const size_t words = original.size() / 4;
    for (size_t at = 5; at < words;) {
        const uint32_t count = word(at) >> 16, op = word(at) & 0xffffu;
        if (count == 0 || at + count > words)
            return std::nullopt;
        if (op == 22 && count == 3 && word(at + 2) == 32)
            floatTypes.push_back(word(at + 1));
        if (op == 43 && count == 4 && word(at + 3) == stockBits &&
            std::find(floatTypes.begin(), floatTypes.end(), word(at + 1)) != floatTypes.end()) {
            constantAt = at + 3;
            ++matches;
        }
        at += count;
    }
    if (matches != 1)
        return std::nullopt;
    std::vector<unsigned char> output = original;
    const float unit = 1.0f / static_cast<float>(1 << shift);
    std::memcpy(output.data() + constantAt * 4, &unit, 4);
    return output;
}

struct ModOverlays {
    std::optional<std::string> loot;
    std::optional<std::string> wardrobe;
};

void publishCraftOverlays();

CraftRecipeMemory craftRecipeMemory(const unsigned char* image, const void* context)
{
    // Save the loader's persistent allocator, since its Context can live on
    // the startup stack. Edits use the current simulation call's Context.
    std::array<const void*, 2> allocator{};
    if (!image || !readable(context, sizeof allocator))
        return {};
    std::memcpy(allocator.data(), context, sizeof allocator);
    if (!allocator[0])
        return {};
    const auto* location = image + 0x8461e0; // craft_amounts allocation site
    const auto release = [image, allocator, location](void* current, void* block) {
        using Free = uint8_t (*)(void*, const void*, const void*, void*);
        reinterpret_cast<Free>(image + 0x5c9680)(block, allocator.data(), location, current);
    };
    const auto allocate = [image, allocator, location, release](void* current, size_t bytes, size_t alignment) -> void* {
        using Allocate = uint8_t (*)(size_t, size_t, const void*, const void*, OdinArray*, void*);
        OdinArray result{};
        if (reinterpret_cast<Allocate>(image + 0x5c9530)(bytes, alignment, allocator.data(), location, &result, current))
            return nullptr;
        if (result.size >= static_cast<int64_t>(bytes))
            return result.data;
        if (result.data)
            release(current, result.data);
        return nullptr;
    };
    return {allocate, release};
}

ModOverlays runMods(const unsigned char* image, bool withLoot, void* context)
{
    struct Report {
        fs::path snapshot;
        Report() { beginLoadReport(); }
        ~Report() {
            if (!snapshot.empty()) {
                std::error_code error;
                fs::remove(snapshot, error);
            }
            finishLoadReport();
        }
    } report;
    const fs::path root = gameFolder();
    const fs::path runtime = root / L"workshop-bridge" / L"runtime";
    const Config* configured = nullptr;
    try {
        configured = &runtimeConfig();
    }
    catch (const std::exception& error) {
        noteLoad("runtime", "Mod selection", false, error.what());
        throw;
    }
    const auto& config = *configured;
    ModStartup startupProfile(config);
    const LuaLoadBatch startupRows;
    if (config.profilePath.filename() != L"profile.tsv")
        report.snapshot = config.profilePath;
    for (const auto& id : config.activeMods)
        noteLoad("mod", id.c_str(), true, "selected");
    for (const auto& [id, reason] : config.javaSkips)
        noteLoad("java-skip", id.c_str(), true, reason.c_str());
    if (config.viewpoint)
        prepareWorldFeed();
    std::shared_ptr<const SandboxView> sandbox;
    if (ef4Layout() || bridgeLayout() || f95Layout() || eightELayout()) {
        // The later forks append creative mode settings after the existing fields.
        constexpr uintptr_t deb8SandboxRva = 0x2c51900;
        constexpr uintptr_t fiveAcSandboxRva = 0xf3f818;
        constexpr uintptr_t f95SandboxRva = 0x11a5000;
        constexpr FamilyRva sandboxAddress{0x2f59548, 0x2c77e08, 0x1241eb8, 0x2f22318, 0x2fab8a8};
        const auto sandboxRva = eightELayout() ? sandboxAddress.current() : f95Layout() ? f95SandboxRva :
            fiveAcLayout() ? fiveAcSandboxRva : deb8Layout() ? deb8SandboxRva : ef4SandboxRva;
        const auto* record = image ? image + sandboxRva : nullptr;
        sandbox = std::make_shared<SandboxView>(readSandboxView(
            record && readable(record, ef4SandboxBytes) ? record : nullptr, config.mediaRoots, config.sandboxOverrides));
    }
    if (config.lua.empty() && config.jars.empty() && !config.legacyJava &&
        (!townWorldLayout() || config.stockLuaRoot.empty()) && (!sandbox || sandbox->defaults.empty()))
        return {};
    startupProfile.stage("Item, recipe and loot catalogs");
    const auto items = std::make_shared<ItemEdits>(image, config.itemModules, context);
    if (ef4Layout() || fiveAcLayout() || eightELayout()) {
        const auto craftAsset = [&root](std::string_view name) {
            if (const auto claimed = claimedForkFile(fs::u8path(name).wstring()))
                return fs::path(*claimed);
            auto staged = configuredAssetPath(name);
            std::error_code error;
            return !staged.empty() && fs::is_regular_file(staged, error) ? staged : root / fs::u8path(name);
        };
        const bool fiveAc = fiveAcLayout();
        const auto recipes = craftAsset("data/crafting/recipes.txt");
        const auto entities = craftAsset("data/crafting/entities.txt");
        const auto resolve = [items](std::string_view name) { return items->name(name); };
        // Newer layouts share the baked recipe format, but not the old native
        // row layout. Only use the startup asset editor on those builds.
        if (eightELayout()) {
            initializeCraftRecipes(nullptr, recipes, entities, resolve);
        } else {
            initializeCraftRecipes(image ? image + (fiveAc ? fiveAcCraftRecipesRva : ef4CraftRecipesRva) : nullptr,
                recipes, entities, resolve, fiveAc ? CraftRecipeMemory{} : craftRecipeMemory(image, context),
                {image ? image + itemRegistryLayout().table : nullptr, image ? image + (fiveAc ? 0xbffd08 : 0x28f9038) : nullptr});
        }
    }
    if (items->available())
        log("Startup binding attached to native item registry");
    else
        log("Native item registry is unavailable");
    static constexpr auto itemPath = "data/items/items.txt";
    auto baked = config.bakedAssets.find(itemPath);
    items->readCatalog(root / fs::u8path(baked == config.bakedAssets.end() ? itemPath : baked->second),
        config.itemTags, config.unbakedItems, config.itemTexts, config.itemProperties);
    std::shared_ptr<LootEdits> loot;
    if (withLoot && !config.lua.empty()) {
        try {
            loot = std::make_shared<LootEdits>(root / L"data" / L"items" / L"loot.txt");
        }
        catch (const std::exception& error) {
            log("Stock loot API unavailable", error.what());
        }
    }
    startupProfile.stage("Lua and Java startup");
    bool luaStarted = false;
    const auto startLua = [&] {
        if (luaStarted)
            return;
        luaStarted = true;
        try {
            const auto configured = config.bakedAssets.find("data/zombie/wardrobe.zmsh.cbor");
            const auto wardrobe = configured == config.bakedAssets.end() ? root / L"data" / L"zombie" / L"wardrobe.zmsh.cbor" :
                root / fs::u8path(configured->second);
            runLua(config, items, loot, wardrobe, sandbox);
        }
        catch (const std::exception& error) {
            items->discard();
            log("Lua host error", error.what());
            noteLoad("runtime", "Lua host", false, error.what());
        }
    };
    if (!config.legacyJava)
        startLua();
    ModOverlays overlays;
    try {
        overlays.wardrobe = runJava(runtime, config, *items, startLua, sandbox);
    }
    catch (const std::exception& error) {
        items->discard();
        log("Java host error", error.what());
        noteLoad("runtime", "Java host", false, error.what());
    }
    startLua();
    startupProfile.stage("Craft, wardrobe and loot overlays");
    if (ef4Layout() || fiveAcLayout() || eightELayout())
        publishCraftOverlays();
    addLuaWardrobeRules(overlays.wardrobe);
    if (!config.characterPreview.empty()) {
        try {
            prepareCharacterOutfits(config.characterPreview);
        }
        catch (const std::exception& error) {
            log("Character outfit adapter unavailable", error.what());
        }
        try {
            prepareCharacterPreview(config.characterPreview);
        }
        catch (const std::exception& error) {
            log("Character preview adapter unavailable", error.what());
        }
    }
    if (loot)
        overlays.loot = loot->render(*items);
    return overlays;
}

void patchMegaMapVehicleChunks(const unsigned char* image) noexcept
{
    if (!image || !b1Layout())
        return;
    struct CodePatch {
        uintptr_t rva;
        uint8_t len;
        uint8_t expected[16];
        uint8_t replacement[16];
    };
    // Redirect out-of-bounds (>= 78x63 cells) vehicles.chunk_bits early-out branches
    // directly to the unbounded vehicles.chunks hash map lookup (0x2f29968).
    static constexpr CodePatch patches[] = {
        { 0x1c3100, 2, {0x7f,0xee}, {0x7f,0x47} },
        { 0x1c3109, 2, {0x7f,0xe5}, {0x7f,0x3e} },
        { 0x1c97b0, 2, {0x7f,0xee}, {0x7f,0x57} },
        { 0x1c97b9, 2, {0x7f,0xe5}, {0x7f,0x4e} },
        { 0x1cae6f, 6, {0x0f,0x87,0x8b,0x04,0x00,0x00}, {0x0f,0x87,0x59,0x00,0x00,0x00} },
        { 0x1cae7c, 6, {0x0f,0x87,0x7e,0x04,0x00,0x00}, {0x0f,0x87,0x4c,0x00,0x00,0x00} },
        { 0x1cb9a1, 2, {0x7f,0xed}, {0x7f,0x48} },
        { 0x1cb9aa, 2, {0x7f,0xe4}, {0x7f,0x3f} },
        { 0x1cbb5a, 6, {0x0f,0x87,0x46,0x01,0x00,0x00}, {0x0f,0x87,0x62,0x00,0x00,0x00} },
        { 0x1cbb70, 6, {0x0f,0x87,0x30,0x01,0x00,0x00}, {0x0f,0x87,0x4c,0x00,0x00,0x00} },
        { 0x1d14e4, 6, {0x0f,0x87,0x56,0x01,0x00,0x00}, {0x0f,0x87,0x5c,0x00,0x00,0x00} },
        { 0x1d14fa, 6, {0x0f,0x87,0x40,0x01,0x00,0x00}, {0x0f,0x87,0x46,0x00,0x00,0x00} },
        { 0x1f78b6, 2, {0x7f,0xe8}, {0x7f,0x58} },
        { 0x1f78bf, 2, {0x7f,0xdf}, {0x7f,0x4f} },
        { 0x206832, 2, {0x7f,0xec}, {0x7f,0x5b} },
        { 0x20683b, 2, {0x7f,0xe3}, {0x7f,0x52} },
        { 0x20fde5, 2, {0x7f,0xe9}, {0x7f,0x66} },
        { 0x20fdee, 2, {0x7f,0xe0}, {0x7f,0x5d} },
        { 0x218199, 6, {0x0f,0x8f,0x31,0x01,0x00,0x00}, {0x0f,0x8f,0x63,0x00,0x00,0x00} },
        { 0x2181a6, 6, {0x0f,0x8f,0x24,0x01,0x00,0x00}, {0x0f,0x8f,0x56,0x00,0x00,0x00} },
        { 0x218a30, 2, {0x7f,0xee}, {0x7f,0x5a} },
        { 0x218a39, 2, {0x7f,0xe5}, {0x7f,0x51} },
        { 0x21e9d7, 6, {0x0f,0x87,0x33,0x05,0x00,0x00}, {0x0f,0x87,0x5f,0x00,0x00,0x00} },
        { 0x21e9e4, 6, {0x0f,0x87,0x26,0x05,0x00,0x00}, {0x0f,0x87,0x52,0x00,0x00,0x00} },
        { 0x22a980, 2, {0x7f,0xee}, {0x7f,0x57} },
        { 0x22a989, 2, {0x7f,0xe5}, {0x7f,0x4e} },
        { 0x2303a3, 2, {0x7f,0xeb}, {0x7f,0x5c} },
        { 0x2303ac, 2, {0x7f,0xe2}, {0x7f,0x53} },
        { 0x1c3184, 12, {0x0f,0x85,0xf3,0x00,0x00,0x00,0x4c,0x89,0xc7,0x48,0x89,0xd3}, {0x4c,0x89,0xc7,0x48,0x89,0xd3,0x0f,0x85,0x4b,0x00,0x00,0x00} },
        { 0x1cb455, 15, {0x0f,0x85,0x59,0x01,0x00,0x00,0x4c,0x89,0xce,0x4c,0x89,0xc7,0x49,0x89,0xd6}, {0x4c,0x89,0xce,0x4c,0x89,0xc7,0x49,0x89,0xd6,0x0f,0x85,0x4c,0x00,0x00,0x00} },
        { 0x224414, 12, {0x0f,0x85,0x07,0x01,0x00,0x00,0x48,0x63,0xfb,0x4d,0x63,0xfd}, {0x48,0x63,0xfb,0x4d,0x63,0xfd,0x0f,0x85,0x4b,0x00,0x00,0x00} },
    };
    for (const auto& p : patches) {
        if (std::memcmp(image + p.rva, p.expected, p.len) != 0)
            return;
    }
    int applied = 0;
    for (const auto& p : patches) {
        auto* addr = const_cast<unsigned char*>(image + p.rva);
        DWORD oldProt = 0;
        if (VirtualProtect(addr, p.len, PAGE_EXECUTE_READWRITE, &oldProt)) {
            std::memcpy(addr, p.replacement, p.len);
            FlushInstructionCache(GetCurrentProcess(), addr, p.len);
            VirtualProtect(addr, p.len, oldProt, &oldProt);
            ++applied;
        }
    }
    if (applied == static_cast<int>(std::size(patches)))
        log("Mega-map vehicle collision hotfix applied (31/31 chunk_bits sites)");
}

const ModOverlays& startup(const unsigned char* image, void* context)
{
    static std::once_flag megaMapOnce;
    std::call_once(megaMapOnce, [image] {
        patchMegaMapVehicleChunks(image);
        if (megaMapOriginNeeded())
            pzre::installMegaMapTiles(image);
        else
            log("Mega-map tile origin left off: the map fits 16-bit tile coordinates");
        installFogUnit(image);
    });
    static const ModOverlays overlays = runMods(image, true, context);
    return overlays;
}

std::optional<GameClock> clock(const unsigned char* image) noexcept
{
    GameClock result{};
    // The native clock keeps day and time of day next to each other. The harness
    // calls this routine for elapsed hours, which are measured from 07:00.
    const auto* address = image + worldClock;
    std::memcpy(&result.timeOfDay, address + 8, sizeof result.timeOfDay);
    std::memcpy(&result.day, address + 16, sizeof result.day);
    if (!std::isfinite(result.timeOfDay) || result.timeOfDay < 0 || result.timeOfDay >= 24 ||
        result.day < 0 || result.day >= std::numeric_limits<int64_t>::max() / 1440)
        return std::nullopt;
    using AgeHours = double (*)(const unsigned char*);
    result.hours = reinterpret_cast<AgeHours>(image + worldAgeHours)(address);
    return result;
}

std::optional<PlayerState> playerState(const unsigned char* image, bool headless) noexcept
{
    if (!nativeLayout())
        return std::nullopt;
    if (!headless && !image[playerReady])
        return std::nullopt;
    // The native harness reports these simulation coordinates even with a detached camera.
    std::array<float, 2> xy{};
    float z = 0;
    std::memcpy(xy.data(), image + playerXY, sizeof xy);
    std::memcpy(&z, image + playerZ, sizeof z);
    if (!std::isfinite(xy[0]) || !std::isfinite(xy[1]) || !std::isfinite(z))
        return std::nullopt;
    return PlayerState{xy[0] / unitsPerTile, xy[1] / unitsPerTile, z, image[playerDead] != 0, clock(image),
        image[playerActorAnimationState], image[playerActionCount]};
}

void simulationFrame(void* context, bool headless) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!nativeLayout())
        return;
    using HarnessFrame = void (*)(void*);
    const auto original = reinterpret_cast<HarnessFrame>(image + harnessFrame);
    try {
        // The headless simulator enters its loop after creating the world. It has no play screen.
        const auto player = playerState(image, headless);
        const bool playing = headless || image[playMode] == 0;
        runFjlWorldFrame(player.has_value(), playing);
        runLuaWorldFrame(player, playing, image, context);
    }
    catch (const std::exception& error) {
        log("Lua world dispatch error", error.what());
    }
    original(context);
}

struct TemporaryOverlay {
    fs::path path;
    std::string relative;

    explicit TemporaryOverlay(const std::string& contents, const wchar_t* extension = nullptr)
    {
        const fs::path directory = gameFolder() / L"workshop-bridge" / L"runtime";
        wchar_t fileName[MAX_PATH]{};
        if (GetTempFileNameW(directory.c_str(), L"pzr", 0, fileName) == 0)
            throw std::runtime_error("Cannot create a native asset overlay");
        path = fileName;
        try {
            if (extension) {
                fs::path renamed = path;
                renamed.replace_extension(extension);
                if (!MoveFileW(path.c_str(), renamed.c_str()))
                    throw std::runtime_error("Cannot name the native asset overlay");
                path = std::move(renamed);
            }
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            file.close();
            if (!file)
                throw std::runtime_error("Cannot write the native asset overlay");
            relative = "workshop-bridge/runtime/" + path.filename().u8string();
        }
        catch (...) {
            std::error_code ignored;
            fs::remove(path, ignored);
            throw;
        }
    }

    OdinString name() const { return {relative.data(), static_cast<int64_t>(relative.size())}; }

    ~TemporaryOverlay()
    {
        if (!path.empty()) {
            std::error_code ignored;
            fs::remove(path, ignored);
        }
    }
};

void publishCraftOverlays()
{
    auto* recipes = activeCraftRecipes();
    if (!recipes)
        return;
    using Asset = std::pair<std::string, std::unique_ptr<TemporaryOverlay>>;
    static std::vector<Asset> published;
    try {
        std::vector<Asset> files;
        for (const auto& overlay : recipes->startupOverlays())
            files.emplace_back(overlay.asset, std::make_unique<TemporaryOverlay>(overlay.text));
        for (const auto& [asset, file] : files) {
            claimForkArea(asset, file->path.u8string());
            noteLoad("file", asset.c_str(), true, "Lua recipe edits prepared");
        }
        published = std::move(files);
    }
    catch (const std::exception& error) {
        log("Could not prepare the craft recipe overlays", error.what());
    }
}

using ReadFile = uint64_t (*)(const OdinString*, void*, const void*, void*, void*);
using OpenZdf = uint64_t (*)(const OdinString*, const void*, uint64_t, const void*, const void*, void*, void*, void*);

const std::string* bakedPath(const OdinString* path)
{
    if (!path || !path->data || path->size <= 0 || path->size > 256)
        return nullptr;
    const auto& assets = runtimeConfig().bakedAssets;
    if (assets.empty())
        return nullptr;
    const auto target = assets.find(std::string(path->data, static_cast<size_t>(path->size)));
    return target == assets.end() ? nullptr : &target->second;
}

uint64_t readBakedAsset(ReadFile read, const OdinString* path, void* allocator, const void* location,
    void* result, void* context)
{
    if (const auto* file = bakedPath(path)) {
        const OdinString redirected{file->data(), static_cast<int64_t>(file->size())};
        const uint64_t status = read(&redirected, allocator, location, result, context);
        const std::string name(path->data, static_cast<size_t>(path->size));
        if (!(status >> 32)) {
            log(name.rfind("data/crafting/", 0) == 0 ? "Native loader read baked crafting asset" :
                "Native loader read baked item asset", name.c_str());
            return status;
        }
        log("Could not read baked asset", name.c_str());
    }
    return read(path, allocator, location, result, context);
}

std::atomic<bool> importedContent{false};

std::wstring loweredPath(const wchar_t* path)
{
    std::wstring text(path);
    for (wchar_t& ch : text) {
        if (ch == L'\\')
            ch = L'/';
        else
            ch = static_cast<wchar_t>(towlower(ch));
    }
    return text;
}

bool pathSuffix(const std::wstring& path, const std::wstring& key)
{
    return !key.empty() && path.size() >= key.size() &&
        (path.size() == key.size() || path[path.size() - key.size() - 1] == L'/') &&
        path.compare(path.size() - key.size(), key.size(), key) == 0;
}

bool isImportedData(const std::wstring& path)
{
    return path.find(L"data/items/") != std::wstring::npos || path.find(L"data/crafting/") != std::wstring::npos;
}

void ensureImportedStartup()
{
    static std::once_flag started;
    std::call_once(started, [] {
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        startup(image, nullptr);
        importedContent.store(true, std::memory_order_release);
    });
}

bool regularFile(const std::wstring& path);
void rememberRedirect(const std::wstring& key);
std::optional<std::wstring> modMediaFile(const std::wstring& lowered);
}

std::mutex areaClaimsLock;
std::vector<std::pair<std::wstring, std::wstring>> areaClaims;

std::wstring areaSuffix(const std::string& area)
{
    if (area == "hotbar") return L"data/items/hotbar.txt";
    if (area == "ui") return L"data/textures/ui/game_ui.txt";
    if (area == "items") return L"data/items/items.txt";
    if (area == "loot") return L"data/items/loot.txt";
    if (area == "recipes") return L"data/crafting/recipes.txt";
    if (area == "farming") return L"data/farming/plants.txt";
    if (area == "forage") return L"data/forage/forage.txt";
    if (area == "vehicles") return L"data/vehicles/vehicles.txt";
    if (area == "fishing") return L"data/items/fishing.txt";
    if (area == "sound") return L"data/sound/sounds.txt";
    std::wstring suffix;
    suffix.reserve(area.size());
    for (const unsigned char ch : area)
        suffix.push_back(ch == '\\' ? L'/' : static_cast<wchar_t>(towlower(ch)));
    return suffix;
}

void claimForkArea(const std::string& area, const std::string& file)
{
    if (area.empty() || file.empty() || area.find("..") != std::string::npos)
        return;
    const int chars = MultiByteToWideChar(CP_UTF8, 0, file.data(), static_cast<int>(file.size()), nullptr, 0);
    if (chars <= 0)
        return;
    std::wstring wide(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, file.data(), static_cast<int>(file.size()), wide.data(), chars);
    const std::wstring suffix = areaSuffix(area);
    std::lock_guard<std::mutex> lock(areaClaimsLock);
    for (auto& claim : areaClaims) {
        if (claim.first == suffix) {
            claim.second = std::move(wide);
            return;
        }
    }
    areaClaims.emplace_back(suffix, std::move(wide));
}

std::optional<std::wstring> claimedForkFile(const std::wstring& loweredPath)
{
    std::lock_guard<std::mutex> lock(areaClaimsLock);
    for (const auto& claim : areaClaims) {
        if (!pathSuffix(loweredPath, claim.first))
            continue;
        const DWORD attributes = GetFileAttributesW(claim.second.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            return claim.second;
    }
    return std::nullopt;
}

namespace {
uint64_t readLoot(ReadFile read, const OdinString* path, void* allocator, const void* location, void* result, void* context,
    const unsigned char* image)
{
    const auto& overlay = startup(image, context).loot;
    if (!overlay || (nativeLootStartup() && claimedForkFile(L"data/items/loot.txt")))
        return read(path, allocator, location, result, context);

    const TemporaryOverlay temp(*overlay);
    const OdinString redirected = temp.name();
    const uint64_t status = read(&redirected, allocator, location, result, context);
    log(status >> 32 ? "Native loader could not read the loot overlay" :
        "Native loader read stock loot edits");
    return status;
}

std::optional<std::wstring> redirectImportedFile(const wchar_t* path)
{
    if (!path || path[0] == L'\0')
        return std::nullopt;
    const std::wstring lowered = loweredPath(path);
    if (const auto claimed = claimedForkFile(lowered)) {
        noteLoad("file", "claimed-area", true, "mod");
        return claimed;
    }
    // Native registry profiles start mods in the loot reader after loading the definitions.
    const bool importStartup = !nativeLootStartup();
    if (importStartup && isImportedData(lowered))
        ensureImportedStartup();
    if (pathSuffix(lowered, L"data/items/hotbar.txt")) {
        std::ifstream input(fs::path(path), std::ios::binary);
        const std::string original((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        const std::string merged = mergedHotbar(original);
        const fs::path file = gameFolder() / L"workshop-bridge" / L"runtime" / L"hotbar.txt";
        std::ofstream stream(file, std::ios::binary | std::ios::trunc);
        stream.write(merged.data(), static_cast<std::streamsize>(merged.size()));
        stream.close();
        if (!stream)
            throw std::runtime_error("Cannot write the bridge hotbar");
        noteLoad("file", "data/items/hotbar.txt", true, "bridge");
        return file.wstring();
    }
    if (importStartup && pathSuffix(lowered, L"data/items/loot.txt")) {
        const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
        const auto& overlay = startup(image, nullptr).loot;
        if (overlay) {
            const fs::path file = gameFolder() / L"workshop-bridge" / L"runtime" / L"imported-loot.txt";
            std::ofstream stream(file, std::ios::binary | std::ios::trunc);
            stream.write(overlay->data(), static_cast<std::streamsize>(overlay->size()));
            stream.close();
            if (!stream)
                throw std::runtime_error("Cannot write the imported loot overlay");
            return file.wstring();
        }
    }
    static const auto bakedPaths = [] {
        std::unordered_map<std::wstring, std::wstring> paths;
        for (const auto& [key, value] : runtimeConfig().bakedAssets) {
            auto target = (gameFolder() / fs::u8path(value)).make_preferred().wstring();
            if (target.size() >= MAX_PATH && target.rfind(L"\\\\?\\", 0) != 0) {
                if (target.rfind(L"\\\\", 0) == 0)
                    target = L"\\\\?\\UNC\\" + target.substr(2);
                else
                    target.insert(0, L"\\\\?\\");
            }
            paths.emplace(loweredPath(fs::u8path(key).c_str()), std::move(target));
        }
        return paths;
    }();
    // The fork's bundled Noto Sans lacks CJK glyphs. Use an installed
    // system font for Chinese without modifying or distributing font files.
    if (pathSuffix(lowered, L"pzre/font/noto_sans/static/notosans-regular.ttf") &&
        runtimeConfig().language == "CN") {
        wchar_t windows[MAX_PATH];
        const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
        if (length && length < MAX_PATH) {
            for (const auto* name : { L"msyh.ttc", L"simsun.ttc" }) {
                const auto font = (fs::path(windows) / L"Fonts" / name).wstring();
                if (regularFile(font)) {
                    rememberRedirect(L"pzre/font/noto_sans/static/notosans-regular.ttf");
                    return font;
                }
            }
        }
    }
    if (pathSuffix(lowered, L"pzre/texts/ui.json")) {
        auto found = bakedPaths.find(L"pzre/texts/ui.json");
        if (found != bakedPaths.end() && regularFile(found->second)) {
            rememberRedirect(found->first);
            return found->second;
        }
    }
    size_t data = lowered.rfind(L"/data/");
    if (lowered.rfind(L"data/", 0) == 0 || data != std::wstring::npos) {
        auto key = data == std::wstring::npos ? lowered : lowered.substr(data + 1);
        const auto asset = bakedPaths.find(key);
        if (asset != bakedPaths.end() && regularFile(asset->second)) {
            rememberRedirect(key);
            return asset->second;
        }
    }
    size_t spv = lowered.rfind(L"/spv/");
    if (lowered.rfind(L"spv/", 0) == 0 || spv != std::wstring::npos) {
        auto key = spv == std::wstring::npos ? lowered : lowered.substr(spv + 1);
        const auto asset = bakedPaths.find(key);
        fs::path source;
        if (asset != bakedPaths.end() && regularFile(asset->second))
            source = asset->second;
        else
            source = gameFolder() / fs::path(key);
        if (pzre::b1Layout() && megaMapOriginNeeded() && regularFile(source.wstring()) &&
            (key.find(L"town.entry.town_vs.spv") != std::wstring::npos ||
             key.find(L"town.entry.town_water_vs.spv") != std::wstring::npos ||
             key.find(L"town.entry.town_puddle_vs.spv") != std::wstring::npos ||
             key.find(L"town.entry.town_vispoly_vs.spv") != std::wstring::npos)) {
            std::ifstream input(source, std::ios::binary);
            const std::vector<unsigned char> original((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            if (const auto rewritten = pzre::rewriteMegaMapShader(original)) {
                const fs::path file = gameFolder() / L"workshop-bridge" / L"runtime" / L"mega-spv" / source.filename();
                fs::create_directories(file.parent_path());
                std::ofstream stream(file, std::ios::binary | std::ios::trunc);
                stream.write(reinterpret_cast<const char*>(rewritten->data()), static_cast<std::streamsize>(rewritten->size()));
                stream.close();
                if (stream) {
                    rememberRedirect(key);
                    return file.wstring();
                }
            }
        }
        if (fogUnitShift() != 5 && regularFile(source.wstring()) &&
            key.find(L"worldmap.entry.worldmap_quad_fs.spv") != std::wstring::npos) {
            std::ifstream input(source, std::ios::binary);
            const std::vector<unsigned char> original((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
            if (const auto rewritten = rewriteFogShader(original, fogUnitShift())) {
                const fs::path file = gameFolder() / L"workshop-bridge" / L"runtime" / L"fog-spv" / source.filename();
                fs::create_directories(file.parent_path());
                std::ofstream stream(file, std::ios::binary | std::ios::trunc);
                stream.write(reinterpret_cast<const char*>(rewritten->data()), static_cast<std::streamsize>(rewritten->size()));
                stream.close();
                if (stream) {
                    rememberRedirect(key);
                    return file.wstring();
                }
            }
            log("World map fog shader could not be rewritten; fog stays at the stock extent");
        }
        if (asset != bakedPaths.end() && regularFile(asset->second)) {
            rememberRedirect(key);
            return asset->second;
        }
    }
    if (const auto modFile = modMediaFile(lowered))
        return modFile;
    return std::nullopt;
}

bool regularFile(const std::wstring& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void rememberRedirect(const std::wstring& key)
{
    static std::mutex gate;
    static int recorded = 0;
    std::lock_guard<std::mutex> lock(gate);
    const bool important = key.find(L"items.txt") != std::wstring::npos || key.find(L"crafting/") != std::wstring::npos ||
        key == L"data/town/catalog.twnc.cbor" || key == L"data/town/pages.twpg.cbor" ||
        key == L"data/town/pages_bc7.twpb.cbor" || key == L"data/town/depth.twnd.cbor" ||
        key == L"data/zombie/wardrobe.zmsh.cbor" ||
        (devDebugEnabled() && key.rfind(L"data/town/c_", 0) == 0);
    if (!important && recorded >= 40)
        return;
    ++recorded;
    std::string narrow(key.size(), '\0');
    for (size_t index = 0; index < key.size(); ++index)
        narrow[index] = static_cast<char>(key[index] < 128 ? key[index] : '?');
    noteLoad("file", narrow.c_str(), true, "served");
}

const std::unordered_map<std::wstring, std::wstring>& modMediaFiles()
{
    static const auto files = [] {
        std::unordered_map<std::wstring, std::wstring> index;
        std::error_code error;
        std::vector<fs::path> roots = runtimeConfig().mediaRoots;
        const auto bridgeMedia = runtimeConfig().profilePath.parent_path() / L"media";
        if (fs::is_directory(bridgeMedia, error))
            roots.push_back(bridgeMedia);
        for (const auto& root : roots) {
            if (!fs::is_directory(root, error))
                continue;
            for (const auto& entry : fs::recursive_directory_iterator(root,
                    fs::directory_options::skip_permission_denied, error)) {
                if (error || !entry.is_regular_file(error))
                    continue;
                std::wstring relative = entry.path().lexically_relative(root).generic_wstring();
                for (wchar_t& ch : relative)
                    ch = static_cast<wchar_t>(towlower(ch));
                const auto path = entry.path().wstring();
                index.insert_or_assign(relative, path);
                index.insert_or_assign(L"media/" + relative, path);
                index.insert_or_assign(L"data/" + relative, path);
            }
        }
        return index;
    }();
    return files;
}

std::optional<std::wstring> modMediaFile(const std::wstring& lowered)
{
    const auto& files = modMediaFiles();
    if (files.empty())
        return std::nullopt;
    const std::wstring folder = loweredPath((gameFolder() / L"").c_str());
    std::wstring key;
    if (lowered.rfind(folder, 0) == 0 && lowered.size() > folder.size()) {
        size_t start = folder.size();
        if (lowered[start] == L'/')
            ++start;
        key = lowered.substr(start);
    }
    else {
        const auto data = lowered.rfind(L"data/");
        const auto media = lowered.rfind(L"media/");
        const auto at = data == std::wstring::npos ? media : media == std::wstring::npos ? data : std::min(data, media);
        if (at == std::wstring::npos)
            return std::nullopt;
        key = lowered.substr(at);
    }
    const auto found = files.find(key);
    if (found == files.end() || !regularFile(found->second))
        return std::nullopt;
    rememberRedirect(key);
    return found->second;
}

bool importedContentReady() noexcept
{
    return importedContent.load(std::memory_order_acquire);
}
}

fs::path stockMediaRoot()
{
    return runtimeConfig().stockLuaRoot.parent_path();
}

const std::vector<fs::path>& modMediaRoots()
{
    return runtimeConfig().mediaRoots;
}

fs::path configuredAssetPath(std::string_view name)
{
    const auto& assets = runtimeConfig().bakedAssets;
    const auto asset = assets.find(std::string(name));
    return asset == assets.end() ? fs::path{} : gameFolder() / fs::u8path(asset->second);
}

std::optional<std::wstring> findMediaFile(const std::wstring& relative)
{
    if (relative.empty() || relative.find(L"..") != std::wstring::npos)
        return std::nullopt;
    std::wstring key = relative;
    for (wchar_t& ch : key) {
        if (ch == L'\\')
            ch = L'/';
        else
            ch = static_cast<wchar_t>(towlower(ch));
    }
    if (key.rfind(L"media/", 0) == 0)
        key.erase(0, 6);
    const auto found = modMediaFiles().find(key);
    if (found == modMediaFiles().end())
        return std::nullopt;
    return found->second;
}

NetworkRole networkRole() noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (nativeLayout())
        return static_cast<NetworkRole>(image[nativeNetworkRole]);
    if (nativeWorldLifecycle())
        return de755NetworkRole(image);
    return NetworkRole::Standalone;
}

ItemEdits::ItemEdits(const unsigned char* image, const ItemModules& moduleNames, void* context)
    : itemImage(image), modules(moduleNames)
{
    const bool contextlessFind = nativeLootStartup();
    if (!image || (!contextlessFind && !nativeLayout()))
        return;
    const auto& registry = itemRegistryLayout();
    OdinArray table{};
    std::memcpy(&table, image + registry.table, sizeof table);
    if (table.size <= 0 || table.size > UINT16_MAX ||
        !readable(table.data, static_cast<size_t>(table.size) * nativeItemDefinitionStride(), true))
        return;
    itemRecords = table.data;
    // The 8e native game builds item_defs once at startup and never replaces its names.
    if (eightELayout())
        nativeItemNames.resize(static_cast<size_t>(table.size));
    for (int64_t index = 0; index < table.size; ++index) {
        unsigned char* record = table.data + index * nativeItemDefinitionStride();
        OdinString name{};
        std::memcpy(&name, record, sizeof name);
        if (name.size <= 0 || name.size > 512 || !readable(name.data, static_cast<size_t>(name.size)))
            continue;
        const std::string_view id(name.data, static_cast<size_t>(name.size));
        if (!nativeItemNames.empty())
            nativeItemNames[static_cast<size_t>(index)] = id;
        auto [slot, added] = items.emplace(id, reinterpret_cast<float*>(record + itemWeight));
        if (!added)
            slot->second = nullptr;
    }
    itemNames.reserve(items.size());
    for (auto& entry : items) {
        if (!entry.second && (contextlessFind || context)) {
            const OdinString query{entry.first.data(), static_cast<int64_t>(entry.first.size())};
            using FindItemContextless = uint32_t (*)(const OdinString*);
            using FindLegacy = uint32_t (*)(const OdinString*, void*);
            const auto* find = image + registry.find;
            const uint32_t match = contextlessFind ? reinterpret_cast<FindItemContextless>(find)(&query)
                : reinterpret_cast<FindLegacy>(find)(&query, context);
            const auto index = match & 0xffff;
            if ((match & 0x10000) != 0 && index < static_cast<uint64_t>(table.size))
                entry.second = reinterpret_cast<float*>(table.data + index * nativeItemDefinitionStride() + itemWeight);
        }
        if (entry.second)
            itemNames.push_back(entry.first);
    }
    for (const auto& mapping : modules)
        qualifiedNames.emplace(mapping.second.module + "." + mapping.second.type, mapping.first);
    std::sort(itemNames.begin(), itemNames.end());
}

std::optional<std::string_view> ItemEdits::name(std::string_view id) const noexcept
{
    auto found = items.find(id);
    if (found == items.end()) {
        const auto alias = qualifiedNames.find(id);
        if (alias != qualifiedNames.end()) {
            found = items.find(alias->second);
        } else if (id.substr(0, 5) == "Base." && moduleName(id.substr(5)) == "Base") {
            found = items.find(id.substr(5));
        }
    }
    if (found == items.end() || !found->second)
        return std::nullopt;
    return found->first;
}

std::optional<uint16_t> ItemEdits::nativeIndex(std::string_view id) const noexcept
{
    const auto* weight = reinterpret_cast<const unsigned char*>(find(id));
    if (!weight || !itemRecords)
        return std::nullopt;
    return static_cast<uint16_t>((weight - itemRecords - itemWeight) / nativeItemDefinitionStride());
}

bool ItemEdits::hasFluidContainer(std::string_view id) const noexcept
{
    if (!fiveAcLayout())
        return false;
    const auto* weight = reinterpret_cast<const unsigned char*>(find(id));
    if (!weight)
        return false;
    // The pinned loot parser at RVA 0x621673 accepts an Empty suffix for this component.
    uint16_t component{};
    std::memcpy(&component, weight - itemWeight + 0x90, sizeof component);
    return component != 0;
}

bool ItemEdits::isUnbaked(std::string_view id) const noexcept
{
    constexpr std::string_view emptySuffix = "Empty";
    return unbakedNames.count(id) != 0 || (id.size() > emptySuffix.size() &&
        id.substr(id.size() - emptySuffix.size()) == emptySuffix &&
        unbakedNames.count(id.substr(0, id.size() - emptySuffix.size())) != 0);
}

std::string_view ItemEdits::moduleName(std::string_view name) const noexcept
{
    const auto module = modules.find(name);
    return module == modules.end() ? std::string_view("Base") : std::string_view(module->second.module);
}

std::string_view ItemEdits::typeName(std::string_view name) const noexcept
{
    const auto identity = modules.find(name);
    return identity == modules.end() ? name : std::string_view(identity->second.type);
}

std::optional<std::string_view> ItemEdits::displayName(std::string_view id) const noexcept
{
    const auto* weight = reinterpret_cast<const unsigned char*>(find(id));
    if (!weight)
        return std::nullopt;
    OdinString text{};
    std::memcpy(&text, weight - itemWeight + itemDisplayName, sizeof text);
    if (text.size <= 0 || text.size > 4096 || !readable(text.data, static_cast<size_t>(text.size)))
        return std::nullopt;
    return std::string_view(text.data, static_cast<size_t>(text.size));
}

std::optional<uint8_t> ItemEdits::kind(std::string_view id) const noexcept
{
    const auto* weight = reinterpret_cast<const unsigned char*>(find(id));
    return weight ? std::optional<uint8_t>(*(weight - itemWeight + itemKindOffset)) : std::nullopt;
}

void ItemEdits::readCatalog(const fs::path& file, const ItemTags& declared, const UnbakedItemNames& unbaked,
    const ItemTexts& texts, const ItemProperties& properties)
{
    unbakedNames = unbaked;
    declaredText = texts;
    bakedScriptProperties = properties;
    for (const auto& name : unbaked)
        if (name.compare(0, 5, "Base.") == 0)
            unbakedNames.insert(name.substr(5));
    constexpr std::pair<std::string_view, std::string_view> categories[] = {
        {"weapon", "Weapon"}, {"container", "Container"}, {"food", "Food"}, {"clothing", "Clothing"},
        {"literature", "Literature"}, {"weaponpart", "WeaponPart"}, {"key", "Key"},
        {"alarmclock", "AlarmClock"}, {"alarmclockclothing", "AlarmClock"}, {"animal", "Animal"}
    };
    std::ifstream stream(file);
    std::string line;
    while (std::getline(stream, line)) {
        const auto first = line.find('\t');
        if (first == std::string::npos)
            continue;
        const std::string_view type(line.data(), first);
        const auto canonical = name(type);
        if (!canonical && !townWorldLayout())
            continue;
        // On de755460d Lua starts before the fork builds the runtime item definition table.
        const auto id = canonical.value_or(type);
        const auto fieldEnd = line.find('\t', first + 1);
        if (fieldEnd != std::string::npos) {
            const auto kindName = std::string_view(line).substr(first + 1, fieldEnd - first - 1);
            const auto known = std::find_if(std::begin(categories), std::end(categories),
                [kindName](const auto& row) { return row.first == kindName; });
            categoryNames.insert_or_assign(std::string(id), known == std::end(categories) ? "Item" : known->second);
            std::string itemType("base:");
            itemType += kindName;
            itemTypes.insert_or_assign(std::string(id), std::move(itemType));
            const auto display = std::string_view(line).substr(fieldEnd + 1);
            displayCategories.insert_or_assign(std::string(id), std::string(display.substr(0, display.find('\t'))));
        }
        constexpr std::string_view clothingField = "\tclothing=";
        if (const auto clothing = line.find(clothingField); clothing != std::string::npos) {
            const auto encoded = std::string_view(line).substr(clothing + clothingField.size());
            const auto value = encoded.substr(0, encoded.find('\t'));
            if (!value.empty()) {
                clothingNames.emplace(id, value);
                auto [found, inserted] = clothingItems.try_emplace(std::string(value), id);
                // Prefer the base garment over item ways that reference the same clothing asset.
                if (!inserted && id == value)
                    found->second = id;
            }
        }
        constexpr std::pair<std::string_view, const char*> bakedFields[] = {
            {"\twear=", "wear"}, {"\tuses=", "maxuses"},
            {"\tattach=", "attachmenttype"}, {"\tattach_provides=", "attachmentsprovided"},
            {"\tattach_replace=", "attachmentreplacement"}, {"\ttwo_hand=", "twohandweapon"}
        };
        for (const auto& [field, property] : bakedFields) {
            const auto begin = line.find(field);
            if (begin == std::string::npos)
                continue;
            const auto encoded = std::string_view(line).substr(begin + field.size());
            const auto value = encoded.substr(0, encoded.find('\t'));
            if (!value.empty())
                bakedScriptProperties[std::string(id)].insert_or_assign(property, value);
        }
        const auto field = line.find("\tctags=");
        if (field == std::string::npos)
            continue;
        const auto known = declared.find(id);
        const auto stop = line.find('\t', field + 7);
        auto encoded = std::string_view(line).substr(field + 7, stop == std::string::npos ? stop : stop - field - 7);
        auto& tags = tagNames[std::string(id)];
        tags.clear();
        while (!encoded.empty()) {
            const auto next = encoded.find(';');
            const auto token = encoded.substr(0, next);
            const auto count = tags.size();
            if (known != declared.end()) {
                for (const auto& tag : known->second) {
                    const std::string_view qualified(tag);
                    if (qualified.substr(qualified.find(':') + 1) == token)
                        tags.push_back(tag);
                }
            }
            if (tags.size() == count)
                tags.push_back(token.find(':') == std::string_view::npos ? "base:" + std::string(token) : std::string(token));
            if (next == std::string_view::npos)
                break;
            encoded.remove_prefix(next + 1);
        }
    }
}

std::string_view ItemEdits::category(std::string_view id) const noexcept
{
    const auto found = categoryNames.find(name(id).value_or(id));
    if (found != categoryNames.end())
        return found->second;
    switch (kind(id).value_or(0)) {
    case 1: return "Weapon";
    case 2: return "Container";
    case 4: return "Clothing";
    case 11: return "WeaponPart";
    case 13: return "AlarmClock";
    default: return "Item";
    }
}

std::string_view ItemEdits::itemType(std::string_view id) const noexcept
{
    const auto found = itemTypes.find(name(id).value_or(id));
    return found == itemTypes.end() ? std::string_view{} : std::string_view(found->second);
}

std::string_view ItemEdits::displayCategory(std::string_view id) const noexcept
{
    const auto key = name(id).value_or(id);
    const auto pendingCategory = pendingDisplayCategories.find(key);
    if (pendingCategory != pendingDisplayCategories.end())
        return pendingCategory->second;
    const auto found = displayCategories.find(key);
    return found == displayCategories.end() ? std::string_view{} : std::string_view(found->second);
}

std::string_view ItemEdits::clothingName(std::string_view id) const noexcept
{
    const auto found = clothingNames.find(id);
    return found == clothingNames.end() ? std::string_view{} : std::string_view(found->second);
}

std::string_view ItemEdits::itemForClothing(std::string_view clothing) const noexcept
{
    const auto found = clothingItems.find(clothing);
    return found == clothingItems.end() ? std::string_view{} : std::string_view(found->second);
}

bool ItemEdits::hasTag(std::string_view id, std::string_view tag) const noexcept
{
    const auto key = name(id).value_or(id);
    const auto found = tagNames.find(key);
    if (found != tagNames.end() && std::find(found->second.begin(), found->second.end(), tag) != found->second.end())
        return true;
    const auto added = extraTags.find(key);
    return added != extraTags.end() && std::find(added->second.begin(), added->second.end(), tag) != added->second.end();
}

std::vector<std::string> ItemEdits::tags(std::string_view id) const
{
    std::vector<std::string> result;
    const auto key = name(id).value_or(id);
    const auto append = [&](const ItemTags& table) {
        const auto found = table.find(key);
        if (found == table.end())
            return;
        for (const auto& tag : found->second)
            if (std::find(result.begin(), result.end(), tag) == result.end())
                result.push_back(tag);
    };
    append(tagNames);
    append(extraTags);
    return result;
}

bool ItemEdits::addTag(std::string_view id, std::string_view tag)
{
    const auto canonical = name(id);
    if (!canonical || tag.empty() || hasTag(id, tag))
        return canonical.has_value();
    extraTags[std::string(*canonical)].emplace_back(tag);
    return true;
}

float* ItemEdits::find(std::string_view id) const noexcept
{
    const auto canonical = name(id);
    return canonical ? items.find(*canonical)->second : nullptr;
}

std::optional<float> ItemEdits::get(std::string_view id) const noexcept
{
    float* field = find(id);
    if (!field)
        return std::nullopt;
    const auto edited = pending.find(field);
    return edited == pending.end() ? *field : edited->second;
}

bool ItemEdits::set(std::string_view id, double weight)
{
    float* field = find(id);
    if (!field || !std::isfinite(weight) || weight < 0 || weight > std::numeric_limits<float>::max())
        return false;
    pending[field] = static_cast<float>(weight);
    return true;
}

bool ItemEdits::setDisplayCategory(std::string_view id, std::string_view category)
{
    const auto key = name(id);
    if (!key)
        return false;
    pendingDisplayCategories.insert_or_assign(std::string(*key), std::string(category));
    return true;
}

std::string_view ItemEdits::scriptText(std::string_view id, ItemTextField field) const noexcept
{
    const auto key = name(id).value_or(id);
    for (const auto* table : {&pendingScriptText, &scriptTextOverrides, &declaredText}) {
        const auto item = table->find(key);
        if (item != table->end()) {
            const auto property = item->second.find(field);
            if (property != item->second.end())
                return property->second;
        }
    }
    return {};
}

bool ItemEdits::setScriptText(std::string_view id, ItemTextField field, std::string_view value)
{
    const auto key = name(id);
    if (!key)
        return false;
    pendingScriptText[std::string(*key)].insert_or_assign(field, std::string(value));
    return true;
}

std::optional<double> ItemEdits::scriptNumber(std::string_view id, ItemNumberField field) const noexcept
{
    // 8e26fe268's Item_Def (pz_item.odin) keeps the pinned offsets for capacity, weight reduction, run speed,
    // ConditionMax and ConditionLowerChanceOneIn. Its light fields have no mapped address.
    if (!fiveAcLayout() && !(eightELayout() && !lightNumber(field)))
        return std::nullopt;
    const auto definition = nativeIndex(id);
    if (!definition)
        return std::nullopt;
    const auto* record = itemRecords + *definition * nativeItemDefinitionStride();
    if ((field == ItemNumberField::Capacity || field == ItemNumberField::WeightReduction) && record[itemKindOffset] != 2)
        return std::nullopt;
    const auto staged = pendingScriptNumbers.find({*definition, field});
    return staged == pendingScriptNumbers.end() ? readItemNumber(itemImage, record, field) : std::optional(staged->second);
}

namespace {
std::string normalizeProperty(std::string_view key)
{
    std::string normalized(key);
    for (char& ch : normalized)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return normalized;
}

bool listedProperty(std::string_view key, std::initializer_list<std::string_view> names)
{
    return std::find(names.begin(), names.end(), key) != names.end();
}

bool booleanText(std::string_view value, bool& parsed)
{
    if (value.size() == 4 && std::equal(value.begin(), value.end(), "true",
            [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; })) {
        parsed = true;
        return true;
    }
    if (value.size() == 5 && std::equal(value.begin(), value.end(), "false",
            [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; })) {
        parsed = false;
        return true;
    }
    return false;
}
}

bool ItemEdits::acceptsScriptProperty(std::string_view key) const
{
    const auto name = normalizeProperty(key);
    return listedProperty(name, {"displayname", "icon", "worldstaticmodel", "staticmodel", "primaryanimmask", "bodylocation", "canbeequipped",
            "attachmenttype", "attachmentsprovided", "clothingitemextra", "clothingitemextraoption", "swingsound",
            "clothingextrasubmenu", "onbreak", "secondaryanimmask", "secondaryanimmaskattachment",
            "evolvedrecipename", "replaceondeplete", "replaceonuse", "replaceonuseon",
            "replaceinprimaryhand", "replaceinsecondhand", "foodtype", "visionmodifier", "bloodlocation", "consolidateoption", "modelweaponpart"}) ||
        listedProperty(name, {"cantbeconsolided", "canhaveholes", "keepondeplete", "disappearonuse", "twohandweapon", "requiresequippedbothhands",
            "splatbloodonnodeath", "removeunhappinesswhencooked"}) ||
        listedProperty(name, {"usedelta", "maxuses", "mindamage", "maxdamage", "weightempty", "insulation",
            "windresistance", "waterresistance", "discomfortmodifier", "maxhitcount", "criticalchance",
            "critdmgmultiplier", "weightwet", "maxcapacity"});
}

std::string ItemEdits::scriptProperty(std::string_view id, std::string_view key) const
{
    const auto canonical = name(id);
    const auto property = normalizeProperty(key);
    if (!canonical)
        return {};
    for (const auto* table : {&pendingScriptProperties, &scriptProperties, &bakedScriptProperties}) {
        const auto item = table->find(*canonical);
        if (item == table->end())
            continue;
        const auto found = item->second.find(property);
        if (found != item->second.end())
            return found->second;
    }
    return {};
}

bool ItemEdits::setScriptProperty(std::string_view id, std::string_view key, std::string_view value)
{
    const auto canonical = name(id);
    auto property = normalizeProperty(key);
    if (!canonical || !acceptsScriptProperty(property))
        return false;
    std::string stored(value);
    if (listedProperty(property, {"cantbeconsolided", "canhaveholes", "keepondeplete", "disappearonuse", "twohandweapon", "requiresequippedbothhands",
            "splatbloodonnodeath", "removeunhappinesswhencooked"})) {
        bool flag = false;
        if (!booleanText(value, flag))
            return false;
        if (property == "keepondeplete") {
            property = "disappearonuse";
            flag = !flag;
        }
        stored = flag ? "true" : "false";
    } else if (listedProperty(property, {"usedelta", "maxuses", "mindamage", "maxdamage", "weightempty", "insulation",
            "windresistance", "waterresistance", "discomfortmodifier", "maxhitcount", "criticalchance",
            "critdmgmultiplier", "weightwet", "maxcapacity"})) {
        double number = 0;
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite(number))
            return false;
        if (property == "maxcapacity" && (number < -1 || number > INT_MAX || number != std::trunc(number)))
            return false;
        char formatted[64];
        const auto text = std::to_chars(formatted, formatted + sizeof formatted, number, std::chars_format::general);
        if (text.ec != std::errc{})
            return false;
        stored.assign(formatted, text.ptr);
    }
    pendingScriptProperties[std::string(*canonical)].insert_or_assign(std::move(property), std::move(stored));
    return true;
}

bool ItemEdits::setScriptNumber(std::string_view id, ItemNumberField field, double value)
{
    if (!std::isfinite(value) || value < 0 || !scriptNumber(id, field))
        return false;
    if (field == ItemNumberField::RunSpeedModifier || field == ItemNumberField::CombatSpeedModifier ||
            lightNumber(field)) {
        if (value > std::numeric_limits<float>::max())
            return false;
    } else {
        if (std::trunc(value) != value)
            return false;
        switch (field) {
            case ItemNumberField::Capacity:
                value = std::min(value, std::max(0.0, std::trunc(50.0 - get(id).value_or(0.0f))));
                if (value == 0)
                    return false;
                break;
            case ItemNumberField::WeightReduction: value = std::min(value, 100.0); break;
            case ItemNumberField::ConditionMax: value = std::min(value, 255.0); break;
            case ItemNumberField::ConditionLowerChanceOneIn: value = std::min(value, 65535.0); break;
            case ItemNumberField::RunSpeedModifier:
            case ItemNumberField::CombatSpeedModifier:
            case ItemNumberField::LightStrength:
            case ItemNumberField::LightDistance: break;
        }
    }
    pendingScriptNumbers.insert_or_assign({*nativeIndex(id), field}, value);
    return true;
}

void ItemEdits::applyScriptNumbers(const NumericEdits& changes, void* context)
{
    std::unordered_map<uint16_t, NativeBagDefinitionEdit> bags;
    if (context) {
        for (const auto& [key, value] : changes) {
            const auto [definition, field] = key;
            const auto* record = itemRecords + definition * nativeItemDefinitionStride();
            const auto previous = readItemNumber(itemImage, record, field);
            if (!previous || *previous == value)
                continue;
            if (field == ItemNumberField::Capacity) {
                bags[definition].capacity = std::pair(static_cast<uint16_t>(*previous), static_cast<uint16_t>(value));
            } else if (field == ItemNumberField::WeightReduction) {
                bags[definition].weightReduction = std::pair(static_cast<uint8_t>(*previous), static_cast<uint8_t>(value));
            }
        }
    }
    for (const auto& [key, value] : changes) {
        const auto [definition, field] = key;
        writeItemNumber(itemImage, itemRecords + definition * nativeItemDefinitionStride(), field, value);
    }
    if (!bags.empty())
        nativeInventoryRefreshBagDefinitions(itemImage, context, bags);
}

void ItemEdits::commit(bool fromLua, void* context)
{
    // Most frame callbacks only read game state. Avoid building the bag edit
    // map and merging empty containers for each listener in that case.
    if (pending.empty() && pendingDisplayCategories.empty() && pendingScriptText.empty() &&
        pendingScriptNumbers.empty() && pendingScriptProperties.empty())
        return;
    if (fiveAcLayout() || f95Layout() || eightELayout()) {
        for (const auto& [field, value] : pending) {
            if (fromLua)
                luaWeightBaseline.try_emplace(field, *field);
            else
                luaWeightBaseline.erase(field);
        }
        for (const auto& entry : pendingDisplayCategories) {
            const auto& id = entry.first;
            if (fromLua && luaCategoryBaseline.find(id) == luaCategoryBaseline.end()) {
                const auto old = displayCategories.find(id);
                if (old == displayCategories.end())
                    luaCategoryBaseline.emplace(id, std::nullopt);
                else
                    luaCategoryBaseline.emplace(id, old->second);
            } else if (!fromLua) {
                luaCategoryBaseline.erase(id);
            }
        }
        for (const auto& edit : pendingScriptNumbers) {
            const auto [definition, field] = edit.first;
            if (fromLua) {
                const auto previous = readItemNumber(itemImage, itemRecords + definition * nativeItemDefinitionStride(), field);
                if (previous)
                    luaNumberBaseline.try_emplace(edit.first, *previous);
            }
            else
                luaNumberBaseline.erase(edit.first);
        }
    }
    for (const auto& edit : pending)
        *edit.first = edit.second;
    for (auto& [id, category] : pendingDisplayCategories) {
        const auto old = displayCategories.find(id);
        if (old != displayCategories.end())
            old->second.swap(category);
    }
    displayCategories.merge(pendingDisplayCategories);
    for (auto& [id, fields] : pendingScriptText) {
        auto& current = scriptTextOverrides[id];
        for (auto& [field, value] : fields)
            current.insert_or_assign(field, std::move(value));
    }
    applyScriptNumbers(pendingScriptNumbers, context);
    for (auto& [id, fields] : pendingScriptProperties) {
        auto& current = scriptProperties[id];
        for (auto& [key, value] : fields)
            current.insert_or_assign(key, std::move(value));
    }
    discard();
}

void ItemEdits::discard() noexcept
{
    pending.clear();
    pendingDisplayCategories.clear();
    pendingScriptText.clear();
    pendingScriptNumbers.clear();
    pendingScriptProperties.clear();
}

void ItemEdits::resetLuaEdits(void* context)
{
    discard();
    for (const auto& [field, weight] : luaWeightBaseline) {
        if (readable(field, sizeof *field, true))
            *field = weight;
    }
    for (auto& [id, category] : luaCategoryBaseline) {
        if (!category)
            displayCategories.erase(id);
        else if (const auto current = displayCategories.find(id); current != displayCategories.end())
            current->second.swap(*category);
    }
    luaWeightBaseline.clear();
    luaCategoryBaseline.clear();
    scriptTextOverrides.clear();
    scriptProperties.clear();
    extraTags.clear();
    applyScriptNumbers(luaNumberBaseline, context);
    luaNumberBaseline.clear();
}

void log(const char* message, const char* detail) noexcept
{
    if (detail)
        std::fprintf(stderr, "PZ: RE Workshop Runtime: %s: %s\n", message, detail);
    else
        std::fprintf(stderr, "PZ: RE Workshop Runtime: %s\n", message);
    if (loadBatchDepth == 0)
        std::fflush(stderr);
}
}

extern "C" __declspec(dllexport) void PzreSimulationFrame(void* context) noexcept
{
    pzre::simulationFrame(context, false);
}

extern "C" __declspec(dllexport) void PzreHeadlessSimulationFrame(void* context) noexcept
{
    pzre::simulationFrame(context, true);
}

extern "C" __declspec(dllexport) void PzreLoadItems(void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using ItemLoader = void (*)(void*);
    const auto original = reinterpret_cast<ItemLoader>(image + pzre::itemLoader);
    original(context);

    static std::once_flag startup;
    try {
        std::call_once(startup, [image, context] { pzre::runMods(image, false, context); });
    }
    catch (const std::exception& error) {
        pzre::log("Startup error", error.what());
    }
}

extern "C" __declspec(dllexport) uint64_t PzreReadLoot(const pzre::OdinString* path, void* allocator,
    const void* location, void* result, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto read = reinterpret_cast<pzre::ReadFile>(image + pzre::itemRegistryLayout().readFile);
    try {
        return pzre::readLoot(read, path, allocator, location, result, context, image);
    }
    catch (const std::exception& error) {
        pzre::log("Loot startup error", error.what());
        return read(path, allocator, location, result, context);
    }
}

extern "C" __declspec(dllexport) uint64_t PzreReadBakedAsset(const pzre::OdinString* path, void* allocator,
    const void* location, void* result, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto read = reinterpret_cast<pzre::ReadFile>(image + pzre::nativeReadFile);
    try {
        return pzre::readBakedAsset(read, path, allocator, location, result, context);
    }
    catch (const std::exception& error) {
        pzre::log("Baked asset startup error", error.what());
        return read(path, allocator, location, result, context);
    }
}

extern "C" __declspec(dllexport) void PzreLoadItemAtlas(const pzre::OdinString* path, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using LoadAtlas = void (*)(const pzre::OdinString*, void*);
    const auto load = reinterpret_cast<LoadAtlas>(image + pzre::nativeLoadItemAtlas);
    try {
        if (const auto* file = pzre::bakedPath(path)) {
            const pzre::OdinString redirected{file->data(), static_cast<int64_t>(file->size())};
            load(&redirected, context);
            pzre::log("Native item atlas used the baked overlay");
            return;
        }
    }
    catch (const std::exception& error) {
        pzre::log("Item atlas startup error", error.what());
    }
    load(path, context);
}

extern "C" __declspec(dllexport) uint64_t PzreOpenWardrobe(const pzre::OdinString* path, const void* kind,
    uint64_t sectionCount, const void* sections, const void* location, void* allocator, void* result, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto open = reinterpret_cast<pzre::OpenZdf>(image + pzre::nativeOpenZdf);
    try {
        const auto& overlay = pzre::startup(image, context).wardrobe;
        if (overlay) {
            const pzre::TemporaryOverlay temp(*overlay, L".zmsh.cbor");
            const pzre::OdinString redirected = temp.name();
            const uint64_t loaded = open(&redirected, kind, sectionCount, sections, location, allocator, result, context);
            if (loaded & 1) {
            pzre::log("Native loader read the edited wardrobe");
                return loaded;
            }
            pzre::log("Native loader rejected Java wardrobe edits");
        }
        if (const auto* baked = pzre::bakedPath(path)) {
            const pzre::OdinString redirected{baked->data(), static_cast<int64_t>(baked->size())};
            const uint64_t loaded = open(&redirected, kind, sectionCount, sections, location, allocator, result, context);
            if (loaded & 1) return loaded;
            pzre::log("Native loader rejected the baked Workshop wardrobe");
        }
    }
    catch (const std::exception& error) {
        pzre::log("Wardrobe startup error", error.what());
    }
    return open(path, kind, sectionCount, sections, location, allocator, result, context);
}

namespace pzre {
// The companion runs independently. A slot goes from free (0) to input (1)
// to output (2). Rendering never waits for inference or accesses the network.
namespace {
struct TranslationSlot {
    volatile LONG state;
    char bytes[4092];
};
static_assert(sizeof(TranslationSlot) == 4096);
class TranslationQueue {
    TranslationSlot* slots = nullptr;
    std::map<std::string, std::string, std::less<>> cache;
    std::array<std::string, 128> pending;
    std::mutex lock;
    ULONGLONG lastPoll = 0;
    size_t next = 0;
public:
    TranslationQueue() {
        wchar_t channel[80]{};
        const auto n = GetEnvironmentVariableW(L"PZRE_TRANSLATION_CHANNEL", channel, 80);
        if (!n || n >= 80 || std::wstring_view(channel).substr(0, 20) != L"Local\\PzreTranslate-") return;
        HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
            static_cast<DWORD>(pending.size() * sizeof(TranslationSlot)), channel);
        if (mapping) {
            slots = static_cast<TranslationSlot*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0,
                pending.size() * sizeof(TranslationSlot)));
            CloseHandle(mapping);
        }
    }
    ~TranslationQueue() { if (slots) UnmapViewOfFile(slots); }
    std::string lookup(std::string_view text) {
        if (!slots) return {};
        std::unique_lock<std::mutex> guard(lock, std::try_to_lock);
        if (!guard) return {};
        auto now = GetTickCount64();
        if (now - lastPoll >= 16) {
            lastPoll = now;
            for (size_t i = 0; i < pending.size(); ++i) {
                if (pending[i].empty() || InterlockedCompareExchange(&slots[i].state, 2, 2) != 2) continue;
                auto& slot = slots[i];
                const auto length = strnlen(slot.bytes, sizeof slot.bytes);
                if (length < sizeof slot.bytes && pending[i] != std::string_view(slot.bytes, length))
                    cache[pending[i]].assign(slot.bytes, length);
                pending[i].clear();
                InterlockedExchange(&slot.state, 0);
            }
        }
        const auto hit = cache.find(text);
        if (hit != cache.end()) return hit->second;
        if (cache.size() >= 8192) {
            cache.clear();
            for (const auto& entry : pending) if (!entry.empty()) cache.try_emplace(entry);
        }
        for (size_t i = 0; i < pending.size(); ++i) {
            const auto index = next++ % pending.size();
            if (!pending[index].empty()) continue;
            pending[index].assign(text);
            cache.try_emplace(pending[index]);
            auto& slot = slots[index];
            std::memcpy(slot.bytes, text.data(), text.size());
            slot.bytes[text.size()] = 0;
            InterlockedExchange(&slot.state, 1);
            break;
        }
        return {};
    }
};
}

std::string offlineText(std::string_view text) noexcept
{
    try {
        if (text.size() < 3 || text.size() > 2048 || runtimeConfig().language == "EN" || text.find('\0') != text.npos ||
            text.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") == text.npos ||
            text.find("###") != text.npos || text.find("://") != text.npos ||
            text.find('\\') != text.npos) return {};
        static TranslationQueue queue;
        return queue.lookup(text);
    } catch (...) { return {}; }
}

using DisplayLabels = std::map<std::string, std::string, std::less<>>;

static std::string inventoryLabel(std::string_view text, const DisplayLabels& labels)
{
    for (const std::string_view prefix : {"Amount:", "Remaining:", "Condition:"}) {
        if (text.substr(0, prefix.size()) != prefix) continue;
        const auto value = text.substr(prefix.size());
        const auto translation = labels.find(prefix);
        if (translation != labels.end() && value.find_first_not_of(" 0123456789./%L") == value.npos)
            return translation->second + std::string(value);
    }
    if (text.back() == ')') {
        const auto suffix = text.rfind(" (");
        if (suffix != text.npos) {
            auto state = labels.find(text.substr(suffix + 1));
            if (state != labels.end())
                return std::string(text.substr(0, suffix + 1)) + state->second;
        }
    }
    if (text.substr(0, 5) != "Age: ") return {};
    text.remove_prefix(5);
    auto format = labels.find("Age: %1 days (stale at %2, rotten at %3)");
    if (format == labels.end()) return {};
    std::string output = format->second;
    char slot[] = "%1";
    for (const std::string_view delimiter : {" days (stale at ", ", rotten at ", ")"}) {
        const auto end = text.find(delimiter);
        const auto at = output.find(slot);
        if (!end || end == text.npos || at == output.npos || text.find_first_not_of("0123456789.") != end)
            return {};
        output.replace(at, 2, text.data(), end);
        text.remove_prefix(end + delimiter.size());
        ++slot[1];
    }
    return text.empty() ? output : std::string{};
}

extern "C" __declspec(dllexport) void* PzreShapeLabel(void* result, void* font, const OdinString* label,
    void* options, void* allocator, void* context) noexcept
{
    static const auto original = reinterpret_cast<decltype(&PzreShapeLabel)>(
        reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) + (pzre::c7Layout() ? 0x5d4640 : 0x3f5050));
    OdinString display = *label;
    std::string formatted;
    try {
        if (label->size > 0 && label->size <= 2048 && runtimeConfig().language != "EN") {
            const std::string_view text(label->data, static_cast<size_t>(label->size));
            // The table owns the bytes for the lifetime of the game. Only the
            // shaping input changes; widget IDs and player data remain intact.
            static const auto labels = [] {
                DisplayLabels table;
                const auto& assets = runtimeConfig().bakedAssets;
                auto file = assets.find("bridge/display.tsv");
                if (file != assets.end()) {
                    std::ifstream input(gameFolder() / fs::u8path(file->second));
                    std::string line;
                    while (std::getline(input, line)) {
                        const auto split = line.find('\t');
                        if (split != std::string::npos && split && split + 1 < line.size())
                            table.emplace(line.substr(0, split), line.substr(split + 1));
                    }
                }
                return table;
            }();
            const auto translated = labels.find(text);
            if (translated != labels.end())
                display = { translated->second.data(), static_cast<int64_t>(translated->second.size()) };
            else {
                if (text.back() == ')' || text.front() == 'A' || text.front() == 'R' || text.front() == 'C')
                    formatted = inventoryLabel(text, labels);
                if (formatted.empty()) formatted = offlineText(text);
                if (!formatted.empty())
                    display = { formatted.data(), static_cast<int64_t>(formatted.size()) };
            }
        }
    } catch (...) {}
    return original(result, font, &display, options, allocator, context);
}

// worldmap_draw_quads (1b6561cfb, 0x37a060) copies 112 bytes for each quad into one of two fixed
// staging arenas that are reset every frame, and the fork panics when a frame does not fit:
// "gpu: an arena of 268435456 bytes (CPU) has 6272 left, 60144 asked for at worldmap.odin:774".
// record_worldmap_pass calls it once per labelled street, so a map with thousands of long named
// streets in view asks for hundreds of megabytes; raising the arenas from 10 to 64 to 256 MiB only
// moved that crash. The function itself returns without drawing when its allocation fails, so leave
// out the batches that no longer fit. The same arenas also stage the font atlas (3.2 MB at a time,
// imgui_ensure_font_atlas, after the map pass) and the rest of the frame's UI, whose allocations
// still panic, so a quarter of the arena is kept back for them.
// PZRE_WORKSHOP_WORLDMAP_QUAD_KB lowers the share the map may use, to exercise this path on a small map.
extern "C" __declspec(dllexport) void PzreWorldMapDrawQuads(void* commands, unsigned char* arena, void* pass,
    const int64_t* quads, void* context) noexcept
{
    using Draw = void (*)(void*, unsigned char*, void*, const int64_t*, void*);
    static const auto original = reinterpret_cast<Draw>(
        reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) + (pzre::c7Layout() ? 0x756000 : 0x37a060));
    if (arena && quads) {
        int64_t capacity = 0, used = 0;
        std::memcpy(&capacity, arena + 0x20, sizeof capacity);
        std::memcpy(&used, arena + 0x28, sizeof used);
        const int64_t count = quads[1];
        static const int64_t testBudget = [] {
            wchar_t text[16]{};
            const DWORD length = GetEnvironmentVariableW(L"PZRE_WORKSHOP_WORLDMAP_QUAD_KB", text, 16);
            return length > 0 && length < 16 ? static_cast<int64_t>(_wtoi64(text)) * 1024 : int64_t{0};
        }();
        const int64_t budget = testBudget > 0 ? std::min(testBudget, capacity - capacity / 4) : capacity - capacity / 4;
        if (capacity >= 0x100000 && used >= 0 && used <= capacity && count > 0 &&
            count > (budget - used) / 112) {
            static std::atomic<bool> reported{false};
            if (!reported.exchange(true))
                pzre::log("World map frame exceeded its staging arena; the quads that did not fit were left out");
            return;
        }
    }
    original(commands, arena, pass, quads, context);
}

extern "C" __declspec(dllexport) HANDLE WINAPI PzreCreateFileW(LPCWSTR name, DWORD access, DWORD share,
    LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags, HANDLE templateFile) noexcept
{
    using Create = HANDLE (WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    static const auto original = reinterpret_cast<Create>(GetProcAddress(GetModuleHandleW(L"KERNEL32.dll"), "CreateFileW"));
    if (!original)
        return INVALID_HANDLE_VALUE;
    static thread_local int depth = 0;
    const wchar_t* used = name;
    std::wstring redirected;
    if (depth == 0 && name) {
        ++depth;
        try {
            if (const auto replacement = redirectImportedFile(name)) {
                redirected = *replacement;
                used = redirected.c_str();
            }
        }
        catch (const std::exception& error) {
            log("Imported file redirect failed", error.what());
        }
        --depth;
    }
    return original(used, access, share, security, disposition, flags, templateFile);
}

extern "C" __declspec(dllexport) HANDLE WINAPI PzreCreateFileA(LPCSTR name, DWORD access, DWORD share,
    LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags, HANDLE templateFile) noexcept
{
    using CreateA = HANDLE (WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    using CreateW = HANDLE (WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    static const auto originalA = reinterpret_cast<CreateA>(GetProcAddress(GetModuleHandleW(L"KERNEL32.dll"), "CreateFileA"));
    static const auto originalW = reinterpret_cast<CreateW>(GetProcAddress(GetModuleHandleW(L"KERNEL32.dll"), "CreateFileW"));
    if (!originalA)
        return INVALID_HANDLE_VALUE;
    if (!name)
        return originalA(name, access, share, security, disposition, flags, templateFile);
    const int chars = MultiByteToWideChar(CP_ACP, 0, name, -1, nullptr, 0);
    std::wstring wide(chars > 0 ? static_cast<size_t>(chars) : 1, L'\0');
    if (chars > 0)
        MultiByteToWideChar(CP_ACP, 0, name, -1, wide.data(), chars);
    const wchar_t* used = wide.c_str();
    std::wstring redirected;
    try {
        if (const auto replacement = redirectImportedFile(wide.c_str())) {
            redirected = *replacement;
            used = redirected.c_str();
            if (originalW)
                return originalW(used, access, share, security, disposition, flags, templateFile);
        }
    }
    catch (const std::exception& error) {
        log("Imported file redirect failed", error.what());
    }
    return originalA(name, access, share, security, disposition, flags, templateFile);
}

extern "C" __declspec(dllexport) DWORD WINAPI PzreGetFileAttributesW(LPCWSTR name) noexcept
{
    using GetAttr = DWORD (WINAPI*)(LPCWSTR);
    static const auto original = reinterpret_cast<GetAttr>(GetProcAddress(GetModuleHandleW(L"KERNEL32.dll"), "GetFileAttributesW"));
    if (!original)
        return INVALID_FILE_ATTRIBUTES;
    static thread_local int depth = 0;
    const wchar_t* used = name;
    std::wstring redirected;
    if (depth == 0 && name) {
        ++depth;
        try {
            if (const auto replacement = redirectImportedFile(name)) {
                redirected = *replacement;
                used = redirected.c_str();
            }
        }
        catch (const std::exception& error) {
            log("Imported file attr redirect failed", error.what());
        }
        --depth;
    }
    return original(used);
}

extern "C" __declspec(dllexport) BOOL WINAPI PzreGetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level,
    LPVOID info) noexcept
{
    using GetAttrEx = BOOL (WINAPI*)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
    static const auto original = reinterpret_cast<GetAttrEx>(GetProcAddress(GetModuleHandleW(L"KERNEL32.dll"), "GetFileAttributesExW"));
    if (!original)
        return FALSE;
    static thread_local int depth = 0;
    const wchar_t* used = name;
    std::wstring redirected;
    if (depth == 0 && name) {
        ++depth;
        try {
            if (const auto replacement = redirectImportedFile(name)) {
                redirected = *replacement;
                used = redirected.c_str();
            }
        }
        catch (const std::exception& error) {
            log("Imported file attrEx redirect failed", error.what());
        }
        --depth;
    }
    return original(used, level, info);
}

namespace {
struct PlayLayout {
    uintptr_t harness;
    uintptr_t mode;
    uintptr_t play;
    uintptr_t loop;
    uintptr_t headlessStep;
    uintptr_t saveAndQuit;
};

constexpr PlayLayout de755Play{0x2bb5df0, 0x2ba70f0, 0x4510f0, 0x1da180, 0x6fc0c0, 0x5d26d0};
constexpr PlayLayout ef4Play{0x290a6e8, 0x28fb9e8, 0x14ae70, 0x54c390, 0x21e960, 0x6b6490};
constexpr PlayLayout deb8Play{0x2924008, 0x2915308, 0x288380, 0x5bdce0, 0x6b1b10, 0x199b20};
constexpr PlayLayout fiveAcPlay{0xc11ed0, 0xc031d0, 0x71c690, 0x387d40, 0x6cccd0, 0xd90e0};
constexpr PlayLayout f95Play{0xe77508, 0xe68808, 0x58a320, 0x716260, 0x6457c0, 0x1cce50};
constexpr PlayLayout eightEPlay{0x2c2b9f0, 0x2c1ccf0, 0x192b60, 0x23d9d0, 0x73bed0, 0x6abb00};
constexpr PlayLayout d4Play{0x294a288, 0x293b588, 0x72acc0, 0x754f70, 0x56d580, 0x29ea0};
constexpr PlayLayout a56Play{0xf13f28, 0xf05228, 0x384680, 0x2c6290, 0x16e0a0, 0x602530};
constexpr PlayLayout b1Play{0x2bf4318, 0x2be5558, 0x348250, 0x627a50, 0x7a2630, 0x176860};
constexpr PlayLayout c7Play{0x2c6fde8, 0x2c61008, 0x404a20, 0x7abce0, 0x7623a0, 0x38fe60};
enum class TownGameMode : unsigned char { Playing = 0, PauseMenu = 1, MainMenu = 2, Dead = 8 };
struct NativeUiLayout {
    uintptr_t draw;
    uintptr_t feed;
};

constexpr NativeUiLayout deb8Ui{0x2b9390, 0x7438c0};
constexpr NativeUiLayout fiveAcUi{0x17d9f0, 0x319a30};
constexpr NativeUiLayout f95Ui{0x3c0700, 0xc33c0};
constexpr NativeUiLayout eightEUi{0x6b2f0, 0x2d2740};
constexpr NativeUiLayout d4Ui{0xa31b0, 0x409570};
constexpr NativeUiLayout a56Ui{0x3d9950, 0x2b13d0};
constexpr NativeUiLayout b1Ui{0x36d4d0, 0x78a300};
constexpr NativeUiLayout c7Ui{0x674170, 0x232e0};
std::atomic<pzre::UiScene> nativeUiSuppressed{pzre::UiScene::None};

const NativeUiLayout& nativeUiLayout() noexcept
{
    if (pzre::eightELayout())
        return pzre::c7Layout() ? c7Ui : pzre::b1Layout() ? b1Ui : pzre::a56Layout() ? a56Ui : pzre::d4Layout() ? d4Ui : eightEUi;
    if (pzre::f95Layout())
        return f95Ui;
    return pzre::fiveAcLayout() ? fiveAcUi : deb8Ui;
}

pzre::UiScene uiSceneForMode(TownGameMode mode) noexcept
{
    using pzre::UiScene;
    switch (mode) {
        case TownGameMode::Playing:
        case TownGameMode::Dead: return UiScene::World;
        case TownGameMode::PauseMenu: return UiScene::Pause;
        case TownGameMode::MainMenu: return UiScene::MainMenu;
        default: return UiScene::None;
    }
}

bool suppressNativeUi(pzre::UiScene scene) noexcept
{
    return scene != pzre::UiScene::None && scene == nativeUiSuppressed.load(std::memory_order_acquire);
}

const PlayLayout& playLayout() noexcept
{
    if (pzre::fiveAcLayout())
        return fiveAcPlay;
    if (pzre::f95Layout())
        return f95Play;
    if (pzre::eightELayout())
        return pzre::c7Layout() ? c7Play : pzre::b1Layout() ? b1Play : pzre::a56Layout() ? a56Play : pzre::d4Layout() ? d4Play : eightEPlay;
    if (pzre::deb8Layout())
        return deb8Play;
    return pzre::ef4Layout() ? ef4Play : de755Play;
}

void townFrame(const unsigned char* image, void* context, bool graphical, float seconds,
    const std::vector<pzre::ZombieUpdateBatch>& zombieUpdates) noexcept
{
    try {
        const auto& layout = playLayout();
        const bool eightE = pzre::eightELayout();
        const bool renderModUi = graphical && pzre::nativeWorldLifecycle();
        const auto mode = static_cast<TownGameMode>(image[layout.mode]);
        const bool f95 = pzre::f95Layout();
        const bool standalone = pzre::networkRole() == pzre::NetworkRole::Standalone;
        const auto uiScene = graphical && (pzre::nativeUiHooksAvailable() || eightE) ?
            uiSceneForMode(mode) : pzre::UiScene::None;
        const bool harnessWorld = image[layout.harness] && uiScene != pzre::UiScene::Pause && uiScene != pzre::UiScene::MainMenu;
        const bool enableWorld = (!f95 && !eightE) || standalone;
        const bool playing = enableWorld && (!graphical || harnessWorld ||
            mode == TownGameMode::Playing || mode == TownGameMode::Dead);
        const bool javaWorld = pzre::ef4Layout() || pzre::bridgeLayout() || f95 || eightE;
        const bool playerWorldOpen = playing || (javaWorld && mode == TownGameMode::PauseMenu);
        if (!enableWorld || (!playing && mode == TownGameMode::MainMenu)) {
            if (javaWorld) {
                pzre::finishJavaWorld(image, context);
                pzre::leaveJavaActorWorld();
                pzre::publishJavaTransactionWorld(nullptr);
                pzre::retireWorldFeed();
            }
            pzre::runFjlWorldFrame(false, false);
            pzre::runZbGameLoopFrame(false, false);
            pzre::runLuaWorldFrame(std::nullopt, false, nullptr, nullptr, renderModUi, seconds, nullptr, uiScene);
            if (mode == TownGameMode::MainMenu)
                pzre::runLuaMainMenuFrame(renderModUi && uiScene == pzre::UiScene::MainMenu, seconds);
            return;
        }
        const auto player = pzre::de755Player(image, context);
        if (megaMapOriginNeeded())
            pzre::updateMegaMapOrigin(image, context);
        const pzre::NativeSurvivorFrame survivorFrame(playing && player ? image : nullptr, context);
        const pzre::NativePlayerVitalsFrame vitalsFrame(playerWorldOpen && player ? image : nullptr,
            context, playing && standalone);
        const pzre::NativeCraftActionFrame craftFrame(playing && player ? image : nullptr, context);
        if (javaWorld) {
            pzre::publishJavaTransactionWorld(!f95 && playerWorldOpen && player ? image : nullptr);
            if (playerWorldOpen && player)
                pzre::publishJavaPlayer(image, *player);
            else
                pzre::leaveJavaActorWorld();
        }
        if (!javaWorld || !playing || !player)
            pzre::runFjlWorldFrame(player.has_value(), playing);
        {
            const pzre::ReadableScope zbMemory;
            pzre::runZbGameLoopFrame(player.has_value(), playing);
        }
        pzre::runLuaWorldFrame(player, playing, image, context, renderModUi && (playing || pzre::nativeUiHooksAvailable()),
            seconds, &zombieUpdates, uiScene);
    }
    catch (const std::exception& error) {
        pzre::log("PZ: RE world dispatch failed", error.what());
    }
}

void saveAndLeaveTown(const void* reason, void* context, bool graphical) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const pzre::UiSoundFrame sound(image, context);
    // Keep the player's bindings available through the save worker's final commit.
    using SaveQuit = void (*)(const void*, void*);
    reinterpret_cast<SaveQuit>(image + playLayout().saveAndQuit)(reason, context);
    try {
        pzre::runLuaWorldFrame(pzre::de755Player(image, context), false, image, context);
    }
    catch (const std::exception& error) {
        pzre::log("PZ: RE final save dispatch failed", error.what());
    }
    try {
        pzre::clearForkClick();
        if (pzre::ef4Layout() || pzre::bridgeLayout() || pzre::f95Layout() || pzre::eightELayout()) {
            pzre::finishJavaWorld(image, context);
            pzre::leaveJavaActorWorld();
            pzre::publishJavaTransactionWorld(nullptr);
            pzre::retireWorldFeed();
        }
        pzre::runFjlWorldFrame(false, false);
        pzre::runZbGameLoopFrame(false, false);
        pzre::runLuaWorldFrame(std::nullopt, false, nullptr, nullptr, graphical && pzre::nativeWorldLifecycle());
        if (pzre::nativeZombieAppearanceAvailable())
            pzre::retireDeb8ZombieVisuals();
    }
    catch (const std::exception& error) {
        pzre::log("PZ: RE world teardown failed", error.what());
    }
}

bool captureZombieUpdates(const unsigned char* image) noexcept
{
    if (pzre::de755NetworkRole(image) != pzre::NetworkRole::Standalone)
        return false;
    return ((pzre::ef4Layout() || pzre::deb8Layout() || pzre::f95Layout() || pzre::eightELayout()) &&
        pzre::wantsLuaZombieUpdates()) ||
        ((pzre::ef4Layout() || pzre::bridgeLayout() || pzre::f95Layout()) && pzre::wantsJavaZombieUpdates());
}
}

void setNativeUiSuppressed(UiScene scene) noexcept
{
    nativeUiSuppressed.store(nativeUiHooksAvailable() ? scene : UiScene::None, std::memory_order_release);
}

extern "C" __declspec(dllexport) void PzreDrawNativeUi(void* command, void* draw, void* viewport,
    void* scale, void* target, void* setup, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto scene = uiSceneForMode(static_cast<TownGameMode>(image[playLayout().mode]));
    {
        // Front-end sub-screens (new game, spawn, options, ...) run no bridge
        // frame, so clear the root-menu brand from this per-screen draw hook.
        const auto mode = static_cast<TownGameMode>(image[playLayout().mode]);
        if (mode != TownGameMode::Playing && mode != TownGameMode::PauseMenu &&
            mode != TownGameMode::MainMenu && mode != TownGameMode::Dead)
            pzre::clearLuaBrandMenu();
    }
    const auto original = reinterpret_cast<NativeUiDraw>(image + nativeUiLayout().draw);
    bool suppress = suppressNativeUi(scene);
    if (!suppress && (scene == UiScene::World || scene == UiScene::Pause)) {
        pzre::compositeViewpointIntoVulkanWorld(image, command, target);
    } else if (scene != UiScene::World && scene != UiScene::Pause) {
        pzre::setViewpointVulkanPresented(false);
    }
    if (!suppress) {
        original(command, draw, viewport, scale, target, setup, context);
        drawModUi(original, command, draw, viewport, scale, target, setup, context, false);
    } else {
        const bool retainWorld = scene == UiScene::World || scene == UiScene::Pause;
        if (!drawModUi(original, command, draw, viewport, scale, target, setup, context, retainWorld)) {
            auto claimed = scene;
            nativeUiSuppressed.compare_exchange_strong(claimed, UiScene::None, std::memory_order_acq_rel);
            original(command, draw, viewport, scale, target, setup, context);
            suppress = false;
        }
    }
    static std::atomic<bool> wasSuppressed{false};
    if (wasSuppressed.exchange(suppress, std::memory_order_relaxed) != suppress)
        pzre::noteLoad("ui", "native-draw", true, suppress ? "suppressed" : "restored");
}

extern "C" __declspec(dllexport) void PzreFeedNativeUi(void* ui, const void* event, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto scene = uiSceneForMode(static_cast<TownGameMode>(image[playLayout().mode]));
    const bool suppress = suppressNativeUi(scene);
    static std::atomic<bool> wasSuppressed{false};
    if (wasSuppressed.exchange(suppress, std::memory_order_relaxed) != suppress)
        noteLoad("ui", "native-input", true, suppress ? "suppressed" : "restored");
    if (!suppress) {
        using Feed = void (*)(void*, const void*, void*);
        reinterpret_cast<Feed>(image + nativeUiLayout().feed)(ui, event, context);
    }
}

extern "C" __declspec(dllexport) void PzreDeb8DrawNativeUi(void* command, void* draw, void* viewport,
    void* scale, void* target, void* setup, void* context) noexcept
{
    PzreDrawNativeUi(command, draw, viewport, scale, target, setup, context);
}

extern "C" __declspec(dllexport) void PzreDeb8FeedNativeUi(void* ui, const void* event, void* context) noexcept
{
    PzreFeedNativeUi(ui, event, context);
}

// 8e26fe268's ImGui calls app.set_cursor (RVA 0x23e3b0) every frame. Off the window thread that is a blocking
// round trip through mlw_app.window_call, which spins until the window thread runs the command; a lost round
// trip froze the frame thread for good in graphical 61-mod runs. The window thread's SDL keeps the cursor it
// was given, so only changes are forwarded.
extern "C" __declspec(dllexport) void PzreEightESetCursor(int64_t kind, void* context) noexcept
{
    static int64_t current = -1;
    if (kind == current)
        return;
    current = kind;
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using SetCursor = void (*)(int64_t, void*);
    reinterpret_cast<SetCursor>(image + pzre::FamilyRva{0x23e3b0, 0x755910, 0x2c6c30, 0x6283f0, 0x7aca30}.current())(kind, context);
}

extern "C" __declspec(dllexport) void PzreDe755Play(float delta, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto& layout = playLayout();
    const bool playing = image[layout.mode] == static_cast<unsigned char>(TownGameMode::Playing);
    const bool normalPlay = playing && !image[layout.harness];
    // PZRE_WORKSHOP_FRAME_TIMING_HARNESS=1 also times scripted -run sessions, for repeatable mod benchmarks.
    static const bool timeHarness = [] {
        wchar_t flag[2]{};
        return GetEnvironmentVariableW(L"PZRE_WORKSHOP_FRAME_TIMING_HARNESS", flag, 2) == 1 && flag[0] == L'1';
    }();
    pzre::sampleGameplayFrame(normalPlay || (playing && timeHarness));
    pzre::sampleMemoryQueryFrame(normalPlay);
    const pzre::NativeFishFrame fish(image, context);
    const pzre::UiSoundFrame sound(image, context);
    const pzre::ActorRagdollFrame ragdolls(image, delta);
    pzre::ZombieUpdateFrame updates(captureZombieUpdates(image));
    using Play = void (*)(float, void*);
    {
        const pzre::GameplayTimingScope timing(pzre::GameplayPhase::NativePlay);
        reinterpret_cast<Play>(image + layout.play)(delta, context);
    }
    if (pzre::nativeWorldLifecycle()) {
        const pzre::GameplayTimingScope timing(pzre::GameplayPhase::BridgeFrame);
        townFrame(image, context, true, delta, updates.finish());
    }
}

extern "C" __declspec(dllexport) void PzreDe755PlayLoop(void* frame, void* finish, void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    using PlayLoop = void (*)(void*, void*, void*);
    pzre::de755Playing.store(true, std::memory_order_release);
    reinterpret_cast<PlayLoop>(image + playLayout().loop)(frame, finish, context);
}

extern "C" __declspec(dllexport) void PzreDe755SaveAndLeave(const void* reason, void* context) noexcept
{
    saveAndLeaveTown(reason, context, pzre::de755InPlay());
    pzre::de755Playing.store(false, std::memory_order_release);
    // Both callers are process exit paths. Tear down Lua on the game thread
    // after the final save instead of relying on DLL detach.
    try {
        pzre::sampleGameplayFrame(false);
        pzre::closeLua();
    }
    catch (const std::exception& error) {
        pzre::log("PZ: RE Lua shutdown failed", error.what());
    }
}

extern "C" __declspec(dllexport) void PzreDe755SaveAndReturnToMenu(const void* reason, void* context) noexcept
{
    saveAndLeaveTown(reason, context, true);
}

extern "C" __declspec(dllexport) void PzreDe755HeadlessFrame(void* context) noexcept
{
    const auto* image = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const pzre::NativeFishFrame fish(image, context);
    const pzre::UiSoundFrame sound(image, context);
    pzre::ZombieUpdateFrame updates(captureZombieUpdates(image));
    using Step = void (*)(void*);
    reinterpret_cast<Step>(image + playLayout().headlessStep)(context);
    if (pzre::nativeWorldLifecycle())
        townFrame(image, context, false, 1.f / 60.f, updates.finish());
}

extern "C" __declspec(dllexport) void PzrePumpEvents() noexcept
{
    using Pump = void (*)();
    static const auto original = reinterpret_cast<Pump>(GetProcAddress(GetModuleHandleW(L"SDL2.dll"), "SDL_PumpEvents"));
    if (original)
        original();
    if (nativeLayout())
        return;
    if (!ef4Layout() && !bridgeLayout() && !f95Layout() && !eightELayout()) {
        watchForkContextMenu();
        watchForkHotbar();
    }
    try {
        if (nativeLootStartup()) {
            if (!de755InPlay())
                runLuaMainMenuFrame();
            return;
        }
        if (importedContentReady()) {
            runLuaUnmappedFrame();
            runFjlWorldFrame(true, true);
        }
        else {
            runLuaMainMenuFrame();
        }
    }
    catch (const std::exception& error) {
        log("Imported frame dispatch failed", error.what());
    }
}
}
