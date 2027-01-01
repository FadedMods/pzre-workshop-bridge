#include "save_hooks.hpp"
#include "animation_variables.hpp"
#include "player_motion.hpp"
#include "zombie_melee.hpp"
#include "zombie_motion.hpp"
#include "zombie_updates.hpp"
#include "zombie_visuals.hpp"
#include "java_actors.hpp"
#include "java_transactions.hpp"
#include "world_feed.hpp"
#include "lua_mod_data.hpp"
#include "runtime.hpp"
#include <windows.h>
#include <cstddef>
#include <fstream>
#include <mutex>
#include <utility>

namespace pzre {
namespace {
struct SaveLayout {
    uintptr_t capture;
    uintptr_t setName;
    uintptr_t worldName;
    uintptr_t saveNumber;
    uintptr_t userDirectory;
    uintptr_t userData;
    uintptr_t harness;
};

constexpr SaveLayout legacySave{0x1239f0, 0x1234f0, 0xee2808, 0xee2818, 0xee27b0, 0xee2760, 0xbb5470};
// de755460d save_encode, save_world, and save_slot_path. The save worker uses the
// same slot filename and atomic rename as the legacy fork.
constexpr SaveLayout de755Save{0x5cb280, 0x5cad80, 0x2ee33b0, 0x2ee33c0, 0x2ee3358, 0x2ee3308, 0x2bb5df0};
constexpr SaveLayout ef4Save{0x6af8a0, 0x6af3a0, 0x2c384b0, 0x2c384c0, 0x2c38458, 0x2c38408, 0x290a6e8};
constexpr SaveLayout deb8Save{0x192f00, 0x191b80, 0x2c51bd0, 0x2c51be0, 0x2c51b78, 0x2c51b28, 0x2924008};
constexpr SaveLayout fiveAcSave{0xd2500, 0xd1100, 0xf3fae8, 0xf3faf8, 0xf3fa90, 0xf3fa40, 0xc11ed0};
constexpr SaveLayout f95Save{0x1c6260, 0x1c5d60, 0x11a52d0, 0x11a52e0, 0x11a5278, 0x11a5228, 0xe77508};
constexpr SaveLayout eightESave{0x6a4f10, 0x6a3b10, 0x2f59818, 0x2f59828, 0x2f597c0, 0x2f59770, 0x2c2b9f0};
constexpr SaveLayout d4Save{0x232b0, 0x21eb0, 0x2c780d8, 0x2c780e8, 0x2c78080, 0x2c78030, 0x294a288};
constexpr SaveLayout a56Save{0x5fb940, 0x5fa540, 0x1242188, 0x1242198, 0x1242130, 0x12420e0, 0xf13f28};
constexpr SaveLayout b1Save{0x16fc70, 0x16e870, 0x2f225e8, 0x2f225f8, 0x2f22590, 0x2f22540, 0x2bf4318};
constexpr SaveLayout c7Save{0x389450, 0x388ac0, 0x2fabb78, 0x2fabb88, 0x2fabb20, 0x2fabad0, 0x2c6fde8};

const SaveLayout& saveLayout() noexcept
{
    if (ef4Layout())
        return ef4Save;
    if (fiveAcLayout())
        return fiveAcSave;
    if (f95Layout())
        return f95Save;
    if (eightELayout())
        return pzre::c7Layout() ? c7Save : pzre::b1Layout() ? b1Save : pzre::a56Layout() ? a56Save : pzre::d4Layout() ? d4Save : eightESave;
    if (deb8Layout())
        return deb8Save;
    return de755WorldLayout() ? de755Save : legacySave;
}

struct OdinString {
    const char* data;
    int64_t size;
};

struct SaveStamp {
    uint64_t size;
    uint64_t writeTime;

    bool operator==(const SaveStamp& other) const noexcept
    {
        return size == other.size && writeTime == other.writeTime;
    }
};
static_assert(sizeof(SaveStamp) == 16);

WorldSaveState activeWorld;
std::mutex captureLock;
struct PendingSave {
    uint64_t revision;
    fs::path slot;
    std::string data;
    std::string populationCheckpoint;
};
std::optional<PendingSave> pendingSave;
std::optional<uint64_t> completedRevision;
fs::path committedSlot;

const unsigned char* gameImage() noexcept
{
    return reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
}

fs::path readNativePath(const unsigned char* address)
{
    const auto& path = *reinterpret_cast<const OdinString*>(address);
    if (path.size <= 0 || path.size > 4096 || !readable(path.data, static_cast<size_t>(path.size)))
        return {};
    return fs::u8path(path.data, path.data + path.size);
}

fs::path saveSlot(const unsigned char* image, const SaveLayout& layout, bool next = false)
{
    const auto name = readNativePath(image + layout.worldName);
    if (name.empty() || name != name.filename() || name == L"." || name == L"..")
        return {};
    const auto dir = image[layout.harness] ? fs::path(L"out/harness/saves") :
        image[layout.userData] ? readNativePath(image + layout.userDirectory) : fs::path(L"saves");
    if (dir.empty())
        return {};
    const auto number = *reinterpret_cast<const uint64_t*>(image + layout.saveNumber) + (next ? 1 : 0);
    return dir / name / (number & 1 ? L"slot1.pzsv.cbor" : L"slot0.pzsv.cbor");
}

std::optional<SaveStamp> stamp(const fs::path& path)
{
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info))
        return std::nullopt;
    return SaveStamp{(static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow,
        (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime};
}

fs::path modDataPath(fs::path save)
{
    save += L".workshop";
    return save;
}

fs::path populationPath(fs::path save)
{
    save += L".deadflow";
    return save;
}

void writeStampedData(const fs::path& slot, const fs::path& path, std::string_view bytes)
{
    if (bytes.empty())
        return;
    const auto identity = stamp(slot);
    if (!identity) {
        if (nativeWorldLifecycle())
            throw std::runtime_error("could not read the stamp for the native save slot");
        return;
    }
    auto temporary = path;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw std::runtime_error("could not create the mod data snapshot");
    DWORD wrote = 0;
    const bool written = WriteFile(file, &*identity, sizeof(SaveStamp), &wrote, nullptr) &&
        wrote == sizeof(SaveStamp) &&
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr) &&
        wrote == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!written || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        throw std::runtime_error("could not publish mod data for the native save slot");
    }
}

void writeModData(const fs::path& slot, std::string_view bytes)
{
    if (bytes.empty())
        return;
    writeStampedData(slot, modDataPath(slot), bytes);
    log("Saved Workshop ModData", slot.filename().u8string().c_str());
}

uint64_t setWorld(const OdinString* name, void* context, bool loaded)
{
    if (nativeZombieAppearanceAvailable()) {
        retireDeb8ZombieVisuals();
        clearDeb8ZombieFakeDeaths();
    }
    if (ef4Layout()) {
        clearAnimationVariables();
        clearEf4PlayerMotion();
        clearEf4ZombieMelee();
        clearEf4ZombieMotion();
        retireEf4ZombieUpdates();
    }
    const auto original = gameImage() + saveLayout().setName;
    uint64_t result;
    if (nativeWorldLifecycle()) {
        using SetName = uint32_t (*)(const OdinString*, void*);
        result = reinterpret_cast<SetName>(original)(name, context);
    } else {
        using SetName = uint64_t (*)(const OdinString*, void*);
        result = reinterpret_cast<SetName>(original)(name, context);
    }
    if (loaded && (ef4Layout() || deb8Layout() || f95Layout())) {
        leaveJavaActorWorld();
        publishJavaTransactionWorld(nullptr);
        retireWorldFeed();
    }
    const std::lock_guard<std::mutex> guard(captureLock);
    pendingSave.reset();
    completedRevision.reset();
    committedSlot.clear();
    activeWorld = {activeWorld.revision + 1, loaded};
    return result;
}
}

WorldSaveState worldSaveState() noexcept
{
    return activeWorld;
}

bool nativeSaveWorldUnnamedHarness() noexcept
{
    const auto* image = gameImage();
    const auto& layout = saveLayout();
    const auto& name = *reinterpret_cast<const OdinString*>(image + layout.worldName);
    return image[layout.harness] && name.size == 0;
}

std::string nativeSaveWorldName()
{
    if (!ef4Layout() && !bridgeLayout() && !f95Layout())
        return {};
    const auto& name = *reinterpret_cast<const OdinString*>(gameImage() + saveLayout().worldName);
    if (name.size <= 0 || name.size > 4096 || !readable(name.data, static_cast<size_t>(name.size)))
        return {};
    return std::string(name.data, static_cast<size_t>(name.size));
}

std::string nativeSaveWorldDirectory()
{
    if (!ef4Layout() && !bridgeLayout() && !f95Layout())
        return {};
    const auto slot = saveSlot(gameImage(), saveLayout());
    return slot.empty() ? std::string{} : fs::absolute(slot.parent_path()).lexically_normal().u8string();
}

bool didSaveWorld(uint64_t revision)
{
    const std::lock_guard<std::mutex> guard(captureLock);
    if (completedRevision != revision)
        return false;
    completedRevision.reset();
    return true;
}

namespace {
std::string readStampedData(const fs::path& path, const SaveStamp& actual, bool strict, size_t limit)
{
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) {
        std::error_code error;
        if (strict && (fs::exists(path, error) || error))
            throw std::runtime_error("could not open the saved ModData snapshot");
        return {};
    }
    const auto length = stream.tellg();
    if (length <= static_cast<std::streamoff>(sizeof(SaveStamp)) ||
        length > static_cast<std::streamoff>(limit + sizeof(SaveStamp))) {
        if (strict)
            throw std::runtime_error("invalid saved ModData length");
        log("Cannot load Workshop ModData", "invalid file length");
        return {};
    }
    stream.seekg(0);
    SaveStamp expected{};
    if (!stream.read(reinterpret_cast<char*>(&expected), sizeof expected) || !(expected == actual)) {
        log("Ignoring Workshop ModData from a different native save");
        return {};
    }
    std::string bytes(static_cast<size_t>(length) - sizeof expected, '\0');
    if (!stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) {
        if (strict)
            throw std::runtime_error("incomplete saved ModData snapshot");
        log("Cannot load Workshop ModData", "incomplete file");
        return {};
    }
    return bytes;
}

std::string readModData(const fs::path& slot, const SaveStamp& actual, bool strict)
{
    auto bytes = readStampedData(modDataPath(slot), actual, strict, modDataLimit);
    if (!bytes.empty())
        log("Read Workshop ModData", slot.filename().u8string().c_str());
    return bytes;
}
}

std::string readPopulationCheckpoint()
{
    const std::lock_guard<std::mutex> guard(captureLock);
    const auto slot = saveSlot(gameImage(), saveLayout());
    const auto actual = slot.empty() ? std::optional<SaveStamp>{} : stamp(slot);
    return actual ? readStampedData(populationPath(slot), *actual, false, 1024 * 1024) : std::string{};
}

std::string readWorldModData(const unsigned char* image)
{
    const std::lock_guard<std::mutex> guard(captureLock);
    const auto slot = saveSlot(image, saveLayout());
    if (slot.empty())
        return {};
    const auto actual = stamp(slot);
    if (!actual)
        return {};
    committedSlot = slot;
    return readModData(slot, *actual, false);
}

void saveNamedWorldModData(lua_State* l, uint64_t revision)
{
    const std::lock_guard<std::mutex> guard(captureLock);
    if (!ef4Layout() || networkRole() == NetworkRole::Client || activeWorld.revision != revision || committedSlot.empty())
        throw std::runtime_error("named ModData requires an active committed native save");
    const auto actual = stamp(committedSlot);
    if (!actual)
        throw std::runtime_error("the committed native save is unavailable");
    const auto prior = readModData(committedSlot, *actual, true);
    const auto checkpoint = checkpointNamedModData(l, prior);
    auto* pending = pendingSave && pendingSave->revision == revision ? &*pendingSave : nullptr;
    auto pendingCheckpoint = pending ? checkpointNamedModData(l, pending->data.empty() ? prior : pending->data) : std::string{};
    writeModData(committedSlot, checkpoint);
    if (pending)
        pending->data = std::move(pendingCheckpoint);
}
}

extern "C" __declspec(dllexport) uint64_t PzreSetNewWorldSave(const pzre::OdinString* name, void* context) noexcept
{
    return pzre::setWorld(name, context, false);
}

extern "C" __declspec(dllexport) uint64_t PzreSetLoadedWorldSave(const pzre::OdinString* name, void* context) noexcept
{
    return pzre::setWorld(name, context, true);
}

extern "C" __declspec(dllexport) void* PzreCaptureWorldSave(void* destination, void* context) noexcept
{
    const auto* image = pzre::gameImage();
    const auto& layout = pzre::saveLayout();
    const bool town = pzre::nativeWorldLifecycle();
    pzre::PendingSave pending{pzre::worldSaveState().revision, {}, {}, {}};
    try {
        // Town builds increment the save number just after encoding the world.
        if (town)
            pending.slot = pzre::saveSlot(image, layout, true);
        pending.data = pzre::captureLuaWorldSave(image, context, pending.populationCheckpoint);
    }
    catch (const std::exception& error) {
        pzre::log("Workshop save dispatch error", error.what());
    }
    {
        const std::lock_guard<std::mutex> guard(pzre::captureLock);
        // A failed write may exit before rename. Replace its capture when
        // the next operation starts, before it can launch its save worker.
        pzre::pendingSave.reset();
        if (town ? !pending.slot.empty() : !pending.data.empty())
            pzre::pendingSave.emplace(std::move(pending));
    }
    if (town) {
        const pzre::Ef4PlayerSaveControl playerControl(image);
        using Capture = void (*)(void*, void*);
        reinterpret_cast<Capture>(image + layout.capture)(destination, context);
        return destination;
    }
    using Capture = void* (*)(void*, void*);
    return reinterpret_cast<Capture>(image + layout.capture)(destination, context);
}

extern "C" __declspec(dllexport) BOOL WINAPI PzreCommitWorldSave(
    const wchar_t* from, const wchar_t* to, DWORD flags) noexcept
{
    const std::lock_guard<std::mutex> guard(pzre::captureLock);
    const BOOL saved = MoveFileExW(from, to, flags);
    const DWORD nativeError = GetLastError();
    std::optional<uint64_t> committedRevision;
    try {
        std::optional<pzre::PendingSave> pending;
        pending.swap(pzre::pendingSave);
        if (saved && pending && (pending->slot.empty() ||
                pending->slot.lexically_normal() == pzre::fs::path(to).lexically_normal())) {
            if (pzre::nativeWorldLifecycle()) {
                committedRevision = pending->revision;
                if (pending->revision == pzre::activeWorld.revision)
                    pzre::committedSlot = pending->slot;
            }
            pzre::writeModData(to, pending->data);
            if (!pending->populationCheckpoint.empty())
                pzre::writeStampedData(to, pzre::populationPath(to), pending->populationCheckpoint);
            committedRevision = pending->revision;
        }
    }
    catch (const std::exception& error) {
        pzre::log("Cannot save Workshop ModData", error.what());
    }
    if (committedRevision)
        pzre::completedRevision = *committedRevision;
    SetLastError(nativeError);
    return saved;
}
